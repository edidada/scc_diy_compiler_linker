cmake_minimum_required(VERSION 3.16)
project(scc_diy_compiler_linker C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(SCC_TOP_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

set(SCC_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/第10章/scc_linker" CACHE PATH "Chapter 10 SCC source directory")
set(SCC_CH4_DIR "${CMAKE_CURRENT_SOURCE_DIR}/第4章/scc_lex" CACHE PATH "Chapter 4 lexer source directory")
set(SCC_CH5_DIR "${CMAKE_CURRENT_SOURCE_DIR}/第5章/scc_syntax" CACHE PATH "Chapter 5 syntax source directory")
set(SCC_CH6_DIR "${CMAKE_CURRENT_SOURCE_DIR}/第6章" CACHE PATH "Chapter 6 fragment source directory")
set(SCC_CH7_DIR "${CMAKE_CURRENT_SOURCE_DIR}/第7章" CACHE PATH "Chapter 7 fragment source directory")
set(SCC_CH8_DIR "${CMAKE_CURRENT_SOURCE_DIR}/第8章" CACHE PATH "Chapter 8 fragment source directory")
set(SCC_CH9_DIR "${CMAKE_CURRENT_SOURCE_DIR}/第9章/scc" CACHE PATH "Chapter 9 compiler source directory")

function(scc_apply_compile_options target)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            /W3
            /utf-8
            /FI"${SCC_TOP_DIR}/compat.h"
        )
    else()
        target_compile_options(${target} PRIVATE
            -O2 -g -Wall
            -Wno-main
            -Wno-unused-variable
            -Wno-unused-but-set-variable
            -Wno-format
            -include "${SCC_TOP_DIR}/compat.h"
            -finput-charset=UTF-8
            -fexec-charset=UTF-8
        )
    endif()
endfunction()

# Chapter 10: full compiler and linker
set(SCC_BACKEND_SOURCES
    "${SCC_SOURCE_DIR}/gencode.c"
    "${SCC_SOURCE_DIR}/outpe.c"
)
option(SCC_TARGET_ELF "Build SCC with native Linux ELF64 object output" OFF)
if(APPLE)
    set(SCC_BACKEND_SOURCES
        "${SCC_SOURCE_DIR}/gencode_macho.c"
        "${SCC_SOURCE_DIR}/outmacho.c"
    )
elseif(SCC_TARGET_ELF)
    set(SCC_BACKEND_SOURCES
        "${SCC_SOURCE_DIR}/gencode_macho.c"
        "${SCC_SOURCE_DIR}/outelf.c"
    )
endif()

add_executable(scc
    "${SCC_SOURCE_DIR}/dynarray.c"
    "${SCC_SOURCE_DIR}/dynstring.c"
    "${SCC_SOURCE_DIR}/error.c"
    ${SCC_BACKEND_SOURCES}
    "${SCC_SOURCE_DIR}/grammar.c"
    "${SCC_SOURCE_DIR}/lex.c"
    "${SCC_SOURCE_DIR}/operand.c"
    "${SCC_SOURCE_DIR}/preproc.c"
    "${SCC_SOURCE_DIR}/outcoff.c"
    "${SCC_SOURCE_DIR}/scc.c"
    "${SCC_SOURCE_DIR}/stack.c"
    "${SCC_SOURCE_DIR}/symbol.c"
)
target_include_directories(scc PRIVATE "${SCC_SOURCE_DIR}")
if(APPLE)
    target_compile_definitions(scc PRIVATE SCC_TARGET_MACHO=1)
elseif(SCC_TARGET_ELF)
    target_compile_definitions(scc PRIVATE SCC_TARGET_ELF=1)
endif()
scc_apply_compile_options(scc)

add_custom_command(TARGET scc POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${SCC_SOURCE_DIR}/demo/lib"
        "$<TARGET_FILE_DIR:scc>/lib"
    COMMENT "Copy SCC runtime symbol libraries next to scc executable"
)

# Chapter 4: lexer executable
add_executable(scc_lex
    "${SCC_CH4_DIR}/dynarray.c"
    "${SCC_CH4_DIR}/dynstring.c"
    "${SCC_CH4_DIR}/error.c"
    "${SCC_CH4_DIR}/lex.c"
    "${SCC_CH4_DIR}/scc.c"
)
target_include_directories(scc_lex PRIVATE "${SCC_CH4_DIR}")
scc_apply_compile_options(scc_lex)

# Chapter 5: syntax analyzer executable
add_executable(scc_syntax
    "${SCC_CH5_DIR}/dynarray.c"
    "${SCC_CH5_DIR}/dynstring.c"
    "${SCC_CH5_DIR}/error.c"
    "${SCC_CH5_DIR}/grammar.c"
    "${SCC_CH5_DIR}/lex.c"
    "${SCC_CH5_DIR}/scc.c"
)
target_include_directories(scc_syntax PRIVATE "${SCC_CH5_DIR}")
scc_apply_compile_options(scc_syntax)

# Chapter 9: compiler executable (object file output, no linker)
add_executable(scc_ch9
    "${SCC_CH9_DIR}/dynarray.c"
    "${SCC_CH9_DIR}/dynstring.c"
    "${SCC_CH9_DIR}/error.c"
    "${SCC_CH9_DIR}/gencode.c"
    "${SCC_CH9_DIR}/grammar.c"
    "${SCC_CH9_DIR}/lex.c"
    "${SCC_CH9_DIR}/operand.c"
    "${SCC_CH9_DIR}/outcoff.c"
    "${SCC_CH9_DIR}/scc.c"
    "${SCC_CH9_DIR}/stack.c"
    "${SCC_CH9_DIR}/symbol.c"
)
target_include_directories(scc_ch9 PRIVATE "${SCC_CH9_DIR}")
scc_apply_compile_options(scc_ch9)

# Chapters 6-8: incremental source fragments, compile-only object libraries
add_library(scc_ch6_objects OBJECT
    "${SCC_CH6_DIR}/stack.c"
    "${SCC_CH6_DIR}/symbol.c"
)
target_include_directories(scc_ch6_objects PRIVATE "${SCC_CH6_DIR}")
scc_apply_compile_options(scc_ch6_objects)

add_library(scc_ch7_objects OBJECT
    "${SCC_CH7_DIR}/outcoff.c"
)
target_include_directories(scc_ch7_objects PRIVATE "${SCC_CH7_DIR}")
scc_apply_compile_options(scc_ch7_objects)

add_library(scc_ch8_objects OBJECT
    "${SCC_CH8_DIR}/gencode.c"
    "${SCC_CH8_DIR}/operand.c"
)
target_include_directories(scc_ch8_objects PRIVATE "${SCC_CH8_DIR}")
scc_apply_compile_options(scc_ch8_objects)

enable_testing()

add_test(
    NAME scc_compile_run_hello
    COMMAND ${CMAKE_COMMAND}
        "-DSCC_EXE=$<TARGET_FILE:scc>"
        "-DSCC_DEMO_DIR=${SCC_SOURCE_DIR}/demo"
        "-DWORK_DIR=${CMAKE_BINARY_DIR}/test"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_scc_test.cmake"
)

add_test(
    NAME scc_ch4_lex_hello
    COMMAND ${CMAKE_COMMAND}
        "-DCHAPTER_EXE=$<TARGET_FILE:scc_lex>"
        "-DDEMO_FILE=${SCC_CH4_DIR}/demo/HelloWorld.c"
        "-DWORK_DIR=${CMAKE_BINARY_DIR}/test_ch4"
        "-DEXPECT_TEXT=HelloWorld.c"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_chapter_test.cmake"
)

add_test(
    NAME scc_ch5_syntax_hello
    COMMAND ${CMAKE_COMMAND}
        "-DCHAPTER_EXE=$<TARGET_FILE:scc_syntax>"
        "-DDEMO_FILE=${SCC_CH5_DIR}/demo/HelloWorld.c"
        "-DWORK_DIR=${CMAKE_BINARY_DIR}/test_ch5"
        "-DEXPECT_TEXT=HelloWorld.c"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_chapter_test.cmake"
)

add_test(
    NAME scc_ch9_compile_hello
    COMMAND ${CMAKE_COMMAND}
        "-DCHAPTER_EXE=$<TARGET_FILE:scc_ch9>"
        "-DDEMO_FILE=${SCC_CH9_DIR}/demo/HelloWorld.c"
        "-DWORK_DIR=${CMAKE_BINARY_DIR}/test_ch9"
        "-DEXPECT_TEXT=HelloWorld.c"
        "-DEXPECT_FILE=HelloWorld.obj"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/run_chapter_test.cmake"
)