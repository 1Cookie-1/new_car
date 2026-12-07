/*
 * test_task_data.c
 *
 * TaskData 任务数据模型的独立 PC 单元测试。
 * 本测试使用主机 C 编译器独立构建，绝不进入 STM32 固件构建目标。
 */
#include <stdio.h>
#include <stddef.h>
#include <string.h>

#include "task_data.h"
#include "task_code.h"

/* ------------------------------------------------------------------ */
/* 极简测试框架：计数 + 断言，不引入第三方测试库。                    */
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

static int task_data_is_zero(const TaskData *td)
{
    return mem_all_byte(td, sizeof(*td), 0);
}

/* ------------------------------------------------------------------ */
/* 颜色映射                                                             */
/* ------------------------------------------------------------------ */
static void test_color_from_digit_valid(void)
{
    TaskColor c;

    c = (TaskColor)0xAB;
    CHECK(TaskColor_FromDigit(1u, &c) == TASK_COLOR_MAP_OK);
    CHECK(c == TASK_COLOR_RED);

    CHECK(TaskColor_FromDigit(2u, &c) == TASK_COLOR_MAP_OK);
    CHECK(c == TASK_COLOR_YELLOW);

    CHECK(TaskColor_FromDigit(3u, &c) == TASK_COLOR_MAP_OK);
    CHECK(c == TASK_COLOR_BLUE);

    CHECK(TaskColor_FromDigit(4u, &c) == TASK_COLOR_MAP_OK);
    CHECK(c == TASK_COLOR_GREEN);

    CHECK(TaskColor_FromDigit(5u, &c) == TASK_COLOR_MAP_OK);
    CHECK(c == TASK_COLOR_BLACK);

    CHECK(TaskColor_FromDigit(6u, &c) == TASK_COLOR_MAP_OK);
    CHECK(c == TASK_COLOR_LIGHT_BLUE);
}

static void test_color_from_digit_invalid(void)
{
    TaskColor c;

    c = (TaskColor)0xAB;   /* 哨兵：失败时 out 不应被写 */
    CHECK(TaskColor_FromDigit(0u, &c) == TASK_COLOR_MAP_ERR_INVALID_DIGIT);
    CHECK(c == (TaskColor)0xAB);

    CHECK(TaskColor_FromDigit(7u, &c) == TASK_COLOR_MAP_ERR_INVALID_DIGIT);
    CHECK(TaskColor_FromDigit(8u, &c) == TASK_COLOR_MAP_ERR_INVALID_DIGIT);
    CHECK(TaskColor_FromDigit(9u, &c) == TASK_COLOR_MAP_ERR_INVALID_DIGIT);
}

static void test_color_from_digit_null(void)
{
    CHECK(TaskColor_FromDigit(1u, NULL) == TASK_COLOR_MAP_ERR_NULL);
}

/* ------------------------------------------------------------------ */
/* TaskData_Build 成功路径                                              */
/* ------------------------------------------------------------------ */
static void test_build_success(void)
{
    TaskCode_ParseResult pr;
    TaskData td;

    /* 规则示例 156+123+516+231 */
    CHECK(TaskCode_Parse("156+123+516+231", 16u, &pr) == TASKCODE_PARSE_OK);
    CHECK(TaskData_Build(&pr, &td) == TASK_DATA_OK);

    /* 第一批颜色顺序：红、黑、浅蓝 */
    CHECK(td.first.colors[0] == TASK_COLOR_RED);
    CHECK(td.first.colors[1] == TASK_COLOR_BLACK);
    CHECK(td.first.colors[2] == TASK_COLOR_LIGHT_BLUE);
    /* 第一批位置：1、2、3 */
    CHECK(td.first.coarse_staging_pos[0] == 1u);
    CHECK(td.first.coarse_staging_pos[1] == 2u);
    CHECK(td.first.coarse_staging_pos[2] == 3u);
    /* 第二批颜色顺序：黑、红、浅蓝 */
    CHECK(td.second.colors[0] == TASK_COLOR_BLACK);
    CHECK(td.second.colors[1] == TASK_COLOR_RED);
    CHECK(td.second.colors[2] == TASK_COLOR_LIGHT_BLUE);
    /* 第二批位置：2、3、1 */
    CHECK(td.second.coarse_pos[0] == 2u);
    CHECK(td.second.coarse_pos[1] == 3u);
    CHECK(td.second.coarse_pos[2] == 1u);
}

