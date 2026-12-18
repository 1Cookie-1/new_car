/*
 * test_motor.c
 *
 * Host-only tests for the portable Motor + TB6612FNG logic. The STM32 port is
 * not linked here; FakePort records every direction/compare/enable/STBY write.
 */
#include <stdio.h>
#include <string.h>

#include "fake_motor_port.h"
#include "motor.h"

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
    FakePort channel;
    FakePort stby;
    MotorDriver driver;
    MotorHandle motor;
} SingleFixture;

typedef struct {
    FakePort channel_a;
    FakePort channel_b;
    FakePort stby;
    MotorDriver driver;
    MotorHandle motor_a;
    MotorHandle motor_b;
} DualFixture;

static void make_driver_config(MotorDriverConfig *cfg, FakePort *stby)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->port.ctx = stby;
    cfg->port.write_stby = FakePort_WriteStby;
}

static void make_motor_config(MotorConfig *cfg, MotorDriver *driver,
                              FakePort *channel)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->channel.driver = driver;
    cfg->channel.port.ctx = channel;
    cfg->channel.port.write_direction = FakePort_WriteDirection;
    cfg->channel.port.set_compare = FakePort_SetCompare;
    cfg->channel.port.set_enabled = FakePort_SetEnabled;
    cfg->channel.max_compare = TEST_MAX_COMPARE;
}

static void setup_driver_only(MotorDriver *driver, FakePort *stby)
{
    MotorDriverConfig cfg;

    FakePort_Reset(stby);
    memset(driver, 0, sizeof(*driver));
    make_driver_config(&cfg, stby);
    CHECK(MotorDriver_Init(driver, &cfg) == MOTOR_OK);
}

static void setup_single(SingleFixture *fixture)
{
    MotorConfig cfg;

    memset(fixture, 0, sizeof(*fixture));
    FakePort_Reset(&fixture->channel);
    FakePort_Reset(&fixture->stby);
    setup_driver_only(&fixture->driver, &fixture->stby);
    make_motor_config(&cfg, &fixture->driver, &fixture->channel);
    CHECK(Motor_Init(&fixture->motor, &cfg) == MOTOR_OK);
}

static void setup_dual(DualFixture *fixture)
{
    MotorConfig cfg_a;
    MotorConfig cfg_b;

    memset(fixture, 0, sizeof(*fixture));
    FakePort_Reset(&fixture->channel_a);
    FakePort_Reset(&fixture->channel_b);
    FakePort_Reset(&fixture->stby);
    setup_driver_only(&fixture->driver, &fixture->stby);

    make_motor_config(&cfg_a, &fixture->driver, &fixture->channel_a);
    make_motor_config(&cfg_b, &fixture->driver, &fixture->channel_b);
    CHECK(Motor_Init(&fixture->motor_a, &cfg_a) == MOTOR_OK);
    CHECK(Motor_Init(&fixture->motor_b, &cfg_b) == MOTOR_OK);
}

static void test_safe_initialization(void)
{
    SingleFixture f;
    MotorOutput output = MOTOR_OUTPUT_FAULT;
    uint16_t channel_events;

    setup_single(&f);

    CHECK(f.stby.stby == 0u);
    CHECK(f.channel.channel_enabled == 0u);
    CHECK(f.channel.compare == 0u);
    CHECK(f.channel.in1 == 0u && f.channel.in2 == 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(FakePort_CountEventsValue(&f.stby, FAKE_EVENT_STBY, 1u) == 0u);
    CHECK(FakePort_CountEventsValue(&f.stby, FAKE_EVENT_STBY, 0u) == 1u);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_DISABLED);

    channel_events = f.channel.event_count;
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) ==
          MOTOR_ERR_STANDBY);
    CHECK(f.channel.event_count == channel_events);
    CHECK(Motor_Stop(&f.motor, MOTOR_STOP_COAST) == MOTOR_ERR_STANDBY);
    CHECK(f.channel.event_count == channel_events);
    CHECK(f.stby.stby == 0u);

    /* Explicit chip-level enable is allowed, but it does not start PWM. */
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    CHECK(f.stby.stby == 1u);
    CHECK(f.channel.channel_enabled == 0u);
    CHECK(f.channel.compare == 0u);
}

