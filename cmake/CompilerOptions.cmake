set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 编译期配置覆盖（06 §3.4）：空串使用 ibcs_config.h 默认值；非空字符串（含显式 "0"）
# 作为编译定义传播，不能按 CMake 真假值判断，否则显式 0 会被当作空值丢弃。
set(IBCS_CONFIG_DEFINITIONS "")
foreach(_ibcs_config_name IN ITEMS
        IBCS_MAX_MESSAGE_BYTES IBCS_SNDHWM IBCS_RCVHWM
        IBCS_DEFAULT_TIMEOUT_MS IBCS_RESULT_PREFER_LATEST)
  # Only a standalone project owns these cache entries. Older CMake versions
  # can erase a parent's normal variable when first creating a cache entry.
  if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(${_ibcs_config_name} "" CACHE STRING
        "Compile-time ${_ibcs_config_name} override (empty uses ibcs_config.h default)")
  endif()
  if(NOT "${${_ibcs_config_name}}" STREQUAL "")
    list(APPEND IBCS_CONFIG_DEFINITIONS "${_ibcs_config_name}=${${_ibcs_config_name}}")
  endif()
endforeach()

function(ibcs_enable_project_warnings target)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
endfunction()
