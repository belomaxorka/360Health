# 360Health's host tests: the app's pure code (parsing, grading, the report, the layout) built with the PC's gcc,
# no xsdk, no console. README.md, "Building".
#
#   cmake -S tests -B tests/build && cmake --build tests/build && ctest --test-dir tests/build --output-on-failure
cmake_minimum_required(VERSION 3.20)
project(360HealthTests C)
enable_testing()

option(HEALTH_TESTS_SANITIZE "Build the tests with AddressSanitizer and UndefinedBehaviorSanitizer" ON)

set(APP_SRC ${CMAKE_CURRENT_SOURCE_DIR}/../src)

# The files that need no kernel, with stand-ins for xsdk's log and text (stubs/) and the console (support/).
add_library(health_host STATIC
	${APP_SRC}/ata_parse.c ${APP_SRC}/dvd_parse.c ${APP_SRC}/flash_parse.c ${APP_SRC}/smc_parse.c ${APP_SRC}/report.c
	${APP_SRC}/ui.c
	support/host.c support/scenes.c)
target_include_directories(health_host PUBLIC ${APP_SRC} stubs support)
target_compile_definitions(health_host PUBLIC
	FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures" GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden")
target_compile_options(health_host PUBLIC -Wall -Wextra -Werror)
set_target_properties(health_host PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
if(HEALTH_TESTS_SANITIZE)
	target_compile_options(health_host PUBLIC -fsanitize=address,undefined -fno-sanitize-recover=all
		-fno-omit-frame-pointer)
	target_link_options(health_host PUBLIC -fsanitize=address,undefined)
endif()
target_link_libraries(health_host PUBLIC m)

foreach(test parse whitelist serial layout report)
	add_executable(test_${test} test_${test}.c)
	target_link_libraries(test_${test} PRIVATE health_host)
	set_target_properties(test_${test} PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
	add_test(NAME ${test} COMMAND test_${test})
endforeach()

# Where the git-ignored logs/ exists (the owner's checkout), search every fixture and golden file for the drive
# serials those logs hold.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../logs)
	add_test(NAME serial_logs COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/extract_fixtures.py --check)
endif()
