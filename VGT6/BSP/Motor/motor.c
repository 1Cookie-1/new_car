/*
 * motor.c
 *
 * Pure-C Motor channel orchestration. This file does not include STM32 HAL
 * headers. TB6612FNG-specific electrical semantics remain in motor_driver.c.
 */
#include "motor.h"

#include <stddef.h>

static uint16_t duty_to_compare(uint16_t duty_permille, uint16_t max_compare)
{
    uint32_t numerator;

    /*
     * The API is expressed in permille, but TIM1 with ARR=49 resolves only 50
     * compare steps. Round upward so a non-zero request never becomes zero and
     * 1000 permille maps exactly to max_compare. Zero permille is rejected
     * before this function is called and has no stop-mode meaning.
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
