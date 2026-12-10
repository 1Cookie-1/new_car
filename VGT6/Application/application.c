/*
 * application.c
 *
 * Application 层实现。详见 application.h 的接口契约。
 */
#include "application.h"

#include <string.h>   /* memset, memcpy */

/* 排空上限：单在途动作下事件吞吐极小；上限防病态死循环。 */
#define APPLICATION_DRAIN_LIMIT 32u
/* poll 上限：单在途 + 少量自发事件，4 已足够。 */
#define APPLICATION_POLL_LIMIT  4u
/* poll 单次最多取出的事件数（executor.h 契约：count ∈ [0, max]）。 */
#define APPLICATION_POLL_MAX    1u

/* -------------------------------------------------------------------------
 * 重叠检测：与 task_state.c 的 ranges_overlap 同法。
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
 * 必需回调完整性
 */
static int exec_complete(const ApplicationExecutor *e)
{
    return e != NULL &&
           e->init != NULL && e->deinit != NULL &&
           e->self_test != NULL && e->start_async != NULL &&
           e->stop != NULL && e->display != NULL &&
           e->poll != NULL && e->abort_all != NULL;
}

/* -------------------------------------------------------------------------
 * 事件队列（主循环单生产者/单消费者）
 */
static Application_Status enqueue_ev(ApplicationContext *app, TaskEventId id,
                                     uint32_t session_id, uint32_t request_id,
                                     uint8_t reason,
                                     const TaskData *task, const char *raw)
{
    ApplicationQueuedEvent *e;

    if (app->evq.count >= APPLICATION_EVENT_QUEUE_LEN) {
        app->err.queue_full_count++;
        return APPLICATION_ERR_QUEUE_FULL;
    }
    e = &app->evq.items[app->evq.tail];
    e->id = id;
    e->session_id = session_id;
    e->request_id = request_id;
    e->reason = reason;
    if (task != NULL) {
        e->task = *task;   /* 值拷贝 */
        e->has_task = 1u;
    } else {
        memset(&e->task, 0, sizeof(e->task));
        e->has_task = 0u;
    }
    if (raw != NULL) {
        memcpy(e->raw_task_code, raw, TASKCODE_TEXT_LEN);
        e->raw_task_code[TASKCODE_TEXT_LEN] = '\0';
    } else {
        memset(e->raw_task_code, 0, TASKCODE_TEXT_BUF_LEN);
    }
    app->evq.tail = (uint8_t)((app->evq.tail + 1u) % APPLICATION_EVENT_QUEUE_LEN);
    app->evq.count++;
    return APPLICATION_OK;
}

static ApplicationQueuedEvent *dequeue_ev(ApplicationContext *app)
{
    ApplicationQueuedEvent *e;

    if (app->evq.count == 0u) {
        return NULL;
    }
    e = &app->evq.items[app->evq.head];
    app->evq.head = (uint8_t)((app->evq.head + 1u) % APPLICATION_EVENT_QUEUE_LEN);
    app->evq.count--;
    return e;
}

/* -------------------------------------------------------------------------
 * TaskState 错误分类
 */
static void classify_state_status(ApplicationContext *app, TaskState_Status st)
{
    if (st == TASK_STATUS_OK) {
        return;
    }
    app->err.last_state_status = st;
    switch (st) {
    case TASK_STATUS_ERR_STALE_EVENT:
        app->err.stale_ack_count++;
        break;
    case TASK_STATUS_ERR_ACTION_MISMATCH:
        app->err.action_mismatch_count++;
        break;
    case TASK_STATUS_ERR_WRONG_STATE:
        app->err.wrong_state_count++;
        break;
    default:
        /* 契约违反：记录并安全停止（fail-closed） */
        app->err.contract_error_count++;
        if (app->exec->stop(app->exec_ctx) != 0) {
            app->err.stop_fail_count++;
        }
        break;
    }
}

/* -------------------------------------------------------------------------
 * 动作分发
 */
