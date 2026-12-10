/*
 * task_state.c
 *
 * 任务状态机实现。详见 task_state.h 的接口契约。
 *
 * 实现要点：
 *   - 纯软件，无 HAL / 硬件依赖。
 *   - 动作只在「状态转移」或「逐件推进」时发出，且每批最多 1 个异步动作。
 *   - 回执匹配：session_id → request_id → outstanding_action → 状态白名单 →
 *     stage 前置，任一不满足即拒绝、不清理在途、不推动状态机。
 *   - FAULT 为粘滞终态：清在途、置 fault、输出一次 STOP+DISPLAY(FAULT)。
 */
#include "task_state.h"

#include <string.h>   /* memset, memcpy */

/* -------------------------------------------------------------------------
 * 重叠检测：判定区间 [a, a+alen) 与 [b, b+blen) 是否相交。
 * 与 task_code.c 的 ranges_overlap 同法（uintptr_t 整数比较，避免未定义行为）。
 */
static int ranges_overlap(const void *a, size_t alen,
                          const void *b, size_t blen)
{
    uintptr_t ua;
    uintptr_t ub;

    if (alen == 0u || blen == 0u) {
        return 0;
    }
    ua = (uintptr_t)a;
    ub = (uintptr_t)b;
    if (ua <= ub) {
        return (ub - ua) < alen;
    }
    return (ua - ub) < blen;
}

/* -------------------------------------------------------------------------
 * 内部辅助
 */
static TaskAction make_action(TaskActionId id)
{
    TaskAction a;
    memset(&a, 0, sizeof(a));
    a.id = id;
    a.request_id = 0u;   /* 默认非阻塞；异步由 emit_async 覆盖 */
    return a;
}

static void clear_outstanding(TaskStateCtx *ctx)
{
    ctx->outstanding_request_id = 0u;
    ctx->outstanding_action = TASK_ACTION_NONE;
}

/* 追加非阻塞动作（DISPLAY/STOP），request_id=0 */
static void append_nonblock(TaskStateCtx *ctx, TaskAction a, TaskActionBatch *out)
{
    if (out->count >= TASK_ACTION_BATCH_MAX) {
        return;
    }
    a.session_id = ctx->session_id;
    a.request_id = 0u;
    out->actions[out->count++] = a;
}

/* 进入 FAULT：清在途、置 fault、输出 STOP + DISPLAY(FAULT)（丢弃半成品） */
static void enter_fault(TaskStateCtx *ctx, TaskFault f, uint32_t now_ms,
                        TaskActionBatch *out)
{
    TaskAction disp;

    clear_outstanding(ctx);
    ctx->state = TASK_STATE_FAULT;
    ctx->state_enter_ms = now_ms;
    ctx->fault = f;

    out->count = 0u;   /* 丢弃任何半成品批次 */
    append_nonblock(ctx, make_action(TASK_ACTION_STOP), out);
    disp = make_action(TASK_ACTION_DISPLAY);
    disp.display_kind = TASK_DISPLAY_FAULT;
    append_nonblock(ctx, disp, out);
}

/*
 * 发出一个异步动作：
 *   - request_seq == UINT32_MAX 时视为编号耗尽 → 进入 FAULT(REQUEST_ID_EXHAUSTED)
 *     并返回 0（不输出半成品）。
 *   - 否则 request_seq+1 作为 request_id，并设置在途请求，返回 1。
 */
static int emit_async(TaskStateCtx *ctx, TaskAction a, uint32_t now_ms,
                      TaskActionBatch *out)
{
    if (ctx->request_seq == UINT32_MAX) {
        enter_fault(ctx, TASK_FAULT_REQUEST_ID_EXHAUSTED, now_ms, out);
        return 0;
    }
    if (out->count >= TASK_ACTION_BATCH_MAX) {
        /* 内部不变量违反：批次已满却要发异步动作。防御进 FAULT，绝不静默丢弃。 */
        enter_fault(ctx, TASK_FAULT_INTERNAL, now_ms, out);
        return 0;
    }
    ctx->request_seq += 1u;
    a.session_id = ctx->session_id;
    a.request_id = ctx->request_seq;
    ctx->outstanding_request_id = ctx->request_seq;
    ctx->outstanding_action = a.id;
    out->actions[out->count++] = a;
    return 1;
}

