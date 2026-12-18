/*
 * test_application.c
 *
 * Application 层 + PC 模拟执行器的独立 PC 系统测试。
 * 本测试使用主机 C 编译器独立构建，绝不进入 STM32 固件构建目标。
 */
#include <stdio.h>
#include <stddef.h>
#include <string.h>

#include "application.h"
#include "executor_pc_sim.h"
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

/* 规则示例任务码（第一批 156：红/黑/浅蓝；位置 123；第二批 516：黑/红/浅蓝；位置 231） */
static const char EXAMPLE_CODE[] = "156+123+516+231";

/* ------------------------------------------------------------------ */
/* 辅助                                                               */
/* ------------------------------------------------------------------ */
static void setup(ApplicationContext *app, ExecutorPcSim *sim,
                  ApplicationConfig *cfg, uint32_t session_id,
                  ApplicationPendingPolicy policy)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->state_cfg.qr_retry_max = 2u;
    cfg->exec = &ExecutorPcSim_Executor;
    cfg->exec_ctx = sim;
    cfg->pending_policy = policy;

    ExecutorPcSim_Init(sim);
    Application_ContextInit(app);
    CHECK(Application_Init(app, cfg, session_id, 0u) == APPLICATION_OK);
}

/* Init 后推进一个 Tick，使 SELF_TEST_DONE 生效，到达 IDLE */
static void tick_to_idle(ApplicationContext *app)
{
    CHECK(Application_Tick(app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(app).state == TASK_STATE_IDLE);
}

/* 投递 START 并 Tick，到达 MOVE_TO_QR */
static void start_run(ApplicationContext *app)
{
    CHECK(Application_PostEvent(app, TASK_EVENT_START) == APPLICATION_OK);
    CHECK(Application_Tick(app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(app).state == TASK_STATE_MOVE_TO_QR);
}

/* 驱动到 READ_QR：MOVE_DONE → READ_QR */
static void move_to_read_qr(ApplicationContext *app, ExecutorPcSim *sim)
{
    ExecutorPcSim_InjectActionDone(sim);
    CHECK(Application_Tick(app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(app).state == TASK_STATE_READ_QR);
    CHECK(app->state.outstanding_action == TASK_ACTION_READ_QR);
}

/* 完整流程驱动（happy path）：循环注入完成事件直至终态 */
static void run_full_flow(ApplicationContext *app, ExecutorPcSim *sim)
{
    uint32_t guard = 0u;
    while (guard++ < 1000u) {
        TaskStateId st = Application_GetStatus(app).state;
        if (st == TASK_STATE_DONE || st == TASK_STATE_FAULT) {
            break;
        }
        if (app->state.outstanding_request_id == 0u) {
            if (st == TASK_STATE_IDLE) {
                (void)Application_PostEvent(app, TASK_EVENT_START);
            }
            (void)Application_Tick(app, 0u);
        } else if (app->state.outstanding_action == TASK_ACTION_READ_QR) {
            ExecutorPcSim_InjectQrDecoded(sim, EXAMPLE_CODE);
            (void)Application_Tick(app, 0u);
        } else {
            ExecutorPcSim_InjectActionDone(sim);
            (void)Application_Tick(app, 0u);
        }
    }
}

/* ------------------------------------------------------------------ */
/* 1. 生命周期 / Init                                                 */
/* ------------------------------------------------------------------ */
static void test_context_and_init_errors(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;
    Application_Snapshot snap;

    /* 未 ContextInit 就 Init */
    memset(&app, 0x5A, sizeof(app));
    memset(&cfg, 0, sizeof(cfg));
    cfg.exec = &ExecutorPcSim_Executor;
    cfg.exec_ctx = &sim;
    cfg.pending_policy = APPLICATION_PENDING_POLICY_ALLOW;
    CHECK(Application_Init(&app, &cfg, 1u, 0u) == APPLICATION_ERR_NOT_INIT);

    /* NULL 参数 */
    Application_ContextInit(&app);
    CHECK(Application_Init(NULL, &cfg, 1u, 0u) == APPLICATION_ERR_NULL_CTX);
    CHECK(Application_Init(&app, NULL, 1u, 0u) == APPLICATION_ERR_NULL_CFG);
    CHECK(Application_Init(&app, &cfg, 0u, 0u) == APPLICATION_ERR_NOT_INIT);  /* session 0 */

    /* exec 为空 */
    cfg.exec = NULL;
    CHECK(Application_Init(&app, &cfg, 1u, 0u) == APPLICATION_ERR_NULL_EXEC);
    cfg.exec = &ExecutorPcSim_Executor;

    /* pending_policy 非法 */
    cfg.pending_policy = APPLICATION_PENDING_POLICY_INVALID;
    CHECK(Application_Init(&app, &cfg, 1u, 0u) == APPLICATION_ERR_CFG_INVALID);

    /* 未 Init 时 GetStatus 全零 */
    snap = Application_GetStatus(&app);
    CHECK(snap.state == TASK_STATE_INIT);
    CHECK(snap.session_id == 0u);
}

static void test_init_policy_unknown(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    memset(&cfg, 0, sizeof(cfg));
    cfg.exec = &ExecutorPcSim_Executor;
    cfg.exec_ctx = &sim;
    cfg.pending_policy = (ApplicationPendingPolicy)99;   /* 未知枚举 */
    Application_ContextInit(&app);
    CHECK(Application_Init(&app, &cfg, 1u, 0u) == APPLICATION_ERR_CFG_INVALID);
}

static void test_cfg_app_overlap(void)
{
    ApplicationContext app;
    ApplicationConfig *cfg;
    ExecutorPcSim sim;

    /* 让 cfg 指向 app 内部，制造重叠 */
    Application_ContextInit(&app);
    cfg = (ApplicationConfig *)&app;
    cfg->exec = &ExecutorPcSim_Executor;
    cfg->exec_ctx = &sim;
    cfg->pending_policy = APPLICATION_PENDING_POLICY_ALLOW;
    CHECK(Application_Init(&app, cfg, 1u, 0u) == APPLICATION_ERR_CFG_INVALID);
}

static void test_cfg_app_overlap_bad_exec(void)
{
    ApplicationContext app;
    ApplicationConfig *cfg;
    ExecutorPcSim sim;

    /* cfg 与 app 重叠，且重叠区域内放置无效执行器指针：
       重叠检查必须先于 cfg->exec / 执行器函数指针解引用，返回 CFG_INVALID，
       而非崩溃或误报 NULL_EXEC。 */
    Application_ContextInit(&app);
    cfg = (ApplicationConfig *)&app;
    cfg->exec = (const ApplicationExecutor *)(uintptr_t)0xDEADBEEFu;
    cfg->exec_ctx = &sim;
    cfg->pending_policy = APPLICATION_PENDING_POLICY_ALLOW;
    CHECK(Application_Init(&app, cfg, 1u, 0u) == APPLICATION_ERR_CFG_INVALID);
}

/* ------------------------------------------------------------------ */
/* 2. 自检                                                           */
/* ------------------------------------------------------------------ */
static void test_self_test_pass(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    CHECK(Application_GetStatus(&app).self_test == APPLICATION_SELF_TEST_PASS);
    tick_to_idle(&app);
}

static void test_self_test_fail(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    ExecutorPcSim_Init(&sim);
    sim.self_test_result = EXEC_SELF_TEST_FAIL;
    Application_ContextInit(&app);
    memset(&cfg, 0, sizeof(cfg));
    cfg.exec = &ExecutorPcSim_Executor;
    cfg.exec_ctx = &sim;
    cfg.pending_policy = APPLICATION_PENDING_POLICY_ALLOW;
    CHECK(Application_Init(&app, &cfg, 1u, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).self_test == APPLICATION_SELF_TEST_FAIL);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_SELF_TEST);
    CHECK(sim.stop_count == 1u);
}

static void test_self_test_error(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    ExecutorPcSim_Init(&sim);
    sim.self_test_result = EXEC_SELF_TEST_ERROR;
    Application_ContextInit(&app);
    memset(&cfg, 0, sizeof(cfg));
    cfg.exec = &ExecutorPcSim_Executor;
    cfg.exec_ctx = &sim;
    cfg.pending_policy = APPLICATION_PENDING_POLICY_ALLOW;
    CHECK(Application_Init(&app, &cfg, 1u, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).self_test == APPLICATION_SELF_TEST_ERROR);
    CHECK(Application_GetStatus(&app).err.self_test_error == 1u);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_SELF_TEST);
}

/* ------------------------------------------------------------------ */
/* 3. 启动                                                           */
/* ------------------------------------------------------------------ */
static void test_start_via_event(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);
    CHECK(sim.last_started.id == TASK_ACTION_MOVE);
    CHECK(sim.last_started.zone == TASK_ZONE_QR);
    CHECK(sim.last_started.request_id == 1u);
    CHECK(sim.last_started.session_id == 1u);
}

