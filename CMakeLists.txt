# Copyright 2026 Jan-Willem Smaal <usenet@gispen.org>
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)

list(APPEND ZEPHYR_EXTRA_MODULES "${CMAKE_CURRENT_SOURCE_DIR}/../zephyr-midi")

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(wssr_sysex)

target_sources(app PRIVATE
	src/main.c
	src/wssr_lib.c
	src/wssr_print.c
	src/wssr_shell.c
	src/wssr_sysex.c
)