static void dispatch_actions(ApplicationContext *app, const TaskActionBatch *batch)
{
    uint8_t i;

    for (i = 0u; i < batch->count; ++i) {
        const TaskAction *a = &batch->actions[i];

        if (a->request_id == 0u) {
            /* 非阻塞动作（STOP / DISPLAY） */
            if (a->id == TASK_ACTION_STOP) {
                if (app->exec->stop(app->exec_ctx) != 0) {
                    app->err.stop_fail_count++;
                }
            } else if (a->id == TASK_ACTION_DISPLAY) {
                const char *text = NULL;
                if ((TaskDisplayKind)a->display_kind == TASK_DISPLAY_TASK_CODE) {
                    text = app->current_task_code;
                }
                if (app->exec->display(app->exec_ctx, (TaskDisplayKind)a->display_kind,
                                       a->display_ms, text) != 0) {
                    app->err.display_fail_count++;
                }
            }
            /* 其他非阻塞 id 不应出现；防御性忽略 */
        } else {
            /* 异步动作：启动失败 → 形成 ACTION_FAILED 闭环 */
            if (app->exec->start_async(app->exec_ctx, a) != 0) {
                app->err.dispatch_fail_count++;
                (void)enqueue_ev(app, TASK_EVENT_ACTION_FAILED, a->session_id,
                                 a->request_id, (uint8_t)TASK_FAIL_EXECUTOR,
                                 NULL, NULL);
            }
        }
    }
}

/* -------------------------------------------------------------------------
 * 执行器错误上报：把不可恢复的执行器异常统一交给 TaskState 进入正式
 * FAULT，并由 TaskState 输出 STOP/DISPLAY 故障动作（经 dispatch_actions 执行）。
 * Application 不维护第二套故障状态机。
 */
static void raise_executor_error(ApplicationContext *app, uint32_t now_ms)
{
    TaskEvent ev;
    TaskActionBatch batch;
    TaskState_Status st;

    memset(&ev, 0, sizeof(ev));
    ev.id = TASK_EVENT_EXECUTOR_ERROR;
    ev.session_id = app->session_id;
    ev.request_id = 0u;

    st = TaskState_Event(&app->state, &ev, now_ms, &batch);
    classify_state_status(app, st);
    if (batch.count > 0u) {
        dispatch_actions(app, &batch);
    }
}

/* -------------------------------------------------------------------------
 * 执行器完成动作 → 事件 id 映射
 */
static TaskEventId map_action_done_to_event(TaskActionId a)
{
    switch (a) {
    case TASK_ACTION_MOVE:          return TASK_EVENT_MOVE_DONE;
    case TASK_ACTION_PICK:          return TASK_EVENT_PICK_DONE;
    case TASK_ACTION_PLACE_ON_BODY: return TASK_EVENT_BODY_LOADED;
    case TASK_ACTION_PLACE:         return TASK_EVENT_PLACE_DONE;
    case TASK_ACTION_RETRIEVE:      return TASK_EVENT_RETRIEVE_DONE;
    case TASK_ACTION_STACK:         return TASK_EVENT_STACK_DONE;
    default:                        return TASK_EVENT_NONE;  /* READ_QR 走 QR 事件 */
    }
}

/* -------------------------------------------------------------------------
 * QR 解码 → 解析/校验/构建/许可 → 入队
 */
static void handle_qr_decoded(ApplicationContext *app, const ExecutorEvent *ee,
                              uint32_t sid, uint32_t rid)
{
    TaskCode_ParseResult pr;
    TaskCode_ValidateReport rep;
    TaskData td;

    if (TaskCode_Parse(ee->qr_code, TASKCODE_TEXT_BUF_LEN, &pr) != TASKCODE_PARSE_OK) {
        (void)enqueue_ev(app, TASK_EVENT_QR_READ_FAIL, sid, rid, 0u, NULL, NULL);
        return;
    }
    rep = TaskCode_Validate(&pr);
    app->pending = rep.pending;
    if (rep.status != TASKCODE_VALIDATE_OK) {
        (void)enqueue_ev(app, TASK_EVENT_QR_READ_FAIL, sid, rid, 0u, NULL, NULL);
        return;
    }
    if (TaskData_Build(&pr, &td) != TASK_DATA_OK) {
        (void)enqueue_ev(app, TASK_EVENT_QR_READ_FAIL, sid, rid, 0u, NULL, NULL);
        return;
    }
    /* pending 执行许可：BLOCK 且存在待确认规则 → QR_REJECTED（非读取失败） */
    if (app->pending_policy == APPLICATION_PENDING_POLICY_BLOCK &&
        app->pending != TASKCODE_PENDING_NONE) {
        (void)enqueue_ev(app, TASK_EVENT_QR_REJECTED, sid, rid, 0u, NULL, NULL);
        return;
    }
    (void)enqueue_ev(app, TASK_EVENT_QR_READ_OK, sid, rid, 0u, &td, pr.raw);
}

