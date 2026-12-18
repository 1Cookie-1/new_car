/*
 * motor_stm32.c
 *
 * STM32F4 HAL port implementation for MotorA and future shared-timer motor
 * channels.
 *
 * Important TIM1 behavior:
 *   - TIM1 is an advanced-control timer. A PWM channel is not visible at the
 *     pin until CCxE is set and MOE is enabled; CEN then makes the timer run.
 *   - HAL_TIM_PWM_Start() enables the channel, MOE, and CEN together.
 *   - HAL_TIM_PWM_Stop() disables the channel, MOE, and CEN together. Using it
 *     for one channel would therefore stop every channel sharing that timer.
 *
 * This port owns a timer's registered channels, per-channel CCxE bits,
 * CEN, and MOE. CEN/MOE are changed only when this manager has no active
 * channel and the actual CCER bits show no enabled channel. The timer's
 * PSC/ARR/PWM mode is never changed here.
 */
#include "motor_stm32.h"

#include <stddef.h>

#define MOTOR_STM32_TIMER_OWNER_SLOTS 8u
#define MOTOR_STM32_CHANNEL_INVALID   0xFFu

/*
 * Explicit module-level ownership table. This is the only global state in the
 * module and exists solely to reject two manager objects for the same TIM
 * instance. All channel and timer runtime state stays in the caller-owned
 * objects. No dynamic allocation or RTOS is involved.
 */
static MotorStm32PwmTimer *s_timer_owners[MOTOR_STM32_TIMER_OWNER_SLOTS];

static uint8_t channel_index(uint32_t channel)
{
    if (channel == TIM_CHANNEL_1) {
        return 0u;
    }
    if (channel == TIM_CHANNEL_2) {
        return 1u;
    }
    if (channel == TIM_CHANNEL_3) {
        return 2u;
    }
    if (channel == TIM_CHANNEL_4) {
        return 3u;
    }
    return MOTOR_STM32_CHANNEL_INVALID;
}

static uint32_t channel_ccer_enable_bit(uint32_t channel)
{
    if (channel == TIM_CHANNEL_1) {
        return TIM_CCER_CC1E;
    }
    if (channel == TIM_CHANNEL_2) {
        return TIM_CCER_CC2E;
    }
    if (channel == TIM_CHANNEL_3) {
        return TIM_CCER_CC3E;
    }
    if (channel == TIM_CHANNEL_4) {
        return TIM_CCER_CC4E;
    }
    return 0u;
}

static uint32_t channel_ccr_value(const MotorStm32PwmChannel *channel)
{
    TIM_TypeDef *tim = channel->timer->htim->Instance;

    if (channel->channel == TIM_CHANNEL_1) {
        return tim->CCR1;
    }
    if (channel->channel == TIM_CHANNEL_2) {
        return tim->CCR2;
    }
    if (channel->channel == TIM_CHANNEL_3) {
        return tim->CCR3;
    }
    return tim->CCR4;
}

static uint8_t channel_preload_enabled(const MotorStm32PwmChannel *channel)
{
    TIM_TypeDef *tim = channel->timer->htim->Instance;

    if (channel->channel == TIM_CHANNEL_1) {
        return (tim->CCMR1 & TIM_CCMR1_OC1PE) != 0u;
    }
    if (channel->channel == TIM_CHANNEL_2) {
        return (tim->CCMR1 & TIM_CCMR1_OC2PE) != 0u;
    }
    if (channel->channel == TIM_CHANNEL_3) {
        return (tim->CCMR2 & TIM_CCMR2_OC3PE) != 0u;
    }
    return (tim->CCMR2 & TIM_CCMR2_OC4PE) != 0u;
}

static uint8_t timer_has_enabled_outputs(const TIM_TypeDef *tim)
{
    return ((tim->CCER & (TIM_CCER_CCxE_MASK | TIM_CCER_CCxNE_MASK)) != 0u);
}

