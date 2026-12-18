/*
 * test_task_state.c
 *
 * TaskState 任务状态机的独立 PC 单元测试。
 * 本测试使用主机 C 编译器独立构建，绝不进入 STM32 固件构建目标。
 */
#include <stdio.h>
#include <stddef.h>
#include <string.h>

#include "task_state.h"
#include "task_data.h"
#include "task_code.h"

/* ------------------------------------------------------------------ */
/* 极简测试框架                                                       */
/* ------------------------------------------------------------------ */
static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                         \
    do {                                                                    \
        ++g_checks;                                                         \
        if (!(cond)) {                                                      \
            ++g_failures;                                                   \
            (void)printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);    \
        }                                                                   \
    } while (0)

static int mem_all_byte(const void *p, size_t n, unsigned char byte)
{
    const unsigned char *q = (const unsigned char *)p;
    size_t i;
    for (i = 0u; i < n; ++i) {
        if (q[i] != byte) {
            return 0;
        }
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* 事件构造辅助                                                       */
/* ------------------------------------------------------------------ */
static TaskEvent ev_sys(TaskEventId id, uint32_t sid)
{
    TaskEvent e;
    memset(&e, 0, sizeof(e));
    e.id = id;
    e.session_id = sid;
    e.request_id = 0u;
    return e;
}

static TaskEvent ev_ack(TaskEventId id, uint32_t sid, uint32_t rid)
{
    TaskEvent e;
    memset(&e, 0, sizeof(e));
    e.id = id;
    e.session_id = sid;
    e.request_id = rid;
    return e;
}

/*
 * 检查一个 TaskAction 是否满足 TaskState 当前生成合同。
 *
 * 未使用的业务字段必须为 0；使用中的字段只检查其实际生成范围。
 * STACK 的目标位置关系按当前 TaskData 校验，但不把尚未确认的
 * 码垛顺序策略或其他比赛规则写进测试合同。
 */
static void check_action_contract(const TaskStateCtx *c, const TaskAction *a)
{
    CHECK(c != NULL);
    CHECK(a != NULL);
    if (c == NULL || a == NULL) {
        return;
    }

    CHECK(a->session_id == c->session_id);
    CHECK(a->id >= TASK_ACTION_MOVE && a->id <= TASK_ACTION_DISPLAY);

    switch (a->id) {
    case TASK_ACTION_MOVE:
        CHECK(a->request_id > 0u);
        CHECK(a->zone >= TASK_ZONE_QR && a->zone <= TASK_ZONE_START);
        CHECK(a->batch == 0u);
        CHECK(a->item == 0u);
        CHECK(a->target_item == 0u);
        CHECK(a->position_code == 0u);
        CHECK(a->color == 0u);
        CHECK(a->display_kind == 0u);
        CHECK(a->display_ms == 0u);
        break;
    case TASK_ACTION_READ_QR:
        CHECK(a->request_id > 0u);
        CHECK(a->zone == 0u);
        CHECK(a->batch == 0u);
        CHECK(a->item == 0u);
        CHECK(a->target_item == 0u);
        CHECK(a->position_code == 0u);
        CHECK(a->color == 0u);
        CHECK(a->display_kind == 0u);
        CHECK(a->display_ms == 0u);
        break;
    case TASK_ACTION_PICK:
        CHECK(a->request_id > 0u);
        CHECK(a->zone == 0u);
        CHECK(a->batch <= 1u);
        CHECK(a->item <= 2u);
        CHECK(a->target_item == 0u);
        CHECK(a->position_code == 0u);
        CHECK(a->color >= 1u && a->color <= 6u);
        CHECK(a->display_kind == 0u);
        CHECK(a->display_ms == 0u);
        break;
    case TASK_ACTION_PLACE_ON_BODY:
        CHECK(a->request_id > 0u);
        CHECK(a->zone == 0u);
        CHECK(a->batch <= 1u);
        CHECK(a->item <= 2u);
        CHECK(a->target_item == 0u);
        CHECK(a->position_code == 0u);
        CHECK(a->color == 0u);
        CHECK(a->display_kind == 0u);
        CHECK(a->display_ms == 0u);
        break;
    case TASK_ACTION_PLACE:
        CHECK(a->request_id > 0u);
        CHECK(a->zone == TASK_ZONE_COARSE || a->zone == TASK_ZONE_STAGING);
        CHECK(a->batch <= 1u);
        CHECK(a->item <= 2u);
        CHECK(a->target_item == 0u);
        CHECK(a->position_code <= 9u);
        CHECK(a->color == 0u);
        CHECK(a->display_kind == 0u);
        CHECK(a->display_ms == 0u);
        break;
    case TASK_ACTION_RETRIEVE:
        CHECK(a->request_id > 0u);
        CHECK(a->zone == TASK_ZONE_COARSE);
        CHECK(a->batch <= 1u);
        CHECK(a->item <= 2u);
        CHECK(a->target_item == 0u);
        CHECK(a->position_code <= 9u);
        CHECK(a->color == 0u);
        CHECK(a->display_kind == 0u);
        CHECK(a->display_ms == 0u);
        break;
    case TASK_ACTION_STACK:
        CHECK(a->request_id > 0u);
        CHECK(a->zone == TASK_ZONE_STAGING);
        CHECK(a->batch == 1u);
        CHECK(a->item <= 2u);
        CHECK(a->target_item <= 2u);
        CHECK(a->position_code <= 9u);
        CHECK(a->color == 0u);
        CHECK(a->display_kind == 0u);
        CHECK(a->display_ms == 0u);
        CHECK(c->task_loaded != 0u);
        if (c->task_loaded != 0u && a->target_item <= 2u) {
            CHECK(a->position_code ==
                  c->task.first.coarse_staging_pos[a->target_item]);
        }
        break;
    case TASK_ACTION_STOP:
        CHECK(a->request_id == 0u);
        CHECK(a->zone == 0u);
        CHECK(a->batch == 0u);
        CHECK(a->item == 0u);
        CHECK(a->target_item == 0u);
        CHECK(a->position_code == 0u);
        CHECK(a->color == 0u);
        CHECK(a->display_kind == 0u);
        CHECK(a->display_ms == 0u);
        break;
    case TASK_ACTION_DISPLAY:
        CHECK(a->request_id == 0u);
        CHECK(a->zone == 0u);
        CHECK(a->batch == 0u);
        CHECK(a->item == 0u);
        CHECK(a->target_item == 0u);
        CHECK(a->position_code == 0u);
        CHECK(a->color == 0u);
        CHECK(a->display_kind >= TASK_DISPLAY_TASK_CODE &&
              a->display_kind <= TASK_DISPLAY_FAULT);
        CHECK(a->display_ms == 0u);
        break;
    default:
        CHECK(0);
        break;
    }
}

static void check_action_batch_contract(const TaskStateCtx *c,
                                        const TaskActionBatch *batch)
{
    uint8_t i;

    CHECK(c != NULL);
    CHECK(batch != NULL);
    if (c == NULL || batch == NULL) {
        return;
    }
    CHECK(batch->count <= TASK_ACTION_BATCH_MAX);

    for (i = 0u; i < batch->count && i < TASK_ACTION_BATCH_MAX; ++i) {
        check_action_contract(c, &batch->actions[i]);
    }
}

/* 发送单个异步动作的回执并断言状态/动作，返回下一个 request_id */
static uint32_t ack1(TaskStateCtx *c, TaskEventId id, uint32_t sid, uint32_t rid,
                     TaskStateId st, TaskActionId act)
{
    TaskEvent e = ev_ack(id, sid, rid);
    TaskActionBatch out;
    TaskState_Status s = TaskState_Event(c, &e, 0u, &out);
    CHECK(s == TASK_STATUS_OK);
    check_action_batch_contract(c, &out);
    CHECK(c->state == st);
    CHECK(out.count == 1);
    CHECK(out.actions[0].id == act);
    return out.actions[0].request_id;
}

/* 构造规则示例任务数据 156+123+516+231 */
static void build_example_task(TaskData *td)
{
    TaskCode_ParseResult pr;
    CHECK(TaskCode_Parse("156+123+516+231", 16u, &pr) == TASKCODE_PARSE_OK);
    CHECK(TaskData_Build(&pr, td) == TASK_DATA_OK);
}

/* ------------------------------------------------------------------ */
/* 逐件阶段驱动辅助（内部含断言）                                     */
/* ------------------------------------------------------------------ */
static uint32_t drive_pick(TaskStateCtx *c, uint32_t sid, uint32_t rid0,
                           uint8_t batch, const TaskColor *colors,
                           TaskStateId pick_state, TaskStateId move_state)
{
    uint32_t rid = rid0;
    uint8_t i;
    for (i = 0u; i < 3u; ++i) {
        TaskEvent e;
        TaskActionBatch out;
        e = ev_ack(TASK_EVENT_PICK_DONE, sid, rid);
        CHECK(TaskState_Event(c, &e, 0u, &out) == TASK_STATUS_OK);
        check_action_batch_contract(c, &out);
        CHECK(c->state == pick_state);
        CHECK(out.count == 1);
        CHECK(out.actions[0].id == TASK_ACTION_PLACE_ON_BODY);
        CHECK(out.actions[0].batch == batch);
        CHECK(out.actions[0].item == i);
        CHECK(c->stage[batch][i] == TASK_ITEM_GRIPPED);
        rid = out.actions[0].request_id;

        e = ev_ack(TASK_EVENT_BODY_LOADED, sid, rid);
        CHECK(TaskState_Event(c, &e, 0u, &out) == TASK_STATUS_OK);
        check_action_batch_contract(c, &out);
        CHECK(c->stage[batch][i] == TASK_ITEM_ON_BODY);
        if (i < 2u) {
            CHECK(c->state == pick_state);
            CHECK(out.count == 1);
            CHECK(out.actions[0].id == TASK_ACTION_PICK);
            CHECK(out.actions[0].batch == batch);
            CHECK(out.actions[0].item == i + 1u);
            CHECK(out.actions[0].color == (uint8_t)colors[i + 1u]);
            rid = out.actions[0].request_id;
        } else {
            CHECK(c->state == move_state);
            CHECK(out.count == 1);
            CHECK(out.actions[0].id == TASK_ACTION_MOVE);
            CHECK(out.actions[0].zone == TASK_ZONE_COARSE);
            rid = out.actions[0].request_id;
        }
    }
    return rid;
}

static uint32_t drive_coarse_place(TaskStateCtx *c, uint32_t sid, uint32_t rid0,
                                   uint8_t batch, const uint8_t *pos,
                                   TaskStateId place_state, TaskStateId retrieve_state)
{
    uint32_t rid = rid0;
    uint8_t i;
    for (i = 0u; i < 3u; ++i) {
        TaskEvent e = ev_ack(TASK_EVENT_PLACE_DONE, sid, rid);
        TaskActionBatch out;
        CHECK(TaskState_Event(c, &e, 0u, &out) == TASK_STATUS_OK);
        check_action_batch_contract(c, &out);
        CHECK(c->stage[batch][i] == TASK_ITEM_COARSE_PLACED);
        if (i < 2u) {
            CHECK(c->state == place_state);
            CHECK(out.count == 1);
            CHECK(out.actions[0].id == TASK_ACTION_PLACE);
            CHECK(out.actions[0].zone == TASK_ZONE_COARSE);
            CHECK(out.actions[0].batch == batch);
            CHECK(out.actions[0].item == i + 1u);
            CHECK(out.actions[0].position_code == pos[i + 1u]);
            rid = out.actions[0].request_id;
        } else {
            CHECK(c->state == retrieve_state);
            CHECK(out.count == 1);
            CHECK(out.actions[0].id == TASK_ACTION_RETRIEVE);
            CHECK(out.actions[0].zone == TASK_ZONE_COARSE);
            CHECK(out.actions[0].batch == batch);
            CHECK(out.actions[0].item == 0u);
            CHECK(out.actions[0].position_code == pos[0]);
            rid = out.actions[0].request_id;
        }
    }
    return rid;
}

static uint32_t drive_retrieve(TaskStateCtx *c, uint32_t sid, uint32_t rid0,
                               uint8_t batch, const uint8_t *pos,
                               TaskStateId retrieve_state, TaskStateId move_state)
{
    uint32_t rid = rid0;
    uint8_t i;
    for (i = 0u; i < 3u; ++i) {
        TaskEvent e = ev_ack(TASK_EVENT_RETRIEVE_DONE, sid, rid);
        TaskActionBatch out;
        CHECK(TaskState_Event(c, &e, 0u, &out) == TASK_STATUS_OK);
        check_action_batch_contract(c, &out);
        CHECK(c->stage[batch][i] == TASK_ITEM_RETRIEVED);
        if (i < 2u) {
            CHECK(c->state == retrieve_state);
            CHECK(out.count == 1);
            CHECK(out.actions[0].id == TASK_ACTION_RETRIEVE);
            CHECK(out.actions[0].batch == batch);
            CHECK(out.actions[0].item == i + 1u);
            CHECK(out.actions[0].position_code == pos[i + 1u]);
            rid = out.actions[0].request_id;
        } else {
            CHECK(c->state == move_state);
            CHECK(out.count == 1);
            CHECK(out.actions[0].id == TASK_ACTION_MOVE);
            CHECK(out.actions[0].zone == TASK_ZONE_STAGING);
            rid = out.actions[0].request_id;
        }
    }
    return rid;
}

static uint32_t drive_staging_place(TaskStateCtx *c, uint32_t sid, uint32_t rid0,
                                    const uint8_t *pos)
{
    uint32_t rid = rid0;
    uint8_t i;
    for (i = 0u; i < 3u; ++i) {
        TaskEvent e = ev_ack(TASK_EVENT_PLACE_DONE, sid, rid);
        TaskActionBatch out;
        CHECK(TaskState_Event(c, &e, 0u, &out) == TASK_STATUS_OK);
        check_action_batch_contract(c, &out);
        CHECK(c->stage[0][i] == TASK_ITEM_FINAL_PLACED);
        if (i < 2u) {
            CHECK(c->state == TASK_STATE_STAGING_PLACE1);
            CHECK(out.count == 1);
            CHECK(out.actions[0].id == TASK_ACTION_PLACE);
            CHECK(out.actions[0].zone == TASK_ZONE_STAGING);
            CHECK(out.actions[0].batch == 0u);
            CHECK(out.actions[0].item == i + 1u);
            CHECK(out.actions[0].position_code == pos[i + 1u]);
            rid = out.actions[0].request_id;
        } else {
            CHECK(c->state == TASK_STATE_MOVE_TO_RAW2);
            CHECK(out.count == 1);
            CHECK(out.actions[0].id == TASK_ACTION_MOVE);
            CHECK(out.actions[0].zone == TASK_ZONE_RAW);
            rid = out.actions[0].request_id;
        }
    }
    return rid;
}

static uint32_t drive_stack(TaskStateCtx *c, uint32_t sid, uint32_t rid0,
                            const uint8_t *targets, const uint8_t *target_pos)
{
    uint32_t rid = rid0;
    uint8_t i;
    for (i = 0u; i < 3u; ++i) {
        TaskEvent e = ev_ack(TASK_EVENT_STACK_DONE, sid, rid);
        TaskActionBatch out;
        CHECK(TaskState_Event(c, &e, 0u, &out) == TASK_STATUS_OK);
        check_action_batch_contract(c, &out);
        CHECK(c->stage[1][i] == TASK_ITEM_FINAL_PLACED);
        if (i < 2u) {
            CHECK(c->state == TASK_STATE_STACK2);
            CHECK(out.count == 1);
            CHECK(out.actions[0].id == TASK_ACTION_STACK);
            CHECK(out.actions[0].zone == TASK_ZONE_STAGING);
            CHECK(out.actions[0].batch == 1u);
            CHECK(out.actions[0].item == i + 1u);
            CHECK(out.actions[0].target_item == targets[i + 1u]);
            CHECK(out.actions[0].position_code == target_pos[i + 1u]);
            rid = out.actions[0].request_id;
        } else {
            CHECK(c->state == TASK_STATE_RETURN);
            CHECK(out.count == 1);
            CHECK(out.actions[0].id == TASK_ACTION_MOVE);
            CHECK(out.actions[0].zone == TASK_ZONE_START);
            rid = out.actions[0].request_id;
        }
    }
    return rid;
}

/* ------------------------------------------------------------------ */
/* A. 初始化                                                          */
/* ------------------------------------------------------------------ */
static void test_init(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    uint8_t b, i;

    memset(&cfg, 0, sizeof(cfg));
    cfg.qr_retry_max = 2u;

    /* 合法 */
    memset(&c, 0x5A, sizeof(c));
    CHECK(TaskState_Init(&c, &cfg, 5u, 100u) == TASK_STATUS_OK);
    CHECK(c.state == TASK_STATE_INIT);
    CHECK(c.session_id == 5u);
    CHECK(c.request_seq == 0u);
    CHECK(c.outstanding_request_id == 0u);
    CHECK(c.outstanding_action == TASK_ACTION_NONE);
    CHECK(c.task_loaded == 0u);
    CHECK(c.batch == 0u && c.item == 0u);
    CHECK(c.run_started == 0u);
    CHECK(c.state_enter_ms == 100u);
    CHECK(c.fault == TASK_FAULT_NONE);
    for (b = 0u; b < 2u; ++b) {
        for (i = 0u; i < 3u; ++i) {
            CHECK(c.stage[b][i] == TASK_ITEM_PENDING);
        }
    }
    CHECK(c.stats.grabs_completed == 0u);
    CHECK(c.stats.on_body_count == 0u);

    /* session_id 为 0 */
    memset(&c, 0x5A, sizeof(c));
    CHECK(TaskState_Init(&c, &cfg, 0u, 0u) == TASK_STATUS_ERR_SESSION_ZERO);
    CHECK(mem_all_byte(&c, sizeof(c), 0x5A));

    /* NULL */
    CHECK(TaskState_Init(NULL, &cfg, 1u, 0u) == TASK_STATUS_ERR_NULL_CTX);
    CHECK(TaskState_Init(&c, NULL, 1u, 0u) == TASK_STATUS_ERR_NULL_CFG);

    /* 重叠 */
    CHECK(TaskState_Init(&c, (const TaskStateCfg *)&c, 1u, 0u) == TASK_STATUS_ERR_OVERLAP);
}

/* ------------------------------------------------------------------ */
/* B. 自检与启动                                                      */
/* ------------------------------------------------------------------ */
static void test_self_test_and_start(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    uint32_t sid = 1u;

    memset(&cfg, 0, sizeof(cfg));
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);

    /* SELF_TEST_FAIL → FAULT，输出 STOP + DISPLAY(FAULT) */
    e = ev_sys(TASK_EVENT_SELF_TEST_FAIL, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_SELF_TEST);
    CHECK(out.count == 2u);
    CHECK(out.actions[0].id == TASK_ACTION_STOP);
    CHECK(out.actions[0].request_id == 0u);
    CHECK(out.actions[1].id == TASK_ACTION_DISPLAY);
    CHECK(out.actions[1].display_kind == TASK_DISPLAY_FAULT);
    CHECK(out.actions[1].request_id == 0u);

    /* 重新来：SELF_TEST_DONE → IDLE → START → MOVE(QR) */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_IDLE);
    CHECK(out.count == 0u);

    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_MOVE_TO_QR);
    CHECK(c.run_started == 1u);
    CHECK(c.run_start_ms == 0u);
    CHECK(out.count == 1u);
    CHECK(out.actions[0].id == TASK_ACTION_MOVE);
    CHECK(out.actions[0].zone == TASK_ZONE_QR);
    CHECK(out.actions[0].request_id == 1u);
}

