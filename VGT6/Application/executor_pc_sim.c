/*
 * executor_pc_sim.c
 *
 * PC 模拟执行器实现。详见 executor_pc_sim.h。
 * 本文件仅用于 PC 软件测试，不进入 MCU 固件构建目标。
 */
#include "executor_pc_sim.h"

#include <string.h>   /* memset */

/*
 * 有界字符串复制：目标缓冲区保证以 '\0' 结尾，最多复制 dst_size-1 个字符。
 * 源参数必须是以 '\0' 结尾的有效 C 字符串；NULL 被视为空字符串。
 */
static void sim_copy_text(char *dst, size_t dst_size, const char *src)
{
    size_t i;

    if (dst == NULL || dst_size == 0u) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    for (i = 0u; i < (dst_size - 1u) && src[i] != '\0'; ++i) {
        dst[i] = src[i];
    }
    dst[i] = '\0';
}

/* -------------------------------------------------------------------------
 * 内部队列（执行器侧事件暂存）
 */
static int sim_q_full(const ExecutorPcSim *s)
{
    return s->qcount >= SIM_EVENT_QUEUE_LEN;
}

static void sim_q_push(ExecutorPcSim *s, const ExecutorEvent *ev)
{
    if (sim_q_full(s)) {
        return;   /* 测试脚本不应溢出；溢出即静默丢弃（仅测试替身行为） */
    }
    s->queue[s->qtail] = *ev;
    s->qtail = (uint8_t)((s->qtail + 1u) % SIM_EVENT_QUEUE_LEN);
    s->qcount++;
}

/* 清除在途动作簿记（完成/失败/取消后调用） */
static void sim_clear_inflight(ExecutorPcSim *s)
{
    s->in_flight = 0;
    memset(&s->inflight, 0, sizeof(s->inflight));
}

/* -------------------------------------------------------------------------
 * 回调实现
 */
static int sim_init(void *ctx)
{
    ExecutorPcSim *s = (ExecutorPcSim *)ctx;
    if (s == NULL) {
        return -1;
    }
    if (s->init_fail) {
        return -1;
    }
    s->inited = 1;
    return 0;
}

static int sim_deinit(void *ctx)
{
    ExecutorPcSim *s = (ExecutorPcSim *)ctx;
    if (s == NULL) {
        return -1;
    }
    if (s->deinit_fail) {
        return -1;
    }
    s->inited = 0;
    sim_clear_inflight(s);
    s->qhead = 0;
    s->qtail = 0;
    s->qcount = 0;
    return 0;
}

static ExecSelfTestResult sim_self_test(void *ctx)
{
    ExecutorPcSim *s = (ExecutorPcSim *)ctx;
    if (s == NULL) {
        return EXEC_SELF_TEST_ERROR;
    }
    return s->self_test_result;
}

static int sim_start_async(void *ctx, const TaskAction *a)
{
    ExecutorPcSim *s = (ExecutorPcSim *)ctx;
    if (s == NULL || a == NULL) {
        return -1;
    }
    if (s->start_async_fail) {
        return -1;
    }
    /* 在途动作仍有效：拒绝覆盖，而非无条件覆写 */
    if (s->in_flight) {
        return -1;
    }
    s->inflight = *a;          /* 完整值拷贝，不引用 a */
    s->last_started = *a;
    s->in_flight = 1;
    s->start_async_count++;
    return 0;
}

static int sim_stop(void *ctx)
{
    ExecutorPcSim *s = (ExecutorPcSim *)ctx;
    if (s == NULL) {
        return -1;
    }
    if (s->stop_fail) {
        return -1;
    }
    s->stop_count++;
    return 0;
}

static int sim_display(void *ctx, TaskDisplayKind kind, uint32_t ms, const char *text)
{
    ExecutorPcSim *s = (ExecutorPcSim *)ctx;
    if (s == NULL) {
        return -1;
    }
    if (s->display_fail) {
        return -1;
    }
    s->last_display_kind = kind;
    s->last_display_ms = ms;
    sim_copy_text(s->last_display_text, sizeof(s->last_display_text), text);
    s->display_count++;
    return 0;
}

