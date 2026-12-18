/*
 * motor_driver.c
 *
 * Portable TB6612FNG driver logic. All GPIO/timer access is through callbacks
 * supplied by the board port; this file never includes STM32 HAL headers.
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
 * Stop PWM and remove direction action without touching STBY.
 * Every callback is attempted even after one fails, so this is a best-effort
 * safe state transition. The chip STBY remains owned by MotorDriver.
 * This helper intentionally does not change channel->output: an existing
 * FAULT latch must survive a successful safety write until explicit recovery.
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
     * First make the failing channel safe. The helper attempts every one of
     * its three callbacks even if an earlier callback fails.
     */
    (void)channel_write_safe_outputs(channel);

    /*
     * The chip-level STBY is shared. Pulling it low is the only chip-wide
     * shutdown available from this layer; try it regardless of which channel
     * failed. A successful port callback is recorded, but it is not treated as
     * physical confirmation of the external STBY pin.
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
     * A channel fault affects the whole shared driver. Best-effort safe
     * outputs are applied to every other registered channel as well, even if
     * STBY could not be confirmed low. Continue through failures so one bad
     * channel callback cannot skip safety work for later channels.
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

    /* Channel and driver faults are latched regardless of the STBY result. */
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
     * A duty-only update must not toggle direction pins. If direction is
     * changing, first force PWM low, then change IN1/IN2, then re-establish the
     * requested duty. This avoids applying a non-zero PWM to the new direction
     * during the transition.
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
     * PWM is first forced to zero. This is deliberately not called COAST:
     * with valid direction pins and PWM=0 this is a short-brake condition.
     */
    status = channel->port.set_compare(channel->port.ctx, 0u);
    if (status != MOTOR_OK) {
        channel_fail_safe(channel);
        return MOTOR_ERR_HW;
    }

    if (mode == MOTOR_STOP_COAST) {
        /*
         * Toshiba TB6612FNG COAST: IN1=0, IN2=0, PWM=1, STBY=1.
         * The PWM channel is kept enabled so PWM=1 is a real high level, not
         * a disabled output or a 0% duty request.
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
         * TB6612FNG short brake: IN1=1, IN2=1, PWM arbitrary, STBY=1.
         * PWM=0 is permitted and is the low-switching choice here.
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
