# 360Health: hard drive SMART and console health for the Xbox 360. Built with xsdk (docs/BUILDING.md).
# The folder keeps its research-era name, probe/; the title is 360Health.xex.
cmake_minimum_required(VERSION 3.25)
project(360Health C)

add_executable(360Health main.c kx.c system.c smc.c disk.c devices.c report.c ui.c)
set_target_properties(360Health PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
target_compile_options(360Health PRIVATE -Wall -Wextra -Werror)
xsdk_add_xex(360Health NAME "360Health" VERSION 0.4.0.0)
