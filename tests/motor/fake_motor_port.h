/*
 * fake_motor_port.h
 *
 * PC-only recording port for Motor/TB6612 tests. It never touches STM32
 * registers or GPIO. Failure flags are one-shot so a test can verify both the
 * failed operation and the following best-effort safe transition.
 */
#ifndef FAKE_MOTOR_PORT_H
#define FAKE_MOTOR_PORT_H

#include "motor_driver.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FAKE_EVENT_MAX 128u

typedef enum {
    FAKE_EVENT_STBY = 1,
    FAKE_EVENT_DIRECTION,
    FAKE_EVENT_COMPARE,
    FAKE_EVENT_ENABLE
} FakeEventType;

typedef struct {
    uint8_t type;
    uint8_t a;
    uint8_t b;
    uint16_t value;
} FakeEvent;

typedef struct {
    FakeEvent events[FAKE_EVENT_MAX];
    uint16_t event_count;

    uint8_t in1;
    uint8_t in2;
    uint16_t compare;
    uint8_t channel_enabled;
    uint8_t stby;

    uint8_t fail_write_stby;
    uint8_t fail_write_direction;
    uint8_t fail_set_compare;
    uint8_t fail_set_enabled;
} FakePort;

void FakePort_Reset(FakePort *port);
void FakePort_ClearLog(FakePort *port);
Motor_Status FakePort_WriteStby(void *ctx, uint8_t enabled);
Motor_Status FakePort_WriteDirection(void *ctx, uint8_t in1, uint8_t in2);
Motor_Status FakePort_SetCompare(void *ctx, uint16_t compare);
Motor_Status FakePort_SetEnabled(void *ctx, uint8_t enabled);
uint16_t FakePort_CountEvents(const FakePort *port, uint8_t type);
uint16_t FakePort_CountEventsValue(const FakePort *port, uint8_t type,
                                   uint16_t value);

#ifdef __cplusplus
}
#endif

#endif /* FAKE_MOTOR_PORT_H */