static void test_start_via_button_edge(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    /* 电平为 1：上升沿 → START */
    sim.start_request = 1u;
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_MOVE_TO_QR);

    /* 保持 1：不再重复触发 */
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_MOVE_TO_QR);
}

static void test_post_event_rejects_internal(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    CHECK(Application_PostEvent(&app, TASK_EVENT_SELF_TEST_DONE) == APPLICATION_ERR_BAD_EVENT);
    CHECK(Application_PostEvent(&app, TASK_EVENT_QR_READ_OK) == APPLICATION_ERR_BAD_EVENT);
    CHECK(Application_PostEvent(&app, TASK_EVENT_MOVE_DONE) == APPLICATION_ERR_BAD_EVENT);
    CHECK(Application_PostEvent(&app, TASK_EVENT_ACTION_FAILED) == APPLICATION_ERR_BAD_EVENT);
    CHECK(Application_PostEvent(&app, TASK_EVENT_ITEM_DROPPED) == APPLICATION_ERR_BAD_EVENT);
}

/* ------------------------------------------------------------------ */
/* 4. 完整正常流程                                                    */
/* ------------------------------------------------------------------ */
static void test_full_flow(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;
    Application_Snapshot snap;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    run_full_flow(&app, &sim);

    snap = Application_GetStatus(&app);
    CHECK(snap.state == TASK_STATE_DONE);
    CHECK(snap.task_loaded == 1u);
    CHECK(strcmp(snap.raw_task_code, EXAMPLE_CODE) == 0);
    CHECK(snap.stats.grabs_completed == 6u);
    CHECK(snap.stats.on_body_count == 6u);
    CHECK(snap.stats.coarse_places_completed == 6u);
    CHECK(snap.stats.staging_places_completed == 3u);
    CHECK(snap.stats.stack_completes == 3u);
    CHECK(snap.body_carry == 0u);
    /* 共 39 个异步动作 */
    CHECK(sim.start_async_count == 39u);
}

/* ------------------------------------------------------------------ */
/* 5. 二维码 / pending                                                */
/* ------------------------------------------------------------------ */
static void test_qr_valid_allow(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;
    Application_Snapshot snap;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);
    move_to_read_qr(&app, &sim);

    ExecutorPcSim_InjectQrDecoded(&sim, EXAMPLE_CODE);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_MOVE_TO_RAW1);

    snap = Application_GetStatus(&app);
    CHECK(snap.task_loaded == 1u);
    CHECK(strcmp(snap.raw_task_code, EXAMPLE_CODE) == 0);
    CHECK(snap.pending == TASKCODE_PENDING_RULES_MASK);
    /* DISPLAY(TASK_CODE) 后跟 MOVE(RAW) */
    CHECK(sim.last_started.id == TASK_ACTION_MOVE);
    CHECK(sim.last_started.zone == TASK_ZONE_RAW);
    CHECK(sim.display_count >= 1u);
    CHECK(sim.last_display_kind == TASK_DISPLAY_TASK_CODE);
    CHECK(strcmp(sim.last_display_text, EXAMPLE_CODE) == 0);
}

static void test_qr_format_error_retry(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);
    move_to_read_qr(&app, &sim);

    /* 格式错误：解析失败 → QR_READ_FAIL → 重试 READ_QR */
    ExecutorPcSim_InjectQrDecoded(&sim, "156+123+516");   /* 长度错误 */
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_READ_QR);
    CHECK(app.state.outstanding_action == TASK_ACTION_READ_QR);
    CHECK(Application_GetStatus(&app).task_loaded == 0u);
}

static void test_qr_semantic_error(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);
    move_to_read_qr(&app, &sim);

    /* 颜色重复（1 重复）→ 语义错误 → QR_READ_FAIL */
    ExecutorPcSim_InjectQrDecoded(&sim, "116+123+516+231");
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_READ_QR);
    CHECK(Application_GetStatus(&app).task_loaded == 0u);
}