static void test_first_drive_and_direction_switch(void)
{
    SingleFixture f;
    MotorOutput output = MOTOR_OUTPUT_FAULT;

    setup_single(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    FakePort_ClearLog(&f.channel);
    FakePort_ClearLog(&f.stby);

    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) == MOTOR_OK);
    CHECK(f.channel.event_count == 4u);
    CHECK(f.channel.events[0].type == FAKE_EVENT_COMPARE);
    CHECK(f.channel.events[0].value == 0u);
    CHECK(f.channel.events[1].type == FAKE_EVENT_DIRECTION);
    CHECK(f.channel.events[1].a == 1u && f.channel.events[1].b == 0u);
    CHECK(f.channel.events[2].type == FAKE_EVENT_ENABLE);
    CHECK(f.channel.events[2].value == 1u);
    CHECK(f.channel.events[3].type == FAKE_EVENT_COMPARE);
    CHECK(f.channel.events[3].value == 25u);
    CHECK(f.channel.channel_enabled == 1u);
    CHECK(f.channel.compare == 25u);
    CHECK(f.channel.in1 == 1u && f.channel.in2 == 0u);
    CHECK(f.stby.stby == 1u);
    CHECK(f.stby.event_count == 0u);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_FORWARD);

    FakePort_ClearLog(&f.channel);
    FakePort_ClearLog(&f.stby);
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_REVERSE, 400u) == MOTOR_OK);
    CHECK(f.channel.event_count == 3u);
    CHECK(f.channel.events[0].type == FAKE_EVENT_COMPARE);
    CHECK(f.channel.events[0].value == 0u);
    CHECK(f.channel.events[1].type == FAKE_EVENT_DIRECTION);
    CHECK(f.channel.events[1].a == 0u && f.channel.events[1].b == 1u);
    CHECK(f.channel.events[2].type == FAKE_EVENT_COMPARE);
    CHECK(f.channel.events[2].value == 20u);
    CHECK(f.stby.event_count == 0u);
    CHECK(f.channel.channel_enabled == 1u);
    CHECK(f.channel.compare == 20u);
    CHECK(f.channel.in1 == 0u && f.channel.in2 == 1u);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_REVERSE);

    FakePort_ClearLog(&f.channel);
    CHECK(Motor_SetDuty(&f.motor, 600u) == MOTOR_OK);
    CHECK(f.channel.event_count == 1u);
    CHECK(f.channel.events[0].type == FAKE_EVENT_COMPARE);
    CHECK(f.channel.events[0].value == 30u);
    CHECK(f.channel.compare == 30u);
    CHECK(f.channel.in1 == 0u && f.channel.in2 == 1u);
}

static void test_duty_quantization_and_errors(void)
{
    SingleFixture f;
    uint16_t channel_events;
    MotorOutput output = MOTOR_OUTPUT_FAULT;

    setup_single(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);

    channel_events = f.channel.event_count;
    CHECK(Motor_SetDuty(&f.motor, 500u) == MOTOR_ERR_STATE);
    CHECK(f.channel.event_count == channel_events);
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 0u) ==
          MOTOR_ERR_DUTY_RANGE);
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 1001u) ==
          MOTOR_ERR_DUTY_RANGE);
    CHECK(Motor_Drive(&f.motor, (MotorDirection)2, 500u) ==
          MOTOR_ERR_ARG);
    CHECK(f.channel.event_count == channel_events);

    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 1u) == MOTOR_OK);
    CHECK(f.channel.compare == 1u);
    CHECK(Motor_SetDuty(&f.motor, 20u) == MOTOR_OK);
    CHECK(f.channel.compare == 1u);   /* 20 permille rounds up to 1/50. */
    CHECK(Motor_SetDuty(&f.motor, 21u) == MOTOR_OK);
    CHECK(f.channel.compare == 2u);
    CHECK(Motor_SetDuty(&f.motor, 501u) == MOTOR_OK);
    CHECK(f.channel.compare == 26u);
    CHECK(Motor_SetDuty(&f.motor, 980u) == MOTOR_OK);
    CHECK(f.channel.compare == 49u);
    CHECK(Motor_SetDuty(&f.motor, 981u) == MOTOR_OK);
    CHECK(f.channel.compare == 50u);
    CHECK(Motor_SetDuty(&f.motor, 999u) == MOTOR_OK);
    CHECK(f.channel.compare == 50u);
    CHECK(Motor_SetDuty(&f.motor, 1000u) == MOTOR_OK);
    CHECK(f.channel.compare == 50u);
    CHECK(Motor_SetDuty(&f.motor, 500u) == MOTOR_OK);
    CHECK(f.channel.compare == 25u);

    /*
     * A zero-permille request is not a stop mode. It must be rejected without
     * changing the running channel; COAST/BRAKE remain explicit operations.
     */
    channel_events = f.channel.event_count;
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 0u) ==
          MOTOR_ERR_DUTY_RANGE);
    CHECK(Motor_SetDuty(&f.motor, 0u) == MOTOR_ERR_DUTY_RANGE);
    CHECK(f.channel.event_count == channel_events);
    CHECK(f.channel.compare == 25u);
    CHECK(f.channel.channel_enabled == 1u);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_FORWARD);

    channel_events = f.channel.event_count;
    CHECK(Motor_Stop(&f.motor, (MotorStopMode)2) == MOTOR_ERR_ARG);
    CHECK(f.channel.event_count == channel_events);
}

