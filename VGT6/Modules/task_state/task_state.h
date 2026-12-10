/*
 * task_state.h
 *
 * 任务状态机（TaskState）接口。
 *
 * 模块职责：
 *   - 实现智能搬运赛项的任务流程状态机（纯软件，无硬件依赖）。
 *   - 管理 21 个任务状态、异步动作的请求/回执匹配、逐件物料阶段、统计与故障。
 *   - 只负责“状态机层面的 STOP 请求输出”（A 层），不负责执行器实际停止（B/C/D 层）。
 *
 * 关键约束（依据多轮设计审查冻结）：
 *   - 同一 session 内 request_id 不复用（0 保留给系统事件/非阻塞动作），
 *     达到 UINT32_MAX 后不再分配，转而进入 FAULT(REQUEST_ID_EXHAUSTED)。
 *   - session_id 由调用方（Application/平台层）生成并保证单调；本模块只校验
 *     非零、保存与匹配，不生成、不持久化。
 *   - 动作批次最多 2 个动作，且最多 1 个异步动作（DISPLAY/STOP 为非阻塞，
 *     request_id=0）。
 *   - Event/Tick 的输出批次在入口清零；任意错误返回时不含可执行动作。
 *   - 回执（含迟到/重复/错误回执）必须匹配 session_id、request_id、
 *     outstanding_action 与当前状态，否则不推动状态机。
 *   - 规则待确认项（位置编码范围/映射/重复、码垛顺序口径等）不在本模块硬编码；
 *     本模块对位置编码原样透传、码垛目标按“颜色匹配”策略（团队执行策略）。
 *
 * 依赖：
 *   - 复用 task_data.h 的 TaskData 类型，不重复定义。
 *   - 不依赖 HAL / STM32 / 硬件寄存器，可独立 PC 单元测试。
 */
#ifndef TASK_STATE_H
#define TASK_STATE_H

#include <stdint.h>   /* uint8_t, uint32_t */
#include <stddef.h>   /* size_t */

#include "task_data.h"   /* TaskData, TaskColor */