static void test_build_all_six_colors(void)
{
    TaskCode_ParseResult pr;
    TaskData td;

    /* 组0 = 123（红黄蓝），组2 = 456（绿黑浅蓝），覆盖全部六色 */
    CHECK(TaskCode_Parse("123+111+456+222", 16u, &pr) == TASKCODE_PARSE_OK);
    CHECK(TaskData_Build(&pr, &td) == TASK_DATA_OK);

    CHECK(td.first.colors[0] == TASK_COLOR_RED);
    CHECK(td.first.colors[1] == TASK_COLOR_YELLOW);
    CHECK(td.first.colors[2] == TASK_COLOR_BLUE);
    CHECK(td.second.colors[0] == TASK_COLOR_GREEN);
    CHECK(td.second.colors[1] == TASK_COLOR_BLACK);
    CHECK(td.second.colors[2] == TASK_COLOR_LIGHT_BLUE);
}

/* ------------------------------------------------------------------ */
/* Build 内部校验与防御                                                  */
/* ------------------------------------------------------------------ */
static void test_build_validate_rejects_invalid_color(void)
{
    TaskCode_ParseResult pr;
    TaskData td;

    /* 组 0 = 106：颜色位 0 越界，Build 内部 Validate 拦截 */
    CHECK(TaskCode_Parse("106+123+516+231", 16u, &pr) == TASKCODE_PARSE_OK);
    CHECK(TaskData_Build(&pr, &td) == TASK_DATA_ERR_NOT_VALIDATED);

    /* 组 2 = 716：颜色位 7 越界 */
    CHECK(TaskCode_Parse("156+123+716+231", 16u, &pr) == TASKCODE_PARSE_OK);
    CHECK(TaskData_Build(&pr, &td) == TASK_DATA_ERR_NOT_VALIDATED);
}

static void test_build_reject_corrupted_result(void)
{
    TaskCode_ParseResult pr;
    TaskData td;

    /* 手工构造损坏对象：颜色合法，但位置组数字 > 9（走完整性检查） */
    memset(&pr, 0, sizeof(pr));
    pr.groups.digit[0][0] = 1u; pr.groups.digit[0][1] = 5u; pr.groups.digit[0][2] = 6u;
    pr.groups.digit[2][0] = 5u; pr.groups.digit[2][1] = 1u; pr.groups.digit[2][2] = 6u;
    pr.groups.digit[1][0] = 200u;   /* 损坏值 > 9 */

    CHECK(TaskData_Build(&pr, &td) == TASK_DATA_ERR_NOT_VALIDATED);
    CHECK(task_data_is_zero(&td));
}

static void test_build_failure_keeps_zero(void)
{
    TaskCode_ParseResult pr;
    TaskData td;

    /* NULL_INPUT：先清零再报错 */
    memset(&td, 0x5A, sizeof(td));
    CHECK(TaskData_Build(NULL, &td) == TASK_DATA_ERR_NULL_INPUT);
    CHECK(task_data_is_zero(&td));

    /* NOT_VALIDATED：清零 */
    CHECK(TaskCode_Parse("106+123+516+231", 16u, &pr) == TASKCODE_PARSE_OK);
    memset(&td, 0x5A, sizeof(td));
    CHECK(TaskData_Build(&pr, &td) == TASK_DATA_ERR_NOT_VALIDATED);
    CHECK(task_data_is_zero(&td));
}

/* ------------------------------------------------------------------ */
/* 位置编码原样保留                                                      */
/* ------------------------------------------------------------------ */
static void test_build_position_raw_preserved(void)
{
    TaskCode_ParseResult pr;
    TaskData td;

    /* 位置组含未确认值 0/7/8/9，应原样保留，不报错 */
    CHECK(TaskCode_Parse("156+078+234+789", 16u, &pr) == TASKCODE_PARSE_OK);
    CHECK(TaskData_Build(&pr, &td) == TASK_DATA_OK);

    CHECK(td.first.coarse_staging_pos[0] == 0u);
    CHECK(td.first.coarse_staging_pos[1] == 7u);
    CHECK(td.first.coarse_staging_pos[2] == 8u);
    CHECK(td.second.coarse_pos[0] == 7u);
    CHECK(td.second.coarse_pos[1] == 8u);
    CHECK(td.second.coarse_pos[2] == 9u);
}

