/*
 * motor_driver.c
 *
 * 可移植的 TB6612FNG 驱动器逻辑。所有 GPIO/定时器访问都通过板级端口
 * 提供的回调函数（Callback）完成；本文件不包含 STM32 HAL 头文件。
 */
#include "motor_driver.h"

#include <stddef.h>

static uint8_t valid_direction(MotorDirection direction)
{
    return (direction == MOTOR_DIR_FORWARD) ||
           (direction == MOTOR_DIR_REVERSE);
}

static void direction_to_pins(MotorDirection direction,
                              uint8_t *in1, uint8_t *in2)
{
    if (direction == MOTOR_DIR_FORWARD) {
        *in1 = 1u;
        *in2 = 0u;
    } else {
        *in1 = 0u;
        *in2 = 1u;
    }
}

static uint8_t channel_is_registered(const MotorDriver *driver,
                                     const MotorDriverChannel *channel)
{
    uint8_t i;

    for (i = 0u; i < driver->channel_count; ++i) {
        if (driver->channels[i] == channel) {
            return 1u;
        }
    }
    return 0u;
}

#define DRIVER_FAULT_STBY_LOW    0x01u
#define DRIVER_FAULT_STBY_HIGH   0x02u
#define DRIVER_FAULT_CHANNEL     0x04u

/*
 * 停止 PWM（脉宽调制）并清除方向动作，但不触碰 STBY（待机控制）。
 * 即使某个回调失败，也会继续尝试其余所有回调，因此这是一个尽力而为的
 * 安全状态转换。芯片 STBY 仍由 MotorDriver 统一管理。
 * 该辅助函数有意不修改 channel->output：已有的 FAULT 锁存必须在
 * 成功执行安全写入后继续保持，直到显式恢复。
 */
static Motor_Status channel_write_safe_outputs(MotorDriverChannel *channel)
{
    Motor_Status result = MOTOR_OK;
    Motor_Status status;

    status = channel->port.set_enabled(channel->port.ctx, 0u);
    if (status != MOTOR_OK) {
        result = MOTOR_ERR_HW;
    }

    status = channel->port.set_compare(channel->port.ctx, 0u);
    if (status != MOTOR_OK) {
        result = MOTOR_ERR_HW;
    }

    status = channel->port.write_direction(channel->port.ctx, 0u, 0u);
    if (status != MOTOR_OK) {
        result = MOTOR_ERR_HW;
    }

    channel->pwm_enabled = 0u;
    channel->compare = 0u;
    return result;
}

static void channel_mark_fault(MotorDriverChannel *channel)
{
    if (channel->driver != NULL) {
        channel->driver->fault_mask |= DRIVER_FAULT_CHANNEL;
    }
    channel->output = MOTOR_OUTPUT_FAULT;
}

static void channel_fail_safe(MotorDriverChannel *channel)
{
    MotorDriver *driver = channel->driver;
    Motor_Status status;
    uint8_t i;

    /*
     * 首先让故障通道进入安全状态。该辅助函数会尝试三个回调中的每一个，
     * 即使前面的回调失败也不会跳过。
     */
    (void)channel_write_safe_outputs(channel);

    /*
     * 芯片级 STBY 是共享资源。将其拉低是本层唯一可用的芯片级关断手段；
     * 无论哪个通道发生故障，都应尝试拉低。端口回调成功只做记录，
     * 不视为对外部 STBY 引脚的物理确认。
     */
    if (driver != NULL && driver->initialized) {
        status = driver->stby.write_stby(driver->stby.ctx, 0u);
        if (status == MOTOR_OK) {
            driver->enabled = 0u;
            driver->stby_unknown = 0u;
        } else {
            driver->stby_unknown = 1u;
            driver->fault_mask |= DRIVER_FAULT_STBY_LOW;
        }
    }

    /*
     * 一个通道故障会影响整个共享驱动器。因此即使 STBY 未能确认拉低，
     * 也会对每个其他已注册通道执行尽力而为的安全输出。
     * 某个通道回调失败后仍继续处理后续通道，不能因为一次失败而跳过
     * 其他通道的安全工作。
     */
    if (driver != NULL) {
        for (i = 0u; i < driver->channel_count; ++i) {
            MotorDriverChannel *other = driver->channels[i];

            if (other == channel) {
                continue;
            }
            status = channel_write_safe_outputs(other);
            if (status != MOTOR_OK) {
                other->output = MOTOR_OUTPUT_FAULT;
                driver->fault_mask |= DRIVER_FAULT_CHANNEL;
            } else if (other->output != MOTOR_OUTPUT_FAULT) {
                other->output = MOTOR_OUTPUT_DISABLED;
            }
        }
    }

    /* 无论 STBY 操作成功还是失败，都锁存通道故障和驱动器故障。 */
    channel_mark_fault(channel);
}