static void test_coast_and_brake_truth_table(void)
{
    SingleFixture f;
    uint16_t stby_events;
    MotorOutput output = MOTOR_OUTPUT_FAULT;

    setup_single(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 600u) == MOTOR_OK);
    stby_events = f.stby.event_count;
    FakePort_ClearLog(&f.channel);

    CHECK(Motor_Stop(&f.motor, MOTOR_STOP_COAST) == MOTOR_OK);
    CHECK(f.channel.event_count == 3u);
    CHECK(f.channel.events[0].type == FAKE_EVENT_COMPARE);
    CHECK(f.channel.events[0].value == 0u);
    CHECK(f.channel.events[1].type == FAKE_EVENT_DIRECTION);
    CHECK(f.channel.events[1].a == 0u && f.channel.events[1].b == 0u);
    CHECK(f.channel.events[2].type == FAKE_EVENT_COMPARE);
    CHECK(f.channel.events[2].value == 50u);
    CHECK(f.channel.compare == 50u);
    CHECK(f.channel.channel_enabled == 1u);
    CHECK(f.channel.in1 == 0u && f.channel.in2 == 0u);
    CHECK(f.stby.stby == 1u);
    CHECK(f.stby.event_count == stby_events);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_COAST);

    /* COAST must be PWM=1, not PWM=0, and must keep STBY high. */
    CHECK(f.channel.compare == TEST_MAX_COMPARE);

    FakePort_ClearLog(&f.channel);
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_REVERSE, 400u) == MOTOR_OK);
    CHECK(f.channel.event_count == 3u);
    CHECK(f.channel.events[0].type == FAKE_EVENT_COMPARE);
    CHECK(f.channel.events[0].value == 0u);
    CHECK(f.channel.events[1].type == FAKE_EVENT_DIRECTION);
    CHECK(f.channel.events[1].a == 0u && f.channel.events[1].b == 1u);
    CHECK(f.channel.events[2].type == FAKE_EVENT_COMPARE);
    CHECK(f.channel.events[2].value == 20u);

    FakePort_ClearLog(&f.channel);
    CHECK(Motor_Stop(&f.motor, MOTOR_STOP_BRAKE) == MOTOR_OK);
    CHECK(f.channel.event_count == 2u);
    CHECK(f.channel.events[0].type == FAKE_EVENT_COMPARE);
    CHECK(f.channel.events[0].value == 0u);
    CHECK(f.channel.events[1].type == FAKE_EVENT_DIRECTION);
    CHECK(f.channel.events[1].a == 1u && f.channel.events[1].b == 1u);
    CHECK(f.channel.compare == 0u);
    CHECK(f.channel.channel_enabled == 1u);
    CHECK(f.channel.in1 == 1u && f.channel.in2 == 1u);
    CHECK(f.stby.stby == 1u);
    CHECK(f.stby.event_count == stby_events);

    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_BRAKE);
}

static void test_invalid_inputs(void)
{
    SingleFixture f;
    MotorConfig cfg;
    MotorDriver empty_driver;
    FakePort empty_stby;
    MotorDriver other_driver;
    FakePort other_stby;
    MotorDriverChannelConfig other_channel_cfg;

    setup_single(&f);

    CHECK(Motor_Init(NULL, NULL) == MOTOR_ERR_ARG);
    CHECK(Motor_Init(&f.motor, NULL) == MOTOR_ERR_ARG);
    make_motor_config(&cfg, &f.driver, &f.channel);
    CHECK(Motor_Init(&f.motor, &cfg) == MOTOR_ERR_STATE);

    CHECK(Motor_Drive(NULL, MOTOR_DIR_FORWARD, 500u) == MOTOR_ERR_ARG);
    CHECK(Motor_SetDuty(NULL, 500u) == MOTOR_ERR_ARG);
    CHECK(Motor_Stop(NULL, MOTOR_STOP_COAST) == MOTOR_ERR_ARG);
    CHECK(Motor_GetOutput(NULL, NULL) == MOTOR_ERR_ARG);

    CHECK(MotorDriver_Init(NULL, NULL) == MOTOR_ERR_ARG);
    CHECK(MotorDriver_Enable(NULL) == MOTOR_ERR_NOT_INIT);
    CHECK(MotorDriver_EnterStandby(NULL) == MOTOR_ERR_NOT_INIT);
    CHECK(MotorDriver_IsFaulted(NULL) == 0u);
    CHECK(MotorDriver_IsStbyUnknown(NULL) != 0u);
    CHECK(MotorDriver_Recover(NULL) == MOTOR_ERR_NOT_INIT);
    CHECK(MotorDriver_ChannelInit(NULL, NULL) == MOTOR_ERR_ARG);
    CHECK(MotorDriver_ChannelDrive(NULL, MOTOR_DIR_FORWARD, 1u) ==
          MOTOR_ERR_ARG);
    CHECK(MotorDriver_ChannelSetCompare(NULL, 1u) == MOTOR_ERR_ARG);
    CHECK(MotorDriver_ChannelStop(NULL, MOTOR_STOP_COAST) ==
          MOTOR_ERR_ARG);
    CHECK(MotorDriver_ChannelGetOutput(NULL, NULL) == MOTOR_ERR_ARG);

    setup_driver_only(&empty_driver, &empty_stby);
    CHECK(MotorDriver_Enable(&empty_driver) == MOTOR_ERR_STATE);

    /*
     * A channel that is already attached to one chip must not be silently
     * moved to another chip; otherwise the old driver would keep a dangling
     * channel pointer.
     */
    setup_driver_only(&other_driver, &other_stby);
    memset(&other_channel_cfg, 0, sizeof(other_channel_cfg));
    other_channel_cfg.driver = &other_driver;
    other_channel_cfg.port = f.motor.channel.port;
    other_channel_cfg.max_compare = TEST_MAX_COMPARE;
    CHECK(MotorDriver_ChannelInit(&f.motor.channel, &other_channel_cfg) ==
          MOTOR_ERR_STATE);
    CHECK(f.motor.channel.driver == &f.driver);
}

