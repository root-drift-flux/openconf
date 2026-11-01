# Runs openconf-check with one argument and checks its exit status and, when
# given, a substring of standard error. A CMake script keeps the test the same
# on every operating system. Variables are passed with -D:
#   CHECK_BIN      path to the executable (required)
#   CHECK_ARG      the single argument, or "-" for standard input (required)
#   EXPECT_EXIT    expected exit status (required)
#   EXPECT_STDERR  substring that standard error must contain (optional)
#   INPUT_FILE     file that is fed to standard input (optional)

foreach(var CHECK_BIN CHECK_ARG EXPECT_EXIT)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "${var} is required")
    endif()
endforeach()

if(DEFINED INPUT_FILE)
    execute_process(
        COMMAND ${CHECK_BIN} ${CHECK_ARG}
        INPUT_FILE ${INPUT_FILE}
        RESULT_VARIABLE status
        OUTPUT_QUIET
        ERROR_VARIABLE stderr_text)
else()
    execute_process(
        COMMAND ${CHECK_BIN} ${CHECK_ARG}
        RESULT_VARIABLE status
        OUTPUT_QUIET
        ERROR_VARIABLE stderr_text)
endif()

if(NOT "${status}" STREQUAL "${EXPECT_EXIT}")
    message(FATAL_ERROR
        "exit status ${status}, expected ${EXPECT_EXIT}\n${stderr_text}")
endif()

if(DEFINED EXPECT_STDERR)
    string(FIND "${stderr_text}" "${EXPECT_STDERR}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR
            "stderr does not contain '${EXPECT_STDERR}':\n${stderr_text}")
    endif()
endif()