static void test_build_position_repeat_preserved(void)
{
    TaskCode_ParseResult pr;
    TaskData td;

    /* 位置重复 111 / 222：不擅自去重 */
    CHECK(TaskCode_Parse("156+111+234+222", 16u, &pr) == TASKCODE_PARSE_OK);
    CHECK(TaskData_Build(&pr, &td) == TASK_DATA_OK);

    CHECK(td.first.coarse_staging_pos[0] == 1u);
    CHECK(td.first.coarse_staging_pos[1] == 1u);
    CHECK(td.first.coarse_staging_pos[2] == 1u);
    CHECK(td.second.coarse_pos[0] == 2u);
    CHECK(td.second.coarse_pos[1] == 2u);
    CHECK(td.second.coarse_pos[2] == 2u);
}

/* ------------------------------------------------------------------ */
/* 两批数据不串位                                                        */
/* ------------------------------------------------------------------ */
static void test_build_no_cross_batch_mix(void)
{
    TaskCode_ParseResult pr;
    TaskData td;

    /* 组0=123 组2=456（颜色完全不同）；组1=654 组3=321（位置完全不同） */
    CHECK(TaskCode_Parse("123+654+456+321", 16u, &pr) == TASKCODE_PARSE_OK);
    CHECK(TaskData_Build(&pr, &td) == TASK_DATA_OK);

    /* 第一批颜色必须来自组 0，不是组 2 */
    CHECK(td.first.colors[0] == TASK_COLOR_RED);
    CHECK(td.first.colors[1] == TASK_COLOR_YELLOW);
    CHECK(td.first.colors[2] == TASK_COLOR_BLUE);
    /* 第二批颜色必须来自组 2，不是组 0 */
    CHECK(td.second.colors[0] == TASK_COLOR_GREEN);
    CHECK(td.second.colors[1] == TASK_COLOR_BLACK);
    CHECK(td.second.colors[2] == TASK_COLOR_LIGHT_BLUE);

    /* 第一批位置必须来自组 1，不是组 3 */
    CHECK(td.first.coarse_staging_pos[0] == 6u);
    CHECK(td.first.coarse_staging_pos[1] == 5u);
    CHECK(td.first.coarse_staging_pos[2] == 4u);
    /* 第二批位置必须来自组 3，不是组 1 */
    CHECK(td.second.coarse_pos[0] == 3u);
    CHECK(td.second.coarse_pos[1] == 2u);
    CHECK(td.second.coarse_pos[2] == 1u);
}

/* ------------------------------------------------------------------ */
/* 空指针                                                               */
/* ------------------------------------------------------------------ */
static void test_build_null(void)
{
    TaskCode_ParseResult pr;
    TaskData td;

    CHECK(TaskCode_Parse("156+123+516+231", 16u, &pr) == TASKCODE_PARSE_OK);

    /* td == NULL → NULL_OUTPUT */
    CHECK(TaskData_Build(&pr, NULL) == TASK_DATA_ERR_NULL_OUTPUT);

    /* parsed == NULL（td 非空）→ NULL_INPUT，td 全零 */
    memset(&td, 0x5A, sizeof(td));
    CHECK(TaskData_Build(NULL, &td) == TASK_DATA_ERR_NULL_INPUT);
    CHECK(task_data_is_zero(&td));
}

/* ------------------------------------------------------------------ */
/* 初始化                                                               */
/* ------------------------------------------------------------------ */
static void test_init(void)
{
    TaskData td;

    /* NULL：直接返回，不崩溃、不操作 */
    TaskData_Init(NULL);

    /* 非 NULL：整体清零 */
    memset(&td, 0x5A, sizeof(td));
    TaskData_Init(&td);
    CHECK(task_data_is_zero(&td));
    CHECK(td.first.colors[0] == 0u);         /* 0 不是合法颜色，表示未构建 */
    CHECK(td.second.coarse_pos[0] == 0u);
}

/* ------------------------------------------------------------------ */
int main(void)
{
    test_color_from_digit_valid();
    test_color_from_digit_invalid();
    test_color_from_digit_null();
    test_build_success();
    test_build_all_six_colors();
    test_build_validate_rejects_invalid_color();
    test_build_reject_corrupted_result();
    test_build_failure_keeps_zero();
    test_build_position_raw_preserved();
    test_build_position_repeat_preserved();
    test_build_no_cross_batch_mix();
    test_build_null();
    test_init();

    (void)printf("checks=%d failures=%d\n", g_checks, g_failures);
    if (g_failures == 0) {
        (void)printf("ALL TESTS PASSED\n");
        return 0;
    }
    (void)printf("TESTS FAILED\n");
    return 1;
}