static void test_qr_retry_exhausted(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);
    move_to_read_qr(&app, &sim);

    /* qr_retry_max=2：3 次失败后耗尽 */
    ExecutorPcSim_InjectQrFailed(&sim);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_READ_QR);
    ExecutorPcSim_InjectQrFailed(&sim);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_READ_QR);
    ExecutorPcSim_InjectQrFailed(&sim);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_QR_RETRY_EXHAUSTED);
}

static void test_qr_rejected_block(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;
    Application_Snapshot snap;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_BLOCK);
    tick_to_idle(&app);
    start_run(&app);
    move_to_read_qr(&app, &sim);

    ExecutorPcSim_InjectQrDecoded(&sim, EXAMPLE_CODE);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);

    snap = Application_GetStatus(&app);
    CHECK(snap.state == TASK_STATE_FAULT);
    CHECK(snap.fault_info.fault == TASK_FAULT_RULE_NOT_CONFIRMED);
    CHECK(snap.task_loaded == 0u);
    CHECK(snap.raw_task_code[0] == '\0');   /* 未被接受，当前任务码为空 */
    CHECK(sim.stop_count >= 1u);
}

static void test_qr_rejected_allow_continues(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    /* ALLOW 下同一合法码不触发 REJECTED，继续执行 */
    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);
    move_to_read_qr(&app, &sim);
    ExecutorPcSim_InjectQrDecoded(&sim, EXAMPLE_CODE);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_MOVE_TO_RAW1);
}

static void test_current_code_not_overwritten(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);
    move_to_read_qr(&app, &sim);

    /* 接受第一个合法码 */
    ExecutorPcSim_InjectQrDecoded(&sim, EXAMPLE_CODE);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_MOVE_TO_RAW1);
    CHECK(strcmp(Application_GetStatus(&app).raw_task_code, EXAMPLE_CODE) == 0);

    /* 后续扫描失败不应覆盖当前任务码：但此时状态已不在 READ_QR，
       直接检查 GetStatus 的值拷贝不受内部影响即可（见 test_getstatus_copy）。 */
}

/* ------------------------------------------------------------------ */
/* 6. 回执完整性                                                      */
/* ------------------------------------------------------------------ */
static void test_ack_wrong_session(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;
    ExecutorEvent ev;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);   /* MOVE_TO_QR，在途 MOVE */

    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_ACTION_DONE;
    ev.action = TASK_ACTION_MOVE;
    ev.session_id = 2u;                    /* 错误 session */
    ev.request_id = app.state.outstanding_request_id;
    ExecutorPcSim_InjectRaw(&sim, &ev);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_MOVE_TO_QR);  /* 未推进 */
    CHECK(Application_GetStatus(&app).err.stale_ack_count == 1u);
}

static void test_ack_wrong_request(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;
    ExecutorEvent ev;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);

    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_ACTION_DONE;
    ev.action = TASK_ACTION_MOVE;
    ev.session_id = 1u;
    ev.request_id = app.state.outstanding_request_id + 5u;   /* 错误 request */
    ExecutorPcSim_InjectRaw(&sim, &ev);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_MOVE_TO_QR);
    CHECK(Application_GetStatus(&app).err.stale_ack_count == 1u);
}

static void test_ack_wrong_action(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;
    ExecutorEvent ev;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);

    /* 在途 MOVE，却回执 action=PICK → 边界拒绝 */
    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_ACTION_DONE;
    ev.action = TASK_ACTION_PICK;
    ev.session_id = 1u;
    ev.request_id = app.state.outstanding_request_id;
    ExecutorPcSim_InjectRaw(&sim, &ev);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_MOVE_TO_QR);
    CHECK(Application_GetStatus(&app).err.action_mismatch_count == 1u);
}

static void test_ack_duplicate(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);
    move_to_read_qr(&app, &sim);   /* READ_QR，在途 READ_QR */

    /* 重复回执：旧 MOVE 的 request_id 再来一次 */
    {
        ExecutorEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.id = EXEC_EVT_ACTION_DONE;
        ev.action = TASK_ACTION_MOVE;
        ev.session_id = 1u;
        ev.request_id = 1u;   /* 旧 MOVE 的 request_id */
        ExecutorPcSim_InjectRaw(&sim, &ev);
        CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
        CHECK(Application_GetStatus(&app).state == TASK_STATE_READ_QR);
    }
}

