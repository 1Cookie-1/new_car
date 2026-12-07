/*
 * task_data.h
 *
 * 任务数据模型接口。
 *
 * 模块职责：
 *   - 定义任务数据模型（TaskData）：将 TaskCode 的解析+校验结果组织为
 *     具有业务含义的数据（第一批/第二批的颜色与位置原始编码）。
 *   - 定义六种颜色枚举及已确认的数字到颜色映射。
 *   - 只保留位置原始编码，不解释范围、重复规则或圆环映射。
 *
 * 约束：
 *   - 纯 C，无动态内存，无硬件依赖（不依赖 HAL/GPIO/UART 等）。
 *   - 不重新实现 TaskCode 的格式解析与语义校验；TaskData_Build 内部调用
 *     TaskCode_Validate() 完成校验前置。
 *   - 不保存原始任务码（由 TaskCode_ParseResult 保存）。
 *   - 不建模第二批暂存区码垛位置（规则无独立位置编码）。
 */
#ifndef TASK_DATA_H
#define TASK_DATA_H

#include <stdint.h>   /* uint8_t */

#include "task_code.h"   /* TaskCode_ParseResult, TaskCode_ValidateReport */

#ifdef __cplusplus
extern "C" {
#endif

/* ============ 六种颜色枚举 ============
 * 底层数值与比赛颜色编码一致：1..6。
 * 0 不作为合法颜色值，留给"未构建/全零"状态。
 */
typedef enum {
    TASK_COLOR_RED         = 1,  /* 红色 */
    TASK_COLOR_YELLOW      = 2,  /* 黄色 */
    TASK_COLOR_BLUE        = 3,  /* 蓝色 */
    TASK_COLOR_GREEN       = 4,  /* 绿色 */
    TASK_COLOR_BLACK       = 5,  /* 黑色 */
    TASK_COLOR_LIGHT_BLUE  = 6,  /* 浅蓝色 */
} TaskColor;

/* ============ 数字→颜色 转换状态 ============ */
typedef enum {
    TASK_COLOR_MAP_OK = 0,
    TASK_COLOR_MAP_ERR_INVALID_DIGIT,  /* 数字不在 1..6 */
    TASK_COLOR_MAP_ERR_NULL,           /* out 为空指针 */
} TaskColorMapStatus;

/*
 * TaskColor_FromDigit 契约：
 *   - digit 为原始颜色数字（0..9）。
 *   - out 非空且 digit 在 1..6 时，写入对应 TaskColor 并返回 OK。
 *   - digit 不在 1..6 时返回 ERR_INVALID_DIGIT，不写 out。
 *   - out 为空指针时返回 ERR_NULL（最先检查），不写。
 *   - 仅负责"数字→颜色类型"转换，不涉及视觉识别/物料定位/放置决策。
 */
TaskColorMapStatus TaskColor_FromDigit(uint8_t digit, TaskColor *out);

/* ============ 位置原始编码 ============
 * 0..9 原始数字；语义（范围/重复/圆环映射）待确认，只原样保存。
 */
typedef uint8_t TaskPositionDigit;

/* ============ 批次结构 ============
 * 数组下标 0..2 对应任务码三位数从左到右的搬运顺序（软件接口约定）。
 */

typedef struct {
    TaskColor         colors[3];               /* 第一批颜色 + 搬运顺序（组 0） */
    TaskPositionDigit coarse_staging_pos[3];   /* 组 1 原始编码（粗加工区+暂存区共用） */
} TaskFirstBatch;

typedef struct {
    TaskColor         colors[3];       /* 第二批颜色 + 搬运顺序（组 2） */
    TaskPositionDigit coarse_pos[3];   /* 组 3 原始编码（仅粗加工区） */
    /* 第二批暂存区：无独立位置编码，不建模 */
} TaskSecondBatch;

typedef struct {
    TaskFirstBatch  first;
    TaskSecondBatch second;
} TaskData;

/* ============ 构建状态 ============ */
typedef enum {
    TASK_DATA_OK = 0,
    TASK_DATA_ERR_NULL_OUTPUT,    /* td == NULL（最先检查） */
    TASK_DATA_ERR_NULL_INPUT,     /* parsed == NULL（清零 td 之后检查） */
    TASK_DATA_ERR_NOT_VALIDATED,  /* 内部 TaskCode_Validate 未通过 */
    TASK_DATA_ERR_INVALID_COLOR,  /* 防御性：颜色映射失败（正常流程不可达） */
} TaskDataStatus;

/*
 * TaskData_Init 契约：
 *   - td == NULL：直接返回，不执行任何操作。
 *   - td != NULL：将整个 TaskData 清零。
 *   - 清零后的全零状态表示"尚未构建有效的 TaskData"。
 */
void TaskData_Init(TaskData *td);

/*
 * TaskData_Build 契约：
 *   - 前置条件：parsed 与 td 不得重叠。违反该前置条件时函数不保证执行结果，
 *     调用方不得依赖重叠情况下的行为；本函数不做运行时重叠检测。
 *   - td == NULL：返回 TASK_DATA_ERR_NULL_OUTPUT（不动任何内存）。
 *   - td != NULL：首先将 td 清零。
 *   - parsed == NULL：返回 TASK_DATA_ERR_NULL_INPUT（td 已清零）。
 *   - 内部调用 TaskCode_Validate(parsed)；不通过返回 TASK_DATA_ERR_NOT_VALIDATED（td 已清零）。
 *   - 颜色转换失败返回 TASK_DATA_ERR_INVALID_COLOR（防御性；正常流程不可达，td 已清零）。
 *   - 位置编码原样复制，不解释。
 *   - 仅当返回 TASK_DATA_OK 时，td 包含有效数据。
 */
TaskDataStatus TaskData_Build(const TaskCode_ParseResult *parsed, TaskData *td);

#ifdef __cplusplus
}
#endif

#endif /* TASK_DATA_H */