static MotorStm32PwmTimer *timer_owner_for(TIM_TypeDef *instance)
{
    uint8_t i;

    for (i = 0u; i < MOTOR_STM32_TIMER_OWNER_SLOTS; ++i) {
        if (s_timer_owners[i] != NULL &&
            s_timer_owners[i]->htim != NULL &&
            s_timer_owners[i]->htim->Instance == instance) {
            return s_timer_owners[i];
        }
    }
    return NULL;
}

static uint8_t timer_owner_slot(const MotorStm32PwmTimer *timer)
{
    uint8_t i;

    for (i = 0u; i < MOTOR_STM32_TIMER_OWNER_SLOTS; ++i) {
        if (s_timer_owners[i] == timer) {
            return i;
        }
    }
    return MOTOR_STM32_CHANNEL_INVALID;
}

static uint8_t timer_owner_free_slot(void)
{
    uint8_t i;

    for (i = 0u; i < MOTOR_STM32_TIMER_OWNER_SLOTS; ++i) {
        if (s_timer_owners[i] == NULL) {
            return i;
        }
    }
    return MOTOR_STM32_CHANNEL_INVALID;
}

static uint8_t channel_is_registered(const MotorStm32PwmTimer *timer,
                                     const MotorStm32PwmChannel *channel)
{
    uint8_t i;

    for (i = 0u; i < 4u; ++i) {
        if (timer->channels[i] == channel) {
            return 1u;
        }
    }
    return 0u;
}

/*
 * Stop the hardware timer only when the manager has no active channel and
 * the actual CCER bits show no enabled channel (including complementary
 * outputs). This must be the only place that touches global CEN/MOE.
 */
static void timer_stop_if_idle(MotorStm32PwmTimer *timer)
{
    TIM_TypeDef *tim;

    if (timer == NULL || timer->htim == NULL ||
        timer->htim->Instance == NULL) {
        return;
    }
    if (timer->active_mask != 0u) {
        return;
    }

    tim = timer->htim->Instance;
    if (timer_has_enabled_outputs(tim)) {
        return;
    }

    __HAL_TIM_DISABLE(timer->htim);
    if (IS_TIM_BREAK_INSTANCE(tim) != RESET) {
        __HAL_TIM_MOE_DISABLE(timer->htim);
    }
}

static Motor_Status write_compare(MotorStm32PwmChannel *channel,
                                  uint16_t compare)
{
    TIM_HandleTypeDef *htim = channel->timer->htim;

    /*
     * The generated CubeMX configuration enables OCxPE. For the safe boundary
     * values 0 (short brake / direction-transition) and max_compare (COAST's
     * PWM=1 and 100% drive), write immediately so an old preloaded compare
     * value cannot leak into a direction change. Intermediate duty updates
     * keep the normal preload behavior.
     */
    if ((compare == 0u || compare >= channel->max_compare) &&
        channel_preload_enabled(channel)) {
        __HAL_TIM_DISABLE_OCxPRELOAD(htim, channel->channel);
        __HAL_TIM_SET_COMPARE(htim, channel->channel, compare);
        __HAL_TIM_ENABLE_OCxPRELOAD(htim, channel->channel);
    } else {
        __HAL_TIM_SET_COMPARE(htim, channel->channel, compare);
    }

    /*
     * HAL compare access is void. Read back the preload register so the port
     * can report a write that did not take effect. This is a register-level
     * check, not a measurement of the physical output pin.
     */
    if (channel_ccr_value(channel) != (uint32_t)compare) {
        return MOTOR_ERR_HW;
    }
    return MOTOR_OK;
}

static Motor_Status gpio_write_checked(GPIO_TypeDef *port, uint16_t pin,
                                       uint8_t level)
{
    uint32_t expected;

    if (port == NULL || pin == 0u || level > 1u) {
        return MOTOR_ERR_ARG;
    }

    HAL_GPIO_WritePin(port, pin, level ? GPIO_PIN_SET : GPIO_PIN_RESET);

    expected = level ? (uint32_t)pin : 0u;
    if ((port->ODR & (uint32_t)pin) != expected) {
        return MOTOR_ERR_HW;
    }
    return MOTOR_OK;
}

