/*
 * motor_driver.h
 *
 * TB6612FNG 芯片级与通道级控制，不依赖 HAL（硬件抽象层）。
 *
 * 驱动器拥有共享芯片 STBY（待机控制）资源。通道端口回调函数（Callback）不会
 * 直接访问 STBY。只有 MotorDriver_Init()、MotorDriver_Enable()、
 * MotorDriver_EnterStandby()、MotorDriver_Recover() 以及驱动器的
 * 通道故障安全处理（Fail-safe）路径会驱动 STBY。
 *
 * 初始化约定：
 *   - MotorDriver 和 MotorDriverChannel 对象在首次调用 Init 前必须完成
 *     零初始化。静态板级对象满足该要求。
 *   - MotorDriver_Init() 将 STBY 拉低，不启动任何 PWM（脉宽调制）通道。
 *     如果该写入失败，驱动器仍会进入已初始化但带故障的对象状态，
 *     STBY 状态报告为未知，不能视为已经进入待机。
 *   - MotorDriver_Enable() 是独立、显式的芯片级操作。
 *   - MotorDriver_ChannelInit() 使通道保持禁用，且不会改变 STBY。
 *
 * 故障与恢复约定：
 *   - STBY 写入失败或通道安全操作失败，都会锁存驱动器级故障。
 *     任何通道端口失败还会把该通道锁存为 FAULT，并锁存驱动器级通道安全故障。
 *   - 发生通道端口失败时，先对故障通道执行尽力而为的安全输出，
 *     然后命令共享 STBY 拉低。其他已注册通道也会接受尽力而为的安全输出，
 *     即使 STBY 未能确认拉低。STBY 回调成功会记录 enabled=0 和
 *     stby_unknown=0；回调失败会记录 stby_unknown=1。这些只是端口级结果，
 *     并非对 STBY 的物理测量。
 *   - 正常的 Drive/SetCompare/Stop/ChannelInit 操作不会清除已锁存故障。
 *     MotorDriver_EnterStandby() 失败同样不会清除故障。
 *   - MotorDriver_Recover() 先尝试 STBY=0，再安全禁用所有已注册通道。
 *     只有上述操作全部成功时才清除锁存，绝不会使能 STBY 或启动 PWM。
 *   - MotorDriver_IsStbyUnknown() 表示最近一次 STBY 写入失败，或驱动器尚未初始化。
 *     这只是端口操作指示，不是对物理 STBY 引脚/器件状态的测量。
 *
 * 本驱动器使用的 TB6612FNG 通道真值表：
 *   COAST（滑行）: IN1=0、IN2=0、PWM=1、STBY=1
 *   BRAKE（刹车）: IN1=1、IN2=1、PWM 任意、STBY=1
 *   STBY=0: 芯片待机
 *
 * "IN1=0、IN2=0、PWM=0" 不代表 COAST。它仅用作临时的禁用/故障状态，
 * 发生在 STBY 为低时，或通道在初始化期间被禁用时。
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
    uint16_t max_compare;  /* ARR + 1；合法比较值（Compare）范围为 0..max_compare。 */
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
    uint8_t enabled;       /* 最近一次成功命令的 STBY 电平（0/1）。 */
    uint8_t stby_unknown;  /* 最近一次 STBY 写入失败；实际状态未知。 */
    uint8_t fault_mask;    /* 锁存的驱动器级故障位。 */
};

/* 芯片级生命周期。Init() 始终使 STBY 保持低电平。 */
Motor_Status MotorDriver_Init(MotorDriver *driver,
                              const MotorDriverConfig *config);
Motor_Status MotorDriver_Enable(MotorDriver *driver);
Motor_Status MotorDriver_EnterStandby(MotorDriver *driver);

/*
 * 只有在最近一次 STBY 电平成功命令为高、且没有锁存任何驱动器/通道故障时，
 * IsEnabled() 才返回 1。IsFaulted() 包含锁存的驱动器故障、STBY 未知状态
 * 以及通道 FAULT 状态；IsStbyUnknown() 对未初始化或为 NULL 的驱动器也返回 1。
 */
uint8_t MotorDriver_IsEnabled(const MotorDriver *driver);
uint8_t MotorDriver_IsFaulted(const MotorDriver *driver);
uint8_t MotorDriver_IsStbyUnknown(const MotorDriver *driver);

/*
 * 显式故障恢复。只有当 STBY=0 且所有已注册通道的安全禁用全部成功时，
 * 才清除锁存的驱动器/通道故障。恢复后驱动器保持 STBY=0、无 PWM 运行；
 * 调用者必须随后显式使能驱动器。任何安全操作失败时返回 MOTOR_ERR_HW。
 * 如果没有锁存故障，Recover() 为空操作并返回 MOTOR_OK。
 */
Motor_Status MotorDriver_Recover(MotorDriver *driver);

/*
 * 通道级生命周期。
 *
 * ChannelInit() 绑定/注册通道，禁用其 PWM 通道，将比较值清零，并把 IN1/IN2 拉低。
 * 初始化成功时不会改变 STBY。如果这些安全初始化写入过程中发生硬件失败，
 * 会进入同一个通道故障兜底路径：共享 STBY 拉低，并对所有已注册通道执行
 * 尽力而为的安全输出。
 * 驱动器存在锁存故障或 STBY 未知时，ChannelInit() 会被拒绝。
 * ChannelDrive() 要求 STBY=1，且比较值在 1..max_compare 范围内。
 * ChannelSetCompare() 仅在通道已经驱动时修改占空比。
 * ChannelStop() 要求 STBY=1，并保持通道定时器使能状态与共享芯片 STBY
 * 资源相互独立。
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