static void test_driver_enable_failure_is_reported(void)
{
    SingleFixture f;

    setup_single(&f);
    f.stby.fail_write_stby = 1u;
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_ERR_HW);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) != 0u);
    CHECK(f.stby.stby == 0u);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_ERR_FAULT);
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) ==
          MOTOR_ERR_FAULT);

    CHECK(MotorDriver_Recover(&f.driver) == MOTOR_OK);
    CHECK(MotorDriver_IsFaulted(&f.driver) == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(f.stby.stby == 0u);

    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 1u);
    CHECK(f.stby.stby == 1u);
}

static void test_shared_stby_and_standby_recovery(void)
{
    DualFixture f;
    MotorConfig cfg_c;
    MotorHandle motor_c;
    FakePort channel_c;
    uint16_t stby_events;

    setup_dual(&f);
    CHECK(FakePort_CountEventsValue(&f.stby, FAKE_EVENT_STBY, 1u) == 0u);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor_a, MOTOR_DIR_FORWARD, 500u) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor_b, MOTOR_DIR_REVERSE, 500u) == MOTOR_OK);

    stby_events = f.stby.event_count;
    CHECK(Motor_Stop(&f.motor_a, MOTOR_STOP_COAST) == MOTOR_OK);
    CHECK(f.stby.stby == 1u);
    CHECK(f.stby.event_count == stby_events);
    CHECK(f.channel_b.channel_enabled == 1u);
    CHECK(f.channel_b.compare == 25u);
    CHECK(f.channel_b.in1 == 0u && f.channel_b.in2 == 1u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 1u);

    CHECK(Motor_Stop(&f.motor_b, MOTOR_STOP_BRAKE) == MOTOR_OK);
    CHECK(f.stby.stby == 1u);
    CHECK(f.stby.event_count == stby_events);

    CHECK(MotorDriver_EnterStandby(&f.driver) == MOTOR_OK);
    CHECK(f.stby.stby == 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(f.channel_a.channel_enabled == 0u);
    CHECK(f.channel_b.channel_enabled == 0u);
    CHECK(f.channel_a.compare == 0u);
    CHECK(f.channel_b.compare == 0u);
    CHECK(f.channel_a.in1 == 0u && f.channel_a.in2 == 0u);
    CHECK(f.channel_b.in1 == 0u && f.channel_b.in2 == 0u);
    CHECK(f.stby.event_count == stby_events + 1u);
    CHECK(Motor_Drive(&f.motor_a, MOTOR_DIR_FORWARD, 500u) ==
          MOTOR_ERR_STANDBY);

    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    CHECK(f.stby.stby == 1u);
    CHECK(f.channel_a.channel_enabled == 0u);
    CHECK(f.channel_b.channel_enabled == 0u);
    CHECK(f.channel_a.compare == 0u);
    CHECK(f.channel_b.compare == 0u);
    CHECK(f.channel_a.in1 == 0u && f.channel_a.in2 == 0u);
    CHECK(f.channel_b.in1 == 0u && f.channel_b.in2 == 0u);

    FakePort_Reset(&channel_c);
    make_motor_config(&cfg_c, &f.driver, &channel_c);
    memset(&motor_c, 0, sizeof(motor_c));
    CHECK(Motor_Init(&motor_c, &cfg_c) == MOTOR_ERR_STATE);
}

static void test_stop_keeps_shared_timer_channel_enabled(void)
{
    DualFixture f;

    setup_dual(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor_a, MOTOR_DIR_FORWARD, 500u) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor_b, MOTOR_DIR_REVERSE, 500u) == MOTOR_OK);
    FakePort_ClearLog(&f.channel_a);
    FakePort_ClearLog(&f.channel_b);

    CHECK(Motor_Stop(&f.motor_a, MOTOR_STOP_COAST) == MOTOR_OK);
    CHECK(FakePort_CountEventsValue(&f.channel_a, FAKE_EVENT_ENABLE, 0u) ==
          0u);
    CHECK(f.channel_a.channel_enabled == 1u);
    CHECK(f.channel_b.event_count == 0u);
    CHECK(f.channel_b.channel_enabled == 1u);
    CHECK(f.channel_b.in1 == 0u && f.channel_b.in2 == 1u);
}

