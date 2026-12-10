/*
 * application.h
 *
 * Application 层接口。
 *
 * 职责：
 *   - 拥有 TaskStateCtx 实例，编排 TaskCode/TaskData/TaskState 三个模块。
 *   - 统一时间、session_id/request_id 语义，把事件翻译进状态机，把动作批次分发到执行器。
 *   - 提供只读状态快照供显示/日志/测试观测。
 *
 * 关键约束（依据 A1-R3 设计冻结）：
 *   - 首次使用前必须先 Application_ContextInit()；用 magic 字段验证上下文，不读未初始化标志。
 *   - session_id 由调用方提供并保证单调，Application 只校验非零、不生成。
 *   - request_id 由 TaskState 生成，Application 不生成、只透传。
 *   - Application 核心不直接调用 HAL_GetTick，now_ms 由调用方注入。
 *   - 队列内嵌 TaskData 值与原始码快照，不保存临时对象指针。
 *   - Application_PostEvent 仅接受 START / ABORT；异步回执只能来自执行器 poll。
 *   - Application_PostEvent 不允许在 ISR 中调用。
 *   - TaskState 是任务状态与故障状态的唯一权威来源，Application 不复制故障状态机。
 */
#ifndef APPLICATION_H
#define APPLICATION_H

#include "task_state.h"   /* TaskStateCtx, TaskStateCfg, TaskEventId, TaskFaultInfo, TaskStats */
#include "task_data.h"    /* TaskData */
#include "task_code.h"    /* TaskCode_PendingRuleMask, TASKCODE_TEXT_BUF_LEN */
#include "executor.h"     /* ApplicationExecutor */

