cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(zb_button)

target_sources(app PRIVATE
	src/main.c
	src/battery.c
	src/zboss_mem_globals.c
)

target_include_directories(app PRIVATE include)

# ZBOSS memory-config globals must not be LTO bytecode (see Nordic light_switch sample).
if(CONFIG_LTO)
	set_source_files_properties(src/zboss_mem_globals.c PROPERTIES COMPILE_OPTIONS -fno-lto)
endif()