Motor_Status MotorStm32PwmTimer_Init(MotorStm32PwmTimer *timer,
                                     TIM_HandleTypeDef *htim)
{
    uint8_t owner_slot;
    uint8_t i;
    uint32_t period;

    if (timer == NULL || htim == NULL || htim->Instance == NULL) {
        return MOTOR_ERR_ARG;
    }
    if (timer->initialized) {
        return MOTOR_ERR_STATE;
    }
    if (timer_owner_for(htim->Instance) != NULL) {
        return MOTOR_ERR_STATE;  /* Another manager owns this TIM. */
    }

    owner_slot = timer_owner_free_slot();
    if (owner_slot == MOTOR_STM32_CHANNEL_INVALID) {
        return MOTOR_ERR_STATE;
    }

    period = (uint32_t)htim->Instance->ARR + 1u;
    if (period > 0xFFFFu) {
        return MOTOR_ERR_ARG;
    }

    timer->htim = htim;
    timer->max_compare = (uint16_t)period;
    timer->registered_mask = 0u;
    timer->active_mask = 0u;
    timer->initialized = 1u;
    for (i = 0u; i < 4u; ++i) {
        timer->channels[i] = NULL;
    }

    s_timer_owners[owner_slot] = timer;
    return MOTOR_OK;
}

Motor_Status MotorStm32PwmTimer_Deinit(MotorStm32PwmTimer *timer)
{
    TIM_TypeDef *tim;
    uint8_t slot;

    if (timer == NULL) {
        return MOTOR_ERR_ARG;
    }
    if (!timer->initialized || timer->htim == NULL ||
        timer->htim->Instance == NULL) {
        return MOTOR_ERR_NOT_INIT;
    }
    if (timer->registered_mask != 0u || timer->active_mask != 0u) {
        return MOTOR_ERR_STATE;
    }
    if (timer_owner_for(timer->htim->Instance) != timer) {
        return MOTOR_ERR_STATE;
    }

    tim = timer->htim->Instance;
    if (timer_has_enabled_outputs(tim)) {
        return MOTOR_ERR_STATE;
    }

    timer_stop_if_idle(timer);

    slot = timer_owner_slot(timer);
    if (slot != MOTOR_STM32_CHANNEL_INVALID) {
        s_timer_owners[slot] = NULL;
    }

    timer->htim = NULL;
    timer->max_compare = 0u;
    timer->registered_mask = 0u;
    timer->active_mask = 0u;
    timer->initialized = 0u;
    for (slot = 0u; slot < 4u; ++slot) {
        timer->channels[slot] = NULL;
    }
    return MOTOR_OK;
}

