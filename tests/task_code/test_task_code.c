/*
 * test_task_code.c
 *
 * 任务码解析与校验模块的独立 PC 单元测试。
 * 本测试使用主机 C 编译器独立构建，绝不进入 STM32 固件构建目标。
 */
#include <stdio.h>
#include <stddef.h>
#include <string.h>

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

static int result_is_zero(const TaskCode_ParseResult *r)
{
    return mem_all_byte(r, sizeof(*r), 0);
}

static int result_is_byte(const TaskCode_ParseResult *r, unsigned char b)
{
    return mem_all_byte(r, sizeof(*r), b);
}

/* ------------------------------------------------------------------ */
/* 测试用例                                                            */
/* ------------------------------------------------------------------ */
static void test_normal_parse(void)
{
    TaskCode_ParseResult r;
    TaskCode_ParseStatus ps;
    TaskCode_ValidateReport rep;

    ps = TaskCode_Parse("156+123+516+231", 16u, &r);
    CHECK(ps == TASKCODE_PARSE_OK);

    CHECK(strcmp(r.raw, "156+123+516+231") == 0);

    /* 组 0（第一批颜色） */
    CHECK(r.groups.digit[0][0] == 1u);
    CHECK(r.groups.digit[0][1] == 5u);
    CHECK(r.groups.digit[0][2] == 6u);
    /* 组 1（第一批位置） */
    CHECK(r.groups.digit[1][0] == 1u);
    CHECK(r.groups.digit[1][1] == 2u);
    CHECK(r.groups.digit[1][2] == 3u);
    /* 组 2（第二批颜色） */
    CHECK(r.groups.digit[2][0] == 5u);
    CHECK(r.groups.digit[2][1] == 1u);
    CHECK(r.groups.digit[2][2] == 6u);
    /* 组 3（第二批位置） */
    CHECK(r.groups.digit[3][0] == 2u);
    CHECK(r.groups.digit[3][1] == 3u);
    CHECK(r.groups.digit[3][2] == 1u);

    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_OK);
}

static void test_null_pointers(void)
{
    TaskCode_ParseResult r;
    TaskCode_ValidateReport rep;

    /* text 为空 */
    CHECK(TaskCode_Parse(NULL, 16u, &r) == TASKCODE_PARSE_ERR_NULL_TEXT);
    /* result 为空 */
    CHECK(TaskCode_Parse("156+123+516+231", 16u, NULL) == TASKCODE_PARSE_ERR_NULL_RESULT);

    /* Validate 入参为空 */
    rep = TaskCode_Validate(NULL);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_NULL_INPUT);
    CHECK(rep.pending == TASKCODE_PENDING_RULES_MASK);
}

static void test_capacity(void)
{
    TaskCode_ParseResult r;

    CHECK(TaskCode_Parse("156+123+516+231", 15u, &r) == TASKCODE_PARSE_ERR_CAPACITY);
    CHECK(TaskCode_Parse("156+123+516+231", 0u, &r) == TASKCODE_PARSE_ERR_CAPACITY);
}

static void test_parse_check_order(void)
{
    TaskCode_ParseResult r;

    /* result 与 text 同时为 NULL：result 最先检查，报 NULL_RESULT */
    CHECK(TaskCode_Parse(NULL, 16u, NULL) == TASKCODE_PARSE_ERR_NULL_RESULT);

    /* text 为 NULL 且 capacity 不足：text 检查先于 capacity，报 NULL_TEXT */
    CHECK(TaskCode_Parse(NULL, 0u, &r) == TASKCODE_PARSE_ERR_NULL_TEXT);

    /* capacity 不足且 text 与 result 重叠：capacity 检查先于 overlap，报 CAPACITY，
     * 且 result 保持原样（CAPACITY 在清零 result 之前返回）。 */
    memset(&r, 0x5A, sizeof(r));
    CHECK(TaskCode_Parse((const char *)&r, 15u, &r) == TASKCODE_PARSE_ERR_CAPACITY);
    CHECK(result_is_byte(&r, 0x5A));
}

static void test_length_error(void)
{
    TaskCode_ParseResult r;
    char s1[16];
    char s2[17];

    /* text[2] 提前出现 '\0'（内容过短） */
    memset(s1, 'x', sizeof(s1));
    s1[0] = '1';
    s1[1] = '5';
    s1[2] = '\0';
    s1[15] = '\0';
    CHECK(TaskCode_Parse(s1, 16u, &r) == TASKCODE_PARSE_ERR_LENGTH);

    /* text[15] != '\0'（内容超长：16 个字符） */
    memset(s2, 0, sizeof(s2));
    memcpy(s2, "156+123+516+2311", 16u); /* 16 个字符，无结尾 '\0' 于 index15 */
    CHECK(TaskCode_Parse(s2, 16u, &r) == TASKCODE_PARSE_ERR_LENGTH);
}