static void test_hardware_failure_fault_and_recovery(void)
{
    SingleFixture f;
    uint16_t stby_events;
    MotorOutput output = MOTOR_OUTPUT_FAULT;

    setup_single(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    stby_events = f.stby.event_count;
    f.channel.fail_set_compare = 1u;

    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) == MOTOR_ERR_HW);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_FAULT);
    CHECK(f.channel.channel_enabled == 0u);
    CHECK(f.channel.compare == 0u);
    CHECK(f.channel.in1 == 0u && f.channel.in2 == 0u);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(f.driver.enabled == 0u);
    CHECK(f.stby.stby == 0u);
    CHECK(f.stby.event_count == stby_events + 1u);
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) ==
          MOTOR_ERR_FAULT);
    CHECK(Motor_Stop(&f.motor, MOTOR_STOP_BRAKE) == MOTOR_ERR_FAULT);

    /*
     * EnterStandby performs the safety operations but does not clear the
     * latched channel/driver fault. Recovery is the explicit clearing step.
     */
    CHECK(MotorDriver_EnterStandby(&f.driver) == MOTOR_ERR_FAULT);
    CHECK(f.stby.stby == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_ERR_FAULT);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_FAULT);

    CHECK(MotorDriver_Recover(&f.driver) == MOTOR_OK);
    CHECK(MotorDriver_IsFaulted(&f.driver) == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_DISABLED);

    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) == MOTOR_OK);
    CHECK(f.channel.compare == 25u);
}

static void test_stby_low_failure_attempts_all_channels(void)
{
    DualFixture f;
    uint16_t stby_events;

    setup_dual(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor_a, MOTOR_DIR_FORWARD, 500u) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor_b, MOTOR_DIR_REVERSE, 500u) == MOTOR_OK);
    stby_events = f.stby.event_count;
    f.stby.fail_write_stby = 1u;

    CHECK(MotorDriver_EnterStandby(&f.driver) == MOTOR_ERR_HW);
    CHECK(f.stby.stby == 1u);  /* The failed low write did not change it. */
    CHECK(f.stby.event_count == stby_events + 1u);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) != 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);

    /* Both channels must have been given safe output writes despite STBY. */
    CHECK(f.channel_a.channel_enabled == 0u);
    CHECK(f.channel_b.channel_enabled == 0u);
    CHECK(f.channel_a.compare == 0u);
    CHECK(f.channel_b.compare == 0u);
    CHECK(f.channel_a.in1 == 0u && f.channel_a.in2 == 0u);
    CHECK(f.channel_b.in1 == 0u && f.channel_b.in2 == 0u);
    CHECK(FakePort_CountEventsValue(&f.channel_a, FAKE_EVENT_ENABLE, 0u) > 0u);
    CHECK(FakePort_CountEventsValue(&f.channel_b, FAKE_EVENT_ENABLE, 0u) > 0u);

    /*
     * A later successful standby write confirms the software-visible STBY
     * command but must not silently clear the latched fault.
     */
    CHECK(MotorDriver_EnterStandby(&f.driver) == MOTOR_ERR_FAULT);
    CHECK(f.stby.stby == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(Motor_Drive(&f.motor_a, MOTOR_DIR_FORWARD, 500u) ==
          MOTOR_ERR_FAULT);

    CHECK(MotorDriver_Recover(&f.driver) == MOTOR_OK);
    CHECK(MotorDriver_IsFaulted(&f.driver) == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
}

static void test_init_low_failure_requires_recovery(void)
{
    FakePort stby;
    FakePort channel;
    MotorDriver driver;
    MotorDriverConfig driver_cfg;
    MotorConfig motor_cfg;
    MotorHandle motor;

    FakePort_Reset(&stby);
    FakePort_Reset(&channel);
    memset(&driver, 0, sizeof(driver));
    memset(&motor, 0, sizeof(motor));
    make_driver_config(&driver_cfg, &stby);
    make_motor_config(&motor_cfg, &driver, &channel);

    stby.fail_write_stby = 1u;
    CHECK(MotorDriver_Init(&driver, &driver_cfg) == MOTOR_ERR_HW);
    CHECK(MotorDriver_IsStbyUnknown(&driver) != 0u);
    CHECK(MotorDriver_IsFaulted(&driver) != 0u);
    CHECK(MotorDriver_IsEnabled(&driver) == 0u);
    CHECK(Motor_Init(&motor, &motor_cfg) == MOTOR_ERR_FAULT);

    CHECK(MotorDriver_Recover(&driver) == MOTOR_OK);
    CHECK(MotorDriver_IsStbyUnknown(&driver) == 0u);
    CHECK(MotorDriver_IsFaulted(&driver) == 0u);
    CHECK(MotorDriver_IsEnabled(&driver) == 0u);
    CHECK(Motor_Init(&motor, &motor_cfg) == MOTOR_OK);
}

static void test_gpio_direction_failure_latches_driver_fault(void)
{
    SingleFixture f;
    MotorOutput output = MOTOR_OUTPUT_FAULT;

    setup_single(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    f.channel.fail_write_direction = 1u;

    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) == MOTOR_ERR_HW);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_FAULT);
    CHECK(f.channel.channel_enabled == 0u);
    CHECK(f.channel.compare == 0u);
    CHECK(f.channel.in1 == 0u && f.channel.in2 == 0u);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(f.driver.enabled == 0u);
    CHECK(f.stby.stby == 0u);
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) ==
          MOTOR_ERR_FAULT);

    CHECK(MotorDriver_Recover(&f.driver) == MOTOR_OK);
    CHECK(MotorDriver_IsFaulted(&f.driver) == 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_DISABLED);
}