/* -------------------------------------------------------------------------
 * 执行器事件 → 队列（含 session/request/action 三重边界校验）
 */
static void enqueue_executor_event(ApplicationContext *app, const ExecutorEvent *ee)
{
    uint32_t sid = ee->session_id;
    uint32_t rid = ee->request_id;

    switch (ee->id) {
    case EXEC_EVT_ACTION_DONE:
        if (sid != app->state.session_id || rid != app->state.outstanding_request_id ||
            ee->action != app->state.outstanding_action) {
            if (sid != app->state.session_id || rid != app->state.outstanding_request_id) {
                app->err.stale_ack_count++;
            } else {
                app->err.action_mismatch_count++;
            }
            return;
        }
        {
            TaskEventId eid = map_action_done_to_event(ee->action);
            if (eid == TASK_EVENT_NONE) {
                app->err.action_mismatch_count++;
                return;
            }
            (void)enqueue_ev(app, eid, sid, rid, 0u, NULL, NULL);
        }
        break;

    case EXEC_EVT_QR_DECODED:
        if (sid != app->state.session_id || rid != app->state.outstanding_request_id ||
            app->state.outstanding_action != TASK_ACTION_READ_QR) {
            app->err.stale_ack_count++;
            return;
        }
        handle_qr_decoded(app, ee, sid, rid);
        break;

    case EXEC_EVT_QR_FAILED:
        if (sid != app->state.session_id || rid != app->state.outstanding_request_id ||
            app->state.outstanding_action != TASK_ACTION_READ_QR) {
            app->err.stale_ack_count++;
            return;
        }
        (void)enqueue_ev(app, TASK_EVENT_QR_READ_FAIL, sid, rid, 0u, NULL, NULL);
        break;

    case EXEC_EVT_ACTION_FAILED:
        if (sid != app->state.session_id || rid != app->state.outstanding_request_id ||
            ee->action != app->state.outstanding_action) {
            if (sid != app->state.session_id || rid != app->state.outstanding_request_id) {
                app->err.stale_ack_count++;
            } else {
                app->err.action_mismatch_count++;
            }
            return;
        }
        (void)enqueue_ev(app, TASK_EVENT_ACTION_FAILED, sid, rid, ee->reason, NULL, NULL);
        break;

    case EXEC_EVT_ITEM_DROPPED:
        (void)enqueue_ev(app, TASK_EVENT_ITEM_DROPPED, app->session_id, 0u, 0u, NULL, NULL);
        break;

    case EXEC_EVT_ABORT:
        (void)enqueue_ev(app, TASK_EVENT_ABORT, app->session_id, 0u, 0u, NULL, NULL);
        break;

    default:
        break;
    }
}

/* -------------------------------------------------------------------------
 * 排空队列
 */
static void drain_queue(ApplicationContext *app, uint32_t now_ms)
{
    uint32_t iter = 0u;

    while (app->evq.count > 0u && iter < APPLICATION_DRAIN_LIMIT) {
        ApplicationQueuedEvent *item = dequeue_ev(app);
        TaskEvent ev;
        TaskActionBatch batch;
        TaskState_Status st;

        if (item == NULL) {
            break;
        }
        ev.id = item->id;
        ev.session_id = item->session_id;
        ev.request_id = item->request_id;
        ev.reason = item->reason;
        ev.task = item->has_task ? &item->task : NULL;

        st = TaskState_Event(&app->state, &ev, now_ms, &batch);
        classify_state_status(app, st);

        /* 仅当 QR_READ_OK 被 TaskState 成功接受后，才更新当前任务码 */
        if (item->id == TASK_EVENT_QR_READ_OK && st == TASK_STATUS_OK) {
            memcpy(app->current_task_code, item->raw_task_code, TASKCODE_TEXT_BUF_LEN);
        }

        if (batch.count > 0u) {
            dispatch_actions(app, &batch);
        }
        iter++;
    }
}

/* -------------------------------------------------------------------------
 * 公开 API
 */
void Application_ContextInit(ApplicationContext *app)
{
    if (app != NULL) {
        memset(app, 0, sizeof(*app));
        app->magic = APPLICATION_MAGIC;
    }
}