/* ------------------------------------------------------------------ */
/* B. 完整正常流程                                                    */
/* ------------------------------------------------------------------ */
static void test_full_flow(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    TaskData td;
    uint32_t sid = 1u;
    uint32_t rid;
    const TaskColor colors0[3] = { TASK_COLOR_RED, TASK_COLOR_BLACK, TASK_COLOR_LIGHT_BLUE };
    const TaskColor colors1[3] = { TASK_COLOR_BLACK, TASK_COLOR_RED, TASK_COLOR_LIGHT_BLUE };
    const uint8_t pos0[3] = { 1u, 2u, 3u };
    const uint8_t pos1[3] = { 2u, 3u, 1u };
    const uint8_t stack_targets[3] = { 1u, 0u, 2u };
    const uint8_t stack_pos[3] = { 2u, 1u, 3u };

    memset(&cfg, 0, sizeof(cfg));
    cfg.qr_retry_max = 2u;

    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);

    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_IDLE);

    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_MOVE_TO_QR);
    CHECK(out.actions[0].request_id == 1u);
    rid = 1u;

    rid = ack1(&c, TASK_EVENT_MOVE_DONE, sid, rid, TASK_STATE_READ_QR, TASK_ACTION_READ_QR);

    /* QR_READ_OK 原子加载 */
    build_example_task(&td);
    e = ev_ack(TASK_EVENT_QR_READ_OK, sid, rid);
    e.task = &td;
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_MOVE_TO_RAW1);
    CHECK(c.task_loaded == 1u);
    CHECK(c.task.first.colors[0] == TASK_COLOR_RED);
    CHECK(out.count == 2u);
    CHECK(out.actions[0].id == TASK_ACTION_DISPLAY);
    CHECK(out.actions[0].display_kind == TASK_DISPLAY_TASK_CODE);
    CHECK(out.actions[0].request_id == 0u);
    CHECK(out.actions[1].id == TASK_ACTION_MOVE);
    CHECK(out.actions[1].zone == TASK_ZONE_RAW);
    rid = out.actions[1].request_id;

    /* MOVE_DONE → PICK1(item0 RED) */
    {
        e = ev_ack(TASK_EVENT_MOVE_DONE, sid, rid);
        CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
        check_action_batch_contract(&c, &out);
        CHECK(c.state == TASK_STATE_PICK1);
        CHECK(out.count == 1u);
        CHECK(out.actions[0].id == TASK_ACTION_PICK);
        CHECK(out.actions[0].batch == 0u);
        CHECK(out.actions[0].item == 0u);
        CHECK(out.actions[0].color == TASK_COLOR_RED);
        rid = out.actions[0].request_id;
    }

    /* 第一批 PICK（3 件）→ MOVE_TO_COARSE1 */
    rid = drive_pick(&c, sid, rid, 0u, colors0, TASK_STATE_PICK1, TASK_STATE_MOVE_TO_COARSE1);

    /* MOVE_DONE → COARSE_PLACE1(item0) */
    rid = ack1(&c, TASK_EVENT_MOVE_DONE, sid, rid, TASK_STATE_COARSE_PLACE1, TASK_ACTION_PLACE);
    /* 第一批粗加工放置（3 件）→ RETRIEVE1 */
    rid = drive_coarse_place(&c, sid, rid, 0u, pos0, TASK_STATE_COARSE_PLACE1, TASK_STATE_RETRIEVE1);
    /* 第一批取回（3 件）→ MOVE_TO_STAGING1 */
    rid = drive_retrieve(&c, sid, rid, 0u, pos0, TASK_STATE_RETRIEVE1, TASK_STATE_MOVE_TO_STAGING1);
    /* MOVE_DONE → STAGING_PLACE1 */
    rid = ack1(&c, TASK_EVENT_MOVE_DONE, sid, rid, TASK_STATE_STAGING_PLACE1, TASK_ACTION_PLACE);
    /* 第一批暂存放置（3 件）→ MOVE_TO_RAW2 */
    rid = drive_staging_place(&c, sid, rid, pos0);

    /* MOVE_DONE → PICK2(item0 BLACK) */
    {
        e = ev_ack(TASK_EVENT_MOVE_DONE, sid, rid);
        CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
        check_action_batch_contract(&c, &out);
        CHECK(c.state == TASK_STATE_PICK2);
        CHECK(out.actions[0].id == TASK_ACTION_PICK);
        CHECK(out.actions[0].batch == 1u);
        CHECK(out.actions[0].item == 0u);
        CHECK(out.actions[0].color == TASK_COLOR_BLACK);
        rid = out.actions[0].request_id;
    }

    /* 第二批 PICK（3 件）→ MOVE_TO_COARSE2 */
    rid = drive_pick(&c, sid, rid, 1u, colors1, TASK_STATE_PICK2, TASK_STATE_MOVE_TO_COARSE2);
    /* MOVE_DONE → COARSE_PLACE2 */
    rid = ack1(&c, TASK_EVENT_MOVE_DONE, sid, rid, TASK_STATE_COARSE_PLACE2, TASK_ACTION_PLACE);
    /* 第二批粗加工放置（3 件）→ RETRIEVE2 */
    rid = drive_coarse_place(&c, sid, rid, 1u, pos1, TASK_STATE_COARSE_PLACE2, TASK_STATE_RETRIEVE2);
    /* 第二批取回（3 件）→ MOVE_TO_STAGING2 */
    rid = drive_retrieve(&c, sid, rid, 1u, pos1, TASK_STATE_RETRIEVE2, TASK_STATE_MOVE_TO_STAGING2);

    /* MOVE_DONE → STACK2(item0 target=1 pos=2) */
    {
        e = ev_ack(TASK_EVENT_MOVE_DONE, sid, rid);
        CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
        check_action_batch_contract(&c, &out);
        CHECK(c.state == TASK_STATE_STACK2);
        CHECK(out.count == 1u);
        CHECK(out.actions[0].id == TASK_ACTION_STACK);
        CHECK(out.actions[0].zone == TASK_ZONE_STAGING);
        CHECK(out.actions[0].batch == 1u);
        CHECK(out.actions[0].item == 0u);
        CHECK(out.actions[0].target_item == 1u);
        CHECK(out.actions[0].position_code == 2u);
        rid = out.actions[0].request_id;
    }

    /* 码垛（3 件）→ RETURN */
    rid = drive_stack(&c, sid, rid, stack_targets, stack_pos);

    /* MOVE_DONE → DONE（STOP + DISPLAY(STATS)） */
    {
        e = ev_ack(TASK_EVENT_MOVE_DONE, sid, rid);
        CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
        check_action_batch_contract(&c, &out);
        CHECK(c.state == TASK_STATE_DONE);
        CHECK(out.count == 2u);
        CHECK(out.actions[0].id == TASK_ACTION_STOP);
        CHECK(out.actions[0].request_id == 0u);
        CHECK(out.actions[1].id == TASK_ACTION_DISPLAY);
        CHECK(out.actions[1].display_kind == TASK_DISPLAY_STATS);
        CHECK(out.actions[1].request_id == 0u);
    }

    /* 统计核对：6 抓取、6 上本体、6 粗加工放置、3 暂存平面放置、3 码垛 */
    CHECK(c.stats.grabs_completed == 6u);
    CHECK(c.stats.on_body_count == 6u);
    CHECK(c.stats.coarse_places_completed == 6u);
    CHECK(c.stats.staging_places_completed == 3u);
    CHECK(c.stats.stack_completes == 3u);

    /* 全部物料 FINAL_PLACED */
    {
        uint8_t b, i;
        for (b = 0u; b < 2u; ++b) {
            for (i = 0u; i < 3u; ++i) {
                CHECK(c.stage[b][i] == TASK_ITEM_FINAL_PLACED);
            }
        }
        CHECK(TaskState_BodyCarry(&c) == 0u);
    }

    /* request_id 共 39 个异步动作，编号 1..39 */
    CHECK(c.request_seq == 39u);
}

