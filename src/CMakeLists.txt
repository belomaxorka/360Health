# 360Health: hard drive SMART and console health for the Xbox 360. Built with xsdk (README.md, "Building").
cmake_minimum_required(VERSION 3.25)
project(360Health C)

# A debug build always keeps 360Health.log, with hex dumps (serial and WWN still blanked); a release build keeps it
# only when debug.txt is beside the .xex, without dumps (hlog.h).
option(HEALTH_DEBUG_LOG "Always log, hex dumps included" OFF)

# ata_parse.c, dvd_parse.c, flash_parse.c and smc_parse.c hold the logic that needs no kernel; tests/ builds them,
# report.c and ui.c on a PC.
add_executable(360Health main.c hlog.c kx.c system.c smc.c smc_parse.c disk.c ata_parse.c dvd.c dvd_parse.c flash.c
	flash_parse.c devices.c
	report.c ui.c)
set_target_properties(360Health PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
target_compile_options(360Health PRIVATE -Wall -Wextra -Werror)
if(HEALTH_DEBUG_LOG)
	target_compile_definitions(360Health PRIVATE HEALTH_DEBUG_LOG)
endif()
# For the README's pictures, never released: Y saves the screen as a BMP beside the .xex, and the HDD tab shows the
# serial masked, as reports do (capture.c).
option(HEALTH_SCREENSHOT "Y saves a screenshot; the serial is shown masked" OFF)
if(HEALTH_SCREENSHOT)
	target_sources(360Health PRIVATE capture.c)
	target_compile_definitions(360Health PRIVATE HEALTH_SCREENSHOT)
endif()

# The xsdk commit, for the log's first line.
execute_process(COMMAND git -C "${XSDK_ROOT}" rev-parse --short=12 HEAD OUTPUT_VARIABLE xsdk_commit
	OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(xsdk_commit)
	target_compile_definitions(360Health PRIVATE XSDK_COMMIT="${xsdk_commit}")
endif()

xsdk_add_xex(360Health NAME "360Health" VERSION 0.6.0.0)
