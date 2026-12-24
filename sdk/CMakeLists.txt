cmake_minimum_required(VERSION 3.16)
project(ibcs_examples LANGUAGES C)

# An unpacked SDK must use its own package, even with a stale CMake cache.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/lib/cmake/IBCS/IBCSConfig.cmake")
  set(IBCS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/lib/cmake/IBCS")
endif()
find_package(IBCS CONFIG REQUIRED)

foreach(example IN ITEMS rpc_server rpc_client stream_tx stream_rx)
  add_executable(${example} examples/${example}.c)
  set_target_properties(${example} PROPERTIES
                        C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  target_link_libraries(${example} PRIVATE IBCS::ibcs)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${example} PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
endforeach()
