cmake_minimum_required(VERSION 3.13.1)
include($ENV{ZEPHYR_BASE}/cmake/app/boilerplate.cmake NO_POLICY_SCOPE)
project(gp5_oled_display)

target_sources(app PRIVATE
    ../src/main.c
    ../src/gp5_protocol.c
    ../src/gp5_current_state.c
    ../src/gp5_scan.c
    ../src/gp5_presentation.c
    ../src/gp5_screen.c
)

target_include_directories(app PRIVATE ../include)
