/*
 * task_code.h
 *
 * 任务码解析与校验模块接口。
 *
 * 模块职责：
 *   - TaskCode_Parse()：对任务码字符串做格式级解析（长度、分隔符、数字字符），
 *     不涉及任何比赛语义。
 *   - TaskCode_Validate()：对已确认的语义规则做校验（颜色范围 1..6、同批颜色去重），
 *     对尚未确认的规则只通过 pending 掩码标记，不产生普通错误。
 *
 * 约束：
 *   - 纯 C，无动态内存，无硬件依赖（不依赖 HAL/GPIO/UART 等）。
 *   - 调用方提供缓冲区；本模块保存原始任务码副本。
 *   - 本模块不推断两批颜色关系，也不生成第二批暂存区码垛映射。
 */
#ifndef TASK_CODE_H
#define TASK_CODE_H

#include <stddef.h>   /* size_t */
#include <stdint.h>   /* uint8_t, uint32_t, uintptr_t */

#ifdef __cplusplus
extern "C" {
#endif

/* ============ 尺寸常量 ============ */
#define TASKCODE_GROUP_COUNT    4u
#define TASKCODE_GROUP_LEN      3u
/* "XXX+XXX+XXX+XXX" 共 15 个字符 */
#define TASKCODE_TEXT_LEN       (TASKCODE_GROUP_COUNT * TASKCODE_GROUP_LEN + (TASKCODE_GROUP_COUNT - 1u))
/* 15 字符 + 结尾 '\0' */
#define TASKCODE_TEXT_BUF_LEN   (TASKCODE_TEXT_LEN + 1u)

/* ============ 规则版本（软件采用的比赛规则解释版本） ============
 * 表示本软件采用的比赛规则解释版本，不是赛事官方文档版本号。
 * 当规则解读变化（如组委会答复确认某项待确认规则、或新增/调整已确认校验）时递增。
 */
#define TASKCODE_RULE_VERSION_MAJOR   1u
#define TASKCODE_RULE_VERSION_MINOR   0u

/* ============ 待确认规则集合（编译期常量，不随输入变化） ============ */
typedef uint32_t TaskCode_PendingRuleMask;

#define TASKCODE_PENDING_NONE                  (0u)
#define TASKCODE_PENDING_CROSS_BATCH_RELATION  (1u << 0)  /* 两批颜色之间的关系 */
#define TASKCODE_PENDING_POSITION_RANGE        (1u << 1)  /* 位置数字合法范围（组 1、组 3） */
#define TASKCODE_PENDING_POSITION_REPEAT       (1u << 2)  /* 位置数字是否允许重复（组 1、组 3） */

#define TASKCODE_PENDING_RULES_MASK            ( \
        TASKCODE_PENDING_CROSS_BATCH_RELATION | \
        TASKCODE_PENDING_POSITION_RANGE       | \
        TASKCODE_PENDING_POSITION_REPEAT )

/* ============ 解析结果 ============ */
typedef uint8_t TaskCode_Digit;   /* 0..9 原始数字值 */

typedef struct {
    TaskCode_Digit digit[TASKCODE_GROUP_COUNT][TASKCODE_GROUP_LEN]; /* 四组 × 三位 */
} TaskCode_Groups;

typedef struct {
    char             raw[TASKCODE_TEXT_BUF_LEN];  /* 原始任务码副本，含 '\0' */
    TaskCode_Groups  groups;                       /* 解析出的原始数字 */
} TaskCode_ParseResult;

/* ============ 解析（格式）状态 ============ */
typedef enum {
    TASKCODE_PARSE_OK = 0,
    TASKCODE_PARSE_ERR_NULL_RESULT,    /* result 为空指针（最先检查） */
    TASKCODE_PARSE_ERR_NULL_TEXT,      /* text 为空指针 */
    TASKCODE_PARSE_ERR_CAPACITY,       /* text_capacity < 16，可读范围不足 */
    TASKCODE_PARSE_ERR_OVERLAP,        /* text 与 result 缓冲区重叠 */
    TASKCODE_PARSE_ERR_LENGTH,         /* 内容长度 ≠ 15（提前 '\0' 或 text[15] != '\0'） */
    TASKCODE_PARSE_ERR_SEPARATOR,      /* text[3]/text[7]/text[11] 不是 '+' */
    TASKCODE_PARSE_ERR_NON_DIGIT,      /* 数字位不是 '0'..'9' */
} TaskCode_ParseStatus;

/*
 * TaskCode_Parse 契约：
 *   - text 指向以 '\0' 结尾的有效 C 字符串，内容恰为 15 个字符。
 *   - text_capacity 为调用方保证自 text 起可读取的字节数；所有扫描限制在该范围内。
 *   - text 与 result 缓冲区不得重叠。
 *   - 检查顺序：result 空 → text 空 → 容量 → 重叠 → 清零 result → 长度 → 分隔符/数字。
 *   - NULL_TEXT、CAPACITY、OVERLAP 返回时 result 保持原样；清零之后的错误保持清零态。
 *   - 仅当全部通过才写入 raw 副本与 groups。
 *   - 返回非 OK 时，调用方不得再调用 TaskCode_Validate。
 */
TaskCode_ParseStatus TaskCode_Parse(const char *text, size_t text_capacity,
                                    TaskCode_ParseResult *result);

/* ============ 语义错误类型 ============ */
typedef enum {
    TASKCODE_SEM_ERR_NONE = 0,
    TASKCODE_SEM_ERR_COLOR_OUT_OF_RANGE = 1,  /* 颜色位数字不在 1..6 */
    TASKCODE_SEM_ERR_COLOR_DUPLICATE = 2,      /* 同批三位颜色重复 */
} TaskCode_SemErrorType;

typedef struct {
    TaskCode_SemErrorType error_type;   /* 错误类型 */
    uint8_t               group_index;  /* 组号（0 起） */
    uint8_t               digit_index;  /* 组内数字位置（0 起） */
    uint8_t               actual_value; /* 实际数字值（0..9） */
} TaskCode_SemError;

/* ============ 校验状态与报告 ============ */
typedef enum {
    TASKCODE_VALIDATE_OK = 0,
    TASKCODE_VALIDATE_ERR_NULL_INPUT,  /* 防御性：parsed 为空指针 */
    TASKCODE_VALIDATE_ERR_INTEGRITY,   /* 防御性：任一数字值 > 9 */
    TASKCODE_VALIDATE_ERR_SEMANTIC,    /* 存在已确认语义错误，见 first_error */
} TaskCode_ValidateStatus;

typedef struct {
    TaskCode_ValidateStatus   status;       /* 校验状态 */
    TaskCode_SemError         first_error;  /* 首个语义错误；仅 status==ERR_SEMANTIC 有效 */
    TaskCode_PendingRuleMask  pending;      /* 当前版本待确认规则集合；所有返回路径恒等于掩码常量 */
} TaskCode_ValidateReport;

/*
 * TaskCode_Validate 契约：
 *   - 不重新解析 raw 字符串，只读 groups 数字数组。
 *   - 检查顺序：空指针 → 数字完整性 → 第一批颜色（范围→去重）→ 第二批颜色（范围→去重）。
 *   - 只报告第一个语义错误；组号 1、3（位置组）跳过（待确认）。
 *   - pending 在所有返回路径（含防御性错误）均恒等于 TASKCODE_PENDING_RULES_MASK。
 */
TaskCode_ValidateReport TaskCode_Validate(const TaskCode_ParseResult *parsed);

#ifdef __cplusplus
}
#endif

#endif /* TASK_CODE_H */