/*
 * 回执校验（不清理在途）：
 *   - request_id 非 0 且等于在途 request_id；
 *   - 在途动作必须等于 expected。
 * 任一不满足返回错误，不修改任何状态。
 */
static TaskState_Status check_ack(const TaskStateCtx *ctx, const TaskEvent *ev,
                                  TaskActionId expected)
{
    if (ev->request_id == 0u) {
        return TASK_STATUS_ERR_STALE_EVENT;
    }
    if (ev->request_id != ctx->outstanding_request_id) {
        return TASK_STATUS_ERR_STALE_EVENT;
    }
    if (ctx->outstanding_action != expected) {
        return TASK_STATUS_ERR_ACTION_MISMATCH;
    }
    return TASK_STATUS_OK;
}

/* 颜色匹配：返回第二批第 item 件对应的第一批下标 j；无匹配返回 -1 */
static int color_match(const TaskData *task, uint8_t item)
{
    uint8_t j;
    TaskColor c = task->second.colors[item];
    for (j = 0u; j < 3u; ++j) {
        if (task->first.colors[j] == c) {
            return (int)j;
        }
    }
    return -1;
}

/* 取当前 batch 对应某 item 的颜色（PICK 用） */
static uint8_t pick_color(const TaskStateCtx *ctx, uint8_t item)
{
    if (ctx->batch == 0u) {
        return (uint8_t)ctx->task.first.colors[item];
    }
    return (uint8_t)ctx->task.second.colors[item];
}

/* 取当前 batch 对应某 item 的粗加工位置编码（PLACE/RETRIEVE 用） */
static uint8_t coarse_pos_code(const TaskStateCtx *ctx, uint8_t item)
{
    if (ctx->batch == 0u) {
        return ctx->task.first.coarse_staging_pos[item];
    }
    return ctx->task.second.coarse_pos[item];
}

/* =========================================================================
 * 生命周期 API
 */
TaskState_Status TaskState_Init(TaskStateCtx *ctx, const TaskStateCfg *cfg,
                                uint32_t session_id, uint32_t now_ms)
{
    if (ctx == NULL) {
        return TASK_STATUS_ERR_NULL_CTX;
    }
    if (cfg == NULL) {
        return TASK_STATUS_ERR_NULL_CFG;
    }
    if (session_id == 0u) {
        return TASK_STATUS_ERR_SESSION_ZERO;
    }
    if (ranges_overlap(ctx, sizeof(*ctx), cfg, sizeof(*cfg))) {
        return TASK_STATUS_ERR_OVERLAP;
    }

    memset(ctx, 0, sizeof(*ctx));
    ctx->state = TASK_STATE_INIT;
    ctx->session_id = session_id;
    ctx->state_enter_ms = now_ms;
    ctx->cfg = *cfg;
    return TASK_STATUS_OK;
}

