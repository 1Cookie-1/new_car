/*
 * motor_a.h
 *
 * STM32F407VGT6 的 MotorA 板级适配层。
 *
 * 当前 CubeMX 配置对应的硬件映射：
 *   PWM（脉宽调制）: PE9 / TIM1_CH1，定时器时钟 168 MHz，PSC=167，ARR=49 -> 20 kHz
 *   IN1 : PB0 / MOTOR_A_IN1
 *   IN2 : PB1 / MOTOR_A_IN2
 *   STBY（待机控制）: PB12 / MOTOR_DRIVER_STBY（由该驱动器的两个通道共享）
 *
 * MotorA_Init() 先将 STBY 拉低，再初始化通道，并使通道保持禁用状态；
 * 它不使能驱动器，也不启动 PWM。MotorA_DriverEnable() 是未来系统层的
 * 显式操作。如果驱动器初始化报告 STBY 失败，MotorA_Init() 会返回该错误，
 * 并让驱动器保持故障状态。MotorA_DriverRecover() 可以执行显式的
 * STBY/安全检查恢复；之后可以重试 MotorA_Init()。恢复过程保持 STBY 为低，
 * 不会使能驱动器。
 *
 * 调用 MotorA_Init() 的前提：CubeMX 的 MX_GPIO_Init() 和 MX_TIM1_Init()
 * 已经执行完毕。本模块不由 main() 或任何 Application/Executor 路径自动调用。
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

/* 显式执行 STBY/安全恢复；保持 STBY 为低，不使能 PWM。 */
Motor_Status MotorA_DriverRecover(void);

#ifdef __cplusplus
}
#endif

#endif /* MOTOR_A_H */
