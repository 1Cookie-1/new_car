cmake_minimum_required(VERSION 3.22)
project(test_task_code C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# 独立 PC 测试目标：只包含被测模块与测试代码，不进入 STM32 固件构建目标。
add_executable(test_task_code
    test_task_code.c
    ../../VGT6/Modules/task_code/task_code.c
)

target_include_directories(test_task_code PRIVATE
    ../../VGT6/Modules/task_code
)
