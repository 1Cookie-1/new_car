/*
 * test_motor_stm32.c
 *
 * Host tests for the real motor_stm32.c implementation, compiled against the
 * minimal HAL stub in stub/stm32f4xx_hal.h. These tests verify channel-level
 * CCxE management and the shared TIM ownership model.
 */
#include <stdio.h>
#include <string.h>

#include "motor_stm32.h"

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                         \
    do {                                                                    \
        ++g_checks;                                                         \
        if (!(cond)) {                                                      \
            ++g_failures;                                                   \
            (void)printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
        }                                                                   \
    } while (0)

#define TEST_MAX_COMPARE 50u

typedef struct {
    TIM_TypeDef tim;
    TIM_HandleTypeDef htim;
    MotorStm32PwmTimer timer;
    MotorStm32PwmChannel ch1;
    MotorStm32PwmChannel ch2;
    MotorStm32Channel ctx1;
    MotorStm32Channel ctx2;
} TimerFixture;

static void fixture_init(TimerFixture *fixture)
{
    memset(fixture, 0, sizeof(*fixture));
    fixture->tim.ARR = TEST_MAX_COMPARE - 1u;
    fixture->htim.Instance = &fixture->tim;
    fixture->ctx1.pwm = &fixture->ch1;
    fixture->ctx2.pwm = &fixture->ch2;
    FakeHal_Reset();
    CHECK(MotorStm32PwmTimer_Init(&fixture->timer,
                                  &fixture->htim) == MOTOR_OK);
}

static void fixture_init_channel(TimerFixture *fixture,
                                 uint8_t which,
                                 uint32_t tim_channel)
{
    if (which == 1u) {
        CHECK(MotorStm32PwmChannel_Init(&fixture->ch1, &fixture->timer,
                                        tim_channel,
                                        TEST_MAX_COMPARE) == MOTOR_OK);
    } else {
        CHECK(MotorStm32PwmChannel_Init(&fixture->ch2, &fixture->timer,
                                        tim_channel,
                                        TEST_MAX_COMPARE) == MOTOR_OK);
    }
}

static void fixture_teardown(TimerFixture *fixture)
{
    if (fixture->ch1.initialized) {
        CHECK(MotorStm32PwmChannel_Deinit(&fixture->ch1) == MOTOR_OK);
    }
    if (fixture->ch2.initialized) {
        CHECK(MotorStm32PwmChannel_Deinit(&fixture->ch2) == MOTOR_OK);
    }
    if (fixture->timer.initialized) {
        CHECK(MotorStm32PwmTimer_Deinit(&fixture->timer) == MOTOR_OK);
    }
}

static void test_shared_timer_independent_enable_disable(void)
{
    TimerFixture f;

    fixture_init(&f);
    fixture_init_channel(&f, 1u, TIM_CHANNEL_1);
    fixture_init_channel(&f, 2u, TIM_CHANNEL_2);

    CHECK(f.timer.registered_mask == 0x03u);
    CHECK(f.timer.active_mask == 0u);
    CHECK((f.tim.CCER & (TIM_CCER_CC1E | TIM_CCER_CC2E)) == 0u);
    CHECK(g_fake_hal_stats.timer_enable_calls == 0u);
    CHECK(g_fake_hal_stats.moe_enable_calls == 0u);

    CHECK(MotorStm32_ChannelSetEnabled(&f.ctx1, 1u) == MOTOR_OK);
    CHECK((f.tim.CCER & TIM_CCER_CC1E) != 0u);
    CHECK((f.tim.CCER & TIM_CCER_CC2E) == 0u);
    CHECK((f.tim.CR1 & TIM_CR1_CEN) != 0u);
    CHECK((f.tim.BDTR & TIM_BDTR_MOE) != 0u);
    CHECK(g_fake_hal_stats.timer_enable_calls == 1u);
    CHECK(g_fake_hal_stats.moe_enable_calls == 1u);

    CHECK(MotorStm32_ChannelSetEnabled(&f.ctx2, 1u) == MOTOR_OK);
    CHECK((f.tim.CCER & (TIM_CCER_CC1E | TIM_CCER_CC2E)) ==
          (TIM_CCER_CC1E | TIM_CCER_CC2E));
    CHECK(g_fake_hal_stats.timer_enable_calls == 1u);
    CHECK(g_fake_hal_stats.moe_enable_calls == 1u);

    /*
     * Test A: CH1 disabled while CH2 remains active. Neither CEN nor MOE may
     * be touched, and CH2's CC2E bit must stay set.
     */
    CHECK(MotorStm32_ChannelSetEnabled(&f.ctx1, 0u) == MOTOR_OK);
    CHECK((f.tim.CCER & TIM_CCER_CC1E) == 0u);
    CHECK((f.tim.CCER & TIM_CCER_CC2E) != 0u);
    CHECK((f.tim.CR1 & TIM_CR1_CEN) != 0u);
    CHECK((f.tim.BDTR & TIM_BDTR_MOE) != 0u);
    CHECK(f.timer.active_mask == 0x02u);
    CHECK(g_fake_hal_stats.timer_disable_calls == 0u);
    CHECK(g_fake_hal_stats.moe_disable_calls == 0u);

    /* Test D: disabling the last channel must close CEN and MOE. */
    CHECK(MotorStm32_ChannelSetEnabled(&f.ctx2, 0u) == MOTOR_OK);
    CHECK((f.tim.CCER & (TIM_CCER_CC1E | TIM_CCER_CC2E)) == 0u);
    CHECK((f.tim.CR1 & TIM_CR1_CEN) == 0u);
    CHECK((f.tim.BDTR & TIM_BDTR_MOE) == 0u);
    CHECK(g_fake_hal_stats.timer_disable_calls == 1u);
    CHECK(g_fake_hal_stats.moe_disable_calls == 1u);

    fixture_teardown(&f);
}

