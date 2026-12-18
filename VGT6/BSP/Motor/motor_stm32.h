/*
 * motor_stm32.h
 *
 * STM32F4 port for the motor BSP. This is the only motor layer that includes
 * STM32 HAL types.
 *
 * The PwmTimer object represents one hardware timer shared by one or more
 * channels. It owns the timer's channel registrations, channel enable bits,
 * CEN and MOE. Only one manager object may own a given TIM instance at a time.
 * Do not mix this manager's channel start/stop with HAL_TIM_PWM_Start() or
 * HAL_TIM_PWM_Stop(), because those HAL calls affect the whole timer.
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
    uint32_t channel;       /* TIM_CHANNEL_1 .. TIM_CHANNEL_4 */
    uint16_t max_compare;   /* ARR + 1 */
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
 * The timer must already have been initialized by CubeMX (PSC/ARR/PWM mode).
 * TimerInit does not start the timer, records ARR+1, and claims the TIM
 * instance. A second manager object for the same TIM is rejected.
 * TimerDeinit is allowed only after all channels are unregistered; it also
 * checks the actual CCxE/CCxNE bits before disabling CEN/MOE.
 *
 * ChannelInit supports reinitialization of the same object while other
 * channels run. It disables only that channel. ChannelDeinit unregisters the
 * channel after disabling it and leaves other registered channels untouched.
 */
Motor_Status MotorStm32PwmTimer_Init(MotorStm32PwmTimer *timer,
                                     TIM_HandleTypeDef *htim);

/* Release timer ownership; fails while any channel is still registered. */
Motor_Status MotorStm32PwmTimer_Deinit(MotorStm32PwmTimer *timer);
Motor_Status MotorStm32PwmChannel_Init(MotorStm32PwmChannel *channel,
                                       MotorStm32PwmTimer *timer,
                                       uint32_t tim_channel,
                                       uint16_t max_compare);

/* Unregister one channel; other channels and their timer state stay active. */
Motor_Status MotorStm32PwmChannel_Deinit(MotorStm32PwmChannel *channel);

/*
 * Callback implementations intended for MotorDriverChannelPort and
 * MotorDriverStbyPort. Each ctx is MotorStm32Channel* or MotorStm32Stby*.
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
