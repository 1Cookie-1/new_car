/*
 * motor.h
 *
 * Public Motor channel API. This is the interface intended for future
 * board-level motor uses such as MotorA/MotorB/MotorC/MotorD.
 *
 * The Motor layer performs validation, maps permille duty to timer compare
 * counts, and forwards output requests to the concrete TB6612FNG driver. It
 * does not include any STM32 HAL header and has no direct access to STBY.
 *
 * Safety semantics:
 *   - Motor_Drive() is the only operation that sets direction and drive duty.
 *     Direction changes use a zero-PWM intermediate state before IN1/IN2 change.
 *   - A requested duty of zero is rejected; stopping must be explicit through
 *     Motor_Stop(MOTOR_STOP_COAST) or Motor_Stop(MOTOR_STOP_BRAKE).
 *   - Motor_Stop() never calls MotorDriver_Enable() or
 *     MotorDriver_EnterStandby(). STBY is not changed by any Motor operation.
 *   - Motor_Init() does not enable the driver or start PWM.
 *
 * Duty quantization:
 *   - The API accepts 1..1000 permille, but that is a software request, not a
 *     claim of 1001 hardware steps. With the current TIM1 ARR=49 there are only
 *     50 compare steps (about 2 % per step).
 *   - Conversion rounds upward. Every non-zero permille request maps to a
 *     non-zero compare value, and 1000 permille maps to max_compare (50).
 *   - Zero permille is not a drive or stop state; it is rejected. COAST,
 *     BRAKE and disabled are separate operations/states.
 */
#ifndef MOTOR_H
#define MOTOR_H

#include "motor_types.h"
#include "motor_driver.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    MotorDriverChannelConfig channel;
} MotorConfig;

typedef struct {
    MotorDriverChannel channel;
    uint8_t initialized;
} MotorHandle;

/*
 * Initializes one logical motor channel. The referenced MotorDriver must
 * already have been initialized. The channel starts disabled with IN1/IN2 low
 * and compare value zero; STBY is not touched and PWM is not started.
 * MotorHandle must be zero-initialized before its first Motor_Init().
 */
Motor_Status Motor_Init(MotorHandle *motor, const MotorConfig *config);

/*
 * Drive in the requested direction at duty_permille (1..MOTOR_DUTY_MAX).
 * STBY must be 1. Direction changes go through compare=0 before changing
 * IN1/IN2. duty_permille is quantized to the timer compare resolution.
 */
Motor_Status Motor_Drive(MotorHandle *motor,
                         MotorDirection direction,
                         uint16_t duty_permille);

/*
 * Changes duty without changing direction. Valid only while already driving.
 * A zero or out-of-range request is rejected.
 */
Motor_Status Motor_SetDuty(MotorHandle *motor, uint16_t duty_permille);

/*
 * Explicit channel stop. COAST maps to IN1=0, IN2=0, PWM=1, STBY=1.
 * BRAKE maps to IN1=1, IN2=1, STBY=1. STBY is never written here.
 */
Motor_Status Motor_Stop(MotorHandle *motor, MotorStopMode mode);

Motor_Status Motor_GetOutput(const MotorHandle *motor, MotorOutput *out);

#ifdef __cplusplus
}
#endif

#endif /* MOTOR_H */