static void test_reinit_ch2_keeps_ch1_running(void)
{
    TimerFixture f;
    uint32_t enable_calls;
    uint32_t disable_calls;

    fixture_init(&f);
    fixture_init_channel(&f, 1u, TIM_CHANNEL_1);
    fixture_init_channel(&f, 2u, TIM_CHANNEL_2);
    CHECK(MotorStm32_ChannelSetEnabled(&f.ctx1, 1u) == MOTOR_OK);
    CHECK(MotorStm32_ChannelSetEnabled(&f.ctx2, 1u) == MOTOR_OK);
    enable_calls = g_fake_hal_stats.timer_enable_calls;
    disable_calls = g_fake_hal_stats.timer_disable_calls;

    /* Test B: reinitializing CH2 must not reset or stop CH1. */
    CHECK(MotorStm32PwmChannel_Init(&f.ch2, &f.timer, TIM_CHANNEL_2,
                                    TEST_MAX_COMPARE) == MOTOR_OK);
    CHECK((f.tim.CCER & TIM_CCER_CC1E) != 0u);
    CHECK((f.tim.CCER & TIM_CCER_CC2E) == 0u);
    CHECK((f.tim.CR1 & TIM_CR1_CEN) != 0u);
    CHECK((f.tim.BDTR & TIM_BDTR_MOE) != 0u);
    CHECK(f.timer.active_mask == 0x01u);
    CHECK(f.ch1.timer == &f.timer && f.ch1.initialized);
    CHECK(f.ch2.timer == &f.timer && f.ch2.initialized);
    CHECK(g_fake_hal_stats.timer_enable_calls == enable_calls);
    CHECK(g_fake_hal_stats.timer_disable_calls == disable_calls);

    fixture_teardown(&f);
}

static void test_new_channel_init_keeps_running_channel(void)
{
    TimerFixture f;
    uint32_t enable_calls;
    uint32_t disable_calls;

    fixture_init(&f);
    fixture_init_channel(&f, 1u, TIM_CHANNEL_1);
    CHECK(MotorStm32_ChannelSetEnabled(&f.ctx1, 1u) == MOTOR_OK);
    enable_calls = g_fake_hal_stats.timer_enable_calls;
    disable_calls = g_fake_hal_stats.timer_disable_calls;

    fixture_init_channel(&f, 2u, TIM_CHANNEL_2);
    CHECK((f.tim.CCER & TIM_CCER_CC1E) != 0u);
    CHECK((f.tim.CCER & TIM_CCER_CC2E) == 0u);
    CHECK((f.tim.CR1 & TIM_CR1_CEN) != 0u);
    CHECK((f.tim.BDTR & TIM_BDTR_MOE) != 0u);
    CHECK(f.timer.active_mask == 0x01u);
    CHECK(f.timer.registered_mask == 0x03u);
    CHECK(g_fake_hal_stats.timer_enable_calls == enable_calls);
    CHECK(g_fake_hal_stats.timer_disable_calls == disable_calls);

    fixture_teardown(&f);
}

