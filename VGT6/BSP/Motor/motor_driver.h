/*
 * motor_driver.h
 *
 * TB6612FNG chip-level and channel-level control, with no HAL dependency.
 *
 * The driver owns the shared chip STBY resource. Channel port callbacks never
 * access STBY directly. MotorDriver_Init(), MotorDriver_Enable(),
 * MotorDriver_EnterStandby(), MotorDriver_Recover(), and the driver's
 * channel-fault safety path are the only places that drive STBY.
 *
 * Initialization contract:
 *   - MotorDriver and MotorDriverChannel objects must be zero-initialized
 *     before their first Init call. Static board objects satisfy this.
 *   - MotorDriver_Init() drives STBY low. It does not start any PWM channel.
 *     If that write fails, the driver becomes an initialized but faulted
 *     object and STBY is reported as unknown; it is not treated as standby.
 *   - MotorDriver_Enable() is an explicit, separate chip-level operation.
 *   - MotorDriver_ChannelInit() leaves its channel disabled and does not
 *     change STBY.
 *
 * Fault and recovery contract:
 *   - A failed STBY write, or a failed channel safety operation, latches a
 *     driver-level fault. Any channel port failure also latches FAULT on that
 *     channel and latches the driver-level channel-safety fault.
 *   - On a channel port failure, the failing channel is first given its
 *     best-effort safe outputs, then the shared STBY is commanded low. Other
 *     registered channels are also given best-effort safe outputs, including
 *     when STBY could not be confirmed low. A successful STBY callback records
 *     enabled=0 and stby_unknown=0; a failed callback records stby_unknown=1.
 *     These are port-level results, not physical measurements of STBY.
 *   - Normal Drive/SetCompare/Stop/ChannelInit operations do not clear a
 *     latched fault. A failed MotorDriver_EnterStandby() also does not clear it.
 *   - MotorDriver_Recover() first attempts STBY=0 and then safe-disables every
 *     registered channel. It clears the latches only if every one of those
 *     operations succeeds. It never enables STBY or starts PWM.
 *   - MotorDriver_IsStbyUnknown() reports that the last STBY write failed or
 *     the driver is not initialized. This is a port-operation indication; the
 *     physical STBY pin/device state is not measured.
 *
 * TB6612FNG channel truth table used by this driver:
 *   COAST : IN1=0, IN2=0, PWM=1, STBY=1
 *   BRAKE : IN1=1, IN2=1, PWM arbitrary, STBY=1
 *   STBY=0: chip standby
 *
 * "IN1=0, IN2=0, PWM=0" is not represented as COAST. It is only used as a
 * temporary disabled/fault state while STBY is low or while the channel is
 * disabled during initialization.
 */
#ifndef MOTOR_DRIVER_H
#define MOTOR_DRIVER_H

#include "motor_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MOTOR_DRIVER_MAX_CHANNELS 2u

typedef struct MotorDriver MotorDriver;
typedef struct MotorDriverChannel MotorDriverChannel;

typedef struct {
    void *ctx;
    Motor_Status (*write_direction)(void *ctx, uint8_t in1, uint8_t in2);
    Motor_Status (*set_compare)(void *ctx, uint16_t compare);
    Motor_Status (*set_enabled)(void *ctx, uint8_t enabled);
} MotorDriverChannelPort;

typedef struct {
    void *ctx;
    Motor_Status (*write_stby)(void *ctx, uint8_t enabled);
} MotorDriverStbyPort;

typedef struct {
    MotorDriver *driver;
    MotorDriverChannelPort port;
    uint16_t max_compare;  /* ARR + 1; legal compare range is 0..max_compare. */
} MotorDriverChannelConfig;

typedef struct {
    MotorDriverStbyPort port;
} MotorDriverConfig;

struct MotorDriverChannel {
    MotorDriver *driver;
    MotorDriverChannelPort port;
    uint16_t max_compare;
    uint16_t compare;
    MotorOutput output;
    uint8_t pwm_enabled;
    uint8_t attached;
};

struct MotorDriver {
    MotorDriverStbyPort stby;
    MotorDriverChannel *channels[MOTOR_DRIVER_MAX_CHANNELS];
    uint8_t channel_count;
    uint8_t initialized;
    uint8_t enabled;       /* Last successfully commanded STBY level (0/1). */
    uint8_t stby_unknown;  /* Last STBY write failed; actual state unknown. */
    uint8_t fault_mask;    /* Latched driver-level fault bits. */
};

/* Chip-level lifecycle. Init() always leaves STBY low. */
Motor_Status MotorDriver_Init(MotorDriver *driver,
                              const MotorDriverConfig *config);
Motor_Status MotorDriver_Enable(MotorDriver *driver);
Motor_Status MotorDriver_EnterStandby(MotorDriver *driver);

/*
 * IsEnabled() returns 1 only when the last STBY level was successfully
 * commanded high and no driver/channel fault is latched. IsFaulted() includes
 * latched driver faults, STBY-unknown state, and channel FAULT states.
 * IsStbyUnknown() also returns 1 for an uninitialized/NULL driver.
 */
uint8_t MotorDriver_IsEnabled(const MotorDriver *driver);
uint8_t MotorDriver_IsFaulted(const MotorDriver *driver);
uint8_t MotorDriver_IsStbyUnknown(const MotorDriver *driver);

/*
 * Explicit fault recovery. Clears latched driver/channel faults only when
 * STBY=0 and safe-disable of every registered channel all succeed. Leaves the
 * driver in STBY=0 with no PWM running; the caller must explicitly enable the
 * driver afterwards. Returns MOTOR_ERR_HW if any safety operation fails.
 * If no fault is latched, Recover() is a no-op returning MOTOR_OK.
 */
Motor_Status MotorDriver_Recover(MotorDriver *driver);

/*
 * Channel-level lifecycle.
 *
 * ChannelInit() binds/registers a channel, disables its PWM channel, sets its
 * compare to zero, and drives IN1/IN2 low. It does not change STBY on success.
 * A hardware failure during those safe initialization writes enters the same
 * channel-fault fallback: shared STBY low and best-effort safe outputs for all
 * registered channels.
 * ChannelInit() is rejected while the driver has a latched fault or unknown
 * STBY state.
 * ChannelDrive() requires STBY=1 and a compare value in 1..max_compare.
 * ChannelSetCompare() changes duty only while the channel is already driving.
 * ChannelStop() requires STBY=1 and keeps the channel's timer enable separate
 * from the shared chip STBY resource.
 */
Motor_Status MotorDriver_ChannelInit(MotorDriverChannel *channel,
                                     const MotorDriverChannelConfig *config);
Motor_Status MotorDriver_ChannelDrive(MotorDriverChannel *channel,
                                      MotorDirection direction,
                                      uint16_t compare);
Motor_Status MotorDriver_ChannelSetCompare(MotorDriverChannel *channel,
                                           uint16_t compare);
Motor_Status MotorDriver_ChannelStop(MotorDriverChannel *channel,
                                     MotorStopMode mode);
Motor_Status MotorDriver_ChannelGetOutput(const MotorDriverChannel *channel,
                                          MotorOutput *out);

#ifdef __cplusplus
}
#endif

#endif /* MOTOR_DRIVER_H */
