cmake_minimum_required(VERSION 3.22)
project(test_motor C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Independent PC test: no HAL/Drivers, no board port, and no STM32 start-up.
add_executable(test_motor
    test_motor.c
    fake_motor_port.c
    ../../VGT6/BSP/Motor/motor.c
    ../../VGT6/BSP/Motor/motor_driver.c
)

target_include_directories(test_motor PRIVATE
    ../../VGT6/BSP/Motor
    .
)

target_compile_options(test_motor PRIVATE
    -Wall
    -Wextra
    -Werror
)

add_executable(test_motor_stm32
    test_motor_stm32.c
    fake_stm32_hal.c
    ../../VGT6/BSP/Motor/motor_stm32.c
)

target_include_directories(test_motor_stm32 PRIVATE
    stub
    ../../VGT6/BSP/Motor
)

target_compile_options(test_motor_stm32 PRIVATE
    -Wall
    -Wextra
    -Werror
)