static void test_deinit_ch1_keeps_ch2_running(void)
{
    TimerFixture f;

    fixture_init(&f);
    fixture_init_channel(&f, 1u, TIM_CHANNEL_1);
    fixture_init_channel(&f, 2u, TIM_CHANNEL_2);
    CHECK(MotorStm32_ChannelSetEnabled(&f.ctx1, 1u) == MOTOR_OK);
    CHECK(MotorStm32_ChannelSetEnabled(&f.ctx2, 1u) == MOTOR_OK);
    FakeHal_Reset();

    /* Test C: unregister CH1 while CH2 is running. */
    CHECK(MotorStm32PwmChannel_Deinit(&f.ch1) == MOTOR_OK);
    CHECK(f.timer.channels[0] == NULL);
    CHECK(f.timer.channels[1] == &f.ch2);
    CHECK(f.timer.registered_mask == 0x02u);
    CHECK(f.timer.active_mask == 0x02u);
    CHECK((f.tim.CCER & TIM_CCER_CC1E) == 0u);
    CHECK((f.tim.CCER & TIM_CCER_CC2E) != 0u);
    CHECK((f.tim.CR1 & TIM_CR1_CEN) != 0u);
    CHECK((f.tim.BDTR & TIM_BDTR_MOE) != 0u);
    CHECK(g_fake_hal_stats.timer_disable_calls == 0u);
    CHECK(g_fake_hal_stats.moe_disable_calls == 0u);
    CHECK(!f.ch1.initialized && f.ch1.timer == NULL);

    fixture_teardown(&f);
}

static void test_last_deinit_stops_timer(void)
{
    TimerFixture f;

    fixture_init(&f);
    fixture_init_channel(&f, 1u, TIM_CHANNEL_1);
    CHECK(MotorStm32_ChannelSetEnabled(&f.ctx1, 1u) == MOTOR_OK);
    FakeHal_Reset();

    CHECK(MotorStm32PwmChannel_Deinit(&f.ch1) == MOTOR_OK);
    CHECK((f.tim.CCER & TIM_CCER_CC1E) == 0u);
    CHECK((f.tim.CR1 & TIM_CR1_CEN) == 0u);
    CHECK((f.tim.BDTR & TIM_BDTR_MOE) == 0u);
    CHECK(g_fake_hal_stats.timer_disable_calls == 1u);
    CHECK(g_fake_hal_stats.moe_disable_calls == 1u);

    fixture_teardown(&f);
}

static void test_timer_ownership_and_channel_slots(void)
{
    TimerFixture f;
    MotorStm32PwmTimer second_timer;
    MotorStm32PwmChannel duplicate_channel;

    fixture_init(&f);
    memset(&second_timer, 0, sizeof(second_timer));
    memset(&duplicate_channel, 0, sizeof(duplicate_channel));

    CHECK(MotorStm32PwmTimer_Init(&f.timer, &f.htim) == MOTOR_ERR_STATE);
    CHECK(MotorStm32PwmTimer_Init(&second_timer, &f.htim) ==
          MOTOR_ERR_STATE);

    fixture_init_channel(&f, 1u, TIM_CHANNEL_1);
    CHECK(MotorStm32PwmChannel_Init(&duplicate_channel, &f.timer,
                                    TIM_CHANNEL_1,
                                    TEST_MAX_COMPARE) == MOTOR_ERR_STATE);
    CHECK(MotorStm32PwmTimer_Deinit(&f.timer) == MOTOR_ERR_STATE);

    CHECK(MotorStm32PwmChannel_Deinit(&f.ch1) == MOTOR_OK);
    CHECK(MotorStm32PwmTimer_Deinit(&f.timer) == MOTOR_OK);
    CHECK(MotorStm32PwmTimer_Init(&second_timer, &f.htim) == MOTOR_OK);
    CHECK(MotorStm32PwmTimer_Deinit(&second_timer) == MOTOR_OK);
}