static uint8_t driver_has_channel_fault(const MotorDriver *driver)
{
    uint8_t i;

    if (driver == NULL) {
        return 0u;
    }
    for (i = 0u; i < driver->channel_count; ++i) {
        if (driver->channels[i]->output == MOTOR_OUTPUT_FAULT) {
            return 1u;
        }
    }
    return 0u;
}

static uint8_t driver_has_fault(const MotorDriver *driver)
{
    if (driver == NULL || !driver->initialized) {
        return 0u;
    }
    return (driver->fault_mask != 0u) ||
           (driver->stby_unknown != 0u) ||
           driver_has_channel_fault(driver);
}

static Motor_Status channel_ready_for_motion(const MotorDriverChannel *channel)
{
    if (!channel->attached) {
        return MOTOR_ERR_NOT_INIT;
    }
    if (channel->driver == NULL || !channel->driver->initialized) {
        return MOTOR_ERR_NOT_INIT;
    }
    if (driver_has_fault(channel->driver)) {
        return MOTOR_ERR_FAULT;
    }
    if (!channel->driver->enabled) {
        return MOTOR_ERR_STANDBY;
    }
    return MOTOR_OK;
}

Motor_Status MotorDriver_Init(MotorDriver *driver,
                              const MotorDriverConfig *config)
{
    Motor_Status status;
    uint8_t i;

    if (driver == NULL || config == NULL ||
        config->port.write_stby == NULL) {
        return MOTOR_ERR_ARG;
    }


    if (driver->initialized) {
        return MOTOR_ERR_STATE;
    }

    driver->stby = config->port;
    driver->channel_count = 0u;
    for (i = 0u; i < MOTOR_DRIVER_MAX_CHANNELS; ++i) {
        driver->channels[i] = NULL;
    }
    driver->initialized = 1u;
    driver->enabled = 0u;
    driver->stby_unknown = 0u;
    driver->fault_mask = 0u;

    status = config->port.write_stby(config->port.ctx, 0u);
    if (status != MOTOR_OK) {
        driver->fault_mask |= DRIVER_FAULT_STBY_LOW;
        driver->stby_unknown = 1u;
        return status;
    }
    return MOTOR_OK;
}

Motor_Status MotorDriver_Enable(MotorDriver *driver)
{
    Motor_Status status;
    uint8_t i;

    if (driver == NULL || !driver->initialized) {
        return MOTOR_ERR_NOT_INIT;
    }
    if (driver_has_fault(driver)) {
        return MOTOR_ERR_FAULT;
    }
    if (driver->channel_count == 0u) {
        return MOTOR_ERR_STATE;
    }

    for (i = 0u; i < driver->channel_count; ++i) {
        if (driver->channels[i]->output != MOTOR_OUTPUT_DISABLED) {
            return MOTOR_ERR_STATE;
        }
    }

    status = driver->stby.write_stby(driver->stby.ctx, 1u);
    if (status != MOTOR_OK) {
        driver->fault_mask |= DRIVER_FAULT_STBY_HIGH;
        driver->stby_unknown = 1u;
        return status;
    }
    driver->stby_unknown = 0u;
    driver->enabled = 1u;
    return MOTOR_OK;
}

