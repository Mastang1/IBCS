cmake_minimum_required(VERSION 3.16)

# Board fixtures use only the installed SDK. Host tests reuse the local target.
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
  project(ibcs_scenarios LANGUAGES CXX)
  find_package(IBCS CONFIG REQUIRED)
endif()

foreach(role IN ITEMS host card)
  set(target ibcs_scenario_${role})
  add_executable(${target} ${role}.cpp server.cpp locate.cpp control.cpp
                 result.cpp binary.cpp wire.cpp ../support/delay_peer.cpp)
  set_target_properties(${target} PROPERTIES CXX_STANDARD 17
                        CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
                        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
  target_include_directories(${target} PRIVATE ..)
  target_link_libraries(${target} PRIVATE IBCS::ibcs)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
endforeach()