TaskState_Status TaskState_Event(TaskStateCtx *ctx, const TaskEvent *ev,
                                 uint32_t now_ms, TaskActionBatch *out)
{
    TaskState_Status s;

    if (ctx == NULL) {
        return TASK_STATUS_ERR_NULL_CTX;
    }
    if (ev == NULL) {
        return TASK_STATUS_ERR_NULL_EV;
    }
    if (out == NULL) {
        return TASK_STATUS_ERR_NULL_OUT;
    }
    /* 重叠检测在写入 out 之前；重叠为调用方前置错误 */
    if (ranges_overlap(ctx, sizeof(*ctx), ev, sizeof(*ev))) {
        return TASK_STATUS_ERR_OVERLAP;
    }
    if (ranges_overlap(ctx, sizeof(*ctx), out, sizeof(*out))) {
        return TASK_STATUS_ERR_OVERLAP;
    }
    if (ranges_overlap(ev, sizeof(*ev), out, sizeof(*out))) {
        return TASK_STATUS_ERR_OVERLAP;
    }

    *out = (TaskActionBatch){0};

    /* 终态 no-op */
    if (ctx->state == TASK_STATE_DONE || ctx->state == TASK_STATE_FAULT) {
        return TASK_STATUS_OK;
    }
    /* 会话校验：先于一切分派 */
    if (ev->session_id != ctx->session_id) {
        return TASK_STATUS_ERR_STALE_EVENT;
    }

    switch (ev->id) {
    /* ============ 系统/自发事件 ============ */
    case TASK_EVENT_SELF_TEST_DONE:
        if (ctx->state != TASK_STATE_INIT) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        ctx->state = TASK_STATE_IDLE;
        ctx->state_enter_ms = now_ms;
        return TASK_STATUS_OK;

    case TASK_EVENT_SELF_TEST_FAIL:
        if (ctx->state != TASK_STATE_INIT) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        enter_fault(ctx, TASK_FAULT_SELF_TEST, now_ms, out);
        return TASK_STATUS_OK;

    case TASK_EVENT_START:
        if (ctx->state != TASK_STATE_IDLE) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        {
            TaskAction a = make_action(TASK_ACTION_MOVE);
            a.zone = TASK_ZONE_QR;
            ctx->run_started = 1u;
            ctx->run_start_ms = now_ms;
            ctx->state = TASK_STATE_MOVE_TO_QR;
            ctx->state_enter_ms = now_ms;
            emit_async(ctx, a, now_ms, out);
        }
        return TASK_STATUS_OK;

    case TASK_EVENT_ITEM_DROPPED:
        enter_fault(ctx, TASK_FAULT_ITEM_DROPPED, now_ms, out);
        return TASK_STATUS_OK;

    case TASK_EVENT_ABORT:
        enter_fault(ctx, TASK_FAULT_ABORT, now_ms, out);
        return TASK_STATUS_OK;

    case TASK_EVENT_EXECUTOR_ERROR:
        enter_fault(ctx, TASK_FAULT_EXECUTOR_ERROR, now_ms, out);
        return TASK_STATUS_OK;

    /* ============ MOVE_DONE ============ */
    case TASK_EVENT_MOVE_DONE:
        s = check_ack(ctx, ev, TASK_ACTION_MOVE);
        if (s != TASK_STATUS_OK) {
            return s;
        }
        switch (ctx->state) {
        case TASK_STATE_MOVE_TO_QR:
        case TASK_STATE_MOVE_TO_RAW1:
        case TASK_STATE_MOVE_TO_COARSE1:
        case TASK_STATE_MOVE_TO_STAGING1:
        case TASK_STATE_MOVE_TO_RAW2:
        case TASK_STATE_MOVE_TO_COARSE2:
        case TASK_STATE_MOVE_TO_STAGING2:
        case TASK_STATE_RETURN:
            break;
        default:
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        clear_outstanding(ctx);
        switch (ctx->state) {
        case TASK_STATE_MOVE_TO_QR: {
            TaskAction a = make_action(TASK_ACTION_READ_QR);
            ctx->qr_attempts = 0u;
            ctx->state = TASK_STATE_READ_QR;
            ctx->state_enter_ms = now_ms;
            emit_async(ctx, a, now_ms, out);
            return TASK_STATUS_OK;
        }
        case TASK_STATE_MOVE_TO_RAW1: {
            TaskAction a = make_action(TASK_ACTION_PICK);
            ctx->batch = 0u;
            ctx->item = 0u;
            a.batch = 0u;
            a.item = 0u;
            a.color = pick_color(ctx, 0u);
            ctx->state = TASK_STATE_PICK1;
            ctx->state_enter_ms = now_ms;
            emit_async(ctx, a, now_ms, out);
            return TASK_STATUS_OK;
        }
        case TASK_STATE_MOVE_TO_COARSE1: {
            TaskAction a = make_action(TASK_ACTION_PLACE);
            ctx->item = 0u;
            a.zone = TASK_ZONE_COARSE;
            a.batch = 0u;
            a.item = 0u;
            a.position_code = coarse_pos_code(ctx, 0u);
            ctx->state = TASK_STATE_COARSE_PLACE1;
            ctx->state_enter_ms = now_ms;
            emit_async(ctx, a, now_ms, out);
            return TASK_STATUS_OK;
        }
        case TASK_STATE_MOVE_TO_STAGING1: {
            TaskAction a = make_action(TASK_ACTION_PLACE);
            ctx->item = 0u;
            a.zone = TASK_ZONE_STAGING;
            a.batch = 0u;
            a.item = 0u;
            a.position_code = ctx->task.first.coarse_staging_pos[0];
            ctx->state = TASK_STATE_STAGING_PLACE1;
            ctx->state_enter_ms = now_ms;
            emit_async(ctx, a, now_ms, out);
            return TASK_STATUS_OK;
        }
        case TASK_STATE_MOVE_TO_RAW2: {
            TaskAction a = make_action(TASK_ACTION_PICK);
            ctx->batch = 1u;
            ctx->item = 0u;
            a.batch = 1u;
            a.item = 0u;
            a.color = pick_color(ctx, 0u);
            ctx->state = TASK_STATE_PICK2;
            ctx->state_enter_ms = now_ms;
            emit_async(ctx, a, now_ms, out);
            return TASK_STATUS_OK;
        }
        case TASK_STATE_MOVE_TO_COARSE2: {
            TaskAction a = make_action(TASK_ACTION_PLACE);
            ctx->item = 0u;
            a.zone = TASK_ZONE_COARSE;
            a.batch = 1u;
            a.item = 0u;
            a.position_code = coarse_pos_code(ctx, 0u);
            ctx->state = TASK_STATE_COARSE_PLACE2;
            ctx->state_enter_ms = now_ms;
            emit_async(ctx, a, now_ms, out);
            return TASK_STATUS_OK;
        }
        case TASK_STATE_MOVE_TO_STAGING2: {
            int j = color_match(&ctx->task, 0u);
            ctx->batch = 1u;
            ctx->item = 0u;
            if (j < 0 || ctx->stage[0][j] != TASK_ITEM_FINAL_PLACED) {
                enter_fault(ctx, TASK_FAULT_STACK_NO_COLOR_MATCH, now_ms, out);
                return TASK_STATUS_OK;
            }
            {
                TaskAction a = make_action(TASK_ACTION_STACK);
                a.zone = TASK_ZONE_STAGING;
                a.batch = 1u;
                a.item = 0u;
                a.target_item = (uint8_t)j;
                a.position_code = ctx->task.first.coarse_staging_pos[j];
                ctx->state = TASK_STATE_STACK2;
                ctx->state_enter_ms = now_ms;
                emit_async(ctx, a, now_ms, out);
            }
            return TASK_STATUS_OK;
        }
        case TASK_STATE_RETURN: {
            TaskAction disp = make_action(TASK_ACTION_DISPLAY);
            disp.display_kind = TASK_DISPLAY_STATS;
            ctx->state = TASK_STATE_DONE;
            ctx->state_enter_ms = now_ms;
            append_nonblock(ctx, make_action(TASK_ACTION_STOP), out);
            append_nonblock(ctx, disp, out);
            return TASK_STATUS_OK;
        }
        default:
            return TASK_STATUS_ERR_WRONG_STATE;
        }

    /* ============ QR_READ_OK（先校验，后原子加载任务） ============ */
    case TASK_EVENT_QR_READ_OK:
        s = check_ack(ctx, ev, TASK_ACTION_READ_QR);
        if (s != TASK_STATUS_OK) {
            return s;
        }
        if (ctx->state != TASK_STATE_READ_QR) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        if (ev->task == NULL) {
            return TASK_STATUS_ERR_NULL_TASK;
        }
        if (ranges_overlap(ev->task, sizeof(*ev->task),
                           &ctx->task, sizeof(ctx->task))) {
            return TASK_STATUS_ERR_OVERLAP;
        }
        /* 全部通过：清在途 + 复制任务 + 置 task_loaded + 转移（原子） */
        clear_outstanding(ctx);
        memcpy(&ctx->task, ev->task, sizeof(ctx->task));
        ctx->task_loaded = 1u;
        ctx->state = TASK_STATE_MOVE_TO_RAW1;
        ctx->state_enter_ms = now_ms;
        {
            TaskAction d = make_action(TASK_ACTION_DISPLAY);
            TaskAction m = make_action(TASK_ACTION_MOVE);
            d.display_kind = TASK_DISPLAY_TASK_CODE;
            m.zone = TASK_ZONE_RAW;
            append_nonblock(ctx, d, out);
            emit_async(ctx, m, now_ms, out);
        }
        return TASK_STATUS_OK;

    /* ============ QR_READ_FAIL（可重试） ============ */
    case TASK_EVENT_QR_READ_FAIL:
        s = check_ack(ctx, ev, TASK_ACTION_READ_QR);
        if (s != TASK_STATUS_OK) {
            return s;
        }
        if (ctx->state != TASK_STATE_READ_QR) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        clear_outstanding(ctx);
        /* 先比较、后自增：避免 qr_attempts(uint8_t) 在 qr_retry_max=255 时回绕 */
        if (ctx->qr_attempts >= ctx->cfg.qr_retry_max) {
            enter_fault(ctx, TASK_FAULT_QR_RETRY_EXHAUSTED, now_ms, out);
        } else {
            ctx->qr_attempts++;
            emit_async(ctx, make_action(TASK_ACTION_READ_QR), now_ms, out);
        }
        return TASK_STATUS_OK;

    /* ============ QR_REJECTED（已识别但执行未许可） ============ */
    case TASK_EVENT_QR_REJECTED:
        s = check_ack(ctx, ev, TASK_ACTION_READ_QR);
        if (s != TASK_STATUS_OK) {
            return s;
        }
        if (ctx->state != TASK_STATE_READ_QR) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        clear_outstanding(ctx);
        enter_fault(ctx, TASK_FAULT_RULE_NOT_CONFIRMED, now_ms, out);
        return TASK_STATUS_OK;

    /* ============ PICK_DONE ============ */
    case TASK_EVENT_PICK_DONE:
        s = check_ack(ctx, ev, TASK_ACTION_PICK);
        if (s != TASK_STATUS_OK) {
            return s;
        }
        if (ctx->state != TASK_STATE_PICK1 && ctx->state != TASK_STATE_PICK2) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        if (ctx->item >= 3u) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        if (ctx->stage[ctx->batch][ctx->item] != TASK_ITEM_PENDING) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        clear_outstanding(ctx);
        ctx->stage[ctx->batch][ctx->item] = TASK_ITEM_GRIPPED;
        ctx->stats.grabs_completed++;
        {
            TaskAction a = make_action(TASK_ACTION_PLACE_ON_BODY);
            a.batch = ctx->batch;
            a.item = ctx->item;
            emit_async(ctx, a, now_ms, out);
        }
        return TASK_STATUS_OK;

    /* ============ BODY_LOADED ============ */
    case TASK_EVENT_BODY_LOADED:
        s = check_ack(ctx, ev, TASK_ACTION_PLACE_ON_BODY);
        if (s != TASK_STATUS_OK) {
            return s;
        }
        if (ctx->state != TASK_STATE_PICK1 && ctx->state != TASK_STATE_PICK2) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        if (ctx->item >= 3u) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        if (ctx->stage[ctx->batch][ctx->item] != TASK_ITEM_GRIPPED) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        clear_outstanding(ctx);
        ctx->stage[ctx->batch][ctx->item] = TASK_ITEM_ON_BODY;
        ctx->stats.on_body_count++;
        ctx->item++;
        if (ctx->item < 3u) {
            TaskAction a = make_action(TASK_ACTION_PICK);
            a.batch = ctx->batch;
            a.item = ctx->item;
            a.color = pick_color(ctx, ctx->item);
            emit_async(ctx, a, now_ms, out);
        } else {
            ctx->item = 0u;
            ctx->state = (ctx->batch == 0u)
                ? TASK_STATE_MOVE_TO_COARSE1 : TASK_STATE_MOVE_TO_COARSE2;
            ctx->state_enter_ms = now_ms;
            {
                TaskAction a = make_action(TASK_ACTION_MOVE);
                a.zone = TASK_ZONE_COARSE;
                emit_async(ctx, a, now_ms, out);
            }
        }
        return TASK_STATUS_OK;

    /* ============ PLACE_DONE（粗加工/暂存共用） ============ */
    case TASK_EVENT_PLACE_DONE:
        s = check_ack(ctx, ev, TASK_ACTION_PLACE);
        if (s != TASK_STATUS_OK) {
            return s;
        }
        if (ctx->state == TASK_STATE_COARSE_PLACE1 || ctx->state == TASK_STATE_COARSE_PLACE2) {
            if (ctx->item >= 3u) {
                return TASK_STATUS_ERR_WRONG_STATE;
            }
            if (ctx->stage[ctx->batch][ctx->item] != TASK_ITEM_ON_BODY) {
                return TASK_STATUS_ERR_WRONG_STATE;
            }
            clear_outstanding(ctx);
            ctx->stage[ctx->batch][ctx->item] = TASK_ITEM_COARSE_PLACED;
            ctx->stats.coarse_places_completed++;
            ctx->item++;
            if (ctx->item < 3u) {
                TaskAction a = make_action(TASK_ACTION_PLACE);
                a.zone = TASK_ZONE_COARSE;
                a.batch = ctx->batch;
                a.item = ctx->item;
                a.position_code = coarse_pos_code(ctx, ctx->item);
                emit_async(ctx, a, now_ms, out);
            } else {
                ctx->item = 0u;
                ctx->state = (ctx->batch == 0u)
                    ? TASK_STATE_RETRIEVE1 : TASK_STATE_RETRIEVE2;
                ctx->state_enter_ms = now_ms;
                {
                    TaskAction a = make_action(TASK_ACTION_RETRIEVE);
                    a.zone = TASK_ZONE_COARSE;
                    a.batch = ctx->batch;
                    a.item = 0u;
                    a.position_code = coarse_pos_code(ctx, 0u);
                    emit_async(ctx, a, now_ms, out);
                }
            }
            return TASK_STATUS_OK;
        }
        if (ctx->state == TASK_STATE_STAGING_PLACE1) {
            if (ctx->item >= 3u) {
                return TASK_STATUS_ERR_WRONG_STATE;
            }
            if (ctx->stage[0][ctx->item] != TASK_ITEM_RETRIEVED) {
                return TASK_STATUS_ERR_WRONG_STATE;
            }
            clear_outstanding(ctx);
            ctx->stage[0][ctx->item] = TASK_ITEM_FINAL_PLACED;
            ctx->stats.staging_places_completed++;
            ctx->item++;
            if (ctx->item < 3u) {
                TaskAction a = make_action(TASK_ACTION_PLACE);
                a.zone = TASK_ZONE_STAGING;
                a.batch = 0u;
                a.item = ctx->item;
                a.position_code = ctx->task.first.coarse_staging_pos[ctx->item];
                emit_async(ctx, a, now_ms, out);
            } else {
                ctx->item = 0u;
                ctx->batch = 1u;
                ctx->state = TASK_STATE_MOVE_TO_RAW2;
                ctx->state_enter_ms = now_ms;
                {
                    TaskAction a = make_action(TASK_ACTION_MOVE);
                    a.zone = TASK_ZONE_RAW;
                    emit_async(ctx, a, now_ms, out);
                }
            }
            return TASK_STATUS_OK;
        }
        return TASK_STATUS_ERR_WRONG_STATE;

    /* ============ RETRIEVE_DONE ============ */
    case TASK_EVENT_RETRIEVE_DONE:
        s = check_ack(ctx, ev, TASK_ACTION_RETRIEVE);
        if (s != TASK_STATUS_OK) {
            return s;
        }
        if (ctx->state != TASK_STATE_RETRIEVE1 && ctx->state != TASK_STATE_RETRIEVE2) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        if (ctx->item >= 3u) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        if (ctx->stage[ctx->batch][ctx->item] != TASK_ITEM_COARSE_PLACED) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        clear_outstanding(ctx);
        ctx->stage[ctx->batch][ctx->item] = TASK_ITEM_RETRIEVED;
        ctx->item++;
        if (ctx->item < 3u) {
            TaskAction a = make_action(TASK_ACTION_RETRIEVE);
            a.zone = TASK_ZONE_COARSE;
            a.batch = ctx->batch;
            a.item = ctx->item;
            a.position_code = coarse_pos_code(ctx, ctx->item);
            emit_async(ctx, a, now_ms, out);
        } else {
            ctx->item = 0u;
            ctx->state = (ctx->batch == 0u)
                ? TASK_STATE_MOVE_TO_STAGING1 : TASK_STATE_MOVE_TO_STAGING2;
            ctx->state_enter_ms = now_ms;
            {
                TaskAction a = make_action(TASK_ACTION_MOVE);
                a.zone = TASK_ZONE_STAGING;
                emit_async(ctx, a, now_ms, out);
            }
        }
        return TASK_STATUS_OK;

    /* ============ STACK_DONE ============ */
    case TASK_EVENT_STACK_DONE:
        s = check_ack(ctx, ev, TASK_ACTION_STACK);
        if (s != TASK_STATUS_OK) {
            return s;
        }
        if (ctx->state != TASK_STATE_STACK2) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        if (ctx->item >= 3u) {
            return TASK_STATUS_ERR_WRONG_STATE;
        }
        {
            int j = color_match(&ctx->task, ctx->item);
            if (j < 0) {
                return TASK_STATUS_ERR_WRONG_STATE;
            }
            if (ctx->stage[1][ctx->item] != TASK_ITEM_RETRIEVED) {
                return TASK_STATUS_ERR_WRONG_STATE;
            }
            if (ctx->stage[0][j] != TASK_ITEM_FINAL_PLACED) {
                return TASK_STATUS_ERR_WRONG_STATE;
            }
            clear_outstanding(ctx);
            ctx->stage[1][ctx->item] = TASK_ITEM_FINAL_PLACED;
            ctx->stats.stack_completes++;
            ctx->item++;
            if (ctx->item < 3u) {
                int j2 = color_match(&ctx->task, ctx->item);
                if (j2 < 0 || ctx->stage[0][j2] != TASK_ITEM_FINAL_PLACED) {
                    enter_fault(ctx, TASK_FAULT_STACK_NO_COLOR_MATCH, now_ms, out);
                    return TASK_STATUS_OK;
                }
                {
                    TaskAction a = make_action(TASK_ACTION_STACK);
                    a.zone = TASK_ZONE_STAGING;
                    a.batch = 1u;
                    a.item = ctx->item;
                    a.target_item = (uint8_t)j2;
                    a.position_code = ctx->task.first.coarse_staging_pos[j2];
                    emit_async(ctx, a, now_ms, out);
                }
            } else {
                ctx->item = 0u;
                ctx->state = TASK_STATE_RETURN;
                ctx->state_enter_ms = now_ms;
                {
                    TaskAction a = make_action(TASK_ACTION_MOVE);
                    a.zone = TASK_ZONE_START;
                    emit_async(ctx, a, now_ms, out);
                }
            }
        }
        return TASK_STATUS_OK;

    /* ============ ACTION_FAILED ============ */
    case TASK_EVENT_ACTION_FAILED:
        if (ev->request_id == 0u) {
            return TASK_STATUS_ERR_STALE_EVENT;
        }
        if (ev->request_id != ctx->outstanding_request_id) {
            return TASK_STATUS_ERR_STALE_EVENT;
        }
        if (ctx->outstanding_action == TASK_ACTION_NONE) {
            return TASK_STATUS_ERR_STALE_EVENT;
        }
        ctx->fault_action = ctx->outstanding_action;
        if (ev->reason < (uint8_t)TASK_FAIL_EXECUTOR ||
            ev->reason > (uint8_t)TASK_FAIL_LOST_TARGET) {
            /* TASK_FAIL_NONE（无失败原因）或越界原因码：回退到通用错误 */
            ctx->fail_reason = TASK_FAIL_EXECUTOR;
        } else {
            ctx->fail_reason = (TaskFailReason)ev->reason;
        }
        enter_fault(ctx, TASK_FAULT_ACTION_FAILED, now_ms, out);
        return TASK_STATUS_OK;

    default:
        return TASK_STATUS_ERR_WRONG_STATE;
    }
}

TaskState_Status TaskState_Tick(TaskStateCtx *ctx, uint32_t now_ms,
                                TaskActionBatch *out)
{
    if (ctx == NULL) {
        return TASK_STATUS_ERR_NULL_CTX;
    }
    if (out == NULL) {
        return TASK_STATUS_ERR_NULL_OUT;
    }
    if (ranges_overlap(ctx, sizeof(*ctx), out, sizeof(*out))) {
        return TASK_STATUS_ERR_OVERLAP;
    }

    *out = (TaskActionBatch){0};

    /* 防御：state 越界则拒绝（避免 timeout_ms[state] 越界读） */
    if ((uint32_t)ctx->state >= (uint32_t)TASK_STATE_COUNT) {
        return TASK_STATUS_ERR_WRONG_STATE;
    }

    if (ctx->state == TASK_STATE_DONE || ctx->state == TASK_STATE_FAULT) {
        return TASK_STATUS_OK;
    }

    /* 全局超时优先 */
    if (ctx->run_started && ctx->cfg.global_timeout_ms != 0u &&
        (uint32_t)(now_ms - ctx->run_start_ms) >= ctx->cfg.global_timeout_ms) {
        enter_fault(ctx, TASK_FAULT_GLOBAL_TIMEOUT, now_ms, out);
        return TASK_STATUS_OK;
    }

    /* 阶段超时 */
    if (ctx->cfg.timeout_ms[ctx->state] != 0u &&
        (uint32_t)(now_ms - ctx->state_enter_ms) >= ctx->cfg.timeout_ms[ctx->state]) {
        enter_fault(ctx, TASK_FAULT_STATE_TIMEOUT, now_ms, out);
        return TASK_STATUS_OK;
    }

    return TASK_STATUS_OK;
}

/* =========================================================================
 * 查询 API
 */
TaskStateId TaskState_GetState(const TaskStateCtx *ctx)
{
    if (ctx == NULL) {
        return TASK_STATE_INIT;
    }
    return ctx->state;
}

uint8_t TaskState_BodyCarry(const TaskStateCtx *ctx)
{
    uint8_t b;
    uint8_t i;
    uint8_t n = 0u;

    if (ctx == NULL) {
        return 0u;
    }
    for (b = 0u; b < 2u; ++b) {
        for (i = 0u; i < 3u; ++i) {
            if (ctx->stage[b][i] == TASK_ITEM_ON_BODY ||
                ctx->stage[b][i] == TASK_ITEM_RETRIEVED) {
                ++n;
            }
        }
    }
    return n;
}

TaskStats TaskState_GetStats(const TaskStateCtx *ctx)
{
    TaskStats z;
    memset(&z, 0, sizeof(z));
    if (ctx == NULL) {
        return z;
    }
    return ctx->stats;
}

TaskFaultInfo TaskState_GetFault(const TaskStateCtx *ctx)
{
    TaskFaultInfo fi;
    memset(&fi, 0, sizeof(fi));
    if (ctx == NULL) {
        return fi;
    }
    fi.fault = ctx->fault;
    fi.fault_action = ctx->fault_action;
    fi.fail_reason = ctx->fail_reason;
    return fi;
}