static void test_separator_error(void)
{
    TaskCode_ParseResult r;

    CHECK(TaskCode_Parse("156-123+516+231", 16u, &r) == TASKCODE_PARSE_ERR_SEPARATOR);
    CHECK(TaskCode_Parse("156+123-516+231", 16u, &r) == TASKCODE_PARSE_ERR_SEPARATOR);
    CHECK(TaskCode_Parse("156+123+516-231", 16u, &r) == TASKCODE_PARSE_ERR_SEPARATOR);
}

static void test_non_digit(void)
{
    TaskCode_ParseResult r;

    CHECK(TaskCode_Parse("15A+123+516+231", 16u, &r) == TASKCODE_PARSE_ERR_NON_DIGIT);
    CHECK(TaskCode_Parse("156+12x+516+231", 16u, &r) == TASKCODE_PARSE_ERR_NON_DIGIT);
}

static void test_ascii_digit_boundary(void)
{
    TaskCode_ParseResult r;
    char s1[16];
    char s2[16];

    /* '/'（0x2F，恰在 '0' 之下）应报非数字 */
    memcpy(s1, "156+123+516+231", 15u);
    s1[0] = '/';
    s1[15] = '\0';
    CHECK(TaskCode_Parse(s1, 16u, &r) == TASKCODE_PARSE_ERR_NON_DIGIT);

    /* ':'（0x3A，恰在 '9' 之上）应报非数字 */
    memcpy(s2, "156+123+516+231", 15u);
    s2[0] = ':';
    s2[15] = '\0';
    CHECK(TaskCode_Parse(s2, 16u, &r) == TASKCODE_PARSE_ERR_NON_DIGIT);
}

