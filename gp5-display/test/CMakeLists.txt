cmake_minimum_required(VERSION 3.13)
project(gp5_protocol_tests C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(gp5_protocol_tests
    test_protocol.c
    ../src/gp5_protocol.c
    ../src/gp5_current_state.c
    ../src/gp5_scan.c
    ../src/gp5_presentation.c
)
target_include_directories(gp5_protocol_tests PRIVATE ../include)
