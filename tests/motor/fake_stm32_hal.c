/*
 * fake_stm32_hal.c
 */
#include "stm32f4xx_hal.h"

#include <string.h>

FakeHalStats g_fake_hal_stats;

void FakeHal_Reset(void)
{
    memset(&g_fake_hal_stats, 0, sizeof(g_fake_hal_stats));
}

void FakeHal_SetCompare(TIM_HandleTypeDef *htim, uint32_t channel,
                        uint16_t compare)
{
    ++g_fake_hal_stats.set_compare_calls;
    if (g_fake_hal_stats.fail_compare_writes) {
        return;
    }

    if (channel == TIM_CHANNEL_1) {
        htim->Instance->CCR1 = compare;
    } else if (channel == TIM_CHANNEL_2) {
        htim->Instance->CCR2 = compare;
    } else if (channel == TIM_CHANNEL_3) {
        htim->Instance->CCR3 = compare;
    } else {
        htim->Instance->CCR4 = compare;
    }
}

void FakeHal_DisablePreload(TIM_HandleTypeDef *htim, uint32_t channel)
{
    ++g_fake_hal_stats.preload_disable_calls;
    if (channel == TIM_CHANNEL_1) {
        htim->Instance->CCMR1 &= ~TIM_CCMR1_OC1PE;
    } else if (channel == TIM_CHANNEL_2) {
        htim->Instance->CCMR1 &= ~TIM_CCMR1_OC2PE;
    } else if (channel == TIM_CHANNEL_3) {
        htim->Instance->CCMR2 &= ~TIM_CCMR2_OC3PE;
    } else {
        htim->Instance->CCMR2 &= ~TIM_CCMR2_OC4PE;
    }
}

void FakeHal_EnablePreload(TIM_HandleTypeDef *htim, uint32_t channel)
{
    ++g_fake_hal_stats.preload_enable_calls;
    if (channel == TIM_CHANNEL_1) {
        htim->Instance->CCMR1 |= TIM_CCMR1_OC1PE;
    } else if (channel == TIM_CHANNEL_2) {
        htim->Instance->CCMR1 |= TIM_CCMR1_OC2PE;
    } else if (channel == TIM_CHANNEL_3) {
        htim->Instance->CCMR2 |= TIM_CCMR2_OC3PE;
    } else {
        htim->Instance->CCMR2 |= TIM_CCMR2_OC4PE;
    }
}

void FakeHal_TimerEnable(TIM_HandleTypeDef *htim)
{
    ++g_fake_hal_stats.timer_enable_calls;
    htim->Instance->CR1 |= TIM_CR1_CEN;
}

void FakeHal_TimerDisable(TIM_HandleTypeDef *htim)
{
    ++g_fake_hal_stats.timer_disable_calls;
    if ((htim->Instance->CCER & (TIM_CCER_CCxE_MASK |
                                 TIM_CCER_CCxNE_MASK)) == 0u) {
        htim->Instance->CR1 &= ~TIM_CR1_CEN;
    }
}

void FakeHal_MoeEnable(TIM_HandleTypeDef *htim)
{
    ++g_fake_hal_stats.moe_enable_calls;
    htim->Instance->BDTR |= TIM_BDTR_MOE;
}

void FakeHal_MoeDisable(TIM_HandleTypeDef *htim)
{
    ++g_fake_hal_stats.moe_disable_calls;
    if ((htim->Instance->CCER & (TIM_CCER_CCxE_MASK |
                                 TIM_CCER_CCxNE_MASK)) == 0u) {
        htim->Instance->BDTR &= ~TIM_BDTR_MOE;
    }
}

void HAL_GPIO_WritePin(GPIO_TypeDef *GPIOx, uint16_t GPIO_Pin,
                       GPIO_PinState PinState)
{
    ++g_fake_hal_stats.gpio_write_calls;
    if (g_fake_hal_stats.fail_gpio_writes) {
        return;
    }

    if (PinState == GPIO_PIN_SET) {
        GPIOx->ODR |= GPIO_Pin;
    } else {
        GPIOx->ODR &= ~(uint32_t)GPIO_Pin;
    }
}