static ExecutorPollStatus sim_poll(void *ctx, ExecutorEvent *out, uint8_t max,
                                   uint8_t *count, uint32_t now_ms)
{
    ExecutorPcSim *s = (ExecutorPcSim *)ctx;
    uint8_t delivered;

    (void)now_ms;
    if (s == NULL || out == NULL || count == NULL || max == 0u) {
        return EXEC_POLL_ERR_ARG;
    }
    *count = 0u;
    if (s->poll_force_once) {
        s->poll_force_once = 0;
        memset(out, 0, sizeof(*out));   /* 防御：交付路径不读未初始化事件 */
        if (s->poll_force_count > 0u) {
            out[0] = s->poll_force_event;   /* 交付脚本指定的事件载荷 */
        }
        *count = s->poll_force_count;
        return s->poll_force_status;
    }
    if (s->poll_internal_error) {
        s->poll_internal_error = 0;
        return EXEC_POLL_ERR_INTERNAL;
    }
    if (s->qcount == 0u) {
        return EXEC_POLL_OK;
    }
    delivered = 0u;
    while (s->qcount > 0u && delivered < max) {
        out[delivered] = s->queue[s->qhead];
        s->qhead = (uint8_t)((s->qhead + 1u) % SIM_EVENT_QUEUE_LEN);
        s->qcount--;
        delivered++;
    }
    *count = delivered;
    if (s->qcount > 0u) {
        return EXEC_POLL_ERR_OVERFLOW;
    }
    return EXEC_POLL_OK;
}

static uint8_t sim_read_start_request(void *ctx)
{
    ExecutorPcSim *s = (ExecutorPcSim *)ctx;
    if (s == NULL) {
        return 0u;
    }
    return s->start_request;
}

static int sim_abort_all(void *ctx)
{
    ExecutorPcSim *s = (ExecutorPcSim *)ctx;
    if (s == NULL) {
        return -1;
    }
    if (s->abort_all_fail) {
        return -1;
    }
    sim_clear_inflight(s);
    s->abort_all_count++;
    return 0;
}

const ApplicationExecutor ExecutorPcSim_Executor = {
    sim_init,
    sim_deinit,
    sim_self_test,
    sim_start_async,
    sim_stop,
    sim_display,
    sim_poll,
    sim_read_start_request,
    sim_abort_all,
};

/* -------------------------------------------------------------------------
 * 公开脚本接口
 */
void ExecutorPcSim_Init(ExecutorPcSim *sim)
{
    if (sim == NULL) {
        return;
    }
    memset(sim, 0, sizeof(*sim));
    sim->self_test_result = EXEC_SELF_TEST_PASS;   /* 默认自检通过，测试可覆盖 */
}

void ExecutorPcSim_InjectRaw(ExecutorPcSim *sim, const ExecutorEvent *ev)
{
    if (sim == NULL || ev == NULL) {
        return;
    }
    sim_q_push(sim, ev);
}

void ExecutorPcSim_InjectActionDone(ExecutorPcSim *sim)
{
    ExecutorEvent ev;
    if (sim == NULL) {
        return;
    }
    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_ACTION_DONE;
    ev.action = sim->inflight.id;
    ev.session_id = sim->inflight.session_id;
    ev.request_id = sim->inflight.request_id;
    sim_q_push(sim, &ev);
    sim_clear_inflight(sim);   /* 完成：清除在途簿记 */
}

void ExecutorPcSim_InjectActionFailed(ExecutorPcSim *sim, uint8_t reason)
{
    ExecutorEvent ev;
    if (sim == NULL) {
        return;
    }
    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_ACTION_FAILED;
    ev.action = sim->inflight.id;
    ev.session_id = sim->inflight.session_id;
    ev.request_id = sim->inflight.request_id;
    ev.reason = reason;
    sim_q_push(sim, &ev);
    sim_clear_inflight(sim);   /* 失败：清除在途簿记 */
}

void ExecutorPcSim_InjectQrDecoded(ExecutorPcSim *sim, const char *code)
{
    ExecutorEvent ev;
    if (sim == NULL) {
        return;
    }
    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_QR_DECODED;
    ev.action = sim->inflight.id;
    ev.session_id = sim->inflight.session_id;
    ev.request_id = sim->inflight.request_id;
    sim_copy_text(ev.qr_code, sizeof(ev.qr_code), code);
    sim_q_push(sim, &ev);
    sim_clear_inflight(sim);   /* READ_QR 完成：清除在途簿记 */
}

void ExecutorPcSim_InjectQrFailed(ExecutorPcSim *sim)
{
    ExecutorEvent ev;
    if (sim == NULL) {
        return;
    }
    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_QR_FAILED;
    ev.action = sim->inflight.id;
    ev.session_id = sim->inflight.session_id;
    ev.request_id = sim->inflight.request_id;
    sim_q_push(sim, &ev);
    sim_clear_inflight(sim);   /* READ_QR 失败：清除在途簿记 */
}

void ExecutorPcSim_InjectItemDropped(ExecutorPcSim *sim)
{
    ExecutorEvent ev;
    if (sim == NULL) {
        return;
    }
    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_ITEM_DROPPED;
    sim_q_push(sim, &ev);
}

void ExecutorPcSim_InjectAbort(ExecutorPcSim *sim)
{
    ExecutorEvent ev;
    if (sim == NULL) {
        return;
    }
    memset(&ev, 0, sizeof(ev));
    ev.id = EXEC_EVT_ABORT;
    sim_q_push(sim, &ev);
}