Motor_Status MotorDriver_EnterStandby(MotorDriver *driver)
{
    Motor_Status result;
    Motor_Status status;
    uint8_t i;

    if (driver == NULL || !driver->initialized) {
        return MOTOR_ERR_NOT_INIT;
    }

    status = driver->stby.write_stby(driver->stby.ctx, 0u);
    if (status != MOTOR_OK) {
        driver->fault_mask |= DRIVER_FAULT_STBY_LOW;
        driver->stby_unknown = 1u;
        result = status;
    } else {
        driver->stby_unknown = 0u;
        driver->enabled = 0u;
        result = MOTOR_OK;
    }

    for (i = 0u; i < driver->channel_count; ++i) {
        MotorDriverChannel *channel = driver->channels[i];

        status = channel_write_safe_outputs(channel);
        if (status != MOTOR_OK) {
            channel->output = MOTOR_OUTPUT_FAULT;
            driver->fault_mask |= DRIVER_FAULT_CHANNEL;
            if (result == MOTOR_OK) {
                result = status;
            }
        } else if (channel->output != MOTOR_OUTPUT_FAULT) {
            channel->output = MOTOR_OUTPUT_DISABLED;
        }
    }

    if (result != MOTOR_OK) {
        return result;
    }
    if (driver_has_fault(driver)) {
        return MOTOR_ERR_FAULT;
    }
    return MOTOR_OK;
}

uint8_t MotorDriver_IsEnabled(const MotorDriver *driver)
{
    if (driver == NULL || !driver->initialized) {
        return 0u;
    }
    if (driver_has_fault(driver)) {
        return 0u;
    }
    return driver->enabled;
}

uint8_t MotorDriver_IsFaulted(const MotorDriver *driver)
{
    return driver_has_fault(driver);
}

uint8_t MotorDriver_IsStbyUnknown(const MotorDriver *driver)
{
    if (driver == NULL || !driver->initialized) {
        return 1u;
    }
    return (driver->stby_unknown != 0u);
}

Motor_Status MotorDriver_Recover(MotorDriver *driver)
{
    Motor_Status result;
    Motor_Status status;
    uint8_t all_ok;
    uint8_t i;

    if (driver == NULL || !driver->initialized) {
        return MOTOR_ERR_NOT_INIT;
    }
    if (!driver_has_fault(driver)) {
        return MOTOR_OK;
    }

    all_ok = 1u;
    status = driver->stby.write_stby(driver->stby.ctx, 0u);
    if (status != MOTOR_OK) {
        driver->fault_mask |= DRIVER_FAULT_STBY_LOW;
        driver->stby_unknown = 1u;
        result = status;
        all_ok = 0u;
    } else {
        driver->stby_unknown = 0u;
        driver->enabled = 0u;
        result = MOTOR_OK;
    }

    for (i = 0u; i < driver->channel_count; ++i) {
        MotorDriverChannel *channel = driver->channels[i];

        status = channel_write_safe_outputs(channel);
        if (status != MOTOR_OK) {
            channel->output = MOTOR_OUTPUT_FAULT;
            driver->fault_mask |= DRIVER_FAULT_CHANNEL;
            if (all_ok) {
                result = status;
            }
            all_ok = 0u;
        }
    }

    if (!all_ok) {
        return result;
    }

    driver->fault_mask = 0u;
    for (i = 0u; i < driver->channel_count; ++i) {
        driver->channels[i]->output = MOTOR_OUTPUT_DISABLED;
        driver->channels[i]->pwm_enabled = 0u;
        driver->channels[i]->compare = 0u;
    }
    return MOTOR_OK;
}