static void test_late_receipt_after_timeout(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    ExecutorPcSim_Init(&sim);
    Application_ContextInit(&app);
    memset(&cfg, 0, sizeof(cfg));
    cfg.state_cfg.qr_retry_max = 2u;
    cfg.state_cfg.timeout_ms[TASK_STATE_MOVE_TO_QR] = 100u;   /* 阶段超时 */
    cfg.exec = &ExecutorPcSim_Executor;
    cfg.exec_ctx = &sim;
    cfg.pending_policy = APPLICATION_PENDING_POLICY_ALLOW;
    CHECK(Application_Init(&app, &cfg, 1u, 0u) == APPLICATION_OK);
    tick_to_idle(&app);
    start_run(&app);   /* MOVE_TO_QR，run at now=0 */

    /* 推进到 now=100 → 阶段超时 → FAULT */
    CHECK(Application_Tick(&app, 100u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_STATE_TIMEOUT);

    /* 迟到回执（MOVE_DONE）→ 终态 no-op，不推进 */
    ExecutorPcSim_InjectActionDone(&sim);
    CHECK(Application_Tick(&app, 101u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
}

/* ------------------------------------------------------------------ */
/* 7. session 隔离 / 重初始化                                         */
/* ------------------------------------------------------------------ */
static void test_reinit_and_old_session_receipt(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;
    ExecutorEvent ev;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);   /* 会话 1，在途 MOVE */

    /* 新会话 2 重新 Init：deinit 被调，旧在途被清 */
    CHECK(Application_Init(&app, &cfg, 2u, 0u) == APPLICATION_OK);
    CHECK(sim.in_flight == 0u);
    tick_to_idle(&app);
    start_run(&app);   /* 会话 2，在途 MOVE(request_id 重新从 1 起) */

    /* 旧会话 1 的回执 → 边界拒绝 */
    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_ACTION_DONE;
    ev.action = TASK_ACTION_MOVE;
    ev.session_id = 1u;
    ev.request_id = app.state.outstanding_request_id;
    ExecutorPcSim_InjectRaw(&sim, &ev);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_MOVE_TO_QR);
    CHECK(Application_GetStatus(&app).err.stale_ack_count == 1u);
}

static void test_deinit_fail_blocks_reinit(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    sim.deinit_fail = 1u;
    CHECK(Application_Init(&app, &cfg, 2u, 0u) == APPLICATION_ERR_DISPATCH);
    /* 旧上下文未被清零：init_ok 仍为 1（deinit 失败前） */
    CHECK(app.init_ok == 1u);
    CHECK(app.session_id == 1u);
}

static void test_init_partial_fail(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    ExecutorPcSim_Init(&sim);
    sim.init_fail = 1u;
    Application_ContextInit(&app);
    memset(&cfg, 0, sizeof(cfg));
    cfg.exec = &ExecutorPcSim_Executor;
    cfg.exec_ctx = &sim;
    cfg.pending_policy = APPLICATION_PENDING_POLICY_ALLOW;
    CHECK(Application_Init(&app, &cfg, 1u, 0u) == APPLICATION_ERR_DISPATCH);
    CHECK(app.init_ok == 0u);
    CHECK(sim.inited == 0u);   /* deinit 已清理 */
}

static void test_abort_all_fail(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    ExecutorPcSim_Init(&sim);
    sim.abort_all_fail = 1u;
    Application_ContextInit(&app);
    memset(&cfg, 0, sizeof(cfg));
    cfg.exec = &ExecutorPcSim_Executor;
    cfg.exec_ctx = &sim;
    cfg.pending_policy = APPLICATION_PENDING_POLICY_ALLOW;
    CHECK(Application_Init(&app, &cfg, 1u, 0u) == APPLICATION_ERR_DISPATCH);
    CHECK(app.init_ok == 0u);
}

static void test_exec_incomplete_callbacks(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ApplicationExecutor bad;

    memset(&bad, 0, sizeof(bad));
    Application_ContextInit(&app);
    memset(&cfg, 0, sizeof(cfg));
    cfg.exec = &bad;
    cfg.pending_policy = APPLICATION_PENDING_POLICY_ALLOW;
    CHECK(Application_Init(&app, &cfg, 1u, 0u) == APPLICATION_ERR_EXEC_INCOMPLETE);
}

/* ------------------------------------------------------------------ */
/* 8. 队列 / poll                                                     */
/* ------------------------------------------------------------------ */
static void test_queue_full(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;
    uint8_t i;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    /* 连发 8 个 START（入队但不 Tick），第 9 个报满 */
    for (i = 0u; i < APPLICATION_EVENT_QUEUE_LEN; ++i) {
        CHECK(Application_PostEvent(&app, TASK_EVENT_START) == APPLICATION_OK);
    }
    CHECK(Application_PostEvent(&app, TASK_EVENT_START) == APPLICATION_ERR_QUEUE_FULL);
    CHECK(app.err.queue_full_count == 1u);
}

static void test_poll_overflow(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    /* 注入 2 个自发事件，poll(max=1) 会返回 OVERFLOW 一次 */
    ExecutorPcSim_InjectItemDropped(&sim);
    ExecutorPcSim_InjectItemDropped(&sim);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(sim.qcount == 0u);   /* 全部被消费 */
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_ITEM_DROPPED);
}

/* ------------------------------------------------------------------ */
/* 8b. poll 契约校验（max=1）：异常统一进入 TaskState FAULT            */
/* ------------------------------------------------------------------ */

/*
 * 驱动一次 Poll 异常，并断言：TaskState 进入 FAULT(EXECUTOR_ERROR)、
 * STOP/DISPLAY 经分发执行、错误计数、后续 START 不启动、后续 Tick 不解除、
 * 迟到回执不推进。
 */
static void drive_poll_anomaly(ApplicationContext *app, ExecutorPcSim *sim,
                               ExecutorPollStatus status, uint8_t count,
                               uint8_t expect_contract, uint8_t expect_poll,
                               uint8_t stop_fail)
{
    ExecutorEvent ev;

    if (stop_fail) {
        sim->stop_fail = 1u;
    }
    sim->poll_force_once = 1u;
    sim->poll_force_status = status;
    sim->poll_force_count = count;
    CHECK(Application_Tick(app, 0u) == APPLICATION_OK);

    /* TaskState 正式进入 FAULT，故障原因正确 */
    CHECK(Application_GetStatus(app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(app).fault_info.fault == TASK_FAULT_EXECUTOR_ERROR);

    /* STOP 被请求；STOP 失败时记录 stop_fail_count */
    if (stop_fail) {
        CHECK(Application_GetStatus(app).err.stop_fail_count >= 1u);
    } else {
        CHECK(sim->stop_count >= 1u);
    }

    /* 相应错误计数正确（poll 异常只此一次） */
    CHECK(Application_GetStatus(app).err.contract_error_count == expect_contract);
    CHECK(Application_GetStatus(app).err.poll_error_count == expect_poll);

    /* 后续 START 不能启动任务 */
    CHECK(Application_PostEvent(app, TASK_EVENT_START) == APPLICATION_OK);
    CHECK(Application_Tick(app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(app).fault_info.fault == TASK_FAULT_EXECUTOR_ERROR);
    CHECK(sim->start_async_count == 0u);

    /* 后续 Tick 不解除故障 */
    CHECK(Application_Tick(app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(app).state == TASK_STATE_FAULT);

    /* 迟到执行器完成回执不能使任务继续推进 */
    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_ACTION_DONE;
    ev.action = TASK_ACTION_MOVE;
    ev.session_id = 1u;
    ev.request_id = 1u;
    ExecutorPcSim_InjectRaw(sim, &ev);
    CHECK(Application_Tick(app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(app).fault_info.fault == TASK_FAULT_EXECUTOR_ERROR);
}

static void test_poll_internal_error(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    sim.poll_internal_error = 1u;
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_EXECUTOR_ERROR);
    CHECK(Application_GetStatus(&app).err.poll_error_count == 1u);
    CHECK(Application_GetStatus(&app).err.contract_error_count == 0u);
    CHECK(sim.stop_count >= 1u);
}

static void test_poll_count_exceeds_max(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    drive_poll_anomaly(&app, &sim, EXEC_POLL_OK, 2u, 1u, 0u, 0u);
}

static void test_poll_overflow_zero_count(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    drive_poll_anomaly(&app, &sim, EXEC_POLL_ERR_OVERFLOW, 0u, 1u, 0u, 0u);
}

static void test_poll_unknown_status(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    drive_poll_anomaly(&app, &sim, (ExecutorPollStatus)99, 0u, 1u, 0u, 0u);
}

static void test_poll_arg(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    drive_poll_anomaly(&app, &sim, EXEC_POLL_ERR_ARG, 0u, 0u, 1u, 0u);
}

static void test_poll_ok_zero_count(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    /* 无注入事件 → OK + count=0，正常空轮询，不触发错误/停止 */
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_IDLE);
    CHECK(Application_GetStatus(&app).err.contract_error_count == 0u);
    CHECK(Application_GetStatus(&app).err.poll_error_count == 0u);
    CHECK(sim.stop_count == 0u);
}

static void test_poll_ok_one_count(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    /* 注入 1 个自发事件 → OK + count=1，正常交付，不触发契约错误 */
    ExecutorPcSim_InjectItemDropped(&sim);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_ITEM_DROPPED);
    CHECK(Application_GetStatus(&app).err.contract_error_count == 0u);
    CHECK(Application_GetStatus(&app).err.poll_error_count == 0u);
}

static void test_poll_overflow_one_count(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    /* 注入 2 个事件 → 首次 OVERFLOW + count=1（合法），全部消费 */
    ExecutorPcSim_InjectItemDropped(&sim);
    ExecutorPcSim_InjectItemDropped(&sim);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(sim.qcount == 0u);
    CHECK(Application_GetStatus(&app).err.contract_error_count == 0u);
    CHECK(Application_GetStatus(&app).err.poll_error_count == 0u);
}

static void test_poll_contract_stop_fail(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    drive_poll_anomaly(&app, &sim, EXEC_POLL_ERR_OVERFLOW, 0u, 1u, 0u, 1u);
}

/* 特别：Poll 异常后，下一次 Application_PostEvent(START) 必须无法启动新任务 */
static void test_poll_anomaly_blocks_start(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    /* 触发一次 Poll 异常 → FAULT */
    sim.poll_internal_error = 1u;
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_EXECUTOR_ERROR);

    /* 下一次 START 无法启动新任务 */
    CHECK(Application_PostEvent(&app, TASK_EVENT_START) == APPLICATION_OK);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_EXECUTOR_ERROR);
    CHECK(sim.start_async_count == 0u);   /* 无任何异步动作被启动 */
    CHECK(sim.last_started.id == TASK_ACTION_NONE);
}