/* ------------------------------------------------------------------ */
/* C. 二维码与任务数据                                                */
/* ------------------------------------------------------------------ */
static void test_qr(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    TaskData td;
    uint32_t sid = 1u;
    uint32_t rid;

    memset(&cfg, 0, sizeof(cfg));
    cfg.qr_retry_max = 2u;
    build_example_task(&td);

    /* 到 READ_QR 状态，rid = READ_QR 请求号 */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    rid = ack1(&c, TASK_EVENT_MOVE_DONE, sid, out.actions[0].request_id,
               TASK_STATE_READ_QR, TASK_ACTION_READ_QR);

    /* task 为 NULL */
    e = ev_ack(TASK_EVENT_QR_READ_OK, sid, rid);
    e.task = NULL;
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_ERR_NULL_TASK);
    CHECK(c.task_loaded == 0u);
    CHECK(mem_all_byte(&c.task, sizeof(c.task), 0));
    CHECK(c.state == TASK_STATE_READ_QR);

    /* 错误 session_id */
    e = ev_ack(TASK_EVENT_QR_READ_OK, sid + 1u, rid);
    e.task = &td;
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_ERR_STALE_EVENT);
    CHECK(c.task_loaded == 0u);
    CHECK(mem_all_byte(&c.task, sizeof(c.task), 0));

    /* 错误 request_id */
    e = ev_ack(TASK_EVENT_QR_READ_OK, sid, rid + 1u);
    e.task = &td;
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_ERR_STALE_EVENT);
    CHECK(c.task_loaded == 0u);
    CHECK(mem_all_byte(&c.task, sizeof(c.task), 0));

    /* 错误 action（在 MOVE_TO_QR 时就发 QR_READ_OK，在途为 MOVE）：
       另起一个 ctx */
    {
        TaskStateCtx c2;
        CHECK(TaskState_Init(&c2, &cfg, sid, 0u) == TASK_STATUS_OK);
        e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
        CHECK(TaskState_Event(&c2, &e, 0u, &out) == TASK_STATUS_OK);
        e = ev_sys(TASK_EVENT_START, sid);
        CHECK(TaskState_Event(&c2, &e, 0u, &out) == TASK_STATUS_OK);
        /* 此时在 MOVE_TO_QR，在途 MOVE(request_id=1) */
        e = ev_ack(TASK_EVENT_QR_READ_OK, sid, 1u);
        e.task = &td;
        CHECK(TaskState_Event(&c2, &e, 0u, &out) == TASK_STATUS_ERR_ACTION_MISMATCH);
        CHECK(c2.task_loaded == 0u);
    }

    /* 错误状态（INIT 时发 QR_READ_OK） */
    {
        TaskStateCtx c3;
        CHECK(TaskState_Init(&c3, &cfg, sid, 0u) == TASK_STATUS_OK);
        e = ev_ack(TASK_EVENT_QR_READ_OK, sid, 1u);
        e.task = &td;
        CHECK(TaskState_Event(&c3, &e, 0u, &out) == TASK_STATUS_ERR_STALE_EVENT);
        CHECK(c3.task_loaded == 0u);
    }

    /* 合法回执：成功复制 + 转移 */
    e = ev_ack(TASK_EVENT_QR_READ_OK, sid, rid);
    e.task = &td;
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    CHECK(c.task_loaded == 1u);
    CHECK(c.state == TASK_STATE_MOVE_TO_RAW1);
    CHECK(c.task.first.colors[0] == TASK_COLOR_RED);
    CHECK(c.task.second.coarse_pos[2] == 1u);
}

