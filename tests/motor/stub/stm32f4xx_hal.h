/*
 * Minimal STM32 HAL stub for host-testing motor_stm32.c.
 *
 * Only the timer/GPIO surface used by the motor port is implemented. Timer
 * write counters make it possible to prove that a single-channel operation
 * does not touch global CEN/MOE unless the resource manager permits it.
 */
#ifndef STM32F4XX_HAL_H
#define STM32F4XX_HAL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RESET 0U
#define SET   1U

#define GPIO_PIN_0  ((uint16_t)0x0001U)
#define GPIO_PIN_1  ((uint16_t)0x0002U)
#define GPIO_PIN_2  ((uint16_t)0x0004U)
#define GPIO_PIN_3  ((uint16_t)0x0008U)
#define GPIO_PIN_4  ((uint16_t)0x0010U)

typedef enum {
    GPIO_PIN_RESET = 0,
    GPIO_PIN_SET = 1
} GPIO_PinState;

typedef struct {
    uint32_t ODR;
} GPIO_TypeDef;

typedef struct {
    uint32_t ARR;
    uint32_t CCR1;
    uint32_t CCR2;
    uint32_t CCR3;
    uint32_t CCR4;
    uint32_t CCER;
    uint32_t CCMR1;
    uint32_t CCMR2;
    uint32_t CR1;
    uint32_t BDTR;
} TIM_TypeDef;

typedef struct {
    TIM_TypeDef *Instance;
} TIM_HandleTypeDef;

#define TIM_CHANNEL_1 0x00000000U
#define TIM_CHANNEL_2 0x00000004U
#define TIM_CHANNEL_3 0x00000008U
#define TIM_CHANNEL_4 0x0000000CU

#define TIM_CCER_CC1E  (1U << 0)
#define TIM_CCER_CC2E  (1U << 4)
#define TIM_CCER_CC3E  (1U << 8)
#define TIM_CCER_CC4E  (1U << 12)
#define TIM_CCER_CCxE_MASK (TIM_CCER_CC1E | TIM_CCER_CC2E | \
                            TIM_CCER_CC3E | TIM_CCER_CC4E)
#define TIM_CCER_CCxNE_MASK ((1U << 2) | (1U << 6) | (1U << 10))

#define TIM_CCMR1_OC1PE (1U << 3)
#define TIM_CCMR1_OC2PE (1U << 11)
#define TIM_CCMR2_OC3PE (1U << 3)
#define TIM_CCMR2_OC4PE (1U << 11)

#define TIM_CR1_CEN   (1U << 0)
#define TIM_BDTR_MOE  (1U << 15)

typedef struct {
    uint32_t set_compare_calls;
    uint32_t preload_enable_calls;
    uint32_t preload_disable_calls;
    uint32_t timer_enable_calls;
    uint32_t timer_disable_calls;
    uint32_t moe_enable_calls;
    uint32_t moe_disable_calls;
    uint32_t gpio_write_calls;
    uint8_t fail_gpio_writes;
    uint8_t fail_compare_writes;
} FakeHalStats;

extern FakeHalStats g_fake_hal_stats;

void FakeHal_Reset(void);
void FakeHal_SetCompare(TIM_HandleTypeDef *htim, uint32_t channel,
                        uint16_t compare);
void FakeHal_DisablePreload(TIM_HandleTypeDef *htim, uint32_t channel);
void FakeHal_EnablePreload(TIM_HandleTypeDef *htim, uint32_t channel);
void FakeHal_TimerEnable(TIM_HandleTypeDef *htim);
void FakeHal_TimerDisable(TIM_HandleTypeDef *htim);
void FakeHal_MoeEnable(TIM_HandleTypeDef *htim);
void FakeHal_MoeDisable(TIM_HandleTypeDef *htim);
void HAL_GPIO_WritePin(GPIO_TypeDef *GPIOx, uint16_t GPIO_Pin,
                       GPIO_PinState PinState);

#define IS_TIM_BREAK_INSTANCE(INSTANCE) (1U)

#define __HAL_TIM_SET_COMPARE(__HANDLE__, __CHANNEL__, __COMPARE__) \
    FakeHal_SetCompare((__HANDLE__), (__CHANNEL__), (__COMPARE__))
#define __HAL_TIM_DISABLE_OCxPRELOAD(__HANDLE__, __CHANNEL__) \
    FakeHal_DisablePreload((__HANDLE__), (__CHANNEL__))
#define __HAL_TIM_ENABLE_OCxPRELOAD(__HANDLE__, __CHANNEL__) \
    FakeHal_EnablePreload((__HANDLE__), (__CHANNEL__))
#define __HAL_TIM_ENABLE(__HANDLE__) FakeHal_TimerEnable((__HANDLE__))
#define __HAL_TIM_DISABLE(__HANDLE__) FakeHal_TimerDisable((__HANDLE__))
#define __HAL_TIM_MOE_ENABLE(__HANDLE__) FakeHal_MoeEnable((__HANDLE__))
#define __HAL_TIM_MOE_DISABLE(__HANDLE__) FakeHal_MoeDisable((__HANDLE__))

#ifdef __cplusplus
}
#endif

#endif /* STM32F4XX_HAL_H */
