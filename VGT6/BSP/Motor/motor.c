/*
 * motor.c
 *
 * 纯 C 的 Motor 通道编排层。本文件不包含 STM32 HAL 头文件。
 * TB6612FNG 相关的电气语义仍保留在 motor_driver.c 中。
 */
#include "motor.h"

#include <stddef.h>

static uint16_t duty_to_compare(uint16_t duty_permille, uint16_t max_compare)
{
    uint32_t numerator;

    /*
     * API 以千分比（‰）表达占空比，但 TIM1 在 ARR=49 时只有 50 个比较值步进。
     * 这里采用向上取整，确保非零请求不会被量化为 0，同时让 1000 千分比
     * 精确映射到 max_compare。0 千分比在调用本函数前已被拒绝，
     * 不表示任何停机模式。
     */
    numerator = (uint32_t)duty_permille * (uint32_t)max_compare;
    numerator += (MOTOR_DUTY_MAX - 1u);
    return (uint16_t)(numerator / MOTOR_DUTY_MAX);
}

Motor_Status Motor_Init(MotorHandle *motor, const MotorConfig *config)
{
    Motor_Status status;

    if (motor == NULL || config == NULL) {
        return MOTOR_ERR_ARG;
    }
    if (motor->initialized) {
        return MOTOR_ERR_STATE;
    }

    status = MotorDriver_ChannelInit(&motor->channel, &config->channel);
    if (status != MOTOR_OK) {
        return status;
    }

    motor->initialized = 1u;
    return MOTOR_OK;
}

Motor_Status Motor_Drive(MotorHandle *motor,
                         MotorDirection direction,
                         uint16_t duty_permille)
{
    uint16_t compare;

    if (motor == NULL) {
        return MOTOR_ERR_ARG;
    }
    if (!motor->initialized) {
        return MOTOR_ERR_NOT_INIT;
    }
    if (direction != MOTOR_DIR_FORWARD &&
        direction != MOTOR_DIR_REVERSE) {
        return MOTOR_ERR_ARG;
    }
    if (duty_permille == 0u || duty_permille > MOTOR_DUTY_MAX) {
        return MOTOR_ERR_DUTY_RANGE;
    }

    compare = duty_to_compare(duty_permille, motor->channel.max_compare);
    return MotorDriver_ChannelDrive(&motor->channel, direction, compare);
}

Motor_Status Motor_SetDuty(MotorHandle *motor, uint16_t duty_permille)
{
    uint16_t compare;

    if (motor == NULL) {
        return MOTOR_ERR_ARG;
    }
    if (!motor->initialized) {
        return MOTOR_ERR_NOT_INIT;
    }
    if (duty_permille == 0u || duty_permille > MOTOR_DUTY_MAX) {
        return MOTOR_ERR_DUTY_RANGE;
    }

    compare = duty_to_compare(duty_permille, motor->channel.max_compare);
    return MotorDriver_ChannelSetCompare(&motor->channel, compare);
}

Motor_Status Motor_Stop(MotorHandle *motor, MotorStopMode mode)
{
    if (motor == NULL) {
        return MOTOR_ERR_ARG;
    }
    if (!motor->initialized) {
        return MOTOR_ERR_NOT_INIT;
    }
    if (mode != MOTOR_STOP_COAST && mode != MOTOR_STOP_BRAKE) {
        return MOTOR_ERR_ARG;
    }

    return MotorDriver_ChannelStop(&motor->channel, mode);
}

Motor_Status Motor_GetOutput(const MotorHandle *motor, MotorOutput *out)
{
    if (motor == NULL || out == NULL) {
        return MOTOR_ERR_ARG;
    }
    if (!motor->initialized) {
        return MOTOR_ERR_NOT_INIT;
    }

    return MotorDriver_ChannelGetOutput(&motor->channel, out);
}
