cmake_minimum_required(VERSION 3.22)
project(test_task_state C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# 独立 PC 测试目标：只包含被测模块与测试代码，不进入 STM32 固件构建目标。
# TaskState 依赖 TaskData 类型；测试构造任务数据需要 TaskCode/TaskData。
add_executable(test_task_state
    test_task_state.c
    ../../VGT6/Modules/task_state/task_state.c
    ../../VGT6/Modules/task_data/task_data.c
    ../../VGT6/Modules/task_code/task_code.c
)

target_include_directories(test_task_state PRIVATE
    ../../VGT6/Modules/task_state
    ../../VGT6/Modules/task_data
    ../../VGT6/Modules/task_code
)