Motor_Status MotorDriver_ChannelInit(MotorDriverChannel *channel,
                                     const MotorDriverChannelConfig *config)
{
    MotorDriver *driver;
    Motor_Status status;
    uint8_t registered;

    if (channel == NULL || config == NULL || config->driver == NULL ||
        config->port.write_direction == NULL ||
        config->port.set_compare == NULL ||
        config->port.set_enabled == NULL ||
        config->max_compare == 0u) {
        return MOTOR_ERR_ARG;
    }

    driver = config->driver;
    if (!driver->initialized) {
        return MOTOR_ERR_NOT_INIT;
    }
    if (driver_has_fault(driver)) {
        return MOTOR_ERR_FAULT;
    }
    if (channel->attached && channel->driver != NULL &&
        channel->driver != driver) {
        return MOTOR_ERR_STATE;
    }

    registered = channel_is_registered(driver, channel);
    if (!registered &&
        driver->channel_count >= MOTOR_DRIVER_MAX_CHANNELS) {
        return MOTOR_ERR_STATE;
    }

    channel->driver = driver;
    channel->port = config->port;
    channel->max_compare = config->max_compare;
    channel->compare = 0u;
    channel->pwm_enabled = 0u;
    channel->output = MOTOR_OUTPUT_DISABLED;
    channel->attached = registered ? 1u : 0u;

    status = channel_write_safe_outputs(channel);
    if (status != MOTOR_OK) {
        channel_fail_safe(channel);
        return status;
    }

    if (!registered) {
        driver->channels[driver->channel_count] = channel;
        ++driver->channel_count;
        channel->attached = 1u;
    }
    return MOTOR_OK;
}

Motor_Status MotorDriver_ChannelDrive(MotorDriverChannel *channel,
                                      MotorDirection direction,
                                      uint16_t compare)
{
    Motor_Status status;
    MotorOutput target_output;
    uint8_t in1;
    uint8_t in2;

    if (channel == NULL) {
        return MOTOR_ERR_ARG;
    }
    status = channel_ready_for_motion(channel);
    if (status != MOTOR_OK) {
        return status;
    }
    if (!valid_direction(direction)) {
        return MOTOR_ERR_ARG;
    }
    if (compare == 0u || compare > channel->max_compare) {
        return MOTOR_ERR_ARG;
    }

    direction_to_pins(direction, &in1, &in2);
    target_output = (direction == MOTOR_DIR_FORWARD)
                        ? MOTOR_OUTPUT_FORWARD
                        : MOTOR_OUTPUT_REVERSE;

    /*
     * 仅修改占空比时，不能翻转方向引脚。方向切换时，先把 PWM 强制为低，
     * 再改变 IN1/IN2，最后恢复请求的占空比。这样可以避免方向切换过程中
     * 把非零 PWM 施加到新方向。
     */
    if (channel->output == target_output && channel->pwm_enabled) {
        status = channel->port.set_compare(channel->port.ctx, compare);
        if (status != MOTOR_OK) {
            channel_fail_safe(channel);
            return MOTOR_ERR_HW;
        }
        channel->compare = compare;
        return MOTOR_OK;
    }

    status = channel->port.set_compare(channel->port.ctx, 0u);
    if (status != MOTOR_OK) {
        channel_fail_safe(channel);
        return MOTOR_ERR_HW;
    }

    status = channel->port.write_direction(channel->port.ctx, in1, in2);
    if (status != MOTOR_OK) {
        channel_fail_safe(channel);
        return MOTOR_ERR_HW;
    }

    if (!channel->pwm_enabled) {
        status = channel->port.set_enabled(channel->port.ctx, 1u);
        if (status != MOTOR_OK) {
            channel_fail_safe(channel);
            return MOTOR_ERR_HW;
        }
        channel->pwm_enabled = 1u;
    }

    status = channel->port.set_compare(channel->port.ctx, compare);
    if (status != MOTOR_OK) {
        channel_fail_safe(channel);
        return MOTOR_ERR_HW;
    }

    channel->compare = compare;
    channel->output = target_output;
    return MOTOR_OK;
}

