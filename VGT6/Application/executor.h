/*
 * executor.h
 *
 * 执行器抽象接口（Application 层与具体执行器之间的隔离缝）。
 *
 * 职责：
 *   - 定义 Application 调用执行器的统一接口（纯 C 函数指针表）。
 *   - 定义执行器向上回报的 ExecutorEvent 结构。
 *   - 不依赖 HAL / STM32 / 具体硬件；真实执行器与 PC 模拟执行器都实现本接口。
 *
 * 约束（设计冻结）：
 *   - 每个回调带 void *ctx 首参，支持多实例，禁止用全局态保存运行数据。
 *   - start_async 必须在返回前复制完整 TaskAction，不得引用 Application 的临时指针。
 *   - 异步完成事件必须原样回传执行时的 session_id / request_id / action。
 *   - poll 用状态码 + count 出参区分：无事件、正常事件、溢出、内部错误。
 *   - deinit / stop / abort_all 必须幂等、可重复调用。
 *   - stop 是“停止当前物理动作”的请求，不等于物理断电或硬件急停。
 */
#ifndef EXECUTOR_H
#define EXECUTOR_H

#include "task_state.h"   /* TaskAction, TaskActionId, TaskDisplayKind */
#include "task_code.h"    /* TASKCODE_TEXT_BUF_LEN */

#ifdef __cplusplus
extern "C" {
#endif

/* ============ 执行器回报事件 ============ */
typedef enum {
    EXEC_EVT_NONE = 0,
    EXEC_EVT_ACTION_DONE,    /* 异步动作完成：action + session_id + request_id */
    EXEC_EVT_QR_DECODED,     /* READ_QR 解码成功：qr_code + session_id + request_id */
    EXEC_EVT_QR_FAILED,      /* READ_QR 未解码：session_id + request_id */
    EXEC_EVT_ACTION_FAILED,  /* 异步动作失败：action + session_id + request_id + reason */
    EXEC_EVT_ITEM_DROPPED,   /* 自发事件：物料掉落（session_id/request_id 填 0） */
    EXEC_EVT_ABORT,          /* 自发事件：急停/中止（session_id/request_id 填 0） */
} ExecutorEventId;

typedef struct {
    ExecutorEventId id;
    TaskActionId    action;       /* ACTION_DONE / ACTION_FAILED 有效 */
    uint32_t        session_id;   /* 回执原样回传；自发事件填 0 */
    uint32_t        request_id;   /* 回执原样回传；自发事件填 0 */
    uint8_t         reason;       /* ACTION_FAILED 的 TaskFailReason */
    char            qr_code[TASKCODE_TEXT_BUF_LEN];  /* QR_DECODED 有效 */
} ExecutorEvent;

/* ============ poll 状态码 ============ */
typedef enum {
    EXEC_POLL_OK = 0,          /* 已填 0..max 条；count==0 表示无新事件 */
    EXEC_POLL_ERR_ARG,         /* out/count 空 或 max==0 */
    EXEC_POLL_ERR_OVERFLOW,    /* 内部事件数 > max，已填满 max，仍有剩余 */
    EXEC_POLL_ERR_INTERNAL,    /* 执行器内部错误 */
} ExecutorPollStatus;

/* ============ 自检回调结果（与 Application 自检状态区分命名） ============ */
typedef enum {
    EXEC_SELF_TEST_PASS  = 0,
    EXEC_SELF_TEST_FAIL  = 1,
    EXEC_SELF_TEST_ERROR = 2,   /* 无法执行（硬件未就绪等）→ fail-closed */
} ExecSelfTestResult;

/* ============ 执行器接口 ============ */
typedef struct ApplicationExecutor {
    /* 必需回调：初始化，0=成功 */
    int (*init)(void *ctx);
    /* 必需回调：停止 + 释放 + 解除资源；幂等，可在部分初始化后调用 */
    int (*deinit)(void *ctx);
    /* 必需回调：自检，返回三态结果 */
    ExecSelfTestResult (*self_test)(void *ctx);
    /* 必需回调：启动异步动作；返回前复制完整 TaskAction；0=成功 */
    int (*start_async)(void *ctx, const TaskAction *a);
    /* 必需回调：停止当前物理动作；无回执；幂等 */
    int (*stop)(void *ctx);
    /* 必需回调：显示；TASK_CODE 时 text 有效（同步使用，不保留指针） */
    int (*display)(void *ctx, TaskDisplayKind kind, uint32_t display_ms, const char *text);
    /* 必需回调：取出执行器事件；*count 为实际填充条数 */
    ExecutorPollStatus (*poll)(void *ctx, ExecutorEvent *out, uint8_t max,
                               uint8_t *count, uint32_t now_ms);
    /* 可选回调：去抖后的启动按键电平 0/1；为 NULL 时 Application 跳过按键边沿 */
    uint8_t (*read_start_request)(void *ctx);
    /* 必需回调：取消全部在途动作并清执行器在途簿记；init 后调用；幂等 */
    int (*abort_all)(void *ctx);
} ApplicationExecutor;

#ifdef __cplusplus
}
#endif

#endif /* EXECUTOR_H */
