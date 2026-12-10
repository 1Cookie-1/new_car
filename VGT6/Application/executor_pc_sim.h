/*
 * executor_pc_sim.h
 *
 * PC 模拟执行器（测试替身）。
 *
 * 用途：
 *   - 仅用于 PC 软件测试与干跑，绝不进入 MCU 固件构建目标。
 *   - 不描述真实硬件行为，不宣称物理停止/断电能力。
 *
 * 能力：
 *   - 无全局运行状态，全部状态存于 ExecutorPcSim 结构体内。
 *   - 时间由 Application 注入，不调用真实时间函数。
 *   - start_async 返回前复制完整 TaskAction。
 *   - 回传事件保留原始 session_id/request_id/action。
 *   - 支持脚本化成功/失败/延迟、QR 解码/失败、自检三态、poll overflow/internal error、
 *     ITEM_DROPPED/ABORT 注入，以及 init/deinit/start_async/stop/display/abort_all 失败注入。
 */
#ifndef EXECUTOR_PC_SIM_H
#define EXECUTOR_PC_SIM_H

#include "executor.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SIM_EVENT_QUEUE_LEN 16u

typedef struct ExecutorPcSim {
    /* 在途异步动作（完整副本） */
    uint8_t    in_flight;
    TaskAction inflight;

    /* 待回报事件队列 */
    ExecutorEvent queue[SIM_EVENT_QUEUE_LEN];
    uint8_t qhead, qtail, qcount;

    /* 自检/启动配置 */
    ExecSelfTestResult self_test_result;
    uint8_t start_request;        /* 去抖后的启动电平 0/1 */

    /* 失败注入（1 = 使对应回调返回失败） */
    uint8_t init_fail;
    uint8_t deinit_fail;
    uint8_t start_async_fail;
    uint8_t stop_fail;
    uint8_t display_fail;
    uint8_t abort_all_fail;
    uint8_t poll_internal_error;  /* 一次性：下次 poll 返回 INTERNAL */
    uint8_t poll_force_once;      /* 一次性：下次 poll 强制返回指定 status/count */
    ExecutorPollStatus poll_force_status;
    uint8_t poll_force_count;
    ExecutorEvent poll_force_event;   /* poll_force_count>0 时交付到 out[0] 的事件载荷 */

    /* 内部状态 */
    uint8_t inited;

    /* 观测（供测试断言） */
    uint8_t start_async_count;
    uint8_t stop_count;
    uint8_t abort_all_count;
    uint8_t display_count;
    TaskDisplayKind last_display_kind;
    uint32_t last_display_ms;
    char last_display_text[TASKCODE_TEXT_BUF_LEN];
    TaskAction last_started;      /* 最近一次 start_async 的动作副本 */
} ExecutorPcSim;

/* 全局只读执行器接口实例（函数指针表） */
extern const ApplicationExecutor ExecutorPcSim_Executor;

/* 复位模拟执行器到确定初态 */
void ExecutorPcSim_Init(ExecutorPcSim *sim);

/* 注入脚本事件（低层：手工构造完整事件，用于错误 session/request/action 测试） */
void ExecutorPcSim_InjectRaw(ExecutorPcSim *sim, const ExecutorEvent *ev);

/* 注入脚本事件（高层：自动从在途动作回填 session/request/action） */
void ExecutorPcSim_InjectActionDone(ExecutorPcSim *sim);                /* 完成在途动作 */
void ExecutorPcSim_InjectActionFailed(ExecutorPcSim *sim, uint8_t reason); /* 在途动作失败 */
void ExecutorPcSim_InjectQrDecoded(ExecutorPcSim *sim, const char *code);  /* 二维码解码成功 */
void ExecutorPcSim_InjectQrFailed(ExecutorPcSim *sim);                  /* 二维码解码失败 */
void ExecutorPcSim_InjectItemDropped(ExecutorPcSim *sim);               /* 物料掉落 */
void ExecutorPcSim_InjectAbort(ExecutorPcSim *sim);                     /* 急停 */

#ifdef __cplusplus
}
#endif

#endif /* EXECUTOR_PC_SIM_H */
