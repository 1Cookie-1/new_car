cmake_minimum_required(VERSION 3.22)
project(test_application C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# 独立 PC 测试目标：只包含被测模块与测试代码，不进入 STM32 固件构建目标。
# Application 依赖 TaskState/TaskData/TaskCode；测试使用 executor_pc_sim 模拟执行器。
add_executable(test_application
    test_application.c
    ../../VGT6/Application/application.c
    ../../VGT6/Application/executor_pc_sim.c
    ../../VGT6/Modules/task_state/task_state.c
    ../../VGT6/Modules/task_data/task_data.c
    ../../VGT6/Modules/task_code/task_code.c
)

target_include_directories(test_application PRIVATE
    ../../VGT6/Application
    ../../VGT6/Modules/task_state
    ../../VGT6/Modules/task_data
    ../../VGT6/Modules/task_code
)
