cmake_minimum_required(VERSION 3.16)

# SuperPing version: "Beta 0.04", going up by 0.01 per release. Windows file versions map 0.04 -> 0.4.0.0,
# 0.10 -> 0.10.0.0, 1.00 -> 1.0.0.0 (major . hundredths).
set(SUPERPING_VERSION "0.04")
string(REGEX MATCH "^([0-9]+)\\.([0-9][0-9])$" _sp_ver "${SUPERPING_VERSION}")
set(SUPERPING_VER_MAJOR ${CMAKE_MATCH_1})
math(EXPR SUPERPING_VER_MINOR "1${CMAKE_MATCH_2} - 100")
project(superping VERSION ${SUPERPING_VER_MAJOR}.${SUPERPING_VER_MINOR}.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(SUPERPING_STATIC "Link the executables statically where the platform allows it" ON)
option(SUPERPING_BUILD_TESTS "Build the doctest test runner" ON)
option(SUPERPING_BUILD_GUI "Build the SuperPing desktop app (needs wxWidgets 3.2+, 3.3.4+ recommended)" OFF)
option(SUPERPING_WX_FETCH "SUPERPING_BUILD_GUI: download and build wxWidgets 3.3.4 statically instead of using an installed one" OFF)

# ---- core library (everything except the UIs)
add_library(superping_core STATIC
  src/timeutil.cpp src/stats.cpp src/icmp_common.cpp src/icmp_posix.cpp src/icmp_windows.cpp
  src/engine.cpp src/dashboard.cpp src/csvlog.cpp src/rate_limit.cpp src/analysis.cpp src/ping_options.cpp src/cli.cpp)
target_include_directories(superping_core PUBLIC src third_party)
target_compile_definitions(superping_core PUBLIC SUPERPING_VERSION="${SUPERPING_VERSION}")
if(MSVC)
  target_compile_options(superping_core PRIVATE /W4 /utf-8 /EHsc)
  target_compile_definitions(superping_core PUBLIC _CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN _WINSOCK_DEPRECATED_NO_WARNINGS)
else()
  target_compile_options(superping_core PRIVATE -Wall -Wextra)
endif()
if(WIN32)
  target_compile_definitions(superping_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0601)
  target_link_libraries(superping_core PUBLIC iphlpapi ws2_32)
endif()
find_package(Threads REQUIRED)
target_link_libraries(superping_core PUBLIC Threads::Threads)

function(superping_static tgt)
  if(NOT MSVC AND NOT APPLE)
    target_link_options(${tgt} PRIVATE $<$<CONFIG:Release,MinSizeRel>:-s>)   # strip symbols
  endif()
  if(NOT SUPERPING_STATIC)
    return()
  endif()
  if(MSVC)
    set_property(TARGET ${tgt} PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  elseif(WIN32)                       # MinGW: no libstdc++/libgcc/winpthread DLLs
    target_link_options(${tgt} PRIVATE -static -static-libgcc -static-libstdc++)
  elseif(APPLE)                       # macOS: no fully static binaries
  else()                              # Linux: static libstdc++/libgcc; glibc stays shared so DNS (NSS) works
    target_link_options(${tgt} PRIVATE -static-libgcc -static-libstdc++)
  endif()
endfunction()

if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  set_property(TARGET superping_core PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ---- CLI
set(SUPERPING_CLI_SOURCES src/main.cpp)
if(WIN32)
  configure_file(gui/res/superping-cli.rc.in ${CMAKE_CURRENT_BINARY_DIR}/superping-cli.rc @ONLY)
  list(APPEND SUPERPING_CLI_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/superping-cli.rc)
endif()
add_executable(superping ${SUPERPING_CLI_SOURCES})
target_link_libraries(superping PRIVATE superping_core)
if(WIN32)
  target_link_libraries(superping PRIVATE shell32)
endif()
superping_static(superping)
install(TARGETS superping RUNTIME DESTINATION bin)

# ---- desktop app (optional; the CLI never depends on it)
if(SUPERPING_BUILD_GUI)
  include(cmake/gui.cmake)
endif()

# ---- tests
if(SUPERPING_BUILD_TESTS)
  enable_testing()
  file(GLOB SUPERPING_TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp)
  add_executable(superping_tests ${SUPERPING_TEST_SOURCES})
  target_link_libraries(superping_tests PRIVATE superping_core)
  target_compile_definitions(superping_tests PRIVATE SUPERPING_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  superping_static(superping_tests)
  if(MSVC)
    target_compile_options(superping_tests PRIVATE /utf-8 /EHsc)
  endif()
  add_test(NAME superping_tests COMMAND superping_tests)
  add_test(NAME superping_version COMMAND superping --version)
  set_tests_properties(superping_version PROPERTIES PASS_REGULAR_EXPRESSION "SuperPing Beta ${SUPERPING_VERSION}")
  add_executable(superping_sample_log tools/make_sample_log.cpp)
  target_link_libraries(superping_sample_log PRIVATE superping_core)
  add_test(NAME superping_make_sample COMMAND superping_sample_log ${CMAKE_CURRENT_BINARY_DIR}/sample_week.csv)
  set_tests_properties(superping_make_sample PROPERTIES FIXTURES_SETUP sample_log)
  add_test(NAME superping_analyze_sample COMMAND superping --analyze ${CMAKE_CURRENT_BINARY_DIR}/sample_week.csv --color never)
  set_tests_properties(superping_analyze_sample PROPERTIES FIXTURES_REQUIRED sample_log
    PASS_REGULAR_EXPRESSION "Outages cluster weekdays 6[^ ]+8 PM")
endif()