#ifdef __cplusplus
extern "C" {
#endif

/* ============ 状态（21 个） ============ */
typedef enum {
    TASK_STATE_INIT = 0,
    TASK_STATE_IDLE,
    TASK_STATE_MOVE_TO_QR,
    TASK_STATE_READ_QR,
    TASK_STATE_MOVE_TO_RAW1,
    TASK_STATE_PICK1,
    TASK_STATE_MOVE_TO_COARSE1,
    TASK_STATE_COARSE_PLACE1,
    TASK_STATE_RETRIEVE1,
    TASK_STATE_MOVE_TO_STAGING1,
    TASK_STATE_STAGING_PLACE1,
    TASK_STATE_MOVE_TO_RAW2,
    TASK_STATE_PICK2,
    TASK_STATE_MOVE_TO_COARSE2,
    TASK_STATE_COARSE_PLACE2,
    TASK_STATE_RETRIEVE2,
    TASK_STATE_MOVE_TO_STAGING2,
    TASK_STATE_STACK2,
    TASK_STATE_RETURN,
    TASK_STATE_DONE,
    TASK_STATE_FAULT,
    TASK_STATE_COUNT
} TaskStateId;

/* ============ 事件 ============ */
typedef enum {
    TASK_EVENT_NONE = 0,
    /* 系统/自发事件（request_id=0） */
    TASK_EVENT_SELF_TEST_DONE,
    TASK_EVENT_SELF_TEST_FAIL,
    TASK_EVENT_START,
    /* 异步动作回执（request_id>0） */
    TASK_EVENT_MOVE_DONE,
    TASK_EVENT_QR_READ_OK,
    TASK_EVENT_QR_READ_FAIL,
    TASK_EVENT_QR_REJECTED,   /* 已识别但执行未许可（pending 规则未确认） */
    TASK_EVENT_PICK_DONE,
    TASK_EVENT_BODY_LOADED,
    TASK_EVENT_PLACE_DONE,
    TASK_EVENT_RETRIEVE_DONE,
    TASK_EVENT_STACK_DONE,
    TASK_EVENT_ACTION_FAILED,   /* 致命失败，带 reason */
    /* 自发事件（request_id=0） */
    TASK_EVENT_ITEM_DROPPED,
    TASK_EVENT_ABORT,
    TASK_EVENT_EXECUTOR_ERROR   /* 执行器不可恢复错误（由 Application 注入） */
} TaskEventId;

/* ============ 动作 ============ */
typedef enum {
    TASK_ACTION_NONE = 0,
    TASK_ACTION_MOVE,
    TASK_ACTION_READ_QR,
    TASK_ACTION_PICK,
    TASK_ACTION_PLACE_ON_BODY,
    TASK_ACTION_PLACE,
    TASK_ACTION_RETRIEVE,
    TASK_ACTION_STACK,
    TASK_ACTION_STOP,
    TASK_ACTION_DISPLAY
} TaskActionId;

/* ============ 物料阶段 ============ */
typedef enum {
    TASK_ITEM_PENDING = 0,
    TASK_ITEM_GRIPPED,
    TASK_ITEM_ON_BODY,
    TASK_ITEM_COARSE_PLACED,
    TASK_ITEM_RETRIEVED,
    TASK_ITEM_FINAL_PLACED
} TaskItemStage;

/* ============ 区域 ============ */
typedef enum {
    TASK_ZONE_NONE = 0,
    TASK_ZONE_QR,
    TASK_ZONE_RAW,
    TASK_ZONE_COARSE,
    TASK_ZONE_STAGING,
    TASK_ZONE_START
} TaskZone;

/* ============ 显示类型 ============ */
typedef enum {
    TASK_DISPLAY_NONE = 0,
    TASK_DISPLAY_TASK_CODE,
    TASK_DISPLAY_STATS,
    TASK_DISPLAY_FAULT
} TaskDisplayKind;

/* ============ ACTION_FAILED 原因码 ============ */
typedef enum {
    TASK_FAIL_NONE = 0,
    TASK_FAIL_EXECUTOR,
    TASK_FAIL_MECHANISM,
    TASK_FAIL_SENSOR,
    TASK_FAIL_OBSTACLE,
    TASK_FAIL_LOST_TARGET
} TaskFailReason;

/* ============ 故障来源 ============ */
typedef enum {
    TASK_FAULT_NONE = 0,
    TASK_FAULT_SELF_TEST,
    TASK_FAULT_GLOBAL_TIMEOUT,
    TASK_FAULT_STATE_TIMEOUT,
    TASK_FAULT_ACTION_FAILED,
    TASK_FAULT_ITEM_DROPPED,
    TASK_FAULT_ABORT,
    TASK_FAULT_STACK_NO_COLOR_MATCH,
    TASK_FAULT_REQUEST_ID_EXHAUSTED,
    TASK_FAULT_QR_RETRY_EXHAUSTED,
    TASK_FAULT_RULE_NOT_CONFIRMED,     /* 规则未确认，执行未许可 */
    TASK_FAULT_INTERNAL,               /* 内部不变量违反（防御） */
    TASK_FAULT_EXECUTOR_ERROR          /* 执行器不可恢复错误（poll 契约违反/内部错误） */
} TaskFault;

/* ============ 状态码 ============ */
typedef enum {
    TASK_STATUS_OK = 0,
    TASK_STATUS_ERR_NULL_CTX,
    TASK_STATUS_ERR_NULL_CFG,
    TASK_STATUS_ERR_NULL_EV,
    TASK_STATUS_ERR_NULL_OUT,
    TASK_STATUS_ERR_NULL_TASK,      /* QR_READ_OK 的 task 指针为空 */
    TASK_STATUS_ERR_SESSION_ZERO,   /* Init 的 session_id == 0 */
    TASK_STATUS_ERR_OVERLAP,        /* 入参缓冲区重叠 */
    TASK_STATUS_ERR_CFG_INVALID,    /* 预留：配置非法（当前无非法配置项） */
    TASK_STATUS_ERR_WRONG_STATE,    /* 事件与当前状态不匹配 */
    TASK_STATUS_ERR_STALE_EVENT,    /* session_id / request_id 不匹配 */
    TASK_STATUS_ERR_ACTION_MISMATCH /* 回执对应动作与在途动作不符 */
} TaskState_Status;

/* ============ 动作 ============ */
typedef struct {
    TaskActionId id;
    uint32_t     session_id;
    uint32_t     request_id;      /* 0=非阻塞(STOP/DISPLAY)；>0=异步需回执 */
    uint8_t      batch;           /* 源批次 0/1 */
    uint8_t      item;            /* 源物料下标 0..2 */
    uint8_t      target_item;     /* STACK：目标第一批下标（target_batch 恒 0） */
    uint8_t      position_code;   /* PLACE/RETRIEVE/STACK 原始位置编码（未解释） */
    uint8_t      color;           /* PICK 目标颜色 1..6 */
    uint8_t      zone;            /* MOVE 目的 / PLACE、RETRIEVE、STACK 的区域 */
    uint8_t      display_kind;    /* DISPLAY 类型 */
    uint32_t     display_ms;      /* DISPLAY：0=持久 */
} TaskAction;

/* ============ 动作批次 ============ */
#define TASK_ACTION_BATCH_MAX 2u
typedef struct {
    uint8_t    count;             /* 0..2 */
    TaskAction actions[TASK_ACTION_BATCH_MAX];
} TaskActionBatch;

/* ============ 事件 ============ */
typedef struct {
    TaskEventId id;
    uint32_t    session_id;
    uint32_t    request_id;       /* 0=系统/自发；>0=回执 */
    uint8_t     reason;           /* ACTION_FAILED 原因码 */
    const TaskData *task;         /* 仅 QR_READ_OK 有效 */
} TaskEvent;

/* ============ 统计（动作级事实，不冒充“正确”） ============ */
typedef struct {
    uint16_t grabs_completed;             /* PICK_DONE 次数 */
    uint16_t on_body_count;               /* BODY_LOADED 次数 */
    uint16_t coarse_places_completed;     /* 粗加工 PLACE_DONE 次数 */
    uint16_t staging_places_completed;    /* 暂存 PLACE_DONE 次数 */
    uint16_t stack_completes;             /* STACK_DONE 次数 */
} TaskStats;

/* ============ 配置 ============ */
typedef struct {
    uint8_t  qr_retry_max;               /* 额外重试次数；0=单次尝试 */
    uint32_t global_timeout_ms;          /* 0=禁用 */
    uint32_t timeout_ms[TASK_STATE_COUNT];/* 逐状态（阶段级）超时；0=禁用 */
} TaskStateCfg;

/* ============ 上下文 ============ */
typedef struct {
    TaskStateId   state;
    uint32_t      session_id;
    uint32_t      request_seq;             /* 下一 request_id（1 起） */
    uint32_t      outstanding_request_id;  /* 0=无在途 */
    TaskActionId  outstanding_action;      /* NONE=无在途 */
    TaskData      task;                    /* TaskData 内部副本 */
    uint8_t       task_loaded;             /* 二维码任务是否已加载 */
    uint8_t       qr_attempts;             /* 本次 READ_QR 已重试次数（0..qr_retry_max） */
    uint8_t       batch;                   /* 0/1 */
    uint8_t       item;                    /* 0..2；==3 仅瞬态，不落盘 */
    TaskItemStage stage[2][3];
    uint8_t       run_started;             /* 0/1 */
    uint32_t      run_start_ms;
    uint32_t      state_enter_ms;
    TaskStateCfg  cfg;                     /* cfg 内部副本 */
    TaskStats     stats;
    TaskFault     fault;                   /* 进入 FAULT 时置位 */
    TaskActionId  fault_action;            /* 仅 ACTION_FAILED 有效 */
    TaskFailReason fail_reason;            /* 仅 ACTION_FAILED 有效 */
} TaskStateCtx;

/* ============ 故障信息 ============ */
typedef struct {
    TaskFault     fault;
    TaskActionId  fault_action;
    TaskFailReason fail_reason;
} TaskFaultInfo;

/* ============ 生命周期 API ============ */

/*
 * TaskState_Init 契约：
 *   - 输入：ctx（写）、cfg（读）、session_id（非 0）、now_ms（单调毫秒）。
 *   - 检查顺序：ctx 空 → cfg 空 → session_id==0 → cfg/ctx 重叠。
 *   - 成功：清零 ctx 后写入初始值（state=INIT、session_id、cfg 副本、
 *     state_enter_ms=now_ms）；其余字段保持全零（PENDING/无在途/统计清零）。
 *   - 非法参数失败时 ctx 保持原状。
 *   - 本函数不做物理安全判断；启动许可由 Application 协调。
 */
TaskState_Status TaskState_Init(TaskStateCtx *ctx, const TaskStateCfg *cfg,
                                uint32_t session_id, uint32_t now_ms);

/*
 * TaskState_Event 契约：
 *   - 输入：ctx、ev、now_ms、out（写）。
 *   - 输出：动作批次（out 入口清零；错误返回时 count=0）。
 *   - 终态（DONE/FAULT）对任何事件 no-op 返回 OK。
 *   - 先校验 session_id，再按事件分派；回执必须匹配 request_id 与
 *     outstanding_action。
 *   - 重叠检测在写入 out 之前完成；重叠为调用方前置错误（此时 out 不被写）。
 */
TaskState_Status TaskState_Event(TaskStateCtx *ctx, const TaskEvent *ev,
                                 uint32_t now_ms, TaskActionBatch *out);

/*
 * TaskState_Tick 契约：
 *   - 输入：ctx、now_ms、out（写）。
 *   - 输出：无动作（count=0），或超时触发 FAULT 时输出 STOP+DISPLAY(FAULT)。
 *   - 超时判定：全局超时优先（run_started && now-run_start >= global_timeout），
 *     其次阶段超时（timeout_ms[state]!=0 && now-state_enter >= timeout）。
 *   - 时间差用无符号差计算（间隔 < 2^32 ms 时正确）。
 *   - 终态 no-op 返回 OK。
 */
TaskState_Status TaskState_Tick(TaskStateCtx *ctx, uint32_t now_ms,
                                TaskActionBatch *out);

/* ============ 查询 API ============ */
TaskStateId   TaskState_GetState(const TaskStateCtx *ctx);
uint8_t       TaskState_BodyCarry(const TaskStateCtx *ctx);
TaskStats     TaskState_GetStats(const TaskStateCtx *ctx);
TaskFaultInfo TaskState_GetFault(const TaskStateCtx *ctx);

#ifdef __cplusplus
}
#endif

#endif /* TASK_STATE_H */