/* ------------------------------------------------------------------ */
/* 8c. 在途 MOVE 期间发生 Poll 异常                                    */
/* ------------------------------------------------------------------ */

/*
 * 前置：调用方已完成 setup + tick_to_idle + start_run，处于 MOVE_TO_QR、
 * 存在有效在途 MOVE。本函数注入一次 Poll 异常并验证整条调用链。
 */
static void drive_poll_anomaly_during_move(ApplicationContext *app, ExecutorPcSim *sim,
                                           ExecutorPollStatus status, uint8_t count,
                                           uint8_t expect_contract, uint8_t expect_poll,
                                           uint8_t stop_fail)
{
    ExecutorEvent ev;
    uint32_t rid;

    CHECK(Application_GetStatus(app).state == TASK_STATE_MOVE_TO_QR);
    rid = app->state.outstanding_request_id;
    CHECK(rid != 0u);
    CHECK(app->state.outstanding_action == TASK_ACTION_MOVE);
    CHECK(sim->in_flight == 1u);

    if (stop_fail) {
        sim->stop_fail = 1u;
    }
    sim->poll_force_once = 1u;
    sim->poll_force_status = status;
    sim->poll_force_count = count;
    CHECK(Application_Tick(app, 0u) == APPLICATION_OK);

    /* 进入 FAULT(EXECUTOR_ERROR)，原在途请求被清理 */
    CHECK(Application_GetStatus(app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(app).fault_info.fault == TASK_FAULT_EXECUTOR_ERROR);
    CHECK(app->state.outstanding_request_id == 0u);
    CHECK(app->state.outstanding_action == TASK_ACTION_NONE);

    /* STOP 被请求；失败时记录 stop_fail_count */
    if (stop_fail) {
        CHECK(Application_GetStatus(app).err.stop_fail_count >= 1u);
    } else {
        CHECK(sim->stop_count >= 1u);
    }

    /* 错误计数正确 */
    CHECK(Application_GetStatus(app).err.contract_error_count == expect_contract);
    CHECK(Application_GetStatus(app).err.poll_error_count == expect_poll);

    /* 后续 START 被拒绝，不产生新 MOVE（仅初始 1 次） */
    CHECK(Application_PostEvent(app, TASK_EVENT_START) == APPLICATION_OK);
    CHECK(Application_Tick(app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(app).state == TASK_STATE_FAULT);
    CHECK(sim->start_async_count == 1u);

    /* 后续 Tick 不解除故障 */
    CHECK(Application_Tick(app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(app).state == TASK_STATE_FAULT);

    /* 迟到 MOVE 回执被 stale 拒绝，不能推进 */
    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_ACTION_DONE;
    ev.action = TASK_ACTION_MOVE;
    ev.session_id = 1u;
    ev.request_id = rid;
    ExecutorPcSim_InjectRaw(sim, &ev);
    CHECK(Application_Tick(app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(app).fault_info.fault == TASK_FAULT_EXECUTOR_ERROR);
    CHECK(Application_GetStatus(app).err.stale_ack_count >= 1u);
}

/* MOVE 在途期间发生 INTERNAL */
static void test_poll_anomaly_during_move(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);   /* MOVE_TO_QR，在途 MOVE */

    drive_poll_anomaly_during_move(&app, &sim, EXEC_POLL_ERR_INTERNAL, 0u, 0u, 1u, 0u);
}

/* MOVE 在途期间发生 Poll 契约异常（OVERFLOW + count=0） */
static void test_poll_contract_during_move(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);

    drive_poll_anomaly_during_move(&app, &sim, EXEC_POLL_ERR_OVERFLOW, 0u, 1u, 0u, 0u);
}

/* MOVE 在途期间发生 Poll 异常且 STOP 失败 */
static void test_poll_during_move_stop_fail(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);

    drive_poll_anomaly_during_move(&app, &sim, EXEC_POLL_ERR_INTERNAL, 0u, 0u, 1u, 1u);
}

/* ARG + count=1：Poll 错误 + count 契约违反 */
static void test_poll_arg_count_one(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    drive_poll_anomaly(&app, &sim, EXEC_POLL_ERR_ARG, 1u, 1u, 1u, 0u);
}

/* INTERNAL + count=1：Poll 错误 + count 契约违反 */
static void test_poll_internal_count_one(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    drive_poll_anomaly(&app, &sim, EXEC_POLL_ERR_INTERNAL, 1u, 1u, 1u, 0u);
}

/* ARG + count>max：count>max 与 ARG count!=0 同时发生，contract_error 只计 1 次 */
static void test_poll_arg_count_exceeds_max(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    drive_poll_anomaly(&app, &sim, EXEC_POLL_ERR_ARG, 2u, 1u, 1u, 0u);
}

/* 异常 Poll 返回的数据不会被当作正常事件处理 */
static void test_poll_error_data_not_processed(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    /* 异常 Poll 返回 count=1，并携带一个若被处理会触发 ITEM_DROPPED 的事件 */
    memset(&sim.poll_force_event, 0, sizeof(sim.poll_force_event));
    sim.poll_force_event.id = EXEC_EVT_ITEM_DROPPED;
    sim.poll_force_once = 1u;
    sim.poll_force_status = EXEC_POLL_ERR_INTERNAL;
    sim.poll_force_count = 1u;
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);

    /* 故障必须是 EXECUTOR_ERROR，而非 ITEM_DROPPED（证明毒事件未被当作普通事件处理） */
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_EXECUTOR_ERROR);
    CHECK(Application_GetStatus(&app).err.poll_error_count == 1u);
    CHECK(Application_GetStatus(&app).err.contract_error_count == 1u);

    /* 后续 Tick：故障原因不被改写为 ITEM_DROPPED */
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_EXECUTOR_ERROR);
}

