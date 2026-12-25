cmake_minimum_required(VERSION 3.16)

project(ibcs LANGUAGES C CXX)

set(IBCS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
include("${IBCS_ROOT}/cmake/CompilerOptions.cmake")
include("${IBCS_ROOT}/cmake/Dependencies.cmake")

add_subdirectory(src)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  include(cmake/Install.cmake)
endif()
