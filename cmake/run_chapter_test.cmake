if(NOT DEFINED CHAPTER_EXE OR NOT DEFINED DEMO_FILE OR NOT DEFINED WORK_DIR OR NOT DEFINED EXPECT_TEXT)
    message(FATAL_ERROR "CHAPTER_EXE, DEMO_FILE, WORK_DIR and EXPECT_TEXT are required")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

get_filename_component(DEMO_NAME "${DEMO_FILE}" NAME)
file(COPY "${DEMO_FILE}" DESTINATION "${WORK_DIR}")

# These early chapter programs return 1 even on success, so rely on output
# markers (and optionally the generated file) instead of the exit code.
execute_process(
    COMMAND "${CHAPTER_EXE}" "${DEMO_NAME}"
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE run_rc
    OUTPUT_VARIABLE run_output
    ERROR_VARIABLE run_error
    TIMEOUT 60
)
message(STATUS "${DEMO_NAME} output (exit ${run_rc}): ${run_output}${run_error}")
if(NOT run_output MATCHES "${EXPECT_TEXT}")
    message(FATAL_ERROR "output did not contain '${EXPECT_TEXT}' (exit ${run_rc}): ${run_output}${run_error}")
endif()
if(DEFINED EXPECT_FILE AND NOT EXISTS "${WORK_DIR}/${EXPECT_FILE}")
    message(FATAL_ERROR "expected output file is missing: ${EXPECT_FILE}")
endif()