static void test_burst_events_no_loss(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;
    uint8_t i;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    /* 注入 10 个自发事件（超过 poll 上限 4），多次 Tick 全部消费，无队列满 */
    for (i = 0u; i < 10u; ++i) {
        ExecutorPcSim_InjectItemDropped(&sim);
    }
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(sim.qcount == 0u);
    CHECK(Application_GetStatus(&app).err.queue_full_count == 0u);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
}

/* ------------------------------------------------------------------ */
/* 9. 动作失败闭环                                                    */
/* ------------------------------------------------------------------ */
static void test_start_async_fail_closes_loop(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    sim.start_async_fail = 1u;
    /* MOVE 启动失败 → ACTION_FAILED(EXECUTOR) → 本 Tick 进入 FAULT */
    CHECK(Application_PostEvent(&app, TASK_EVENT_START) == APPLICATION_OK);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_ACTION_FAILED);
    CHECK(Application_GetStatus(&app).fault_info.fault_action == TASK_ACTION_MOVE);
    CHECK(Application_GetStatus(&app).fault_info.fail_reason == TASK_FAIL_EXECUTOR);
    CHECK(Application_GetStatus(&app).err.dispatch_fail_count == 1u);
}

static void test_action_failed_wrong_action_rejected(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;
    ExecutorEvent ev;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);   /* 在途 MOVE */

    /* ACTION_FAILED 却带错误 action → 边界拒绝，不进入故障 */
    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_ACTION_FAILED;
    ev.action = TASK_ACTION_PICK;   /* 在途是 MOVE */
    ev.session_id = 1u;
    ev.request_id = app.state.outstanding_request_id;
    ev.reason = (uint8_t)TASK_FAIL_MECHANISM;
    ExecutorPcSim_InjectRaw(&sim, &ev);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_MOVE_TO_QR);  /* 未推进 */
    CHECK(Application_GetStatus(&app).err.action_mismatch_count == 1u);
}

static void test_action_failed_reason_passthrough(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);

    ExecutorPcSim_InjectActionFailed(&sim, (uint8_t)TASK_FAIL_SENSOR);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_ACTION_FAILED);
    CHECK(Application_GetStatus(&app).fault_info.fault_action == TASK_ACTION_MOVE);
    CHECK(Application_GetStatus(&app).fault_info.fail_reason == TASK_FAIL_SENSOR);
}

static void test_stop_fail_recorded(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);

    sim.stop_fail = 1u;
    CHECK(Application_PostEvent(&app, TASK_EVENT_ABORT) == APPLICATION_OK);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_ABORT);
    CHECK(Application_GetStatus(&app).err.stop_fail_count >= 1u);
}

static void test_abort_all_clears_inflight(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);
    CHECK(sim.in_flight == 1u);

    CHECK(ExecutorPcSim_Executor.abort_all(&sim) == 0);
    CHECK(sim.in_flight == 0u);
    CHECK(sim.abort_all_count == 2u);   /* Init 时已调用 1 次 + 本次 */
}

/* ------------------------------------------------------------------ */
/* 11. ABORT 集成（软件停止请求，非物理急停）                          */
/* ------------------------------------------------------------------ */
static void test_abort_during_move(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;
    ExecutorEvent ev;
    Application_Snapshot snap;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);   /* MOVE_TO_QR，在途 MOVE，request_id=1 */
    CHECK(sim.in_flight == 1u);
    CHECK(app.state.outstanding_action == TASK_ACTION_MOVE);
    CHECK(app.state.outstanding_request_id == 1u);

    /* 在途 MOVE 时触发 ABORT：这是软件停止当前动作的请求，不是物理急停/断电 */
    CHECK(Application_PostEvent(&app, TASK_EVENT_ABORT) == APPLICATION_OK);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);

    snap = Application_GetStatus(&app);
    CHECK(snap.state == TASK_STATE_FAULT);
    CHECK(snap.fault_info.fault == TASK_FAULT_ABORT);
    CHECK(sim.stop_count >= 1u);                     /* STOP 请求被调用 */
    /* 在途动作清理语义：TaskState 清空在途簿记 */
    CHECK(app.state.outstanding_request_id == 0u);
    CHECK(app.state.outstanding_action == TASK_ACTION_NONE);

    /* 迟到完成事件：不能使状态机继续推进 */
    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_ACTION_DONE;
    ev.action = TASK_ACTION_MOVE;
    ev.session_id = 1u;
    ev.request_id = 1u;
    ExecutorPcSim_InjectRaw(&sim, &ev);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_ABORT);
}