Motor_Status MotorStm32PwmChannel_Init(MotorStm32PwmChannel *channel,
                                       MotorStm32PwmTimer *timer,
                                       uint32_t tim_channel,
                                       uint16_t max_compare)
{
    TIM_TypeDef *tim;
    uint32_t enable_bit;
    uint32_t bit;
    uint8_t slot;
    uint8_t registered;
    uint8_t i;

    if (channel == NULL || timer == NULL) {
        return MOTOR_ERR_ARG;
    }
    if (!timer->initialized || timer->htim == NULL ||
        timer->htim->Instance == NULL) {
        return MOTOR_ERR_NOT_INIT;
    }
    if (timer_owner_for(timer->htim->Instance) != timer) {
        return MOTOR_ERR_STATE;
    }
    slot = channel_index(tim_channel);
    if (slot == MOTOR_STM32_CHANNEL_INVALID) {
        return MOTOR_ERR_ARG;
    }
    if (max_compare == 0u || max_compare != timer->max_compare) {
        return MOTOR_ERR_ARG;
    }

    registered = channel_is_registered(timer, channel);
    if (registered) {
        /* Same object: reinitialization is allowed without touching others. */
        if (timer->channels[slot] != channel ||
            channel->timer != timer || channel->channel != tim_channel) {
            return MOTOR_ERR_STATE;
        }
    } else {
        if (timer->channels[slot] != NULL) {
            return MOTOR_ERR_STATE;  /* Channel slot owned by another object. */
        }
        if (channel->initialized) {
            return MOTOR_ERR_STATE;  /* Move only through Deinit/Init. */
        }
        for (i = 0u; i < 4u; ++i) {
            if (timer->channels[i] == channel) {
                return MOTOR_ERR_STATE;
            }
        }
    }

    tim = timer->htim->Instance;
    if (((uint32_t)tim->ARR + 1u) != (uint32_t)timer->max_compare) {
        return MOTOR_ERR_STATE;  /* PSC/ARR changed after Timer_Init. */
    }
    enable_bit = channel_ccer_enable_bit(tim_channel);
    bit = 1u << slot;
    if (enable_bit == 0u) {
        return MOTOR_ERR_ARG;
    }

    /*
     * Only this channel's output-enable bit is cleared. If this was the last
     * active channel, the common timer stop helper runs; otherwise CEN/MOE
     * and every other channel remain untouched.
     */
    tim->CCER &= ~enable_bit;
    if ((timer->active_mask & bit) != 0u) {
        timer->active_mask &= (uint8_t)~bit;
        if (timer->active_mask == 0u) {
            timer_stop_if_idle(timer);
        }
    }

    /*
     * Channel initialization is a controlled setup operation. The channel
     * is already disabled above, so zeroing its compare cannot create a pulse.
     */
    __HAL_TIM_SET_COMPARE(timer->htim, tim_channel, 0u);

    channel->timer = timer;
    channel->channel = tim_channel;
    channel->max_compare = max_compare;
    channel->initialized = 1u;

    if (!registered) {
        timer->channels[slot] = channel;
        timer->registered_mask |= (uint8_t)bit;
    }
    return MOTOR_OK;
}

Motor_Status MotorStm32PwmChannel_Deinit(MotorStm32PwmChannel *channel)
{
    MotorStm32PwmTimer *timer;
    TIM_TypeDef *tim;
    uint32_t enable_bit;
    uint32_t bit;
    uint8_t slot;
    uint8_t i;

    if (channel == NULL) {
        return MOTOR_ERR_ARG;
    }
    if (!channel->initialized || channel->timer == NULL) {
        return MOTOR_ERR_NOT_INIT;
    }

    timer = channel->timer;
    if (!timer->initialized || timer->htim == NULL ||
        timer->htim->Instance == NULL) {
        return MOTOR_ERR_NOT_INIT;
    }
    if (timer_owner_for(timer->htim->Instance) != timer) {
        return MOTOR_ERR_STATE;
    }

    slot = channel_index(channel->channel);
    if (slot == MOTOR_STM32_CHANNEL_INVALID ||
        timer->channels[slot] != channel) {
        return MOTOR_ERR_STATE;
    }
    for (i = 0u; i < 4u; ++i) {
        if (i != slot && timer->channels[i] == channel) {
            return MOTOR_ERR_STATE;
        }
    }

    tim = timer->htim->Instance;
    enable_bit = channel_ccer_enable_bit(channel->channel);
    bit = 1u << slot;

    tim->CCER &= ~enable_bit;
    if ((timer->active_mask & bit) != 0u) {
        timer->active_mask &= (uint8_t)~bit;
        if (timer->active_mask == 0u) {
            timer_stop_if_idle(timer);
        }
    }
    __HAL_TIM_SET_COMPARE(timer->htim, channel->channel, 0u);

    timer->channels[slot] = NULL;
    timer->registered_mask &= (uint8_t)~bit;
    channel->timer = NULL;
    channel->channel = 0u;
    channel->max_compare = 0u;
    channel->initialized = 0u;
    return MOTOR_OK;
}

static Motor_Status pwm_set_compare(MotorStm32PwmChannel *channel,
                                    uint16_t compare)
{
    MotorStm32PwmTimer *timer;

    if (channel == NULL) {
        return MOTOR_ERR_ARG;
    }
    if (!channel->initialized || channel->timer == NULL ||
        channel->timer->htim == NULL) {
        return MOTOR_ERR_NOT_INIT;
    }
    timer = channel->timer;
    if (!timer->initialized ||
        timer_owner_for(timer->htim->Instance) != timer ||
        !channel_is_registered(timer, channel)) {
        return MOTOR_ERR_NOT_INIT;
    }
    if (compare > channel->max_compare) {
        return MOTOR_ERR_ARG;
    }

    return write_compare(channel, compare);
}

