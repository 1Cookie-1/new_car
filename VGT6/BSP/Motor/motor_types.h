/*
 * motor_types.h
 *
 * Pure-C common types for the motor BSP.
 *
 * This header intentionally has no STM32 HAL dependency.
 */
#ifndef MOTOR_TYPES_H
#define MOTOR_TYPES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Requested duty is expressed in permille and quantized by the PWM port. */
#define MOTOR_DUTY_MAX 1000u

typedef enum {
    MOTOR_OK = 0,
    MOTOR_ERR_ARG,             /* Null pointer, invalid field, or bad channel. */
    MOTOR_ERR_NOT_INIT,        /* The driver or channel has not been initialized. */
    MOTOR_ERR_DUTY_RANGE,      /* Requested duty is outside 1..MOTOR_DUTY_MAX. */
    MOTOR_ERR_STATE,           /* Operation is not valid in the current state. */
    MOTOR_ERR_STANDBY,         /* The shared driver is in STBY=0. */
    MOTOR_ERR_HW,              /* The hardware port reported a failure. */
    MOTOR_ERR_FAULT            /* The channel is latched in a fault state. */
} Motor_Status;

typedef enum {
    MOTOR_DIR_FORWARD = 0,
    MOTOR_DIR_REVERSE = 1
} MotorDirection;

typedef enum {
    MOTOR_STOP_COAST = 0,
    MOTOR_STOP_BRAKE = 1
} MotorStopMode;

typedef enum {
    MOTOR_OUTPUT_DISABLED = 0,
    MOTOR_OUTPUT_FORWARD,
    MOTOR_OUTPUT_REVERSE,
    MOTOR_OUTPUT_COAST,
    MOTOR_OUTPUT_BRAKE,
    MOTOR_OUTPUT_FAULT
} MotorOutput;

#ifdef __cplusplus
}
#endif

#endif /* MOTOR_TYPES_H */
