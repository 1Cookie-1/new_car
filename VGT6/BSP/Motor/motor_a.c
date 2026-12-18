/*
 * motor_a.c
 *
 * STM32F407VGT6 MotorA board configuration. It wires the STM32 TIM1/GPIO port
 * to the shared TB6612FNG driver and one channel. B/C/D can follow the same
 * pattern while sharing the Motor and MotorDriver implementation.
 */
#include "motor_a.h"

#include "motor_stm32.h"
#include "main.h"
#include "tim.h"

#include <stddef.h>

#define MOTOR_A_MAX_COMPARE 50u  /* ARR=49, so ARR+1=50. */

static MotorStm32PwmTimer s_tim1;
static MotorStm32PwmChannel s_tim1_ch1;
static MotorStm32Channel s_channel_port;
static MotorStm32Stby s_driver_stby;

static MotorDriver s_driver;
static MotorHandle s_motor;
static uint8_t s_initialized;

static const MotorDriverConfig s_driver_config = {
    .port = {
        .ctx = &s_driver_stby,
        .write_stby = MotorStm32_WriteStby
    }
};

static const MotorConfig s_motor_config = {
    .channel = {
        .driver = &s_driver,
        .port = {
            .ctx = &s_channel_port,
            .write_direction = MotorStm32_ChannelWriteDirection,
            .set_compare = MotorStm32_ChannelSetCompare,
            .set_enabled = MotorStm32_ChannelSetEnabled
        },
        .max_compare = MOTOR_A_MAX_COMPARE
    }
};

Motor_Status MotorA_Init(void)
{
    Motor_Status status;

    if (s_initialized) {
        if (MotorDriver_IsFaulted(&s_driver)) {
            return MOTOR_ERR_FAULT;
        }
        return MOTOR_OK;
    }
    if (htim1.Instance != TIM1) {
        return MOTOR_ERR_NOT_INIT;
    }

    s_channel_port.pwm = &s_tim1_ch1;
    s_channel_port.in1_port = MOTOR_A_IN1_GPIO_Port;
    s_channel_port.in1_pin = MOTOR_A_IN1_Pin;
    s_channel_port.in2_port = MOTOR_A_IN2_GPIO_Port;
    s_channel_port.in2_pin = MOTOR_A_IN2_Pin;

    s_driver_stby.port = MOTOR_DRIVER_STBY_GPIO_Port;
    s_driver_stby.pin = MOTOR_DRIVER_STBY_Pin;

    if (!s_driver.initialized) {
        status = MotorDriver_Init(&s_driver, &s_driver_config);
        if (status != MOTOR_OK) {
            return status;
        }
    }
    if (MotorDriver_IsStbyUnknown(&s_driver) ||
        MotorDriver_IsFaulted(&s_driver)) {
        return MOTOR_ERR_FAULT;
    }

    if (!s_tim1.initialized) {
        status = MotorStm32PwmTimer_Init(&s_tim1, &htim1);
        if (status != MOTOR_OK) {
            return status;
        }
    }

    if (!s_tim1_ch1.initialized) {
        status = MotorStm32PwmChannel_Init(&s_tim1_ch1, &s_tim1,
                                           TIM_CHANNEL_1,
                                           MOTOR_A_MAX_COMPARE);
        if (status != MOTOR_OK) {
            return status;
        }
    }

    if (!s_motor.initialized) {
        status = Motor_Init(&s_motor, &s_motor_config);
        if (status != MOTOR_OK) {
            return status;
        }
    }

    s_initialized = 1u;
    return MOTOR_OK;
}

MotorHandle *MotorA_GetHandle(void)
{
    if (!s_initialized) {
        return NULL;
    }
    return &s_motor;
}

Motor_Status MotorA_DriverEnable(void)
{
    if (!s_initialized) {
        return MOTOR_ERR_NOT_INIT;
    }
    return MotorDriver_Enable(&s_driver);
}

Motor_Status MotorA_DriverStandby(void)
{
    if (!s_initialized) {
        return MOTOR_ERR_NOT_INIT;
    }
    return MotorDriver_EnterStandby(&s_driver);
}

Motor_Status MotorA_DriverRecover(void)
{
    if (!s_driver.initialized) {
        return MOTOR_ERR_NOT_INIT;
    }
    return MotorDriver_Recover(&s_driver);
}