/* 二维码失败重试与耗尽 */
static void test_qr_retry(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    uint32_t sid = 1u;
    uint32_t rid;

    memset(&cfg, 0, sizeof(cfg));
    cfg.qr_retry_max = 2u;  /* 允许 2 次额外重试，总尝试 3 次 */

    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    rid = ack1(&c, TASK_EVENT_MOVE_DONE, sid, out.actions[0].request_id,
               TASK_STATE_READ_QR, TASK_ACTION_READ_QR);

    /* 第 1 次失败 → 重试 */
    rid = ack1(&c, TASK_EVENT_QR_READ_FAIL, sid, rid, TASK_STATE_READ_QR, TASK_ACTION_READ_QR);
    /* 第 2 次失败 → 重试 */
    rid = ack1(&c, TASK_EVENT_QR_READ_FAIL, sid, rid, TASK_STATE_READ_QR, TASK_ACTION_READ_QR);
    /* 第 3 次失败 → 耗尽 → FAULT */
    e = ev_ack(TASK_EVENT_QR_READ_FAIL, sid, rid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_QR_RETRY_EXHAUSTED);
    CHECK(out.count == 2u);
    CHECK(out.actions[0].id == TASK_ACTION_STOP);
    CHECK(out.actions[1].id == TASK_ACTION_DISPLAY);
    CHECK(out.actions[1].display_kind == TASK_DISPLAY_FAULT);
}