static void test_pwm_enable_failure_latches_driver_fault(void)
{
    SingleFixture f;
    MotorOutput output = MOTOR_OUTPUT_FAULT;

    setup_single(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    f.channel.fail_set_enabled = 1u;

    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) == MOTOR_ERR_HW);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_FAULT);
    CHECK(f.channel.channel_enabled == 0u);
    CHECK(f.channel.compare == 0u);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(f.driver.enabled == 0u);
    CHECK(f.stby.stby == 0u);
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) ==
          MOTOR_ERR_FAULT);

    CHECK(MotorDriver_Recover(&f.driver) == MOTOR_OK);
    CHECK(MotorDriver_IsFaulted(&f.driver) == 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
}

static void test_partial_recovery_keeps_fault_latched(void)
{
    SingleFixture f;
    MotorOutput output = MOTOR_OUTPUT_FAULT;

    setup_single(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    f.channel.fail_set_compare = 1u;
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) == MOTOR_ERR_HW);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);

    /*
     * The recovery's STBY=0 step succeeds, but one channel safety step fails.
     * The overall fault must remain latched for a later retry.
     */
    f.channel.fail_set_enabled = 1u;
    CHECK(MotorDriver_Recover(&f.driver) == MOTOR_ERR_HW);
    CHECK(f.stby.stby == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_FAULT);

    CHECK(MotorDriver_Recover(&f.driver) == MOTOR_OK);
    CHECK(MotorDriver_IsFaulted(&f.driver) == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_DISABLED);
}

static void test_recovery_stby_failure_keeps_fault_latched(void)
{
    SingleFixture f;

    setup_single(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    f.stby.fail_write_stby = 1u;
    CHECK(MotorDriver_EnterStandby(&f.driver) == MOTOR_ERR_HW);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) != 0u);

    /* Recovery's own STBY=0 step fails; the fault must stay latched. */
    f.stby.fail_write_stby = 1u;
    CHECK(MotorDriver_Recover(&f.driver) == MOTOR_ERR_HW);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) != 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);

    CHECK(MotorDriver_Recover(&f.driver) == MOTOR_OK);
    CHECK(MotorDriver_IsFaulted(&f.driver) == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
}

