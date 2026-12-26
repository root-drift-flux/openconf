cmake_minimum_required(VERSION 3.16)

project(openconf VERSION 2.1.1 LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(FetchContent)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(OPENCONF_BUILD_TESTS_DEFAULT ON)
else()
    set(OPENCONF_BUILD_TESTS_DEFAULT OFF)
endif()

option(OPENCONF_BUILD_TESTS "Build the openconf unit, model, and CLI tests" ${OPENCONF_BUILD_TESTS_DEFAULT})
option(OPENCONF_BUILD_STRESS "Build the large generated-document stress test" OFF)
option(OPENCONF_BUILD_BENCHMARKS "Build the benchmark runner" OFF)
option(OPENCONF_BUILD_FUZZER "Build the libFuzzer harness (requires Clang)" OFF)
option(OPENCONF_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(OPENCONF_FETCH_OPENHASH "Fetch openhash v2.0.0 when no installed openhash 2.0 package is found" ON)

set(OPENCONF_OPENHASH_GIT_URL "https://github.com/root-drift-flux/openhash.git")
# Full commit of the openhash v2.0.0 code. Fetching by SHA pins the exact source.
set(OPENCONF_OPENHASH_GIT_TAG "c32b406df1c8fab1274245721da24e14bbd5826c") # v2.0.0

# Source tree of openhash, needed only by the allocation-failure test and the
# fuzzer, which compile openhash source with test hooks or sanitizers. Left
# empty, it is populated automatically from the pinned tag or from
# FETCHCONTENT_SOURCE_DIR_* overrides.
set(OPENCONF_OPENHASH_SOURCE_DIR "" CACHE PATH "openhash source tree for test and fuzzer builds")

function(openconf_enable_warnings target)
    if(MSVC)
        # The portable C library functions used by the adapters (fopen,
        # strerror) produce MSVC C4996 "secure CRT" warnings. Those are
        # suppressed only here, so /WX still rejects every other warning.
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS)
        target_compile_options(${target} PRIVATE /W4)
        if(OPENCONF_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        if(OPENCONF_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

# Dependency on the openhash 2.0 package (v2.0.0). An installed package is
# preferred.
find_package(openhash 2.0 CONFIG QUIET)

# An older installed openhash is refused, even when fetching is enabled, so
# that an old copy cannot be used by accident.
if(NOT openhash_FOUND)
    find_package(openhash CONFIG QUIET)
    if(openhash_FOUND AND openhash_VERSION VERSION_LESS 2.0)
        message(FATAL_ERROR "openhash ${openhash_VERSION} is installed, but openconf needs openhash 2.0. Install openhash 2.0, or remove the old package from CMAKE_PREFIX_PATH.")
    endif()
endif()

if(NOT openhash_FOUND)
    if(NOT OPENCONF_FETCH_OPENHASH)
        message(FATAL_ERROR "openhash 2.0 was not found. Install it, set CMAKE_PREFIX_PATH, or enable OPENCONF_FETCH_OPENHASH.")
    endif()
    # Options of the fetched project are set as normal variables so that the
    # cache of the consuming build is not changed.
    set(OPENHASH_BUILD_TESTS OFF)
    set(OPENHASH_BUILD_STRESS OFF)
    set(OPENHASH_BUILD_BENCHMARKS OFF)
    set(OPENHASH_BUILD_FUZZER OFF)
    set(OPENHASH_WARNINGS_AS_ERRORS OFF)
    FetchContent_Declare(openhash
        GIT_REPOSITORY ${OPENCONF_OPENHASH_GIT_URL}
        GIT_TAG ${OPENCONF_OPENHASH_GIT_TAG}
    )
    FetchContent_MakeAvailable(openhash)
    set(OPENCONF_OPENHASH_FETCHED ON)
endif()

if(NOT TARGET openhash::openhash)
    message(FATAL_ERROR "openhash::openhash target is unavailable")
endif()

if((OPENCONF_BUILD_TESTS OR OPENCONF_BUILD_FUZZER) AND OPENCONF_OPENHASH_SOURCE_DIR STREQUAL "")
    if(DEFINED openhash_SOURCE_DIR)
        set(OPENCONF_OPENHASH_SOURCE_DIR "${openhash_SOURCE_DIR}")
    else()
        FetchContent_Declare(openhash_source
            GIT_REPOSITORY ${OPENCONF_OPENHASH_GIT_URL}
            GIT_TAG ${OPENCONF_OPENHASH_GIT_TAG}
        )
        FetchContent_Populate(openhash_source)
        set(OPENCONF_OPENHASH_SOURCE_DIR "${openhash_source_SOURCE_DIR}")
    endif()
endif()

add_library(openconf STATIC openconf.c)
add_library(openconf::openconf ALIAS openconf)
target_compile_features(openconf PUBLIC c_std_11)
target_include_directories(openconf
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
target_link_libraries(openconf PRIVATE openhash::openhash)
set_target_properties(openconf PROPERTIES
    PUBLIC_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/openconf.h"
)
openconf_enable_warnings(openconf)

# Shared stdio code plus the adapter for standard input on this system.
set(OPENCONF_PLATFORM_SOURCE src/platform_stdio.c)
if(WIN32)
    list(APPEND OPENCONF_PLATFORM_SOURCE src/platform_win32.c)
else()
    list(APPEND OPENCONF_PLATFORM_SOURCE src/platform_posix.c)
endif()

add_executable(openconf-check
    cli/openconf_check.c
    cli/openconf_cli.c
    cli/openconf_display.c
    ${OPENCONF_PLATFORM_SOURCE}
)
target_compile_features(openconf-check PRIVATE c_std_11)
target_include_directories(openconf-check PRIVATE cli src)
target_link_libraries(openconf-check PRIVATE openconf::openconf)
openconf_enable_warnings(openconf-check)

if(OPENCONF_BUILD_TESTS)
    enable_testing()

    add_executable(test_openconf tests/test_openconf.c)
    target_compile_features(test_openconf PRIVATE c_std_11)
    target_link_libraries(test_openconf PRIVATE openconf::openconf)
    openconf_enable_warnings(test_openconf)
    add_test(NAME openconf_unit COMMAND test_openconf)

    add_executable(test_openconf_model tests/test_openconf_model.c)
    target_compile_features(test_openconf_model PRIVATE c_std_11)
    target_link_libraries(test_openconf_model PRIVATE openconf::openconf)
    openconf_enable_warnings(test_openconf_model)
    add_test(NAME openconf_model COMMAND test_openconf_model)

    if(OPENCONF_OPENHASH_SOURCE_DIR STREQUAL "")
        message(FATAL_ERROR "openhash source is required for the allocation test")
    endif()
    # The allocation test compiles the core and the openhash source directly so
    # that the test-only hooks are available. The hooks are not installed.
    add_executable(test_openconf_alloc
        tests/test_openconf_alloc.c
        openconf.c
        ${OPENCONF_OPENHASH_SOURCE_DIR}/hashmap.c
    )
    target_compile_features(test_openconf_alloc PRIVATE c_std_11)
    target_compile_definitions(test_openconf_alloc PRIVATE OPENCONF_TESTING OPENHASH_TESTING)
    target_include_directories(test_openconf_alloc PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${OPENCONF_OPENHASH_SOURCE_DIR}
    )
    openconf_enable_warnings(test_openconf_alloc)
    add_test(NAME openconf_alloc COMMAND test_openconf_alloc)

    # The CLI test compiles the parser directly so that the out-of-memory hook
    # is available. The hook is not installed.
    add_executable(test_openconf_cli tests/test_openconf_cli.c cli/openconf_cli.c
        cli/openconf_display.c ${OPENCONF_PLATFORM_SOURCE} openconf.c
    )
    target_compile_features(test_openconf_cli PRIVATE c_std_11)
    target_compile_definitions(test_openconf_cli PRIVATE OPENCONF_TESTING)
    target_include_directories(test_openconf_cli PRIVATE cli src ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(test_openconf_cli PRIVATE openhash::openhash)
    openconf_enable_warnings(test_openconf_cli)
    add_test(NAME openconf_cli COMMAND test_openconf_cli ${CMAKE_CURRENT_BINARY_DIR})

    add_executable(test_openconf_display tests/test_openconf_display.c
        cli/openconf_display.c
    )
    target_compile_features(test_openconf_display PRIVATE c_std_11)
    target_include_directories(test_openconf_display PRIVATE cli)
    openconf_enable_warnings(test_openconf_display)
    add_test(NAME openconf_display COMMAND test_openconf_display
        ${CMAKE_CURRENT_BINARY_DIR})

    # Uses the same platform adapter as the executable, on every operating system.
    add_executable(test_openconf_platform tests/test_openconf_platform.c
        ${OPENCONF_PLATFORM_SOURCE}
    )
    target_compile_features(test_openconf_platform PRIVATE c_std_11)
    target_include_directories(test_openconf_platform PRIVATE src)
    openconf_enable_warnings(test_openconf_platform)
    add_test(NAME openconf_platform COMMAND test_openconf_platform ${CMAKE_CURRENT_BINARY_DIR})

    # Runs the built executable itself, on every operating system, with the
    # fixtures. tests/fixtures/crlf.ini is stored with -text in .gitattributes,
    # so its CRLF bytes are the same in every checkout.
    set(openconf_check_script ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli_exit_check.cmake)
    add_test(NAME openconf_check_valid_fixture COMMAND ${CMAKE_COMMAND}
        -DCHECK_BIN=$<TARGET_FILE:openconf-check>
        -DCHECK_ARG=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/valid.ini
        -DEXPECT_EXIT=0 -P ${openconf_check_script})
    add_test(NAME openconf_check_invalid_fixture COMMAND ${CMAKE_COMMAND}
        -DCHECK_BIN=$<TARGET_FILE:openconf-check>
        -DCHECK_ARG=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/invalid.ini
        -DEXPECT_EXIT=1 "-DEXPECT_STDERR=invalid.ini:3:5: error: missing '='"
        -P ${openconf_check_script})
    add_test(NAME openconf_check_missing_file COMMAND ${CMAKE_COMMAND}
        -DCHECK_BIN=$<TARGET_FILE:openconf-check>
        -DCHECK_ARG=${CMAKE_CURRENT_BINARY_DIR}/does_not_exist.ini
        -DEXPECT_EXIT=2 -P ${openconf_check_script})
    add_test(NAME openconf_check_stdin_crlf COMMAND ${CMAKE_COMMAND}
        -DCHECK_BIN=$<TARGET_FILE:openconf-check>
        -DCHECK_ARG=-
        -DINPUT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/crlf.ini
        -DEXPECT_EXIT=0 -P ${openconf_check_script})

    if(UNIX)
        # A device with no end must stop at the input limit, as a file and as
        # standard input. The FIFO case checks that a FIFO is read by bytes.
        add_test(NAME openconf_check_devzero_file COMMAND ${CMAKE_COMMAND}
            -DCHECK_BIN=$<TARGET_FILE:openconf-check>
            -DCHECK_ARG=/dev/zero
            -DEXPECT_EXIT=2 "-DEXPECT_STDERR=input too large"
            -P ${openconf_check_script})
        add_test(NAME openconf_check_devzero_stdin COMMAND ${CMAKE_COMMAND}
            -DCHECK_BIN=$<TARGET_FILE:openconf-check>
            -DCHECK_ARG=-
            -DINPUT_FILE=/dev/zero
            -DEXPECT_EXIT=2 "-DEXPECT_STDERR=<stdin>: error: input too large"
            -P ${openconf_check_script})
        add_test(NAME openconf_check_fifo COMMAND sh
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/fifo_check.sh
            $<TARGET_FILE:openconf-check> ${CMAKE_CURRENT_BINARY_DIR})
        set_tests_properties(openconf_check_devzero_file
            openconf_check_devzero_stdin openconf_check_fifo
            PROPERTIES TIMEOUT 120)
        # A failing standard error must raise a syntax error's exit 1 to 2.
        # The script skips when the system has no device that fails writes.
        add_test(NAME openconf_check_full_stderr COMMAND sh
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/full_stderr_check.sh
            $<TARGET_FILE:openconf-check>
            ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/invalid.ini)
        set_tests_properties(openconf_check_full_stderr PROPERTIES
            SKIP_RETURN_CODE 77)
    endif()
endif()

if(OPENCONF_BUILD_STRESS)
    add_executable(test_openconf_stress tests/stress_openconf.c)
    target_compile_features(test_openconf_stress PRIVATE c_std_11)
    target_link_libraries(test_openconf_stress PRIVATE openconf::openconf)
    openconf_enable_warnings(test_openconf_stress)
    if(OPENCONF_BUILD_TESTS)
        add_test(NAME openconf_stress COMMAND test_openconf_stress)
    endif()
endif()

if(OPENCONF_BUILD_BENCHMARKS)
    add_executable(bench_openconf bench/bench_openconf.c)
    target_compile_features(bench_openconf PRIVATE c_std_11)
    target_link_libraries(bench_openconf PRIVATE openconf::openconf)
    openconf_enable_warnings(bench_openconf)
    if(OPENCONF_BUILD_TESTS)
        add_test(NAME openconf_bench_smoke COMMAND bench_openconf 1)
    endif()
endif()

if(OPENCONF_BUILD_FUZZER)
    if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "OPENCONF_BUILD_FUZZER requires Clang")
    endif()
    add_executable(fuzz_openconf
        fuzz/fuzz_openconf.c
        openconf.c
        ${OPENCONF_OPENHASH_SOURCE_DIR}/hashmap.c
    )
    target_compile_features(fuzz_openconf PRIVATE c_std_11)
    target_include_directories(fuzz_openconf PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${OPENCONF_OPENHASH_SOURCE_DIR}
    )
    target_compile_options(fuzz_openconf PRIVATE
        -fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer
    )
    target_link_options(fuzz_openconf PRIVATE
        -fsanitize=fuzzer,address,undefined
    )
    openconf_enable_warnings(fuzz_openconf)
endif()

install(TARGETS openconf
    EXPORT openconfTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(TARGETS openconf-check
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

set(OPENCONF_CMAKE_INSTALL_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/openconf")

install(EXPORT openconfTargets
    FILE openconfTargets.cmake
    NAMESPACE openconf::
    DESTINATION ${OPENCONF_CMAKE_INSTALL_DIR}
)

configure_package_config_file(
    cmake/openconfConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/openconfConfig.cmake"
    INSTALL_DESTINATION ${OPENCONF_CMAKE_INSTALL_DIR}
)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/openconfConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/openconfConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/openconfConfigVersion.cmake"
    DESTINATION ${OPENCONF_CMAKE_INSTALL_DIR}
)