/* ------------------------------------------------------------------ */
/* D. 异步请求（迟到/重复/错误）                                      */
/* ------------------------------------------------------------------ */
static void test_async_receipts(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    uint32_t sid = 1u;
    uint32_t rid;

    memset(&cfg, 0, sizeof(cfg));
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    /* MOVE_TO_QR，在途 MOVE rid=1 */
    CHECK(c.state == TASK_STATE_MOVE_TO_QR);
    CHECK(c.outstanding_request_id == 1u);
    rid = 1u;

    /* 错误 action：发 PICK_DONE（在途是 MOVE） */
    e = ev_ack(TASK_EVENT_PICK_DONE, sid, rid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_ERR_ACTION_MISMATCH);
    CHECK(c.state == TASK_STATE_MOVE_TO_QR);

    /* 错误 session */
    e = ev_ack(TASK_EVENT_MOVE_DONE, sid + 1u, rid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_ERR_STALE_EVENT);
    CHECK(c.state == TASK_STATE_MOVE_TO_QR);

    /* 错误 request_id（迟到/错误编号） */
    e = ev_ack(TASK_EVENT_MOVE_DONE, sid, rid + 7u);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_ERR_STALE_EVENT);
    CHECK(c.state == TASK_STATE_MOVE_TO_QR);

    /* request_id 为 0 的回执 */
    e = ev_ack(TASK_EVENT_MOVE_DONE, sid, 0u);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_ERR_STALE_EVENT);
    CHECK(c.state == TASK_STATE_MOVE_TO_QR);

    /* 正确回执 → 前进到 READ_QR */
    rid = ack1(&c, TASK_EVENT_MOVE_DONE, sid, rid, TASK_STATE_READ_QR, TASK_ACTION_READ_QR);

    /* 重复回执（旧 request_id 再来一次）→ 拒绝，不推动 */
    e = ev_ack(TASK_EVENT_MOVE_DONE, sid, 1u);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_ERR_STALE_EVENT);
    CHECK(c.state == TASK_STATE_READ_QR);
    CHECK(c.outstanding_request_id == 2u);
}

/* ------------------------------------------------------------------ */
/* E. 超时与错误                                                      */
/* ------------------------------------------------------------------ */
static void test_timeout(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    uint32_t sid = 1u;

    /* 阶段超时 */
    memset(&cfg, 0, sizeof(cfg));
    cfg.timeout_ms[TASK_STATE_IDLE] = 5000u;
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    CHECK(c.state == TASK_STATE_IDLE);
    CHECK(c.state_enter_ms == 0u);
    /* 未超时 */
    CHECK(TaskState_Tick(&c, 4999u, &out) == TASK_STATUS_OK);
    CHECK(c.state == TASK_STATE_IDLE);
    CHECK(out.count == 0u);
    /* 超时 → FAULT(STATE_TIMEOUT) */
    CHECK(TaskState_Tick(&c, 5000u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_STATE_TIMEOUT);
    CHECK(out.count == 2u);
    CHECK(out.actions[0].id == TASK_ACTION_STOP);

    /* 全局超时 */
    memset(&cfg, 0, sizeof(cfg));
    cfg.global_timeout_ms = 30000u;
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    CHECK(c.run_start_ms == 0u);
    CHECK(TaskState_Tick(&c, 30000u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_GLOBAL_TIMEOUT);
}

static void test_fault(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    uint32_t sid = 1u;
    uint32_t rid;

    memset(&cfg, 0, sizeof(cfg));

    /* ACTION_FAILED */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    rid = out.actions[0].request_id;   /* MOVE rid=1 */
    e = ev_ack(TASK_EVENT_ACTION_FAILED, sid, rid);
    e.reason = (uint8_t)TASK_FAIL_MECHANISM;
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_ACTION_FAILED);
    CHECK(c.fault_action == TASK_ACTION_MOVE);
    CHECK(c.fail_reason == TASK_FAIL_MECHANISM);
    CHECK(c.outstanding_request_id == 0u);
    CHECK(c.outstanding_action == TASK_ACTION_NONE);
    CHECK(out.count == 2u);

    /* ITEM_DROPPED */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_ITEM_DROPPED, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_ITEM_DROPPED);

    /* ABORT */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_ABORT, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_ABORT);
}

/* 初始化并驱动到 MOVE_TO_QR，返回在途 MOVE 的 request_id */
static uint32_t init_to_move_qr(TaskStateCtx *c, const TaskStateCfg *cfg, uint32_t sid)
{
    TaskEvent e;
    TaskActionBatch out;

    CHECK(TaskState_Init(c, cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(c, &out);
    CHECK(c->state == TASK_STATE_MOVE_TO_QR);
    return out.actions[0].request_id;
}

/* ACTION_FAILED 的 reason 语义：NONE/越界回退到 EXECUTOR，正常原因原样透传 */
static void test_action_failed_reason(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    uint32_t rid;

    memset(&cfg, 0, sizeof(cfg));

    /* 正常原因：EXECUTOR 原样透传 */
    rid = init_to_move_qr(&c, &cfg, 1u);
    e = ev_ack(TASK_EVENT_ACTION_FAILED, 1u, rid);
    e.reason = (uint8_t)TASK_FAIL_EXECUTOR;
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_ACTION_FAILED);
    CHECK(c.fault_action == TASK_ACTION_MOVE);
    CHECK(c.fail_reason == TASK_FAIL_EXECUTOR);

    /* 正常原因上界：LOST_TARGET 原样透传 */
    rid = init_to_move_qr(&c, &cfg, 2u);
    e = ev_ack(TASK_EVENT_ACTION_FAILED, 2u, rid);
    e.reason = (uint8_t)TASK_FAIL_LOST_TARGET;
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_ACTION_FAILED);
    CHECK(c.fault_action == TASK_ACTION_MOVE);
    CHECK(c.fail_reason == TASK_FAIL_LOST_TARGET);

    /* TASK_FAIL_NONE：无失败原因 → 回退到通用 EXECUTOR */
    rid = init_to_move_qr(&c, &cfg, 3u);
    e = ev_ack(TASK_EVENT_ACTION_FAILED, 3u, rid);
    e.reason = (uint8_t)TASK_FAIL_NONE;
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_ACTION_FAILED);
    CHECK(c.fault_action == TASK_ACTION_MOVE);
    CHECK(c.fail_reason == TASK_FAIL_EXECUTOR);

    /* 越界原因：LOST_TARGET + 1 → 回退到通用 EXECUTOR */
    rid = init_to_move_qr(&c, &cfg, 4u);
    e = ev_ack(TASK_EVENT_ACTION_FAILED, 4u, rid);
    e.reason = (uint8_t)(TASK_FAIL_LOST_TARGET + 1u);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_ACTION_FAILED);
    CHECK(c.fail_reason == TASK_FAIL_EXECUTOR);
}

static void test_fault_sticky(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    uint32_t sid = 1u;

    memset(&cfg, 0, sizeof(cfg));
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_ABORT, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);

    /* 普通事件不能退出 FAULT，输出保持空 */
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(out.count == 0u);

    e = ev_ack(TASK_EVENT_MOVE_DONE, sid, 1u);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(out.count == 0u);

    CHECK(TaskState_Tick(&c, 99999u, &out) == TASK_STATUS_OK);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(out.count == 0u);
}

