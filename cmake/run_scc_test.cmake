if(NOT DEFINED SCC_EXE OR NOT DEFINED SCC_DEMO_DIR OR NOT DEFINED WORK_DIR)
    message(FATAL_ERROR "SCC_EXE, SCC_DEMO_DIR and WORK_DIR are required")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
file(COPY "${SCC_DEMO_DIR}/HelloWorld.c" DESTINATION "${WORK_DIR}")

execute_process(
    COMMAND "${SCC_EXE}" -v
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE version_rc
    OUTPUT_VARIABLE version_output
    ERROR_VARIABLE version_error
)
message(STATUS "scc -v output: ${version_output}")
if(NOT version_rc EQUAL 0)
    message(FATAL_ERROR "scc -v failed (${version_rc}): ${version_error}")
endif()

if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    execute_process(
        COMMAND "${SCC_EXE}" -o HelloWorld HelloWorld.c
        WORKING_DIRECTORY "${WORK_DIR}"
        RESULT_VARIABLE macho_compile_rc
        OUTPUT_VARIABLE macho_compile_output
        ERROR_VARIABLE macho_compile_error
    )
    message(STATUS "macOS Mach-O compile output: ${macho_compile_output}${macho_compile_error}")
    if(NOT macho_compile_rc EQUAL 0)
        message(FATAL_ERROR "compiling Mach-O HelloWorld failed (${macho_compile_rc})")
    endif()
    if(NOT EXISTS "${WORK_DIR}/HelloWorld")
        message(FATAL_ERROR "HelloWorld Mach-O executable was not produced")
    endif()
    file(READ "${WORK_DIR}/HelloWorld" macho_magic LIMIT 4 HEX)
    string(TOUPPER "${macho_magic}" macho_magic)
    if(NOT macho_magic STREQUAL "CFFAEDFE")
        message(FATAL_ERROR "HelloWorld is not a 64-bit Mach-O file (magic=${macho_magic})")
    endif()
    execute_process(
        COMMAND "${WORK_DIR}/HelloWorld"
        WORKING_DIRECTORY "${WORK_DIR}"
        RESULT_VARIABLE macho_run_rc
        OUTPUT_VARIABLE macho_run_output
        ERROR_VARIABLE macho_run_error
    )
    message(STATUS "HelloWorld Mach-O output: ${macho_run_output}${macho_run_error}")
    if(NOT macho_run_rc EQUAL 0)
        message(FATAL_ERROR "running Mach-O HelloWorld failed (${macho_run_rc})")
    endif()
    if(NOT macho_run_output MATCHES "Hello World!")
        message(FATAL_ERROR "HelloWorld Mach-O did not print expected text: ${macho_run_output}")
    endif()
    return()
endif()

execute_process(
    COMMAND "${SCC_EXE}" -o HelloWorld.obj -c HelloWorld.c
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE compile_rc
    OUTPUT_VARIABLE compile_output
    ERROR_VARIABLE compile_error
)
message(STATUS "compile output: ${compile_output}${compile_error}")
if(NOT compile_rc EQUAL 0)
    message(FATAL_ERROR "compiling HelloWorld.c failed (${compile_rc})")
endif()

execute_process(
    COMMAND "${SCC_EXE}" -lmsvcrt -o HelloWorld.exe HelloWorld.obj
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE link_rc
    OUTPUT_VARIABLE link_output
    ERROR_VARIABLE link_error
)
message(STATUS "link output: ${link_output}${link_error}")
if(NOT link_rc EQUAL 0)
    message(FATAL_ERROR "linking HelloWorld.exe failed (${link_rc})")
endif()

if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    if(NOT EXISTS "${WORK_DIR}/HelloWorld.exe")
        message(FATAL_ERROR "HelloWorld.exe was not produced")
    endif()
    file(READ "${WORK_DIR}/HelloWorld.exe" pe_magic LIMIT 2 HEX)
    string(TOUPPER "${pe_magic}" pe_magic)
    if(NOT pe_magic STREQUAL "4D5A")
        message(FATAL_ERROR "HelloWorld.exe is not a PE file (magic=${pe_magic})")
    endif()
    message(STATUS "macOS host: verified PE output HelloWorld.exe (MZ header); skipping execution of Windows PE")
    return()
endif()

execute_process(
    COMMAND "${WORK_DIR}/HelloWorld.exe"
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE run_rc
    OUTPUT_VARIABLE run_output
    ERROR_VARIABLE run_error
)
message(STATUS "HelloWorld.exe output: ${run_output}${run_error}")
if(NOT run_rc EQUAL 0)
    message(FATAL_ERROR "running HelloWorld.exe failed (${run_rc})")
endif()
if(NOT run_output MATCHES "Hello World!")
    message(FATAL_ERROR "HelloWorld.exe did not print expected text: ${run_output}")
endif()