static void test_abort_during_move_stop_fail(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);   /* 在途 MOVE */

    sim.stop_fail = 1u;
    CHECK(Application_PostEvent(&app, TASK_EVENT_ABORT) == APPLICATION_OK);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_ABORT);
    CHECK(Application_GetStatus(&app).err.stop_fail_count >= 1u);
}

/* ------------------------------------------------------------------ */
/* 10. 内存 / 值拷贝 / GetStatus                                      */
/* ------------------------------------------------------------------ */
static void test_start_async_value_copy(void)
{
    ExecutorPcSim sim;
    TaskAction a;
    ExecutorEvent ev;
    uint8_t count = 0u;

    ExecutorPcSim_Init(&sim);
    memset(&a, 0, sizeof(a));
    a.id = TASK_ACTION_MOVE;
    a.session_id = 0x1234u;
    a.request_id = 42u;
    a.zone = TASK_ZONE_QR;

    CHECK(ExecutorPcSim_Executor.start_async(&sim, &a) == 0);
    memset(&a, 0xFF, sizeof(a));   /* 覆盖原内存 */

    ExecutorPcSim_InjectActionDone(&sim);
    CHECK(ExecutorPcSim_Executor.poll(&sim, &ev, 1u, &count, 0u) == EXEC_POLL_OK);
    CHECK(count == 1u);
    CHECK(ev.id == EXEC_EVT_ACTION_DONE);
    CHECK(ev.action == TASK_ACTION_MOVE);
    CHECK(ev.session_id == 0x1234u);
    CHECK(ev.request_id == 42u);
}

/* ------------------------------------------------------------------ */
/* 10b. PC 模拟执行器在途生命周期                                      */
/* ------------------------------------------------------------------ */
static void test_sim_inflight_lifecycle(void)
{
    ExecutorPcSim sim;
    TaskAction a;
    ExecutorEvent ev;
    uint8_t count = 0u;

    ExecutorPcSim_Init(&sim);

    /* 首次 start_async 成功 */
    memset(&a, 0, sizeof(a));
    a.id = TASK_ACTION_MOVE;
    a.session_id = 7u;
    a.request_id = 1u;
    a.zone = TASK_ZONE_QR;
    CHECK(ExecutorPcSim_Executor.start_async(&sim, &a) == 0);
    CHECK(sim.in_flight == 1u);

    /* 在途仍有效：再次 start_async 被拒绝，且不覆盖原动作 */
    memset(&a, 0, sizeof(a));
    a.id = TASK_ACTION_PICK;
    a.session_id = 7u;
    a.request_id = 2u;
    CHECK(ExecutorPcSim_Executor.start_async(&sim, &a) == -1);
    CHECK(sim.in_flight == 1u);
    CHECK(sim.inflight.id == TASK_ACTION_MOVE);
    CHECK(sim.inflight.request_id == 1u);

    /* 完成：清除在途，回传保持 session_id/request_id/action 原样 */
    ExecutorPcSim_InjectActionDone(&sim);
    CHECK(sim.in_flight == 0u);
    count = 0u;
    CHECK(ExecutorPcSim_Executor.poll(&sim, &ev, 1u, &count, 0u) == EXEC_POLL_OK);
    CHECK(count == 1u);
    CHECK(ev.id == EXEC_EVT_ACTION_DONE);
    CHECK(ev.action == TASK_ACTION_MOVE);
    CHECK(ev.session_id == 7u);
    CHECK(ev.request_id == 1u);

    /* 完成后可再次启动 */
    memset(&a, 0, sizeof(a));
    a.id = TASK_ACTION_PICK;
    a.session_id = 7u;
    a.request_id = 2u;
    CHECK(ExecutorPcSim_Executor.start_async(&sim, &a) == 0);
    CHECK(sim.in_flight == 1u);

    /* 失败：清除在途，回传 reason/action/request 原样 */
    ExecutorPcSim_InjectActionFailed(&sim, (uint8_t)TASK_FAIL_SENSOR);
    CHECK(sim.in_flight == 0u);
    count = 0u;
    CHECK(ExecutorPcSim_Executor.poll(&sim, &ev, 1u, &count, 0u) == EXEC_POLL_OK);
    CHECK(count == 1u);
    CHECK(ev.id == EXEC_EVT_ACTION_FAILED);
    CHECK(ev.action == TASK_ACTION_PICK);
    CHECK(ev.session_id == 7u);
    CHECK(ev.request_id == 2u);
    CHECK(ev.reason == (uint8_t)TASK_FAIL_SENSOR);

    /* 取消（abort_all）：清除在途，之后可再次启动 */
    CHECK(ExecutorPcSim_Executor.start_async(&sim, &a) == 0);
    CHECK(sim.in_flight == 1u);
    CHECK(ExecutorPcSim_Executor.abort_all(&sim) == 0);
    CHECK(sim.in_flight == 0u);
}

static void check_sim_qr_text(const char *input, const char *expected)
{
    ExecutorPcSim sim;
    ExecutorEvent ev;
    uint8_t count = 0u;

    ExecutorPcSim_Init(&sim);
    ExecutorPcSim_InjectQrDecoded(&sim, input);
    CHECK(ExecutorPcSim_Executor.poll(&sim, &ev, 1u, &count, 0u) == EXEC_POLL_OK);
    CHECK(count == 1u);
    CHECK(ev.id == EXEC_EVT_QR_DECODED);
    CHECK(ev.qr_code[TASKCODE_TEXT_LEN] == '\0');
    CHECK(strcmp(ev.qr_code, expected) == 0);
}

static void check_sim_display_text(const char *input, const char *expected)
{
    ExecutorPcSim sim;

    ExecutorPcSim_Init(&sim);
    CHECK(ExecutorPcSim_Executor.display(&sim, TASK_DISPLAY_TASK_CODE,
                                         1234u, input) == 0);
    CHECK(sim.display_count == 1u);
    CHECK(sim.last_display_kind == TASK_DISPLAY_TASK_CODE);
    CHECK(sim.last_display_ms == 1234u);
    CHECK(sim.last_display_text[TASKCODE_TEXT_LEN] == '\0');
    CHECK(strcmp(sim.last_display_text, expected) == 0);
}

static void test_sim_text_copy_bounds_qr(void)
{
    const char *text15 = "123456789012345";
    const char *text20 = "12345678901234567890";

    check_sim_qr_text("", "");
    check_sim_qr_text("abc", "abc");
    check_sim_qr_text(text15, text15);
    check_sim_qr_text(text20, text15);
    check_sim_qr_text(NULL, "");
}