/* ------------------------------------------------------------------ */
/* EXECUTOR_ERROR：不可恢复执行器错误 → FAULT(EXECUTOR_ERROR)          */
/* ------------------------------------------------------------------ */
static void test_executor_error(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    uint32_t sid = 1u;
    uint32_t rid;

    memset(&cfg, 0, sizeof(cfg));

    /* 1) IDLE 状态收到 Executor 错误事件 → FAULT，故障原因正确 */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    CHECK(c.state == TASK_STATE_IDLE);

    e = ev_sys(TASK_EVENT_EXECUTOR_ERROR, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_EXECUTOR_ERROR);
    /* 4) 产生 STOP + DISPLAY(FAULT) 动作 */
    CHECK(out.count == 2u);
    CHECK(out.actions[0].id == TASK_ACTION_STOP);
    CHECK(out.actions[0].request_id == 0u);
    CHECK(out.actions[1].id == TASK_ACTION_DISPLAY);
    CHECK(out.actions[1].display_kind == TASK_DISPLAY_FAULT);
    CHECK(out.actions[1].request_id == 0u);
    /* 5) outstanding 清理（IDLE 本无在途，仍验证为 0） */
    CHECK(c.outstanding_request_id == 0u);
    CHECK(c.outstanding_action == TASK_ACTION_NONE);

    /* 6) FAULT 状态下 START 被拒绝：状态不变、无动作输出 */
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(out.count == 0u);

    /* 7) FAULT 状态下迟到完成回执不能推进 */
    e = ev_ack(TASK_EVENT_MOVE_DONE, sid, 1u);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(out.count == 0u);

    /* 8) 重复 Executor 错误事件不覆盖故障信息、不产生动作 */
    e = ev_sys(TASK_EVENT_EXECUTOR_ERROR, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_EXECUTOR_ERROR);
    CHECK(out.count == 0u);

    /* 8b) 已有其它故障时，Executor 错误事件不得覆盖 */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_ABORT, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.fault == TASK_FAULT_ABORT);
    e = ev_sys(TASK_EVENT_EXECUTOR_ERROR, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_ABORT);   /* 保持原故障，不被覆盖 */
    CHECK(out.count == 0u);

    /* 2) 运动过程中收到 Executor 错误事件 → FAULT，清理在途 */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    CHECK(c.state == TASK_STATE_MOVE_TO_QR);
    rid = out.actions[0].request_id;
    CHECK(c.outstanding_request_id == rid);
    CHECK(c.outstanding_action == TASK_ACTION_MOVE);

    e = ev_sys(TASK_EVENT_EXECUTOR_ERROR, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_EXECUTOR_ERROR);
    CHECK(c.outstanding_request_id == 0u);
    CHECK(c.outstanding_action == TASK_ACTION_NONE);
    CHECK(out.count == 2u);
    CHECK(out.actions[0].id == TASK_ACTION_STOP);
    CHECK(out.actions[1].display_kind == TASK_DISPLAY_FAULT);
}

/* ------------------------------------------------------------------ */
/* F. 编号边界                                                        */
/* ------------------------------------------------------------------ */
static void test_request_id_boundary(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    uint32_t sid = 1u;

    memset(&cfg, 0, sizeof(cfg));
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);

    /* 编号耗尽：request_seq == UINT32_MAX */
    c.request_seq = UINT32_MAX;
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_REQUEST_ID_EXHAUSTED);
    CHECK(out.count == 2u);
    CHECK(out.actions[0].id == TASK_ACTION_STOP);
    CHECK(out.actions[1].display_kind == TASK_DISPLAY_FAULT);
    /* 不回绕 */
    CHECK(c.request_seq == UINT32_MAX);
}

/* ------------------------------------------------------------------ */
/* G. 动作批次                                                        */
/* ------------------------------------------------------------------ */
static void test_batch(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    TaskData td;
    uint32_t sid = 1u;
    uint32_t rid;
    uint8_t i;

    memset(&cfg, 0, sizeof(cfg));
    cfg.qr_retry_max = 2u;
    build_example_task(&td);

    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    rid = out.actions[0].request_id;
    rid = ack1(&c, TASK_EVENT_MOVE_DONE, sid, rid, TASK_STATE_READ_QR, TASK_ACTION_READ_QR);

    /* DISPLAY + MOVE：2 个动作，仅 1 个异步 */
    e = ev_ack(TASK_EVENT_QR_READ_OK, sid, rid);
    e.task = &td;
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    CHECK(out.count == 2u);
    {
        uint8_t async_count = 0u;
        for (i = 0u; i < out.count; ++i) {
            if (out.actions[i].request_id != 0u) async_count++;
        }
        CHECK(async_count == 1u);
    }
    CHECK(out.actions[0].id == TASK_ACTION_DISPLAY);
    CHECK(out.actions[0].request_id == 0u);
    CHECK(out.actions[1].id == TASK_ACTION_MOVE);
    CHECK(out.actions[1].request_id != 0u);

    /* 批次不超过 2 */
    CHECK(out.count <= TASK_ACTION_BATCH_MAX);
}

/* ------------------------------------------------------------------ */
/* H. 重叠检测（Event/Tick 的 ERR_OVERLAP 路径）                       */
/* ------------------------------------------------------------------ */

/*
 * Event 入口的三组重叠检查（ctx↔ev、ctx↔out、ev↔out）与 Tick 的
 * ctx↔out 检查都发生在写入 out 之前；触发时返回 ERR_OVERLAP，
 * 且 out 不被写（ctx 中被 out 覆盖的区域同样不被写）。
 */
static void test_overlap_guards(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskEvent e;
    uint32_t sid = 1u;

    memset(&cfg, 0, sizeof(cfg));

    /* 1) ctx 与 ev 重叠：ev 指向 ctx 自身，返回前不写 out */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    {
        TaskActionBatch out;
        memset(&out, 0x5A, sizeof(out));
        CHECK(TaskState_Event(&c, (const TaskEvent *)&c, 0u, &out)
              == TASK_STATUS_ERR_OVERLAP);
        CHECK(mem_all_byte(&out, sizeof(out), 0x5A));   /* out 未被写 */
    }

    /* 2) ctx 与 out 重叠：out 指向 ctx 内部，ctx 全程不被写 */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    {
        unsigned char before[sizeof(TaskStateCtx)];
        memcpy(before, &c, sizeof(c));
        e = ev_sys(TASK_EVENT_ABORT, sid);
        CHECK(TaskState_Event(&c, &e, 0u, (TaskActionBatch *)&c)
              == TASK_STATUS_ERR_OVERLAP);
        CHECK(memcmp(&c, before, sizeof(c)) == 0);      /* ctx 未被写 */
    }

    /* 3) ev 与 out 重叠（ctx 独立）：out 区域不被写 */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    {
        unsigned char buf[128];
        memset(buf, 0x5A, sizeof(buf));
        CHECK(TaskState_Event(&c, (const TaskEvent *)buf, 0u,
                              (TaskActionBatch *)(buf + 4))
              == TASK_STATUS_ERR_OVERLAP);
        CHECK(mem_all_byte(buf, sizeof(buf), 0x5A));    /* out 未被写 */
    }

    /* 3b) ev 与 out 重叠（ev 地址更高）：覆盖 ranges_overlap 的 ua > ub 分支 */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    {
        unsigned char buf[128];
        memset(buf, 0x5A, sizeof(buf));
        CHECK(TaskState_Event(&c, (const TaskEvent *)(buf + 8), 0u,
                              (TaskActionBatch *)(buf + 0))
              == TASK_STATUS_ERR_OVERLAP);
        CHECK(mem_all_byte(buf, sizeof(buf), 0x5A));    /* out 未被写 */
    }

    /* 4) Tick：ctx 与 out 重叠，ctx 全程不被写 */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    {
        unsigned char before[sizeof(TaskStateCtx)];
        memcpy(before, &c, sizeof(c));
        CHECK(TaskState_Tick(&c, 0u, (TaskActionBatch *)&c) == TASK_STATUS_ERR_OVERLAP);
        CHECK(memcmp(&c, before, sizeof(c)) == 0);      /* ctx 未被写 */
    }
}

/*
 * QR_READ_OK 的 task 指针与 ctx->task 重叠：这是发生在 *out 已清零
 * 之后的深层检查；返回 ERR_OVERLAP 时 out.count==0、状态不推进、在途不清理。
 */
