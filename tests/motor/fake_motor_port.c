/*
 * fake_motor_port.c
 */
#include "fake_motor_port.h"

#include <string.h>

static void record_event(FakePort *port, uint8_t type, uint8_t a, uint8_t b,
                         uint16_t value)
{
    if (port->event_count < FAKE_EVENT_MAX) {
        port->events[port->event_count].type = type;
        port->events[port->event_count].a = a;
        port->events[port->event_count].b = b;
        port->events[port->event_count].value = value;
    }
    ++port->event_count;
}

void FakePort_Reset(FakePort *port)
{
    if (port != NULL) {
        memset(port, 0, sizeof(*port));
    }
}

void FakePort_ClearLog(FakePort *port)
{
    if (port != NULL) {
        port->event_count = 0u;
    }
}

Motor_Status FakePort_WriteStby(void *ctx, uint8_t enabled)
{
    FakePort *port = (FakePort *)ctx;

    if (port == NULL) {
        return MOTOR_ERR_ARG;
    }
    record_event(port, (uint8_t)FAKE_EVENT_STBY, enabled, 0u, enabled);
    if (port->fail_write_stby) {
        port->fail_write_stby = 0u;
        return MOTOR_ERR_HW;
    }
    port->stby = enabled;
    return MOTOR_OK;
}

Motor_Status FakePort_WriteDirection(void *ctx, uint8_t in1, uint8_t in2)
{
    FakePort *port = (FakePort *)ctx;

    if (port == NULL || in1 > 1u || in2 > 1u) {
        return MOTOR_ERR_ARG;
    }
    record_event(port, (uint8_t)FAKE_EVENT_DIRECTION, in1, in2,
                 (uint16_t)(((uint16_t)in1 << 8) | in2));
    if (port->fail_write_direction) {
        port->fail_write_direction = 0u;
        return MOTOR_ERR_HW;
    }
    port->in1 = in1;
    port->in2 = in2;
    return MOTOR_OK;
}

Motor_Status FakePort_SetCompare(void *ctx, uint16_t compare)
{
    FakePort *port = (FakePort *)ctx;

    if (port == NULL) {
        return MOTOR_ERR_ARG;
    }
    record_event(port, (uint8_t)FAKE_EVENT_COMPARE, 0u, 0u, compare);
    if (port->fail_set_compare) {
        port->fail_set_compare = 0u;
        return MOTOR_ERR_HW;
    }
    port->compare = compare;
    return MOTOR_OK;
}

Motor_Status FakePort_SetEnabled(void *ctx, uint8_t enabled)
{
    FakePort *port = (FakePort *)ctx;

    if (port == NULL || enabled > 1u) {
        return MOTOR_ERR_ARG;
    }
    record_event(port, (uint8_t)FAKE_EVENT_ENABLE, enabled, 0u, enabled);
    if (port->fail_set_enabled) {
        port->fail_set_enabled = 0u;
        return MOTOR_ERR_HW;
    }
    port->channel_enabled = enabled;
    return MOTOR_OK;
}

uint16_t FakePort_CountEvents(const FakePort *port, uint8_t type)
{
    uint16_t i;
    uint16_t count = 0u;
    uint16_t total;

    if (port == NULL) {
        return 0u;
    }
    total = (port->event_count < FAKE_EVENT_MAX)
                ? port->event_count
                : (uint16_t)FAKE_EVENT_MAX;
    for (i = 0u; i < total; ++i) {
        if (port->events[i].type == type) {
            ++count;
        }
    }
    return count;
}

uint16_t FakePort_CountEventsValue(const FakePort *port, uint8_t type,
                                   uint16_t value)
{
    uint16_t i;
    uint16_t count = 0u;
    uint16_t total;

    if (port == NULL) {
        return 0u;
    }
    total = (port->event_count < FAKE_EVENT_MAX)
                ? port->event_count
                : (uint16_t)FAKE_EVENT_MAX;
    for (i = 0u; i < total; ++i) {
        if (port->events[i].type == type &&
            port->events[i].value == value) {
            ++count;
        }
    }
    return count;
}