Application_Status Application_Init(ApplicationContext *app,
                                    const ApplicationConfig *cfg,
                                    uint32_t session_id,
                                    uint32_t now_ms)
{
    ExecSelfTestResult r;

    if (app == NULL) {
        return APPLICATION_ERR_NULL_CTX;
    }
    if (cfg == NULL) {
        return APPLICATION_ERR_NULL_CFG;
    }
    /* 重叠检查须在解引用 cfg->exec / 执行器函数指针之前完成，
       避免 cfg 与 app 重叠时读到损坏的函数指针表而误调用/崩溃。 */
    if (ranges_overlap(app, sizeof(*app), cfg, sizeof(*cfg))) {
        return APPLICATION_ERR_CFG_INVALID;
    }
    if (cfg->exec == NULL) {
        return APPLICATION_ERR_NULL_EXEC;
    }
    if (session_id == 0u) {
        return APPLICATION_ERR_NOT_INIT;
    }
    if (!exec_complete(cfg->exec)) {
        return APPLICATION_ERR_EXEC_INCOMPLETE;
    }
    if (cfg->pending_policy != APPLICATION_PENDING_POLICY_ALLOW &&
        cfg->pending_policy != APPLICATION_PENDING_POLICY_BLOCK) {
        return APPLICATION_ERR_CFG_INVALID;
    }
    if (app->magic != APPLICATION_MAGIC) {
        return APPLICATION_ERR_NOT_INIT;   /* 未 ContextInit */
    }

    /* 重初始化：先结束旧执行器生命周期；deinit 失败则不得开始新会话 */
    if (app->init_ok) {
        if (app->exec->deinit(app->exec_ctx) != 0) {
            return APPLICATION_ERR_DISPATCH;
        }
        app->init_ok = 0;
    }

    {
        uint32_t magic = app->magic;
        memset(app, 0, sizeof(*app));
        app->magic = magic;
    }
    app->self_test = APPLICATION_SELF_TEST_NOT_RUN;
    app->exec = cfg->exec;
    app->exec_ctx = cfg->exec_ctx;
    app->pending_policy = cfg->pending_policy;
    app->session_id = session_id;

    if (TaskState_Init(&app->state, &cfg->state_cfg, session_id, now_ms) != TASK_STATUS_OK) {
        return APPLICATION_ERR_NOT_INIT;
    }
    if (app->exec->init(app->exec_ctx) != 0) {
        app->exec->deinit(app->exec_ctx);
        return APPLICATION_ERR_DISPATCH;
    }
    if (app->exec->abort_all(app->exec_ctx) != 0) {
        app->exec->deinit(app->exec_ctx);
        return APPLICATION_ERR_DISPATCH;
    }
    app->init_ok = 1;

    r = app->exec->self_test(app->exec_ctx);
    switch (r) {
    case EXEC_SELF_TEST_PASS:
        app->self_test = APPLICATION_SELF_TEST_PASS;
        (void)enqueue_ev(app, TASK_EVENT_SELF_TEST_DONE, app->session_id, 0u, 0u, NULL, NULL);
        break;
    case EXEC_SELF_TEST_FAIL:
        app->self_test = APPLICATION_SELF_TEST_FAIL;
        (void)enqueue_ev(app, TASK_EVENT_SELF_TEST_FAIL, app->session_id, 0u, 0u, NULL, NULL);
        break;
    case EXEC_SELF_TEST_ERROR:
    default:
        app->self_test = APPLICATION_SELF_TEST_ERROR;
        app->err.self_test_error = 1u;
        (void)enqueue_ev(app, TASK_EVENT_SELF_TEST_FAIL, app->session_id, 0u, 0u, NULL, NULL);
        break;
    }
    return APPLICATION_OK;
}

Application_Status Application_PostEvent(ApplicationContext *app, TaskEventId id)
{
    if (app == NULL) {
        return APPLICATION_ERR_NULL_CTX;
    }
    if (app->magic != APPLICATION_MAGIC) {
        return APPLICATION_ERR_NOT_INIT;
    }
    if (!app->init_ok) {
        return APPLICATION_ERR_NOT_INIT;
    }
    if (id != TASK_EVENT_START && id != TASK_EVENT_ABORT) {
        return APPLICATION_ERR_BAD_EVENT;
    }
    return enqueue_ev(app, id, app->session_id, 0u, 0u, NULL, NULL);
}