static void test_other_channel_blocked_after_channel_fault(void)
{
    DualFixture f;
    MotorOutput output_a = MOTOR_OUTPUT_FAULT;
    MotorOutput output_b = MOTOR_OUTPUT_FAULT;
    uint16_t stby_events;

    setup_dual(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor_a, MOTOR_DIR_FORWARD, 500u) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor_b, MOTOR_DIR_REVERSE, 500u) == MOTOR_OK);
    stby_events = f.stby.event_count;
    f.channel_a.fail_set_compare = 1u;

    CHECK(Motor_SetDuty(&f.motor_a, 600u) == MOTOR_ERR_HW);
    CHECK(f.stby.stby == 0u);
    CHECK(f.stby.event_count == stby_events + 1u);
    CHECK(f.driver.enabled == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(f.channel_a.channel_enabled == 0u);
    CHECK(f.channel_b.channel_enabled == 0u);
    CHECK(f.channel_a.compare == 0u);
    CHECK(f.channel_b.compare == 0u);
    CHECK(f.channel_a.in1 == 0u && f.channel_a.in2 == 0u);
    CHECK(f.channel_b.in1 == 0u && f.channel_b.in2 == 0u);
    CHECK(Motor_GetOutput(&f.motor_a, &output_a) == MOTOR_OK);
    CHECK(output_a == MOTOR_OUTPUT_FAULT);
    CHECK(Motor_GetOutput(&f.motor_b, &output_b) == MOTOR_OK);
    CHECK(output_b == MOTOR_OUTPUT_DISABLED);

    /* The shared driver fault must prevent MotorB from continuing to drive. */
    CHECK(Motor_Drive(&f.motor_b, MOTOR_DIR_FORWARD, 500u) ==
          MOTOR_ERR_FAULT);

    CHECK(MotorDriver_Recover(&f.driver) == MOTOR_OK);
    CHECK(MotorDriver_IsFaulted(&f.driver) == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(Motor_GetOutput(&f.motor_a, &output_a) == MOTOR_OK);
    CHECK(output_a == MOTOR_OUTPUT_DISABLED);
    CHECK(Motor_GetOutput(&f.motor_b, &output_b) == MOTOR_OK);
    CHECK(output_b == MOTOR_OUTPUT_DISABLED);
    CHECK(f.channel_a.channel_enabled == 0u);
    CHECK(f.channel_b.channel_enabled == 0u);
    CHECK(f.channel_a.compare == 0u);
    CHECK(f.channel_b.compare == 0u);
    CHECK(f.channel_a.in1 == 0u && f.channel_a.in2 == 0u);
    CHECK(f.channel_b.in1 == 0u && f.channel_b.in2 == 0u);
}

static void test_compare_failure_with_stby_low_failure(void)
{
    DualFixture f;
    MotorOutput output_a = MOTOR_OUTPUT_FAULT;
    MotorOutput output_b = MOTOR_OUTPUT_FAULT;
    uint16_t stby_events;

    setup_dual(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor_a, MOTOR_DIR_FORWARD, 500u) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor_b, MOTOR_DIR_REVERSE, 500u) == MOTOR_OK);
    stby_events = f.stby.event_count;
    f.channel_a.fail_set_compare = 1u;
    f.stby.fail_write_stby = 1u;

    CHECK(Motor_SetDuty(&f.motor_a, 600u) == MOTOR_ERR_HW);
    CHECK(f.stby.stby == 1u);
    CHECK(f.stby.event_count == stby_events + 1u);
    CHECK(f.driver.enabled == 1u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) != 0u);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(f.channel_a.channel_enabled == 0u);
    CHECK(f.channel_b.channel_enabled == 0u);
    CHECK(f.channel_a.compare == 0u);
    CHECK(f.channel_b.compare == 0u);
    CHECK(f.channel_a.in1 == 0u && f.channel_a.in2 == 0u);
    CHECK(f.channel_b.in1 == 0u && f.channel_b.in2 == 0u);
    CHECK(Motor_GetOutput(&f.motor_a, &output_a) == MOTOR_OK);
    CHECK(output_a == MOTOR_OUTPUT_FAULT);
    CHECK(Motor_GetOutput(&f.motor_b, &output_b) == MOTOR_OK);
    CHECK(output_b == MOTOR_OUTPUT_DISABLED);
    CHECK(Motor_Drive(&f.motor_b, MOTOR_DIR_FORWARD, 500u) ==
          MOTOR_ERR_FAULT);

    /*
     * STBY is still unknown and Recover's own STBY low write fails. The
     * latched fault must survive this failed recovery attempt.
     */
    f.stby.fail_write_stby = 1u;
    CHECK(MotorDriver_Recover(&f.driver) == MOTOR_ERR_HW);
    CHECK(f.stby.stby == 1u);
    CHECK(f.driver.enabled == 1u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) != 0u);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(Motor_GetOutput(&f.motor_a, &output_a) == MOTOR_OK);
    CHECK(output_a == MOTOR_OUTPUT_FAULT);

    CHECK(MotorDriver_Recover(&f.driver) == MOTOR_OK);
    CHECK(f.stby.stby == 0u);
    CHECK(f.driver.enabled == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(MotorDriver_IsFaulted(&f.driver) == 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(Motor_GetOutput(&f.motor_a, &output_a) == MOTOR_OK);
    CHECK(output_a == MOTOR_OUTPUT_DISABLED);
    CHECK(Motor_GetOutput(&f.motor_b, &output_b) == MOTOR_OK);
    CHECK(output_b == MOTOR_OUTPUT_DISABLED);
    CHECK(f.channel_a.channel_enabled == 0u);
    CHECK(f.channel_b.channel_enabled == 0u);
}

static void test_channel_fail_safe_continues_callbacks(void)
{
    SingleFixture f;
    MotorOutput output = MOTOR_OUTPUT_FAULT;

    setup_single(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) == MOTOR_OK);
    FakePort_ClearLog(&f.channel);
    FakePort_ClearLog(&f.stby);
    f.channel.fail_set_compare = 1u;
    f.channel.fail_set_enabled = 1u;

    CHECK(Motor_SetDuty(&f.motor, 600u) == MOTOR_ERR_HW);
    CHECK(f.channel.event_count == 4u);
    CHECK(f.channel.events[0].type == FAKE_EVENT_COMPARE);
    CHECK(f.channel.events[0].value == 30u);
    CHECK(f.channel.events[1].type == FAKE_EVENT_ENABLE);
    CHECK(f.channel.events[1].value == 0u);
    CHECK(f.channel.events[2].type == FAKE_EVENT_COMPARE);
    CHECK(f.channel.events[2].value == 0u);
    CHECK(f.channel.events[3].type == FAKE_EVENT_DIRECTION);
    CHECK(f.channel.events[3].a == 0u && f.channel.events[3].b == 0u);
    CHECK(f.stby.event_count == 1u);
    CHECK(f.stby.stby == 0u);
    CHECK(f.channel.compare == 0u);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_FAULT);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
}

