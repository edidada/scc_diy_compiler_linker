cmake_minimum_required(VERSION 3.16)
project(scc_diy_compiler_linker C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(SCC_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/第10章/scc_linker" CACHE PATH "SCC source directory")
set(SCC_SOURCES
    "${SCC_SOURCE_DIR}/dynarray.c"
    "${SCC_SOURCE_DIR}/dynstring.c"
    "${SCC_SOURCE_DIR}/error.c"
    "${SCC_SOURCE_DIR}/gencode.c"
    "${SCC_SOURCE_DIR}/grammar.c"
    "${SCC_SOURCE_DIR}/lex.c"
    "${SCC_SOURCE_DIR}/operand.c"
    "${SCC_SOURCE_DIR}/outcoff.c"
    "${SCC_SOURCE_DIR}/outpe.c"
    "${SCC_SOURCE_DIR}/scc.c"
    "${SCC_SOURCE_DIR}/stack.c"
    "${SCC_SOURCE_DIR}/symbol.c"
)

add_executable(scc ${SCC_SOURCES})
target_include_directories(scc PRIVATE "${SCC_SOURCE_DIR}")

if(MSVC)
    target_compile_options(scc PRIVATE
        /W3
        /utf-8
        /FI${CMAKE_CURRENT_SOURCE_DIR}/compat.h
    )
else()
    target_compile_options(scc PRIVATE
        -O2 -g -Wall
        -Wno-main
        -Wno-unused-variable
        -Wno-unused-but-set-variable
        -Wno-format
        -include "${CMAKE_CURRENT_SOURCE_DIR}/compat.h"
        -finput-charset=UTF-8
        -fexec-charset=UTF-8
    )
endif()

add_custom_command(TARGET scc POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${SCC_SOURCE_DIR}/demo/lib"
        "$<TARGET_FILE_DIR:scc>/lib"
    COMMENT "Copy SCC runtime symbol libraries next to scc executable"
)

enable_testing()
add_test(
    NAME scc_compile_run_hello
    COMMAND ${CMAKE_COMMAND}
        "-DSCC_EXE=$<TARGET_FILE:scc>"
        "-DSCC_DEMO_DIR=${SCC_SOURCE_DIR}/demo"
        "-DWORK_DIR=${CMAKE_BINARY_DIR}/test"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_scc_test.cmake"
)