Motor_Status MotorDriver_ChannelSetCompare(MotorDriverChannel *channel,
                                           uint16_t compare)
{
    Motor_Status status;

    if (channel == NULL) {
        return MOTOR_ERR_ARG;
    }
    status = channel_ready_for_motion(channel);
    if (status != MOTOR_OK) {
        return status;
    }
    if (channel->output != MOTOR_OUTPUT_FORWARD &&
        channel->output != MOTOR_OUTPUT_REVERSE) {
        return MOTOR_ERR_STATE;
    }
    if (compare == 0u || compare > channel->max_compare) {
        return MOTOR_ERR_ARG;
    }

    status = channel->port.set_compare(channel->port.ctx, compare);
    if (status != MOTOR_OK) {
        channel_fail_safe(channel);
        return MOTOR_ERR_HW;
    }

    channel->compare = compare;
    return MOTOR_OK;
}

Motor_Status MotorDriver_ChannelStop(MotorDriverChannel *channel,
                                     MotorStopMode mode)
{
    Motor_Status status;

    if (channel == NULL) {
        return MOTOR_ERR_ARG;
    }
    status = channel_ready_for_motion(channel);
    if (status != MOTOR_OK) {
        return status;
    }
    if (mode != MOTOR_STOP_COAST && mode != MOTOR_STOP_BRAKE) {
        return MOTOR_ERR_ARG;
    }

    /*
     * 先把 PWM 强制为 0。此处有意不称为 COAST：在方向引脚仍然有效的情况下，
     * PWM=0 属于短刹车状态。
     */
    status = channel->port.set_compare(channel->port.ctx, 0u);
    if (status != MOTOR_OK) {
        channel_fail_safe(channel);
        return MOTOR_ERR_HW;
    }

    if (mode == MOTOR_STOP_COAST) {
        /*
         * 东芝 TB6612FNG 的 COAST（滑行）：IN1=0、IN2=0、PWM=1、STBY=1。
         * 保持 PWM 通道使能，确保 PWM=1 是真实高电平，而不是禁用输出
         * 或 0% 占空比请求。
         */
        status = channel->port.write_direction(channel->port.ctx, 0u, 0u);
        if (status != MOTOR_OK) {
            channel_fail_safe(channel);
            return MOTOR_ERR_HW;
        }
        if (!channel->pwm_enabled) {
            status = channel->port.set_enabled(channel->port.ctx, 1u);
            if (status != MOTOR_OK) {
                channel_fail_safe(channel);
                return MOTOR_ERR_HW;
            }
            channel->pwm_enabled = 1u;
        }
        status = channel->port.set_compare(channel->port.ctx,
                                           channel->max_compare);
        if (status != MOTOR_OK) {
            channel_fail_safe(channel);
            return MOTOR_ERR_HW;
        }
        channel->compare = channel->max_compare;
        channel->output = MOTOR_OUTPUT_COAST;
    } else {
        /*
         * TB6612FNG 短刹车：IN1=1、IN2=1、PWM 任意、STBY=1。
         * 允许 PWM=0，本实现选择低电平开关方案。
         */
        status = channel->port.write_direction(channel->port.ctx, 1u, 1u);
        if (status != MOTOR_OK) {
            channel_fail_safe(channel);
            return MOTOR_ERR_HW;
        }
        if (!channel->pwm_enabled) {
            status = channel->port.set_enabled(channel->port.ctx, 1u);
            if (status != MOTOR_OK) {
                channel_fail_safe(channel);
                return MOTOR_ERR_HW;
            }
            channel->pwm_enabled = 1u;
        }
        channel->compare = 0u;
        channel->output = MOTOR_OUTPUT_BRAKE;
    }

    return MOTOR_OK;
}

Motor_Status MotorDriver_ChannelGetOutput(const MotorDriverChannel *channel,
                                          MotorOutput *out)
{
    if (channel == NULL || out == NULL) {
        return MOTOR_ERR_ARG;
    }
    if (!channel->attached) {
        return MOTOR_ERR_NOT_INIT;
    }
    *out = channel->output;
    return MOTOR_OK;
}