static void test_channel_init_failure_pulls_stby_and_safes_other(void)
{
    SingleFixture f;
    FakePort channel_b;
    MotorConfig cfg_b;
    MotorHandle motor_b;
    MotorOutput output = MOTOR_OUTPUT_FAULT;
    uint16_t stby_events;

    setup_single(&f);
    CHECK(MotorDriver_Enable(&f.driver) == MOTOR_OK);
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) == MOTOR_OK);

    FakePort_Reset(&channel_b);
    memset(&motor_b, 0, sizeof(motor_b));
    channel_b.fail_set_enabled = 1u;
    make_motor_config(&cfg_b, &f.driver, &channel_b);
    stby_events = f.stby.event_count;

    CHECK(Motor_Init(&motor_b, &cfg_b) == MOTOR_ERR_HW);
    CHECK(f.stby.stby == 0u);
    CHECK(f.stby.event_count == stby_events + 1u);
    CHECK(f.driver.enabled == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(MotorDriver_IsFaulted(&f.driver) != 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(f.channel.channel_enabled == 0u);
    CHECK(f.channel.compare == 0u);
    CHECK(f.channel.in1 == 0u && f.channel.in2 == 0u);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_DISABLED);
    CHECK(motor_b.initialized == 0u);
    CHECK(motor_b.channel.output == MOTOR_OUTPUT_FAULT);
    CHECK(motor_b.channel.attached == 0u);
    CHECK(Motor_Drive(&f.motor, MOTOR_DIR_FORWARD, 500u) ==
          MOTOR_ERR_FAULT);

    CHECK(MotorDriver_Recover(&f.driver) == MOTOR_OK);
    CHECK(MotorDriver_IsFaulted(&f.driver) == 0u);
    CHECK(MotorDriver_IsStbyUnknown(&f.driver) == 0u);
    CHECK(MotorDriver_IsEnabled(&f.driver) == 0u);
    CHECK(Motor_GetOutput(&f.motor, &output) == MOTOR_OK);
    CHECK(output == MOTOR_OUTPUT_DISABLED);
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
    run_test("test_safe_initialization", test_safe_initialization);
    run_test("test_first_drive_and_direction_switch",
             test_first_drive_and_direction_switch);
    run_test("test_duty_quantization_and_errors",
             test_duty_quantization_and_errors);
    run_test("test_coast_and_brake_truth_table",
             test_coast_and_brake_truth_table);
    run_test("test_invalid_inputs", test_invalid_inputs);
    run_test("test_driver_enable_failure_is_reported",
             test_driver_enable_failure_is_reported);
    run_test("test_shared_stby_and_standby_recovery",
             test_shared_stby_and_standby_recovery);
    run_test("test_stop_keeps_shared_timer_channel_enabled",
             test_stop_keeps_shared_timer_channel_enabled);
    run_test("test_hardware_failure_fault_and_recovery",
             test_hardware_failure_fault_and_recovery);
    run_test("test_stby_low_failure_attempts_all_channels",
             test_stby_low_failure_attempts_all_channels);
    run_test("test_init_low_failure_requires_recovery",
             test_init_low_failure_requires_recovery);
    run_test("test_gpio_direction_failure_latches_driver_fault",
             test_gpio_direction_failure_latches_driver_fault);
    run_test("test_pwm_enable_failure_latches_driver_fault",
             test_pwm_enable_failure_latches_driver_fault);
    run_test("test_partial_recovery_keeps_fault_latched",
             test_partial_recovery_keeps_fault_latched);
    run_test("test_recovery_stby_failure_keeps_fault_latched",
             test_recovery_stby_failure_keeps_fault_latched);
    run_test("test_other_channel_blocked_after_channel_fault",
             test_other_channel_blocked_after_channel_fault);
    run_test("test_compare_failure_with_stby_low_failure",
             test_compare_failure_with_stby_low_failure);
    run_test("test_channel_fail_safe_continues_callbacks",
             test_channel_fail_safe_continues_callbacks);
    run_test("test_channel_init_failure_pulls_stby_and_safes_other",
             test_channel_init_failure_pulls_stby_and_safes_other);

    (void)printf("checks=%d failures=%d\n", g_checks, g_failures);
    if (g_failures == 0) {
        (void)printf("ALL TESTS PASSED\n");
        return 0;
    }
    return 1;
}
