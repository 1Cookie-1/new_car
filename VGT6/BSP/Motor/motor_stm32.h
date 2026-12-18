/*
 * motor_stm32.h
 *
 * 电机 BSP（板级支持包）的 STM32F4 端口。该层是电机模块中唯一包含
 * STM32 HAL（硬件抽象层）类型的层。
 *
 * MotorStm32PwmTimer 对象表示一个由一个或多个通道共享的硬件定时器（Timer）。
 * 它拥有定时器的通道注册关系、通道使能位、CEN 和 MOE。同一时刻，
 * 只允许一个管理器对象拥有给定的 TIM 实例。不要把这个管理器的通道启停
 * 与 HAL_TIM_PWM_Start() 或 HAL_TIM_PWM_Stop() 混用，因为那些 HAL 调用
 * 会影响整个定时器。
 */
#ifndef MOTOR_STM32_H
#define MOTOR_STM32_H

#include "motor_types.h"
#include "motor_driver.h"
#include "stm32f4xx_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MotorStm32PwmChannel MotorStm32PwmChannel;

typedef struct {
    TIM_HandleTypeDef *htim;
    MotorStm32PwmChannel *channels[4];
    uint16_t max_compare;
    uint8_t registered_mask;
    uint8_t active_mask;
    uint8_t initialized;
} MotorStm32PwmTimer;

struct MotorStm32PwmChannel {
    MotorStm32PwmTimer *timer;
    uint32_t channel;       /* TIM_CHANNEL_1 至 TIM_CHANNEL_4 */
    uint16_t max_compare;   /* ARR + 1（自动重装载值 + 1） */
    uint8_t initialized;
};

typedef struct {
    MotorStm32PwmChannel *pwm;
    GPIO_TypeDef *in1_port;
    uint16_t in1_pin;
    GPIO_TypeDef *in2_port;
    uint16_t in2_pin;
} MotorStm32Channel;

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
} MotorStm32Stby;

/*
 * 定时器必须已经由 CubeMX 完成初始化（PSC/ARR/PWM 模式）。
 * TimerInit 不启动定时器，而是记录 ARR+1 并声明该 TIM 实例的所有权。
 * 同一 TIM 的第二个管理器对象会被拒绝。
 * 只有所有通道都注销后才能调用 TimerDeinit；它在关闭 CEN/MOE 之前，
 * 还会检查实际的 CCxE/CCxNE 位。
 *
 * ChannelInit 支持在其他通道运行时对同一对象重新初始化；它只禁用该通道。
 * ChannelDeinit 在禁用通道后将其注销，不影响其他已注册通道。
 */
Motor_Status MotorStm32PwmTimer_Init(MotorStm32PwmTimer *timer,
                                     TIM_HandleTypeDef *htim);

/* 释放定时器所有权；仍有通道注册时会失败。 */
Motor_Status MotorStm32PwmTimer_Deinit(MotorStm32PwmTimer *timer);
Motor_Status MotorStm32PwmChannel_Init(MotorStm32PwmChannel *channel,
                                       MotorStm32PwmTimer *timer,
                                       uint32_t tim_channel,
                                       uint16_t max_compare);

/* 注销一个通道；其他通道及其定时器状态保持活动。 */
Motor_Status MotorStm32PwmChannel_Deinit(MotorStm32PwmChannel *channel);

/*
 * 供 MotorDriverChannelPort 和 MotorDriverStbyPort 使用的回调函数（Callback）
 * 实现。每个 ctx 分别为 MotorStm32Channel* 或 MotorStm32Stby*。
 */
Motor_Status MotorStm32_ChannelWriteDirection(void *ctx,
                                              uint8_t in1,
                                              uint8_t in2);
Motor_Status MotorStm32_ChannelSetCompare(void *ctx, uint16_t compare);
Motor_Status MotorStm32_ChannelSetEnabled(void *ctx, uint8_t enabled);
Motor_Status MotorStm32_WriteStby(void *ctx, uint8_t enabled);

#ifdef __cplusplus
}
#endif

#endif /* MOTOR_STM32_H */