static void test_gpio_and_compare_failures(void)
{
    TimerFixture f;
    GPIO_TypeDef gpio;
    MotorStm32Stby stby;
    MotorStm32Channel direction_ctx;

    memset(&gpio, 0, sizeof(gpio));
    FakeHal_Reset();
    stby.port = &gpio;
    stby.pin = GPIO_PIN_4;

    g_fake_hal_stats.fail_gpio_writes = 1u;
    CHECK(MotorStm32_WriteStby(&stby, 1u) == MOTOR_ERR_HW);
    CHECK((gpio.ODR & GPIO_PIN_4) == 0u);
    g_fake_hal_stats.fail_gpio_writes = 0u;
    CHECK(MotorStm32_WriteStby(&stby, 1u) == MOTOR_OK);
    CHECK((gpio.ODR & GPIO_PIN_4) != 0u);
    g_fake_hal_stats.fail_gpio_writes = 1u;
    CHECK(MotorStm32_WriteStby(&stby, 0u) == MOTOR_ERR_HW);
    CHECK((gpio.ODR & GPIO_PIN_4) != 0u);
    g_fake_hal_stats.fail_gpio_writes = 0u;
    CHECK(MotorStm32_WriteStby(&stby, 0u) == MOTOR_OK);
    CHECK((gpio.ODR & GPIO_PIN_4) == 0u);

    memset(&direction_ctx, 0, sizeof(direction_ctx));
    direction_ctx.in1_port = &gpio;
    direction_ctx.in1_pin = GPIO_PIN_1;
    direction_ctx.in2_port = &gpio;
    direction_ctx.in2_pin = GPIO_PIN_2;
    g_fake_hal_stats.fail_gpio_writes = 1u;
    CHECK(MotorStm32_ChannelWriteDirection(&direction_ctx, 1u, 0u) ==
          MOTOR_ERR_HW);
    CHECK((gpio.ODR & (GPIO_PIN_1 | GPIO_PIN_2)) == 0u);
    g_fake_hal_stats.fail_gpio_writes = 0u;
    CHECK(MotorStm32_ChannelWriteDirection(&direction_ctx, 1u, 0u) ==
          MOTOR_OK);
    CHECK((gpio.ODR & GPIO_PIN_1) != 0u);
    CHECK((gpio.ODR & GPIO_PIN_2) == 0u);

    fixture_init(&f);
    fixture_init_channel(&f, 1u, TIM_CHANNEL_1);
    FakeHal_Reset();
    CHECK(MotorStm32_ChannelSetCompare(&f.ctx1, 25u) == MOTOR_OK);
    CHECK(f.tim.CCR1 == 25u);
    g_fake_hal_stats.fail_compare_writes = 1u;
    CHECK(MotorStm32_ChannelSetCompare(&f.ctx1, 26u) == MOTOR_ERR_HW);
    CHECK(f.tim.CCR1 == 25u);
    g_fake_hal_stats.fail_compare_writes = 0u;
    CHECK(MotorStm32_ChannelSetCompare(&f.ctx1, 26u) == MOTOR_OK);
    CHECK(f.tim.CCR1 == 26u);

    fixture_teardown(&f);
}

static void run_test(const char *name, void (*test)(void))
{
    int checks_before = g_checks;
    int failures_before = g_failures;

    test();
    (void)printf("%-58s checks=%d failures=%d %s\n",
                 name,
                 g_checks - checks_before,
                 g_failures - failures_before,
                 (g_failures == failures_before) ? "PASS" : "FAIL");
}

int main(void)
{
    run_test("test_shared_timer_independent_enable_disable",
             test_shared_timer_independent_enable_disable);
    run_test("test_reinit_ch2_keeps_ch1_running",
             test_reinit_ch2_keeps_ch1_running);
    run_test("test_new_channel_init_keeps_running_channel",
             test_new_channel_init_keeps_running_channel);
    run_test("test_deinit_ch1_keeps_ch2_running",
             test_deinit_ch1_keeps_ch2_running);
    run_test("test_last_deinit_stops_timer",
             test_last_deinit_stops_timer);
    run_test("test_timer_ownership_and_channel_slots",
             test_timer_ownership_and_channel_slots);
    run_test("test_gpio_and_compare_failures",
             test_gpio_and_compare_failures);

    (void)printf("checks=%d failures=%d\n", g_checks, g_failures);
    if (g_failures == 0) {
        (void)printf("ALL STM32 PORT TESTS PASSED\n");
        return 0;
    }
    return 1;
}
