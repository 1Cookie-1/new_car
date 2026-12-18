/*
 * motor_types.h
 *
 * 电机 BSP（板级支持包）的纯 C 公共类型定义。
 *
 * 本头文件有意不依赖 STM32 HAL（硬件抽象层）。
 */
#ifndef MOTOR_TYPES_H
#define MOTOR_TYPES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 请求占空比以千分比（‰）表示，由 PWM（脉宽调制）端口负责量化。 */
#define MOTOR_DUTY_MAX 1000u

typedef enum {
    MOTOR_OK = 0,
    MOTOR_ERR_ARG,             /* 空指针、无效字段或错误通道。 */
    MOTOR_ERR_NOT_INIT,        /* 驱动器或通道尚未初始化。 */
    MOTOR_ERR_DUTY_RANGE,      /* 请求占空比超出 1..MOTOR_DUTY_MAX 范围。 */
    MOTOR_ERR_STATE,           /* 当前状态下该操作无效。 */
    MOTOR_ERR_STANDBY,         /* 共享驱动器处于 STBY（待机控制）=0 状态。 */
    MOTOR_ERR_HW,              /* 硬件端口返回失败。 */
    MOTOR_ERR_FAULT            /* 通道已锁存在故障状态。 */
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