static Motor_Status pwm_set_enabled(MotorStm32PwmChannel *channel,
                                    uint8_t enabled)
{
    MotorStm32PwmTimer *timer;
    TIM_TypeDef *tim;
    uint32_t enable_bit;
    uint32_t bit;
    uint8_t slot;
    uint8_t was_active;

    if (channel == NULL) {
        return MOTOR_ERR_ARG;
    }
    if (!channel->initialized || channel->timer == NULL ||
        channel->timer->htim == NULL) {
        return MOTOR_ERR_NOT_INIT;
    }

    timer = channel->timer;
    if (!timer->initialized || !channel_is_registered(timer, channel)) {
        return MOTOR_ERR_NOT_INIT;
    }
    if (timer_owner_for(timer->htim->Instance) != timer) {
        return MOTOR_ERR_STATE;
    }

    slot = channel_index(channel->channel);
    if (slot == MOTOR_STM32_CHANNEL_INVALID) {
        return MOTOR_ERR_ARG;
    }
    enable_bit = channel_ccer_enable_bit(channel->channel);
    bit = 1u << slot;

    if (enabled) {
        if ((timer->active_mask & bit) != 0u) {
            return MOTOR_OK;
        }
        was_active = (timer->active_mask != 0u);
        tim = timer->htim->Instance;
        tim->CCER |= enable_bit;
        timer->active_mask |= (uint8_t)bit;
        if (!was_active) {
            if (IS_TIM_BREAK_INSTANCE(tim) != RESET) {
                __HAL_TIM_MOE_ENABLE(timer->htim);
            }
            __HAL_TIM_ENABLE(timer->htim);
        }
    } else {
        if ((timer->active_mask & bit) == 0u) {
            return MOTOR_OK;
        }
        tim = timer->htim->Instance;
        tim->CCER &= ~enable_bit;
        timer->active_mask &= (uint8_t)~bit;
        if (timer->active_mask == 0u) {
            timer_stop_if_idle(timer);
        }
    }

    return MOTOR_OK;
}

Motor_Status MotorStm32_ChannelWriteDirection(void *ctx,
                                              uint8_t in1,
                                              uint8_t in2)
{
    MotorStm32Channel *channel = (MotorStm32Channel *)ctx;
    Motor_Status in1_status;
    Motor_Status in2_status;

    if (channel == NULL ||
        channel->in1_port == NULL || channel->in2_port == NULL ||
        in1 > 1u || in2 > 1u) {
        return MOTOR_ERR_ARG;
    }

    in1_status = gpio_write_checked(channel->in1_port, channel->in1_pin, in1);
    in2_status = gpio_write_checked(channel->in2_port, channel->in2_pin, in2);
    if (in1_status != MOTOR_OK) {
        return in1_status;
    }
    return in2_status;
}

Motor_Status MotorStm32_ChannelSetCompare(void *ctx, uint16_t compare)
{
    MotorStm32Channel *channel = (MotorStm32Channel *)ctx;

    if (channel == NULL || channel->pwm == NULL) {
        return MOTOR_ERR_ARG;
    }
    return pwm_set_compare(channel->pwm, compare);
}

Motor_Status MotorStm32_ChannelSetEnabled(void *ctx, uint8_t enabled)
{
    MotorStm32Channel *channel = (MotorStm32Channel *)ctx;

    if (channel == NULL || channel->pwm == NULL || enabled > 1u) {
        return MOTOR_ERR_ARG;
    }
    return pwm_set_enabled(channel->pwm, enabled);
}

Motor_Status MotorStm32_WriteStby(void *ctx, uint8_t enabled)
{
    MotorStm32Stby *stby = (MotorStm32Stby *)ctx;

    if (stby == NULL || enabled > 1u) {
        return MOTOR_ERR_ARG;
    }
    return gpio_write_checked(stby->port, stby->pin, enabled);
}