static void test_overlap_qr_task(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    uint32_t sid = 1u;
    uint32_t rid;

    memset(&cfg, 0, sizeof(cfg));
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    rid = ack1(&c, TASK_EVENT_MOVE_DONE, sid, out.actions[0].request_id,
               TASK_STATE_READ_QR, TASK_ACTION_READ_QR);

    /* task 指向 ctx->task 自身，与内部副本完全重叠 */
    e = ev_ack(TASK_EVENT_QR_READ_OK, sid, rid);
    e.task = &c.task;
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_ERR_OVERLAP);
    CHECK(c.state == TASK_STATE_READ_QR);               /* 未推进 */
    CHECK(c.task_loaded == 0u);
    CHECK(out.count == 0u);                             /* 无动作输出 */
    CHECK(c.outstanding_request_id == rid);             /* 在途未清理 */
}

/* ------------------------------------------------------------------ */
/* 从 INIT 驱动到 MOVE_TO_STAGING2（STACK 前置），返回 MOVE(STAGING) 的 request_id */
static uint32_t drive_to_move_staging2(TaskStateCtx *c, TaskStateCfg *cfg, uint32_t sid,
                                       const TaskData *td,
                                       const TaskColor *c0, const TaskColor *c1,
                                       const uint8_t *p0, const uint8_t *p1)
{
    TaskEvent e;
    TaskActionBatch out;
    uint32_t rid;

    CHECK(TaskState_Init(c, cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(c, &out);
    rid = out.actions[0].request_id;
    rid = ack1(c, TASK_EVENT_MOVE_DONE, sid, rid, TASK_STATE_READ_QR, TASK_ACTION_READ_QR);

    e = ev_ack(TASK_EVENT_QR_READ_OK, sid, rid);
    e.task = td;
    CHECK(TaskState_Event(c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(c, &out);
    CHECK(c->state == TASK_STATE_MOVE_TO_RAW1);
    rid = out.actions[1].request_id;   /* MOVE(RAW) */

    rid = ack1(c, TASK_EVENT_MOVE_DONE, sid, rid, TASK_STATE_PICK1, TASK_ACTION_PICK);
    rid = drive_pick(c, sid, rid, 0u, c0, TASK_STATE_PICK1, TASK_STATE_MOVE_TO_COARSE1);
    rid = ack1(c, TASK_EVENT_MOVE_DONE, sid, rid, TASK_STATE_COARSE_PLACE1, TASK_ACTION_PLACE);
    rid = drive_coarse_place(c, sid, rid, 0u, p0, TASK_STATE_COARSE_PLACE1, TASK_STATE_RETRIEVE1);
    rid = drive_retrieve(c, sid, rid, 0u, p0, TASK_STATE_RETRIEVE1, TASK_STATE_MOVE_TO_STAGING1);
    rid = ack1(c, TASK_EVENT_MOVE_DONE, sid, rid, TASK_STATE_STAGING_PLACE1, TASK_ACTION_PLACE);
    rid = drive_staging_place(c, sid, rid, p0);
    rid = ack1(c, TASK_EVENT_MOVE_DONE, sid, rid, TASK_STATE_PICK2, TASK_ACTION_PICK);
    rid = drive_pick(c, sid, rid, 1u, c1, TASK_STATE_PICK2, TASK_STATE_MOVE_TO_COARSE2);
    rid = ack1(c, TASK_EVENT_MOVE_DONE, sid, rid, TASK_STATE_COARSE_PLACE2, TASK_ACTION_PLACE);
    rid = drive_coarse_place(c, sid, rid, 1u, p1, TASK_STATE_COARSE_PLACE2, TASK_STATE_RETRIEVE2);
    rid = drive_retrieve(c, sid, rid, 1u, p1, TASK_STATE_RETRIEVE2, TASK_STATE_MOVE_TO_STAGING2);
    return rid;
}

/* qr_retry_max = 0：首次失败即耗尽 */
static void test_qr_retry_zero(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    uint32_t sid = 1u;
    uint32_t rid;

    memset(&cfg, 0, sizeof(cfg));
    cfg.qr_retry_max = 0u;

    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    rid = ack1(&c, TASK_EVENT_MOVE_DONE, sid, out.actions[0].request_id,
               TASK_STATE_READ_QR, TASK_ACTION_READ_QR);

    e = ev_ack(TASK_EVENT_QR_READ_FAIL, sid, rid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_QR_RETRY_EXHAUSTED);
    CHECK(out.count == 2u);
    CHECK(out.actions[0].id == TASK_ACTION_STOP);
}

/* qr_retry_max = 255：允许 255 次重试，不发生回绕，第 256 次失败耗尽 */
static void test_qr_retry_max255(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    uint32_t sid = 1u;
    uint32_t rid;
    uint16_t i;

    memset(&cfg, 0, sizeof(cfg));
    cfg.qr_retry_max = 255u;

    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    rid = ack1(&c, TASK_EVENT_MOVE_DONE, sid, out.actions[0].request_id,
               TASK_STATE_READ_QR, TASK_ACTION_READ_QR);

    for (i = 0u; i < 255u; ++i) {
        rid = ack1(&c, TASK_EVENT_QR_READ_FAIL, sid, rid,
                   TASK_STATE_READ_QR, TASK_ACTION_READ_QR);
    }
    e = ev_ack(TASK_EVENT_QR_READ_FAIL, sid, rid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_QR_RETRY_EXHAUSTED);
    CHECK(c.qr_attempts == 255u);
}

/* STACK_NO_COLOR_MATCH：MOVE_TO_STAGING2 阶段 item0 颜色无匹配 */
static void test_stack_no_color_match_entry(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    TaskData td;
    uint32_t sid = 1u;
    uint32_t rid;
    const TaskColor c0[3] = { TASK_COLOR_RED, TASK_COLOR_YELLOW, TASK_COLOR_BLUE };
    const TaskColor c1[3] = { TASK_COLOR_GREEN, TASK_COLOR_RED, TASK_COLOR_YELLOW };
    const uint8_t p0[3] = { 1u, 2u, 3u };
    const uint8_t p1[3] = { 1u, 2u, 3u };

    memset(&cfg, 0, sizeof(cfg));
    memset(&td, 0, sizeof(td));
    td.first.colors[0] = TASK_COLOR_RED;
    td.first.colors[1] = TASK_COLOR_YELLOW;
    td.first.colors[2] = TASK_COLOR_BLUE;
    td.first.coarse_staging_pos[0] = 1u;
    td.first.coarse_staging_pos[1] = 2u;
    td.first.coarse_staging_pos[2] = 3u;
    td.second.colors[0] = TASK_COLOR_GREEN;   /* 第一批无 GREEN */
    td.second.colors[1] = TASK_COLOR_RED;
    td.second.colors[2] = TASK_COLOR_YELLOW;
    td.second.coarse_pos[0] = 1u;
    td.second.coarse_pos[1] = 2u;
    td.second.coarse_pos[2] = 3u;

    rid = drive_to_move_staging2(&c, &cfg, sid, &td, c0, c1, p0, p1);

    e = ev_ack(TASK_EVENT_MOVE_DONE, sid, rid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_STACK_NO_COLOR_MATCH);
    CHECK(out.count == 2u);
    CHECK(out.actions[0].id == TASK_ACTION_STOP);
    CHECK(out.actions[1].display_kind == TASK_DISPLAY_FAULT);
    CHECK(c.outstanding_request_id == 0u);
    CHECK(c.outstanding_action == TASK_ACTION_NONE);
}

/* STACK_NO_COLOR_MATCH：STACK_DONE 逐件推进阶段（第三件）颜色无匹配 */
static void test_stack_no_color_match_advance(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    TaskData td;
    uint32_t sid = 1u;
    uint32_t rid;
    const TaskColor c0[3] = { TASK_COLOR_RED, TASK_COLOR_YELLOW, TASK_COLOR_BLUE };
    const TaskColor c1[3] = { TASK_COLOR_RED, TASK_COLOR_YELLOW, TASK_COLOR_GREEN };
    const uint8_t p0[3] = { 1u, 2u, 3u };
    const uint8_t p1[3] = { 1u, 2u, 3u };

    memset(&cfg, 0, sizeof(cfg));
    memset(&td, 0, sizeof(td));
    td.first.colors[0] = TASK_COLOR_RED;
    td.first.colors[1] = TASK_COLOR_YELLOW;
    td.first.colors[2] = TASK_COLOR_BLUE;
    td.first.coarse_staging_pos[0] = 1u;
    td.first.coarse_staging_pos[1] = 2u;
    td.first.coarse_staging_pos[2] = 3u;
    td.second.colors[0] = TASK_COLOR_RED;
    td.second.colors[1] = TASK_COLOR_YELLOW;
    td.second.colors[2] = TASK_COLOR_GREEN;   /* 第三件无匹配 */
    td.second.coarse_pos[0] = 1u;
    td.second.coarse_pos[1] = 2u;
    td.second.coarse_pos[2] = 3u;

    rid = drive_to_move_staging2(&c, &cfg, sid, &td, c0, c1, p0, p1);

    e = ev_ack(TASK_EVENT_MOVE_DONE, sid, rid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_STACK2);
    CHECK(out.actions[0].id == TASK_ACTION_STACK);
    CHECK(out.actions[0].target_item == 0u);
    rid = out.actions[0].request_id;

    e = ev_ack(TASK_EVENT_STACK_DONE, sid, rid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_STACK2);
    CHECK(out.actions[0].id == TASK_ACTION_STACK);
    CHECK(out.actions[0].target_item == 1u);
    rid = out.actions[0].request_id;

    e = ev_ack(TASK_EVENT_STACK_DONE, sid, rid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_STACK_NO_COLOR_MATCH);
    CHECK(out.count == 2u);
    CHECK(c.outstanding_request_id == 0u);
    CHECK(c.outstanding_action == TASK_ACTION_NONE);
}

/*
 * 位置编码透传边界：TaskData 允许 0..9 原始数字。
 * 这里通过公开 TaskState 流程验证 0 和 9 会进入 PLACE/RETRIEVE/STACK
 * 动作的 position_code，且不会把物理位置含义写进合同。
 */
static void test_position_code_bounds(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    TaskData td;
    TaskCode_ParseResult pr;
    uint32_t sid = 1u;
    uint32_t rid;
    const TaskColor c0[3] = { TASK_COLOR_RED, TASK_COLOR_BLACK, TASK_COLOR_LIGHT_BLUE };
    const TaskColor c1[3] = { TASK_COLOR_BLACK, TASK_COLOR_RED, TASK_COLOR_LIGHT_BLUE };
    const uint8_t p0[3] = { 0u, 0u, 9u };
    const uint8_t p1[3] = { 9u, 0u, 9u };
    const uint8_t stack_targets[3] = { 1u, 0u, 2u };
    const uint8_t stack_positions[3] = { 0u, 0u, 9u };

    memset(&cfg, 0, sizeof(cfg));
    memset(&td, 0, sizeof(td));

    /* 颜色为 156 / 516，位置组为 009 / 909，均属于当前 TaskData 允许范围。 */
    CHECK(TaskCode_Parse("156+009+516+909", 16u, &pr) == TASKCODE_PARSE_OK);
    CHECK(TaskData_Build(&pr, &td) == TASK_DATA_OK);
    CHECK(td.first.coarse_staging_pos[0] == 0u);
    CHECK(td.first.coarse_staging_pos[1] == 0u);
    CHECK(td.first.coarse_staging_pos[2] == 9u);
    CHECK(td.second.coarse_pos[0] == 9u);
    CHECK(td.second.coarse_pos[1] == 0u);
    CHECK(td.second.coarse_pos[2] == 9u);

    rid = drive_to_move_staging2(&c, &cfg, sid, &td, c0, c1, p0, p1);

    e = ev_ack(TASK_EVENT_MOVE_DONE, sid, rid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_STACK2);
    CHECK(out.count == 1u);
    CHECK(out.actions[0].id == TASK_ACTION_STACK);
    CHECK(out.actions[0].target_item == 1u);
    CHECK(out.actions[0].position_code == 0u);
    rid = out.actions[0].request_id;

    rid = drive_stack(&c, sid, rid, stack_targets, stack_positions);
    CHECK(c.state == TASK_STATE_RETURN);
}

/* ------------------------------------------------------------------ */
/* QR_REJECTED：已识别但执行未许可 → FAULT(RULE_NOT_CONFIRMED) */
static void test_qr_rejected(void)
{
    TaskStateCtx c;
    TaskStateCfg cfg;
    TaskActionBatch out;
    TaskEvent e;
    uint32_t sid = 1u;
    uint32_t rid;

    memset(&cfg, 0, sizeof(cfg));
    cfg.qr_retry_max = 2u;

    /* 到 READ_QR */
    CHECK(TaskState_Init(&c, &cfg, sid, 0u) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    e = ev_sys(TASK_EVENT_START, sid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    rid = ack1(&c, TASK_EVENT_MOVE_DONE, sid, out.actions[0].request_id,
               TASK_STATE_READ_QR, TASK_ACTION_READ_QR);

    /* 错误 request_id → STALE，不推进 */
    e = ev_ack(TASK_EVENT_QR_REJECTED, sid, rid + 1u);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_ERR_STALE_EVENT);
    CHECK(c.state == TASK_STATE_READ_QR);

    /* 错误 session → STALE */
    e = ev_ack(TASK_EVENT_QR_REJECTED, sid + 1u, rid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_ERR_STALE_EVENT);
    CHECK(c.state == TASK_STATE_READ_QR);

    /* 错误 action：在 MOVE_TO_QR 时发 QR_REJECTED（在途是 MOVE） */
    {
        TaskStateCtx c2;
        CHECK(TaskState_Init(&c2, &cfg, sid, 0u) == TASK_STATUS_OK);
        e = ev_sys(TASK_EVENT_SELF_TEST_DONE, sid);
        CHECK(TaskState_Event(&c2, &e, 0u, &out) == TASK_STATUS_OK);
        e = ev_sys(TASK_EVENT_START, sid);
        CHECK(TaskState_Event(&c2, &e, 0u, &out) == TASK_STATUS_OK);
        e = ev_ack(TASK_EVENT_QR_REJECTED, sid, 1u);   /* 在途是 MOVE */
        CHECK(TaskState_Event(&c2, &e, 0u, &out) == TASK_STATUS_ERR_ACTION_MISMATCH);
        CHECK(c2.state == TASK_STATE_MOVE_TO_QR);
    }

    /* 正确回执 → FAULT(RULE_NOT_CONFIRMED) + STOP + DISPLAY(FAULT) */
    e = ev_ack(TASK_EVENT_QR_REJECTED, sid, rid);
    CHECK(TaskState_Event(&c, &e, 0u, &out) == TASK_STATUS_OK);
    check_action_batch_contract(&c, &out);
    CHECK(c.state == TASK_STATE_FAULT);
    CHECK(c.fault == TASK_FAULT_RULE_NOT_CONFIRMED);
    CHECK(c.outstanding_request_id == 0u);
    CHECK(c.outstanding_action == TASK_ACTION_NONE);
    CHECK(c.task_loaded == 0u);
    CHECK(out.count == 2u);
    CHECK(out.actions[0].id == TASK_ACTION_STOP);
    CHECK(out.actions[0].request_id == 0u);
    CHECK(out.actions[1].id == TASK_ACTION_DISPLAY);
    CHECK(out.actions[1].display_kind == TASK_DISPLAY_FAULT);
    CHECK(out.actions[1].request_id == 0u);
}

/* ------------------------------------------------------------------ */
int main(void)
{
    test_init();
    test_self_test_and_start();
    test_full_flow();
    test_position_code_bounds();
    test_qr();
    test_qr_retry();
    test_qr_retry_zero();
    test_qr_retry_max255();
    test_qr_rejected();
    test_stack_no_color_match_entry();
    test_stack_no_color_match_advance();
    test_async_receipts();
    test_timeout();
    test_fault();
    test_action_failed_reason();
    test_fault_sticky();
    test_executor_error();
    test_request_id_boundary();
    test_batch();
    test_overlap_guards();
    test_overlap_qr_task();

    (void)printf("checks=%d failures=%d\n", g_checks, g_failures);
    if (g_failures == 0) {
        (void)printf("ALL TESTS PASSED\n");
        return 0;
    }
    (void)printf("TESTS FAILED\n");
    return 1;
}
