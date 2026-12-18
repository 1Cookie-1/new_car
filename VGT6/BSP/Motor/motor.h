/*
 * motor.h
 *
 * Motor 通道（Channel）公共 API。该接口面向后续板级电机使用，
 * 例如 MotorA/MotorB/MotorC/MotorD。
 *
 * Motor 层负责参数校验，将千分比（‰）占空比映射为定时器比较值（Compare）计数，
 * 并把输出请求转发给具体的 TB6612FNG 驱动器。该层不包含任何 STM32 HAL
 * 头文件，也不能直接访问 STBY（待机控制）。
 *
 * 安全语义：
 *   - Motor_Drive() 是唯一同时设置方向和驱动占空比的操作。
 *     方向切换时，先进入零 PWM（脉宽调制）中间状态，再改变 IN1/IN2。
 *   - 请求占空比为 0 会被拒绝；停机必须显式调用
 *     Motor_Stop(MOTOR_STOP_COAST) 或 Motor_Stop(MOTOR_STOP_BRAKE)。
 *   - Motor_Stop() 从不调用 MotorDriver_Enable() 或
 *     MotorDriver_EnterStandby()。任何 Motor 操作都不会改变 STBY。
 *   - Motor_Init() 不使能驱动器，也不启动 PWM。
 *
 * 占空比量化：
 *   - API 接受 1..1000 千分比，但这只是软件请求，不代表硬件具有
 *     1001 个档位。当前 TIM1 的 ARR=49，实际只有 50 个比较值档位
 *     （每档约 2%）。
 *   - 转换时向上取整。每个非零千分比请求都会映射为非零比较值，
 *     1000 千分比精确映射到 max_compare（50）。
 *   - 0 千分比既不是驱动状态，也不是停机状态；该值会被拒绝。
 *     COAST（滑行）、BRAKE（刹车）和禁用是彼此独立的状态/操作。
 */
#ifndef MOTOR_H
#define MOTOR_H

#include "motor_types.h"
#include "motor_driver.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    MotorDriverChannelConfig channel;
} MotorConfig;

typedef struct {
    MotorDriverChannel channel;
    uint8_t initialized;
} MotorHandle;

/*
 * 初始化一个逻辑电机通道。所引用的 MotorDriver 必须已经完成初始化。
 * 通道初始为禁用状态：IN1/IN2 为低、比较值为 0；不触碰 STBY，也不启动 PWM。
 * MotorHandle 在首次调用 Motor_Init() 前必须完成零初始化。
 */
Motor_Status Motor_Init(MotorHandle *motor, const MotorConfig *config);

/*
 * 按请求方向以 duty_permille（1..MOTOR_DUTY_MAX）指定的占空比驱动。
 * STBY 必须为 1。方向切换时先令 compare=0，再改变 IN1/IN2。
 * duty_permille 会量化到定时器的比较值分辨率。
 */
Motor_Status Motor_Drive(MotorHandle *motor,
                         MotorDirection direction,
                         uint16_t duty_permille);

/*
 * 在不改变方向的情况下修改占空比。仅在通道已处于驱动状态时有效。
 * 0 或越界请求会被拒绝。
 */
Motor_Status Motor_SetDuty(MotorHandle *motor, uint16_t duty_permille);

/*
 * 显式停止通道。COAST 对应 IN1=0、IN2=0、PWM=1、STBY=1。
 * BRAKE 对应 IN1=1、IN2=1、STBY=1。此处绝不写入 STBY。
 */
Motor_Status Motor_Stop(MotorHandle *motor, MotorStopMode mode);

Motor_Status Motor_GetOutput(const MotorHandle *motor, MotorOutput *out);

#ifdef __cplusplus
}
#endif

#endif /* MOTOR_H */
