cmake_minimum_required(VERSION 3.16)

project(ibcs_consumer LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(IBCS CONFIG REQUIRED)

add_executable(ibcs_consumer_c main.c)
target_link_libraries(ibcs_consumer_c PRIVATE IBCS::ibcs)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(ibcs_consumer_c PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()

add_executable(ibcs_consumer_cpp main.cpp)
target_link_libraries(ibcs_consumer_cpp PRIVATE IBCS::ibcs)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(ibcs_consumer_cpp PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
