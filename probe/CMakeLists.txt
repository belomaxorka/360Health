# 360Health probe: a research title that logs what the kernel lets us read. Built with xsdk (docs/BUILDING.md).
cmake_minimum_required(VERSION 3.25)
project(probe C)

add_executable(probe main.c kx.c report.c system.c smc.c disk.c devices.c)
set_target_properties(probe PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
target_compile_options(probe PRIVATE -Wall -Wextra -Werror)
xsdk_add_xex(probe NAME "360Health probe" VERSION 0.3.0.0)