static void test_color_out_of_range(void)
{
    TaskCode_ParseResult r;
    TaskCode_ValidateReport rep;

    /* 组 0 出现 0 */
    CHECK(TaskCode_Parse("106+123+516+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_SEMANTIC);
    CHECK(rep.first_error.error_type == TASKCODE_SEM_ERR_COLOR_OUT_OF_RANGE);
    CHECK(rep.first_error.group_index == 0u);
    CHECK(rep.first_error.digit_index == 1u);
    CHECK(rep.first_error.actual_value == 0u);

    /* 组 2 出现 7 */
    CHECK(TaskCode_Parse("156+123+716+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_SEMANTIC);
    CHECK(rep.first_error.error_type == TASKCODE_SEM_ERR_COLOR_OUT_OF_RANGE);
    CHECK(rep.first_error.group_index == 2u);
    CHECK(rep.first_error.digit_index == 0u);
    CHECK(rep.first_error.actual_value == 7u);
}

static void test_color_boundaries(void)
{
    TaskCode_ParseResult r;
    TaskCode_ValidateReport rep;

    /* 颜色下界 1 与上界 6 均合法 */
    CHECK(TaskCode_Parse("126+123+345+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_OK);

    /* 上界之外的 8 报颜色越界 */
    CHECK(TaskCode_Parse("128+123+345+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_SEMANTIC);
    CHECK(rep.first_error.error_type == TASKCODE_SEM_ERR_COLOR_OUT_OF_RANGE);
    CHECK(rep.first_error.group_index == 0u);
    CHECK(rep.first_error.digit_index == 2u);
    CHECK(rep.first_error.actual_value == 8u);

    /* 上界之外的 9 报颜色越界 */
    CHECK(TaskCode_Parse("129+123+345+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_SEMANTIC);
    CHECK(rep.first_error.error_type == TASKCODE_SEM_ERR_COLOR_OUT_OF_RANGE);
    CHECK(rep.first_error.group_index == 0u);
    CHECK(rep.first_error.digit_index == 2u);
    CHECK(rep.first_error.actual_value == 9u);

    /* 位置组中的 8/9 不应被当作颜色越界 */
    CHECK(TaskCode_Parse("156+898+516+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_OK);
}

static void test_color_duplicate(void)
{
    TaskCode_ParseResult r;
    TaskCode_ValidateReport rep;

    /* 组 0 = 116：第二位重复 */
    CHECK(TaskCode_Parse("116+123+516+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_SEMANTIC);
    CHECK(rep.first_error.error_type == TASKCODE_SEM_ERR_COLOR_DUPLICATE);
    CHECK(rep.first_error.group_index == 0u);
    CHECK(rep.first_error.digit_index == 1u);
    CHECK(rep.first_error.actual_value == 1u);

    /* 组 2 = 616：第三位与第一位重复（重复值在第二次出现处报告） */
    CHECK(TaskCode_Parse("156+123+616+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_SEMANTIC);
    CHECK(rep.first_error.error_type == TASKCODE_SEM_ERR_COLOR_DUPLICATE);
    CHECK(rep.first_error.group_index == 2u);
    CHECK(rep.first_error.digit_index == 2u);
    CHECK(rep.first_error.actual_value == 6u);
}

static void test_color_duplicate_third_vs_second(void)
{
    TaskCode_ParseResult r;
    TaskCode_ValidateReport rep;

    /* 第三个颜色与第二个颜色重复（v2 == v1 分支）：
     * 按接口约定在重复值第二次出现处（digit_index=2）报告。 */
    CHECK(TaskCode_Parse("166+123+516+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_SEMANTIC);
    CHECK(rep.first_error.error_type == TASKCODE_SEM_ERR_COLOR_DUPLICATE);
    CHECK(rep.first_error.group_index == 0u);
    CHECK(rep.first_error.digit_index == 2u);
    CHECK(rep.first_error.actual_value == 6u);
}

static void test_error_priority(void)
{
    TaskCode_ParseResult r;
    TaskCode_ValidateReport rep;

    /* 组 0 重复 + 组 2 越界：应报组 0 的去重错误 */
    CHECK(TaskCode_Parse("116+123+716+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_SEMANTIC);
    CHECK(rep.first_error.error_type == TASKCODE_SEM_ERR_COLOR_DUPLICATE);
    CHECK(rep.first_error.group_index == 0u);

    /* 组 0 越界 + 组 2 越界：应报组 0 的越界错误 */
    CHECK(TaskCode_Parse("106+123+716+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_SEMANTIC);
    CHECK(rep.first_error.error_type == TASKCODE_SEM_ERR_COLOR_OUT_OF_RANGE);
    CHECK(rep.first_error.group_index == 0u);

    /* 同批内范围检查先于去重：组 0 = 110，第 3 位 0 越界（而非去重） */
    CHECK(TaskCode_Parse("110+123+516+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_SEMANTIC);
    CHECK(rep.first_error.error_type == TASKCODE_SEM_ERR_COLOR_OUT_OF_RANGE);
    CHECK(rep.first_error.digit_index == 2u);
    CHECK(rep.first_error.actual_value == 0u);
}

static void test_validate_integrity_priority(void)
{
    TaskCode_ParseResult r;
    TaskCode_ValidateReport rep;

    /* 颜色组存在越界值（0，本应报语义错误），位置组存在损坏值（10，>9）：
     * 数字完整性检查先于语义检查，必须报 INTEGRITY。 */
    memset(&r, 0, sizeof(r));
    r.groups.digit[0][0] = 0u;   /* 颜色越界 */
    r.groups.digit[1][2] = 10u;  /* 位置组损坏 >9 */
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_INTEGRITY);
    CHECK(rep.pending == TASKCODE_PENDING_RULES_MASK);
}

static void test_position_not_validated(void)
{
    TaskCode_ParseResult r;
    TaskCode_ValidateReport rep;

    /* 位置组含 7/8/9 与 0：范围待确认，不报语义错误 */
    CHECK(TaskCode_Parse("156+789+516+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_OK);

    CHECK(TaskCode_Parse("156+123+516+999", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_OK);

    /* 位置组重复也不报错（位置重复规则待确认） */
    CHECK(TaskCode_Parse("156+111+516+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_OK);
}

static void test_integrity(void)
{
    TaskCode_ParseResult r;
    TaskCode_ValidateReport rep;

    memset(&r, 0, sizeof(r));
    r.groups.digit[1][0] = 10u; /* 数字值 > 9，对象损坏 */
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_INTEGRITY);
    CHECK(rep.pending == TASKCODE_PENDING_RULES_MASK);

    memset(&r, 0, sizeof(r));
    r.groups.digit[3][2] = 200u;
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_INTEGRITY);
}

static void test_pending(void)
{
    TaskCode_ParseResult r;
    TaskCode_ValidateReport rep;

    /* 掩码仅含三项待确认规则 */
    CHECK(TASKCODE_PENDING_RULES_MASK ==
          (TASKCODE_PENDING_CROSS_BATCH_RELATION |
           TASKCODE_PENDING_POSITION_RANGE |
           TASKCODE_PENDING_POSITION_REPEAT));
    CHECK(TASKCODE_PENDING_RULES_MASK == 0x07u);

    /* OK 路径 */
    CHECK(TaskCode_Parse("156+123+516+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_OK);
    CHECK(rep.pending == TASKCODE_PENDING_RULES_MASK);

    /* 语义错误路径 */
    CHECK(TaskCode_Parse("106+123+516+231", 16u, &r) == TASKCODE_PARSE_OK);
    rep = TaskCode_Validate(&r);
    CHECK(rep.status == TASKCODE_VALIDATE_ERR_SEMANTIC);
    CHECK(rep.pending == TASKCODE_PENDING_RULES_MASK);
}

static void test_buffer_boundary(void)
{
    TaskCode_ParseResult r;
    TaskCode_ParseStatus ps;
    char buf[32];
    size_t i;

    /* 只在 [0..15] 放置有效内容，[16..31] 为哨兵字节 */
    memset(buf, 0xAA, sizeof(buf));
    memcpy(buf, "156+123+516+231", 15u);
    buf[15] = '\0';

    ps = TaskCode_Parse(buf, 16u, &r);
    CHECK(ps == TASKCODE_PARSE_OK);

    /* 哨兵区不得被读取或写入 */
    for (i = 16u; i < sizeof(buf); ++i) {
        if (buf[i] != (char)0xAA) {
            CHECK(0);
            break;
        }
    }
    CHECK(i == sizeof(buf)); /* 循环完整走完，哨兵未被改动 */

    /* capacity 不足时立即返回，哨兵区（buf[16..31]）不得被读取或写入 */
    memset(buf, 0xBB, sizeof(buf));
    memcpy(buf, "156+123+516+231", 15u);
    buf[15] = '\0';
    CHECK(TaskCode_Parse(buf, 15u, &r) == TASKCODE_PARSE_ERR_CAPACITY);
    for (i = 16u; i < sizeof(buf); ++i) {
        if (buf[i] != (char)0xBB) {
            CHECK(0);
            break;
        }
    }
    CHECK(i == sizeof(buf));
}

static void test_overlap(void)
{
    TaskCode_ParseResult r;
    char buf[64];

    /* text 指向 result 自身 */
    memset(&r, 0, sizeof(r));
    CHECK(TaskCode_Parse((const char *)&r, sizeof(r), &r) == TASKCODE_PARSE_ERR_OVERLAP);

    /* result 落在 text 前 16 字节内 */
    memset(buf, 0, sizeof(buf));
    {
        TaskCode_ParseResult *rp = (TaskCode_ParseResult *)(buf + 4);
        CHECK(TaskCode_Parse(buf, sizeof(buf), rp) == TASKCODE_PARSE_ERR_OVERLAP);
    }

    /* text_capacity > 16，result 与输入缓冲区在第 16 字节之后重叠 */
    memset(buf, 0x5A, sizeof(buf));
    {
        TaskCode_ParseResult *rp = (TaskCode_ParseResult *)(buf + 20);
        CHECK(TaskCode_Parse(buf, sizeof(buf), rp) == TASKCODE_PARSE_ERR_OVERLAP);
    }
    /* 返回 OVERLAP 前未触碰 result（整个缓冲区保持原样） */
    CHECK(mem_all_byte(buf, sizeof(buf), 0x5A));
}

/* 相邻布局测试结构体：text 与 result 两成员之间必须无填充、字节紧邻。 */
typedef struct {
    char text[TASKCODE_TEXT_BUF_LEN];
    TaskCode_ParseResult result;
} TaskCode_AdjacentTextFirst;

typedef struct {
    TaskCode_ParseResult result;
    char text[TASKCODE_TEXT_BUF_LEN];
} TaskCode_AdjacentResultFirst;

/* 编译期布局检查：确保相邻测试所依赖的“无填充紧邻”成立。 */
_Static_assert(offsetof(TaskCode_AdjacentTextFirst, result) == TASKCODE_TEXT_BUF_LEN,
               "TaskCode_AdjacentTextFirst.result must be at offset TASKCODE_TEXT_BUF_LEN");
_Static_assert(offsetof(TaskCode_AdjacentResultFirst, text) == sizeof(TaskCode_ParseResult),
               "TaskCode_AdjacentResultFirst.text must be at offset sizeof(TaskCode_ParseResult)");

static void test_overlap_direction_and_adjacent(void)
{
    TaskCode_ParseResult *rp;
    char buf[64];

    /* result 起始地址位于 text 之前且区间重叠（覆盖 ua > ub 分支） */
    memset(buf, 0x5A, sizeof(buf));
    rp = (TaskCode_ParseResult *)(buf + 0);
    /* text 起点 buf+20，容量 16；result 区间 [0,28) 与 text 区间 [20,36) 重叠 */
    CHECK(TaskCode_Parse(buf + 20, 16u, rp) == TASKCODE_PARSE_ERR_OVERLAP);
    /* 重叠失败时输入与 result 原内容均未被修改 */
    CHECK(mem_all_byte(buf, sizeof(buf), 0x5A));

    /* text 数组后紧邻 TaskCode_ParseResult（相邻但不重叠）：应正常解析 */
    {
        TaskCode_AdjacentTextFirst s;

        memcpy(s.text, "156+123+516+231", 15u);
        s.text[15] = '\0';
        memset(&s.result, 0x5A, sizeof(s.result));
        CHECK(TaskCode_Parse(s.text, TASKCODE_TEXT_BUF_LEN, &s.result) == TASKCODE_PARSE_OK);
        CHECK(strcmp(s.result.raw, "156+123+516+231") == 0);
    }

    /* TaskCode_ParseResult 后紧邻 text 数组（相邻但不重叠）：应正常解析 */
    {
        TaskCode_AdjacentResultFirst s;

        memcpy(s.text, "156+123+516+231", 15u);
        s.text[15] = '\0';
        memset(&s.result, 0x5A, sizeof(s.result));
        CHECK(TaskCode_Parse(s.text, TASKCODE_TEXT_BUF_LEN, &s.result) == TASKCODE_PARSE_OK);
        CHECK(strcmp(s.result.raw, "156+123+516+231") == 0);
    }
}

static void test_result_state_on_failure(void)
{
    TaskCode_ParseResult r;
    char s1[16];
    char s2[16];
    char s3[16];

    memset(s1, 'x', sizeof(s1));
    s1[0] = '1'; s1[1] = '5'; s1[2] = '\0'; s1[15] = '\0';   /* 长度错误 */
    memcpy(s2, "156-123+516+231", 15u); s2[15] = '\0';         /* 分隔符错误 */
    memcpy(s3, "15A+123+516+231", 15u); s3[15] = '\0';         /* 非数字 */

    /* NULL_TEXT：result 保持原样 */
    memset(&r, 0x5A, sizeof(r));
    CHECK(TaskCode_Parse(NULL, 16u, &r) == TASKCODE_PARSE_ERR_NULL_TEXT);
    CHECK(result_is_byte(&r, 0x5A));

    /* CAPACITY：result 保持原样 */
    memset(&r, 0x5A, sizeof(r));
    CHECK(TaskCode_Parse("156+123+516+231", 15u, &r) == TASKCODE_PARSE_ERR_CAPACITY);
    CHECK(result_is_byte(&r, 0x5A));

    /* OVERLAP：result 保持原样 */
    memset(&r, 0x5A, sizeof(r));
    CHECK(TaskCode_Parse((const char *)&r, sizeof(r), &r) == TASKCODE_PARSE_ERR_OVERLAP);
    CHECK(result_is_byte(&r, 0x5A));

    /* LENGTH（清零之后）：result 保持清零态 */
    memset(&r, 0x5A, sizeof(r));
    CHECK(TaskCode_Parse(s1, 16u, &r) == TASKCODE_PARSE_ERR_LENGTH);
    CHECK(result_is_zero(&r));

    /* SEPARATOR（清零之后）：result 保持清零态 */
    memset(&r, 0x5A, sizeof(r));
    CHECK(TaskCode_Parse(s2, 16u, &r) == TASKCODE_PARSE_ERR_SEPARATOR);
    CHECK(result_is_zero(&r));

    /* NON_DIGIT（清零之后）：result 保持清零态 */
    memset(&r, 0x5A, sizeof(r));
    CHECK(TaskCode_Parse(s3, 16u, &r) == TASKCODE_PARSE_ERR_NON_DIGIT);
    CHECK(result_is_zero(&r));
}

/* ------------------------------------------------------------------ */
int main(void)
{
    test_normal_parse();
    test_null_pointers();
    test_capacity();
    test_parse_check_order();
    test_length_error();
    test_separator_error();
    test_non_digit();
    test_ascii_digit_boundary();
    test_color_out_of_range();
    test_color_boundaries();
    test_color_duplicate();
    test_color_duplicate_third_vs_second();
    test_error_priority();
    test_validate_integrity_priority();
    test_position_not_validated();
    test_integrity();
    test_pending();
    test_buffer_boundary();
    test_overlap();
    test_overlap_direction_and_adjacent();
    test_result_state_on_failure();

    (void)printf("checks=%d failures=%d\n", g_checks, g_failures);
    if (g_failures == 0) {
        (void)printf("ALL TESTS PASSED\n");
        return 0;
    }
    (void)printf("TESTS FAILED\n");
    return 1;
}