Application_Status Application_Tick(ApplicationContext *app, uint32_t now_ms)
{
    uint32_t poll_iters;
    TaskActionBatch batch;

    if (app == NULL) {
        return APPLICATION_ERR_NULL_CTX;
    }
    if (app->magic != APPLICATION_MAGIC) {
        return APPLICATION_ERR_NOT_INIT;
    }
    if (!app->init_ok) {
        return APPLICATION_ERR_NOT_INIT;
    }

    /* 1. 启动边沿（可选回调） */
    if (app->exec->read_start_request != NULL) {
        uint8_t req = app->exec->read_start_request(app->exec_ctx);
        if (req != 0u && app->last_start_req == 0u) {
            (void)Application_PostEvent(app, TASK_EVENT_START);
        }
        app->last_start_req = (req != 0u) ? 1u : 0u;
    }

    /* 2. 先排空队列（保证 poll 前队列有空间） */
    drain_queue(app, now_ms);

    /* 3. 逐条 poll（max=1），poll 前排空 → 不会满。
       poll 契约（executor.h）：
         OK        → count ∈ [0, max]
         OVERFLOW  → count == max（已填满，仍有剩余）
         ARG       → count == 0（参数错误，不交付数据）
         INTERNAL  → count == 0（内部错误，不交付数据）
       计数规则（同一异常只计一次）：
         ARG/INTERNAL 本身 → poll_error_count++；
         count 违反契约 → contract_error_count++，判定优先级为
         count>max → (ARG/INTERNAL 且 count!=0) → (OVERFLOW 且 count!=max) → 未知状态码。 */
    for (poll_iters = 0u; poll_iters < APPLICATION_POLL_LIMIT; ++poll_iters) {
        ExecutorEvent ee;
        uint8_t count = 0u;
        ExecutorPollStatus ps;
        uint8_t is_poll_err;
        uint8_t is_contract;

        ps = app->exec->poll(app->exec_ctx, &ee, APPLICATION_POLL_MAX, &count, now_ms);

        is_poll_err = (ps == EXEC_POLL_ERR_INTERNAL || ps == EXEC_POLL_ERR_ARG) ? 1u : 0u;
        is_contract = 0u;

        if (count > APPLICATION_POLL_MAX) {
            is_contract = 1u;                          /* 无论状态码，count>max 即契约违反 */
        } else if (is_poll_err) {
            is_contract = (count != 0u) ? 1u : 0u;     /* ARG/INTERNAL 不应交付数据 */
        } else if (ps == EXEC_POLL_ERR_OVERFLOW) {
            is_contract = (count != APPLICATION_POLL_MAX) ? 1u : 0u;
        } else if (ps != EXEC_POLL_OK) {
            is_contract = 1u;                          /* 未知状态码 */
        }

        if (is_poll_err) {
            app->err.poll_error_count++;
        }
        if (is_contract) {
            app->err.contract_error_count++;
        }

        if (is_poll_err || is_contract) {
            /* 异常：不得处理该条不可信事件，统一进入 TaskState FAULT */
            raise_executor_error(app, now_ms);
            break;
        }

        if (ps == EXEC_POLL_OK) {
            if (count == 1u) {
                enqueue_executor_event(app, &ee);
                drain_queue(app, now_ms);
            }
            break;   /* count==0 无事件，或 count==1 已交付最后一条 */
        }
        /* 合法 OVERFLOW：count==max，已交付 1 条，继续 poll */
        enqueue_executor_event(app, &ee);
        drain_queue(app, now_ms);
        continue;
    }

    /* 4. 超时检查 */
    {
        TaskState_Status st = TaskState_Tick(&app->state, now_ms, &batch);
        classify_state_status(app, st);
        if (batch.count > 0u) {
            dispatch_actions(app, &batch);
        }
    }
    return APPLICATION_OK;
}

Application_Snapshot Application_GetStatus(const ApplicationContext *app)
{
    Application_Snapshot s;

    memset(&s, 0, sizeof(s));
    if (app == NULL || app->magic != APPLICATION_MAGIC) {
        return s;
    }
    s.state = TaskState_GetState(&app->state);
    s.fault_info = TaskState_GetFault(&app->state);
    s.stats = TaskState_GetStats(&app->state);
    s.body_carry = TaskState_BodyCarry(&app->state);
    s.task_loaded = app->state.task_loaded;
    s.run_started = app->state.run_started;
    s.self_test = app->self_test;
    s.session_id = app->session_id;
    s.pending = app->pending;
    memcpy(s.raw_task_code, app->current_task_code, TASKCODE_TEXT_BUF_LEN);
    s.err = app->err;
    return s;
}
