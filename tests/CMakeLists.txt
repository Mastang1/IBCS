cmake_minimum_required(VERSION 3.16)
project(ibcs_tests LANGUAGES C CXX)

get_filename_component(IBCS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
include("${IBCS_ROOT}/cmake/CompilerOptions.cmake")
include("${IBCS_ROOT}/cmake/Dependencies.cmake")
include("${CMAKE_CURRENT_SOURCE_DIR}/GTest.cmake")
find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_subdirectory("${IBCS_ROOT}/src" src)
include("${IBCS_ROOT}/cmake/Install.cmake")

# T013 最小限额树：M=38 的独立构建只定义并注册边界用例；默认树保留全部用例。
set(IBCS_SMALL_LIMIT_TREE FALSE)
if("${IBCS_MAX_MESSAGE_BYTES}" STREQUAL "38")
  set(IBCS_SMALL_LIMIT_TREE TRUE)
endif()

# T023 顺序策略树：IBCS_RESULT_PREFER_LATEST=0 的独立构建只注册策略用例
# T023；与最小限额树或配置覆盖树共用时按各树自身范围处理，不共用缓存或二进制。
set(IBCS_ORDERED_RESULT_TREE FALSE)
if("${IBCS_RESULT_PREFER_LATEST}" STREQUAL "0" AND NOT IBCS_SMALL_LIMIT_TREE)
  set(IBCS_ORDERED_RESULT_TREE TRUE)
endif()

include(Targets.cmake)
enable_testing()
include(Cases.cmake)
