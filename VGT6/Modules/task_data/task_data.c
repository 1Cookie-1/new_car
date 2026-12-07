/*
 * task_data.c
 *
 * 任务数据模型实现。详见 task_data.h 的接口契约。
 */
#include "task_data.h"

#include <string.h>   /* memset */

TaskColorMapStatus TaskColor_FromDigit(uint8_t digit, TaskColor *out)
{
    if (out == NULL) {
        return TASK_COLOR_MAP_ERR_NULL;
    }

    switch (digit) {
        case 1u: *out = TASK_COLOR_RED;         return TASK_COLOR_MAP_OK;
        case 2u: *out = TASK_COLOR_YELLOW;      return TASK_COLOR_MAP_OK;
        case 3u: *out = TASK_COLOR_BLUE;        return TASK_COLOR_MAP_OK;
        case 4u: *out = TASK_COLOR_GREEN;       return TASK_COLOR_MAP_OK;
        case 5u: *out = TASK_COLOR_BLACK;       return TASK_COLOR_MAP_OK;
        case 6u: *out = TASK_COLOR_LIGHT_BLUE;  return TASK_COLOR_MAP_OK;
        default:                                 return TASK_COLOR_MAP_ERR_INVALID_DIGIT;
    }
}

void TaskData_Init(TaskData *td)
{
    if (td == NULL) {
        return;
    }
    memset(td, 0, sizeof(*td));
}

TaskDataStatus TaskData_Build(const TaskCode_ParseResult *parsed, TaskData *td)
{
    TaskCode_ValidateReport rep;
    size_t i;

    if (td == NULL) {
        return TASK_DATA_ERR_NULL_OUTPUT;
    }
    memset(td, 0, sizeof(*td));

    if (parsed == NULL) {
        return TASK_DATA_ERR_NULL_INPUT;
    }

    /* 复用 TaskCode 的已确认语义校验；不重复实现校验逻辑。 */
    rep = TaskCode_Validate(parsed);
    if (rep.status != TASKCODE_VALIDATE_OK) {
        return TASK_DATA_ERR_NOT_VALIDATED;
    }

    /* 第一批颜色（组 0）。校验已通过，映射本应成功；FromDigit 为防御性边界。 */
    for (i = 0u; i < 3u; ++i) {
        if (TaskColor_FromDigit(parsed->groups.digit[0][i],
                                &td->first.colors[i]) != TASK_COLOR_MAP_OK) {
            memset(td, 0, sizeof(*td));   /* 失败返回前清零，保证非空 td 保持全零 */
            return TASK_DATA_ERR_INVALID_COLOR;
        }
    }

    /* 第二批颜色（组 2）。 */
    for (i = 0u; i < 3u; ++i) {
        if (TaskColor_FromDigit(parsed->groups.digit[2][i],
                                &td->second.colors[i]) != TASK_COLOR_MAP_OK) {
            memset(td, 0, sizeof(*td));   /* 失败返回前清零，保证非空 td 保持全零 */
            return TASK_DATA_ERR_INVALID_COLOR;
        }
    }

    /* 位置原始编码原样复制（组 1 → first，组 3 → second）；不解释语义。 */
    for (i = 0u; i < 3u; ++i) {
        td->first.coarse_staging_pos[i] = parsed->groups.digit[1][i];
        td->second.coarse_pos[i]        = parsed->groups.digit[3][i];
    }

    return TASK_DATA_OK;
}
