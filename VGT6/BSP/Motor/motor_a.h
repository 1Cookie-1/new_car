/*
 * motor_a.h
 *
 * MotorA board adapter for STM32F407VGT6.
 *
 * Hardware mapping from the current CubeMX configuration:
 *   PWM : PE9 / TIM1_CH1, 168 MHz timer clock, PSC=167, ARR=49 -> 20 kHz
 *   IN1 : PB0 / MOTOR_A_IN1
 *   IN2 : PB1 / MOTOR_A_IN2
 *   STBY: PB12 / MOTOR_DRIVER_STBY (shared by both channels of this driver)
 *
 * MotorA_Init() first drives STBY low, then initializes the channel, and
 * leaves it disabled. It does not enable the driver and does not start PWM.
 * MotorA_DriverEnable() is an explicit future system-level operation.
 * If driver initialization reports a STBY failure, MotorA_Init() returns the
 * error and leaves the driver faulted. MotorA_DriverRecover() can perform the
 * explicit STBY/safety recovery; MotorA_Init() can then be retried. Recovery
 * leaves STBY low and does not enable the driver.
 *
 * Preconditions for MotorA_Init(): CubeMX MX_GPIO_Init() and MX_TIM1_Init()
 * have already run. This module does not call itself from main() or any
 * Application/Executor path.
 */
#ifndef MOTOR_A_H
#define MOTOR_A_H

#include "motor.h"

#ifdef __cplusplus
extern "C" {
#endif

Motor_Status MotorA_Init(void);
MotorHandle *MotorA_GetHandle(void);
Motor_Status MotorA_DriverEnable(void);
Motor_Status MotorA_DriverStandby(void);

/* Explicit STBY/safety recovery; leaves STBY low and does not enable PWM. */
Motor_Status MotorA_DriverRecover(void);

#ifdef __cplusplus
}
#endif

#endif /* MOTOR_A_H */