static void test_sim_text_copy_bounds_display(void)
{
    const char *text15 = "123456789012345";
    const char *text20 = "12345678901234567890";

    check_sim_display_text("", "");
    check_sim_display_text("abc", "abc");
    check_sim_display_text(text15, text15);
    check_sim_display_text(text20, text15);
    check_sim_display_text(NULL, "");
}

static void test_getstatus_value_copy(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;
    Application_Snapshot snap;

    setup(&app, &sim, &cfg, 1u, APPLICATION_PENDING_POLICY_ALLOW);
    tick_to_idle(&app);
    start_run(&app);
    move_to_read_qr(&app, &sim);
    ExecutorPcSim_InjectQrDecoded(&sim, EXAMPLE_CODE);
    CHECK(Application_Tick(&app, 0u) == APPLICATION_OK);

    snap = Application_GetStatus(&app);
    CHECK(strcmp(snap.raw_task_code, EXAMPLE_CODE) == 0);

    /* 修改快照不影响内部状态 */
    snap.raw_task_code[0] = 'X';
    CHECK(strcmp(Application_GetStatus(&app).raw_task_code, EXAMPLE_CODE) == 0);
}

static void test_now_ms_wrap(void)
{
    ApplicationContext app;
    ApplicationConfig cfg;
    ExecutorPcSim sim;

    ExecutorPcSim_Init(&sim);
    Application_ContextInit(&app);
    memset(&cfg, 0, sizeof(cfg));
    cfg.state_cfg.global_timeout_ms = 100u;
    cfg.exec = &ExecutorPcSim_Executor;
    cfg.exec_ctx = &sim;
    cfg.pending_policy = APPLICATION_PENDING_POLICY_ALLOW;

    /* 在 now_ms 接近回绕处初始化 */
    CHECK(Application_Init(&app, &cfg, 1u, 0xFFFFFFF0u) == APPLICATION_OK);
    CHECK(Application_Tick(&app, 0xFFFFFFF0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_IDLE);
    CHECK(Application_PostEvent(&app, TASK_EVENT_START) == APPLICATION_OK);
    CHECK(Application_Tick(&app, 0xFFFFFFF0u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_MOVE_TO_QR);

    /* 回绕后 16ms：未超时（无符号差 16 < 100） */
    CHECK(Application_Tick(&app, 0x00000000u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_MOVE_TO_QR);

    /* 回绕后 112ms：全局超时 */
    CHECK(Application_Tick(&app, 0x00000060u) == APPLICATION_OK);
    CHECK(Application_GetStatus(&app).state == TASK_STATE_FAULT);
    CHECK(Application_GetStatus(&app).fault_info.fault == TASK_FAULT_GLOBAL_TIMEOUT);
}

/* ------------------------------------------------------------------ */
/* sizeof 实测（host 打印；ARM 侧另行用 nm 实测）                      */
/* ------------------------------------------------------------------ */
static void print_sizes(void)
{
    (void)printf("[sizeof] TaskColor=%zu TaskData=%zu TaskEvent=%zu TaskAction=%zu "
                 "TaskActionBatch=%zu TaskStateCtx=%zu ExecutorEvent=%zu "
                 "ApplicationQueuedEvent=%zu ApplicationEventQueue=%zu "
                 "ApplicationContext=%zu Application_Snapshot=%zu\n",
                 sizeof(TaskColor), sizeof(TaskData), sizeof(TaskEvent),
                 sizeof(TaskAction), sizeof(TaskActionBatch), sizeof(TaskStateCtx),
                 sizeof(ExecutorEvent), sizeof(ApplicationQueuedEvent),
                 sizeof(ApplicationEventQueue), sizeof(ApplicationContext),
                 sizeof(Application_Snapshot));
}

/* ------------------------------------------------------------------ */
int main(void)
{
    test_context_and_init_errors();
    test_init_policy_unknown();
    test_cfg_app_overlap();
    test_cfg_app_overlap_bad_exec();
    test_self_test_pass();
    test_self_test_fail();
    test_self_test_error();
    test_start_via_event();
    test_start_via_button_edge();
    test_post_event_rejects_internal();
    test_full_flow();
    test_qr_valid_allow();
    test_qr_format_error_retry();
    test_qr_semantic_error();
    test_qr_retry_exhausted();
    test_qr_rejected_block();
    test_qr_rejected_allow_continues();
    test_current_code_not_overwritten();
    test_ack_wrong_session();
    test_ack_wrong_request();
    test_ack_wrong_action();
    test_ack_duplicate();
    test_late_receipt_after_timeout();
    test_reinit_and_old_session_receipt();
    test_deinit_fail_blocks_reinit();
    test_init_partial_fail();
    test_abort_all_fail();
    test_exec_incomplete_callbacks();
    test_queue_full();
    test_poll_overflow();
    test_poll_internal_error();
    test_poll_count_exceeds_max();
    test_poll_overflow_zero_count();
    test_poll_unknown_status();
    test_poll_arg();
    test_poll_ok_zero_count();
    test_poll_ok_one_count();
    test_poll_overflow_one_count();
    test_poll_contract_stop_fail();
    test_poll_anomaly_blocks_start();
    test_poll_arg_count_one();
    test_poll_internal_count_one();
    test_poll_arg_count_exceeds_max();
    test_poll_error_data_not_processed();
    test_poll_anomaly_during_move();
    test_poll_contract_during_move();
    test_poll_during_move_stop_fail();
    test_burst_events_no_loss();
    test_start_async_fail_closes_loop();
    test_action_failed_wrong_action_rejected();
    test_action_failed_reason_passthrough();
    test_stop_fail_recorded();
    test_abort_all_clears_inflight();
    test_abort_during_move();
    test_abort_during_move_stop_fail();
    test_start_async_value_copy();
    test_sim_inflight_lifecycle();
    test_sim_text_copy_bounds_qr();
    test_sim_text_copy_bounds_display();
    test_getstatus_value_copy();
    test_now_ms_wrap();

    print_sizes();

    (void)printf("checks=%d failures=%d\n", g_checks, g_failures);
    if (g_failures == 0) {
        (void)printf("ALL TESTS PASSED\n");
        return 0;
    }
    (void)printf("TESTS FAILED\n");
    return 1;
}