#ifdef __cplusplus
extern "C" {
#endif

#define APPLICATION_MAGIC           0x41505031u   /* "APP1" */
#define APPLICATION_EVENT_QUEUE_LEN 8u

/* ============ 返回码 ============ */
typedef enum {
    APPLICATION_OK = 0,
    APPLICATION_ERR_NULL_CTX,
    APPLICATION_ERR_NULL_CFG,
    APPLICATION_ERR_NULL_EXEC,       /* cfg->exec 为空 */
    APPLICATION_ERR_EXEC_INCOMPLETE, /* 必需回调缺失 */
    APPLICATION_ERR_CFG_INVALID,     /* pending_policy 非法 / cfg 与 app 重叠 */
    APPLICATION_ERR_NOT_INIT,        /* 未 ContextInit / 未 Init / session_id==0 */
    APPLICATION_ERR_QUEUE_FULL,
    APPLICATION_ERR_BAD_EVENT,       /* 公开 PostEvent 收到非法事件 id */
    APPLICATION_ERR_DISPATCH,        /* exec init/abort_all/deinit 失败 */
} Application_Status;

/* ============ pending 执行许可策略 ============ */
typedef enum {
    APPLICATION_PENDING_POLICY_INVALID = 0,  /* 零初始化/未配置，Init 拒绝 */
    APPLICATION_PENDING_POLICY_ALLOW   = 1,  /* 仅明确配置的 PC 流程测试 */
    APPLICATION_PENDING_POLICY_BLOCK   = 2,  /* 默认安全策略：pending 非空拒绝执行 */
} ApplicationPendingPolicy;

/* ============ 自检状态（独立字段，不由 state != INIT 推断） ============ */
typedef enum {
    APPLICATION_SELF_TEST_NOT_RUN = 0,
    APPLICATION_SELF_TEST_PASS     = 1,
    APPLICATION_SELF_TEST_FAIL     = 2,
    APPLICATION_SELF_TEST_ERROR    = 3,  /* 无法执行 → fail-closed */
} ApplicationSelfTestState;

/* ============ 事件队列条目（内嵌 TaskData 值与原始码快照） ============ */
typedef struct {
    TaskEventId id;
    uint32_t    session_id;   /* 回执=执行器原样回传；系统/自发=当前 session */
    uint32_t    request_id;   /* 0=系统/自发；>0=回执 */
    uint8_t     reason;       /* ACTION_FAILED 原因码 */
    uint8_t     has_task;     /* 1 = task/raw_task_code 有效（仅 QR_READ_OK） */
    TaskData    task;         /* 值载荷 */
    char        raw_task_code[TASKCODE_TEXT_BUF_LEN];
} ApplicationQueuedEvent;

typedef struct {
    ApplicationQueuedEvent items[APPLICATION_EVENT_QUEUE_LEN];
    uint8_t head;
    uint8_t tail;
    uint8_t count;
} ApplicationEventQueue;

/* ============ 错误观测（只读计数，不复制 TaskState 故障状态机） ============ */
typedef struct {
    uint8_t  self_test_error;
    uint16_t queue_full_count;
    uint16_t stale_ack_count;       /* 旧 session / 旧 request 被拒次数 */
    uint16_t action_mismatch_count; /* 错误 action 被拒次数 */
    uint16_t wrong_state_count;     /* WRONG_STATE 次数 */
    uint16_t contract_error_count;  /* NULL/INVALID/OVERLAP 等契约违反次数 */
    uint16_t poll_error_count;      /* poll internal error / arg 次数 */
    uint16_t dispatch_fail_count;   /* start_async 失败次数 */
    uint16_t stop_fail_count;
    uint16_t display_fail_count;
    TaskState_Status last_state_status;
} ApplicationErrInfo;

/* ============ 上下文 ============ */
typedef struct {
    uint32_t                magic;          /* 首字段；==APPLICATION_MAGIC */
    TaskStateCtx            state;          /* 状态机实例（Application 拥有） */
    uint32_t                session_id;     /* 当前会话（接收自调用方） */
    TaskCode_PendingRuleMask pending;       /* 最近一次成功解析的 pending（版本级） */
    char                    current_task_code[TASKCODE_TEXT_BUF_LEN]; /* 已被 TaskState 接受的当前任务码 */
    ApplicationSelfTestState self_test;     /* 独立自检结果 */
    uint8_t                 init_ok;        /* 逻辑就绪标志（不代表硬件回滚） */
    uint8_t                 last_start_req; /* START 边沿检测 */
    ApplicationPendingPolicy pending_policy;
    ApplicationEventQueue   evq;
    const ApplicationExecutor *exec;
    void                   *exec_ctx;
    ApplicationErrInfo      err;
} ApplicationContext;

/* ============ 配置 ============ */
typedef struct {
    TaskStateCfg             state_cfg;      /* 透传 TaskState_Init */
    const ApplicationExecutor *exec;
    void                    *exec_ctx;       /* 可空：无状态执行器 */
    ApplicationPendingPolicy pending_policy;
} ApplicationConfig;

/* ============ 只读快照（值拷贝，不暴露内部指针） ============ */
typedef struct {
    TaskStateId      state;
    TaskFaultInfo    fault_info;
    TaskStats        stats;
    uint8_t          body_carry;
    uint8_t          task_loaded;
    uint8_t          run_started;
    ApplicationSelfTestState self_test;
    uint32_t         session_id;
    TaskCode_PendingRuleMask pending;
    char             raw_task_code[TASKCODE_TEXT_BUF_LEN];
    ApplicationErrInfo err;
} Application_Snapshot;

/* ============ 公开 API ============ */

/* 内存初始化：将上下文置于确定初态；首次 Application_Init 前必须调用。 */
void Application_ContextInit(ApplicationContext *app);

Application_Status Application_Init(ApplicationContext *app,
                                    const ApplicationConfig *cfg,
                                    uint32_t session_id,
                                    uint32_t now_ms);

/* 公开事件入口：仅接受 TASK_EVENT_START / TASK_EVENT_ABORT。 */
Application_Status Application_PostEvent(ApplicationContext *app, TaskEventId id);

Application_Status Application_Tick(ApplicationContext *app, uint32_t now_ms);

Application_Snapshot Application_GetStatus(const ApplicationContext *app);

#ifdef __cplusplus
}
#endif

#endif /* APPLICATION_H */
