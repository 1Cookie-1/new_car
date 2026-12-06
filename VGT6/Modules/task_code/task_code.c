/*
 * task_code.c
 *
 * 任务码解析与校验模块实现。详见 task_code.h 的接口契约。
 */
#include "task_code.h"

#include <string.h>   /* memset, memcpy */

/* -------------------------------------------------------------------------
 * 重叠检测：判定区间 [a, a+alen) 与 [b, b+blen) 是否相交。
 *
 * 平台假设：
 *   - uintptr_t 存在且能完整表示指针值（C99 起；ARM GCC 与主机 GCC 均提供）。
 *   - 地址减法不溢出（真实地址空间中成立）。
 *
 * 实现说明：
 *   - 对指向不同对象的指针做 <、> 关系比较是未定义行为，故转换为 uintptr_t 整数比较。
 *   - 用减法判相交，避免 base + len 加法溢出。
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
        return (ub - ua) < alen;  /* b 起点落在 [a, a+alen) 内 */
    }
    return (ua - ub) < blen;      /* a 起点落在 [b, b+blen) 内 */
}

TaskCode_ParseStatus TaskCode_Parse(const char *text, size_t text_capacity,
                                    TaskCode_ParseResult *result)
{
    size_t i;

    if (result == NULL) {
        return TASKCODE_PARSE_ERR_NULL_RESULT;
    }
    if (text == NULL) {
        return TASKCODE_PARSE_ERR_NULL_TEXT;
    }
    if (text_capacity < TASKCODE_TEXT_BUF_LEN) {
        return TASKCODE_PARSE_ERR_CAPACITY;
    }
    if (ranges_overlap(text, TASKCODE_TEXT_BUF_LEN, result, sizeof(*result))) {
        return TASKCODE_PARSE_ERR_OVERLAP;
    }

    memset(result, 0, sizeof(*result));

    /* 长度检查：text[0..14] 不得提前出现 '\0'，text[15] 必须为 '\0'。 */
    for (i = 0; i < TASKCODE_TEXT_LEN; ++i) {
        if (text[i] == '\0') {
            return TASKCODE_PARSE_ERR_LENGTH;
        }
    }
    if (text[TASKCODE_TEXT_LEN] != '\0') {
        return TASKCODE_PARSE_ERR_LENGTH;
    }

    /* 分隔符与数字检查：text[3]、text[7]、text[11] 为 '+'，其余 12 位为数字。 */
    for (i = 0; i < TASKCODE_TEXT_LEN; ++i) {
        if (i == 3u || i == 7u || i == 11u) {
            if (text[i] != '+') {
                return TASKCODE_PARSE_ERR_SEPARATOR;
            }
        } else if (text[i] < '0' || text[i] > '9') {
            return TASKCODE_PARSE_ERR_NON_DIGIT;
        }
    }

    /* 原始任务码副本（含 '\0'，共 16 字节）。 */
    memcpy(result->raw, text, TASKCODE_TEXT_BUF_LEN);

    /* 四组 × 三位数字。位置 3/7/11 为分隔符，其余按 i/4 分组、i%4 定位。 */
    for (i = 0; i < TASKCODE_TEXT_LEN; ++i) {
        size_t group;
        size_t digit;

        if (i == 3u || i == 7u || i == 11u) {
            continue;
        }
        group = i / 4u;
        digit = i % 4u;
        result->groups.digit[group][digit] = (TaskCode_Digit)(text[i] - '0');
    }

    return TASKCODE_PARSE_OK;
}

TaskCode_ValidateReport TaskCode_Validate(const TaskCode_ParseResult *parsed)
{
    TaskCode_ValidateReport rep;
    size_t g;
    size_t d;

    rep.status = TASKCODE_VALIDATE_OK;
    rep.first_error.error_type = TASKCODE_SEM_ERR_NONE;
    rep.first_error.group_index = 0u;
    rep.first_error.digit_index = 0u;
    rep.first_error.actual_value = 0u;
    rep.pending = TASKCODE_PENDING_RULES_MASK;

    if (parsed == NULL) {
        rep.status = TASKCODE_VALIDATE_ERR_NULL_INPUT;
        return rep;
    }

    /* 数字完整性：任一数字 > 9 视为解析对象损坏。 */
    for (g = 0; g < TASKCODE_GROUP_COUNT; ++g) {
        for (d = 0; d < TASKCODE_GROUP_LEN; ++d) {
            if (parsed->groups.digit[g][d] > 9u) {
                rep.status = TASKCODE_VALIDATE_ERR_INTEGRITY;
                return rep;
            }
        }
    }

    /* 颜色校验：组 0（第一批）先，组 2（第二批）后；位置组 1、3 跳过。 */
    for (g = 0; g < TASKCODE_GROUP_COUNT; ++g) {
        TaskCode_Digit v0;
        TaskCode_Digit v1;
        TaskCode_Digit v2;

        if (g != 0u && g != 2u) {
            continue;
        }

        /* 范围 [1,6]（左→右）。 */
        for (d = 0; d < TASKCODE_GROUP_LEN; ++d) {
            TaskCode_Digit v = parsed->groups.digit[g][d];
            if (v < 1u || v > 6u) {
                rep.status = TASKCODE_VALIDATE_ERR_SEMANTIC;
                rep.first_error.error_type = TASKCODE_SEM_ERR_COLOR_OUT_OF_RANGE;
                rep.first_error.group_index = (uint8_t)g;
                rep.first_error.digit_index = (uint8_t)d;
                rep.first_error.actual_value = v;
                return rep;
            }
        }

        /* 去重（左→右，首个重复：重复值在其第二次出现处报告）。 */
        v0 = parsed->groups.digit[g][0];
        v1 = parsed->groups.digit[g][1];
        v2 = parsed->groups.digit[g][2];
        if (v1 == v0) {
            rep.status = TASKCODE_VALIDATE_ERR_SEMANTIC;
            rep.first_error.error_type = TASKCODE_SEM_ERR_COLOR_DUPLICATE;
            rep.first_error.group_index = (uint8_t)g;
            rep.first_error.digit_index = 1u;
            rep.first_error.actual_value = v1;
            return rep;
        }
        if (v2 == v0 || v2 == v1) {
            rep.status = TASKCODE_VALIDATE_ERR_SEMANTIC;
            rep.first_error.error_type = TASKCODE_SEM_ERR_COLOR_DUPLICATE;
            rep.first_error.group_index = (uint8_t)g;
            rep.first_error.digit_index = 2u;
            rep.first_error.actual_value = v2;
            return rep;
        }
    }

    return rep;
}
