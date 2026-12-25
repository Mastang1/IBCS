cmake_minimum_required(VERSION 3.16)

project(ibcs LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(IBCS_BUILD_TESTS "Build host tests" ON)

# 编译期配置覆盖（06 §3.4）：空串使用 ibcs_config.h 默认值；非空字符串（含显式 "0"）
# 作为编译定义传播，不能按 CMake 真假值判断，否则显式 0 会被当作空值丢弃。
foreach(_ibcs_config_name IN ITEMS
        IBCS_MAX_MESSAGE_BYTES IBCS_SNDHWM IBCS_RCVHWM
        IBCS_DEFAULT_TIMEOUT_MS IBCS_RESULT_PREFER_LATEST)
  set(${_ibcs_config_name} "" CACHE STRING
      "Compile-time ${_ibcs_config_name} override (empty uses ibcs_config.h default)")
endforeach()
set(IBCS_CONFIG_DEFINITIONS "")
foreach(_ibcs_config_name IN ITEMS
        IBCS_MAX_MESSAGE_BYTES IBCS_SNDHWM IBCS_RCVHWM
        IBCS_DEFAULT_TIMEOUT_MS IBCS_RESULT_PREFER_LATEST)
  if(NOT "${${_ibcs_config_name}}" STREQUAL "")
    list(APPEND IBCS_CONFIG_DEFINITIONS "${_ibcs_config_name}=${${_ibcs_config_name}}")
  endif()
endforeach()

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

# No prefix selects a local, per-build dependency tree. An explicit prefix
# remains strict, including when it is empty on disk or a cross SDK.
if("${CMAKE_PREFIX_PATH}" STREQUAL "")
  include(cmake/OfflineDeps.cmake)
  ibcs_prepare_dependencies()
endif()
# Do not retain imported package paths across changes of prefix.
foreach(pkg IN ITEMS ZeroMQ cppzmq GTest)
  unset(${pkg}_DIR CACHE)
endforeach()

# 依赖只允许来自 CMAKE_PREFIX_PATH 指向的隔离前缀，禁止回退系统包。
set(IBCS_DEPS_PATHS ${CMAKE_PREFIX_PATH})

function(ibcs_require_inside_prefix label path)
  get_filename_component(_real "${path}" REALPATH)
  set(_inside FALSE)
  foreach(_prefix IN LISTS IBCS_DEPS_PATHS)
    get_filename_component(_prefix_real "${_prefix}" REALPATH)
    string(FIND "${_real}/" "${_prefix_real}/" _position)
    if(_position EQUAL 0)
      set(_inside TRUE)
      break()
    endif()
  endforeach()
  if(NOT _inside)
    message(FATAL_ERROR "IBCS: ${label} '${path}' resolves outside CMAKE_PREFIX_PATH")
  endif()
endfunction()

find_package(ZeroMQ 4.3.5 EXACT CONFIG REQUIRED PATHS ${IBCS_DEPS_PATHS} NO_DEFAULT_PATH)
find_package(cppzmq 4.10.0 EXACT CONFIG REQUIRED PATHS ${IBCS_DEPS_PATHS} NO_DEFAULT_PATH)
if(IBCS_BUILD_TESTS)
  find_package(GTest 1.14.0 EXACT CONFIG REQUIRED PATHS ${IBCS_DEPS_PATHS} NO_DEFAULT_PATH)
endif()

# 核对解析结果位于指定前缀内，版本精确，头文件与传递链接正确。
ibcs_require_inside_prefix("ZeroMQ package" "${ZeroMQ_DIR}")
ibcs_require_inside_prefix("cppzmq package" "${cppzmq_DIR}")
if(IBCS_BUILD_TESTS)
  ibcs_require_inside_prefix("GTest package" "${GTest_DIR}")
endif()

if(NOT TARGET libzmq)
  message(FATAL_ERROR "IBCS: ZeroMQ shared library target libzmq not found")
endif()
get_target_property(_libzmq_location libzmq LOCATION)
if(NOT _libzmq_location)
  message(FATAL_ERROR "IBCS: libzmq imported location missing")
endif()
ibcs_require_inside_prefix("libzmq library" "${_libzmq_location}")
get_target_property(_libzmq_soname libzmq IMPORTED_SONAME_RELEASE)
if(NOT _libzmq_soname STREQUAL "libzmq.so.5")
  message(FATAL_ERROR "IBCS: libzmq SONAME must be libzmq.so.5, got '${_libzmq_soname}'")
endif()
if(NOT ZeroMQ_INCLUDE_DIR)
  message(FATAL_ERROR "IBCS: ZeroMQ_INCLUDE_DIR missing")
endif()
foreach(_dir IN LISTS ZeroMQ_INCLUDE_DIR)
  ibcs_require_inside_prefix("ZeroMQ include directory" "${_dir}")
  ibcs_require_inside_prefix("ZeroMQ header" "${_dir}/zmq.h")
  if(NOT EXISTS "${_dir}/zmq.h")
    message(FATAL_ERROR "IBCS: zmq.h missing in ${_dir}")
  endif()
endforeach()

if(NOT TARGET cppzmq)
  message(FATAL_ERROR "IBCS: cppzmq target not found")
endif()
get_target_property(_cppzmq_includes cppzmq INTERFACE_INCLUDE_DIRECTORIES)
if(NOT _cppzmq_includes)
  message(FATAL_ERROR "IBCS: cppzmq include directories missing")
endif()
set(_zmq_hpp_found FALSE)
foreach(_dir IN LISTS _cppzmq_includes)
  ibcs_require_inside_prefix("cppzmq include directory" "${_dir}")
  if(EXISTS "${_dir}/zmq.hpp")
    ibcs_require_inside_prefix("cppzmq header" "${_dir}/zmq.hpp")
    set(_zmq_hpp_found TRUE)
  endif()
endforeach()
if(NOT _zmq_hpp_found)
  message(FATAL_ERROR "IBCS: zmq.hpp missing in cppzmq include directories")
endif()
get_target_property(_cppzmq_links cppzmq INTERFACE_LINK_LIBRARIES)
if(NOT "libzmq" IN_LIST _cppzmq_links)
  message(FATAL_ERROR "IBCS: cppzmq must link libzmq, got '${_cppzmq_links}'")
endif()

# ELF 架构核对：共享库必须与当前构建目标架构一致。
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
  set(IBCS_ELF_CLASS "02")
  set(IBCS_ELF_MACHINE "003e")
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)$")
  set(IBCS_ELF_CLASS "02")
  set(IBCS_ELF_MACHINE "00b7")
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(i386|i686|x86)$")
  set(IBCS_ELF_CLASS "01")
  set(IBCS_ELF_MACHINE "0003")
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(armv7l|armv7|arm)$")
  set(IBCS_ELF_CLASS "01")
  set(IBCS_ELF_MACHINE "0028")
else()
  message(FATAL_ERROR "IBCS: unsupported CMAKE_SYSTEM_PROCESSOR '${CMAKE_SYSTEM_PROCESSOR}'")
endif()

function(ibcs_check_elf label path)
  file(READ "${path}" _magic OFFSET 0 LIMIT 4 HEX)
  file(READ "${path}" _class OFFSET 4 LIMIT 1 HEX)
  file(READ "${path}" _data OFFSET 5 LIMIT 1 HEX)
  file(READ "${path}" _machine OFFSET 18 LIMIT 2 HEX)
  if(NOT _magic STREQUAL "7f454c46")
    message(FATAL_ERROR "IBCS: ${label} is not an ELF file: ${path}")
  endif()
  if(_data STREQUAL "01")
    string(SUBSTRING "${_machine}" 0 2 _low)
    string(SUBSTRING "${_machine}" 2 2 _high)
    set(_machine "${_high}${_low}")
  endif()
  string(TOLOWER "${_machine}" _machine)
  if(NOT _class STREQUAL IBCS_ELF_CLASS OR NOT _machine STREQUAL IBCS_ELF_MACHINE)
    message(FATAL_ERROR "IBCS: ${label} architecture mismatch: class ${_class}, machine ${_machine}")
  endif()
endfunction()

ibcs_check_elf("libzmq" "${_libzmq_location}")

if(IBCS_BUILD_TESTS)
  if(NOT TARGET GTest::gtest OR NOT TARGET GTest::gtest_main)
    message(FATAL_ERROR "IBCS: GTest targets missing")
  endif()
  foreach(_target IN ITEMS GTest::gtest GTest::gtest_main)
    get_target_property(_gtest_location ${_target} LOCATION)
    if(NOT EXISTS "${_gtest_location}")
      message(FATAL_ERROR "IBCS: ${_target} library location missing")
    endif()
    ibcs_require_inside_prefix("${_target} library" "${_gtest_location}")
  endforeach()
  set(_gtest_header_found FALSE)
  get_target_property(_gtest_includes GTest::gtest INTERFACE_INCLUDE_DIRECTORIES)
  foreach(_dir IN LISTS _gtest_includes)
    ibcs_require_inside_prefix("GTest include directory" "${_dir}")
    if(EXISTS "${_dir}/gtest/gtest.h")
      ibcs_require_inside_prefix("GTest header" "${_dir}/gtest/gtest.h")
      set(_gtest_header_found TRUE)
    endif()
  endforeach()
  if(NOT _gtest_header_found)
    message(FATAL_ERROR "IBCS: gtest/gtest.h missing")
  endif()
endif()

message(STATUS "IBCS dependency: ZeroMQ ${ZeroMQ_VERSION} ${ZeroMQ_DIR}")
message(STATUS "IBCS dependency: cppzmq ${cppzmq_VERSION} ${cppzmq_DIR}")
if(IBCS_BUILD_TESTS)
  message(STATUS "IBCS dependency: GTest ${GTest_VERSION} ${GTest_DIR}")
endif()

function(ibcs_enable_project_warnings target)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
  endif()
endfunction()

# M2-M6 内部实现静态库：PIC、默认隐藏符号，仅由测试与共享库私有链接。
add_library(ibcs_core STATIC src/endpoint.cpp src/deadline.cpp
                             src/context.cpp src/stream_queue.cpp
                             src/transport.cpp src/channel.cpp src/server.cpp)
set_target_properties(ibcs_core PROPERTIES
                      POSITION_INDEPENDENT_CODE ON
                      CXX_VISIBILITY_PRESET hidden
                      VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(ibcs_core PRIVATE
                           ${CMAKE_CURRENT_SOURCE_DIR}/src
                           ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_definitions(ibcs_core PRIVATE ${IBCS_CONFIG_DEFINITIONS})
target_link_libraries(ibcs_core PRIVATE cppzmq)
ibcs_enable_project_warnings(ibcs_core)

# M1 公开 C ABI 共享库：默认隐藏，api.cpp 已实现定义显式默认可见，
# 并以版本脚本白名单限制导出；编译期配置定义向消费方公开传播。
# Compile the same ABI boundary once for the shared library and fault test.
add_library(ibcs_api OBJECT src/api.cpp)
set_target_properties(ibcs_api PROPERTIES POSITION_INDEPENDENT_CODE ON
                      CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(ibcs_api PRIVATE src include)
target_compile_definitions(ibcs_api PRIVATE ${IBCS_CONFIG_DEFINITIONS})
ibcs_enable_project_warnings(ibcs_api)

add_library(ibcs SHARED $<TARGET_OBJECTS:ibcs_api>)
set_target_properties(ibcs PROPERTIES
                      OUTPUT_NAME ibcs_v3
                      LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/ibcs.map"
                      CXX_VISIBILITY_PRESET hidden
                      VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(ibcs PUBLIC
                           $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
                           $<INSTALL_INTERFACE:include>)
target_compile_definitions(ibcs PUBLIC ${IBCS_CONFIG_DEFINITIONS})
target_link_libraries(ibcs PRIVATE ibcs_core)
target_link_options(ibcs PRIVATE
                    "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/src/ibcs.map")

# 安装布局（06 §3.2）：公开头平铺到 include/，共享库到 lib/，CMake 包配置
# 导出 IBCS::ibcs 并随接口传播配置定义；ibcs_core 与测试目标不安装。
include(CMakePackageConfigHelpers)
set(IBCS_INSTALL_CMAKEDIR "lib/cmake/IBCS")
install(TARGETS ibcs EXPORT IBCSTargets
        LIBRARY DESTINATION lib
        ARCHIVE DESTINATION lib
        RUNTIME DESTINATION bin)
install(FILES include/ibcs.h include/ibcs_config.h DESTINATION include)
install(EXPORT IBCSTargets
        FILE IBCSTargets.cmake
        NAMESPACE IBCS::
        DESTINATION "${IBCS_INSTALL_CMAKEDIR}")
configure_package_config_file(
    cmake/IBCSConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/IBCSConfig.cmake"
    INSTALL_DESTINATION "${IBCS_INSTALL_CMAKEDIR}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/IBCSConfig.cmake"
        DESTINATION "${IBCS_INSTALL_CMAKEDIR}")

# Keep the default installation minimal. Add these files only on request.
install(FILES sdk/CMakeLists.txt DESTINATION . COMPONENT SDK EXCLUDE_FROM_ALL)
install(FILES sdk/examples/rpc_client.c sdk/examples/rpc_server.c
              sdk/examples/stream_tx.c sdk/examples/stream_rx.c
        DESTINATION examples COMPONENT SDK EXCLUDE_FROM_ALL)
install(FILES sdk/docs/quick-start.md sdk/docs/api-reference.md
              sdk/docs/integration-manual.md
        DESTINATION docs COMPONENT SDK EXCLUDE_FROM_ALL)

if(IBCS_BUILD_TESTS)
  find_package(Python3 COMPONENTS Interpreter REQUIRED)

  if(NOT IBCS_ORDERED_RESULT_TREE)
    add_executable(ibcs_peer tests/tools/peer.cpp)
    target_link_libraries(ibcs_peer PRIVATE cppzmq)
    ibcs_enable_project_warnings(ibcs_peer)
  endif()

  # T014：仅测试构建的 LD_PRELOAD 故障注入 shim；单独链接 dl 以转发真实
  # libzmq 符号，不链接、不安装进产品或安装前缀。
  if(NOT IBCS_SMALL_LIMIT_TREE AND NOT IBCS_ORDERED_RESULT_TREE)
    add_library(ibcs_fault_shim SHARED tests/support/fault_shim.cpp)
    target_include_directories(ibcs_fault_shim PRIVATE
                               ${CMAKE_CURRENT_SOURCE_DIR}/tests
                               ${ZeroMQ_INCLUDE_DIR})
    target_link_libraries(ibcs_fault_shim PRIVATE ${CMAKE_DL_LIBS})
    ibcs_enable_project_warnings(ibcs_fault_shim)
  endif()

  # T002：显式 0 覆盖的专用编译单元。仅当两个宏被显式覆盖为 0 时定义，其静态断言要求
  # 两者为 0；config.py 以覆盖缓存变量配置独立构建并运行 Config.ZeroOverride。
  if("${IBCS_RESULT_PREFER_LATEST}" STREQUAL "0"
     AND "${IBCS_DEFAULT_TIMEOUT_MS}" STREQUAL "0")
    add_executable(ibcs_config_override_tests tests/unit/config.cpp)
    target_include_directories(ibcs_config_override_tests PRIVATE
                               ${CMAKE_CURRENT_SOURCE_DIR}/include
                               ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(ibcs_config_override_tests PRIVATE GTest::gtest_main)
    target_compile_definitions(ibcs_config_override_tests PRIVATE
                               ${IBCS_CONFIG_DEFINITIONS})
    ibcs_enable_project_warnings(ibcs_config_override_tests)
  endif()

  if(NOT IBCS_SMALL_LIMIT_TREE AND NOT IBCS_ORDERED_RESULT_TREE)
    # Link M1 directly only here so --wrap can fault M8 through ibcsOpen.
    add_executable(ibcs_unit_tests $<TARGET_OBJECTS:ibcs_api>
                                   tests/unit/endpoint.cpp
                                   tests/unit/deadline.cpp
                                   tests/unit/context.cpp
                                   tests/support/ports.cpp
                                   tests/unit/socket_open.cpp
                                   tests/unit/stream_queue.cpp
                                   tests/unit/wire.cpp
                                   tests/scenarios/wire.cpp)
    target_include_directories(ibcs_unit_tests PRIVATE
                               ${CMAKE_CURRENT_SOURCE_DIR}/src
                               ${CMAKE_CURRENT_SOURCE_DIR}/include
                               ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(ibcs_unit_tests PRIVATE ibcs_core GTest::gtest_main
                                                 cppzmq)
    target_compile_definitions(ibcs_unit_tests PRIVATE ${IBCS_CONFIG_DEFINITIONS})
    # WSL x86_64 单元测试专用，按线程注入 M8 槽位分配失败。
    target_link_options(ibcs_unit_tests PRIVATE "LINKER:--wrap=_Znwm")
    ibcs_enable_project_warnings(ibcs_unit_tests)

    # Isolate wakeup injection from all other tests and the installed library.
    add_executable(ibcs_stop_test tests/unit/server_stop.cpp $<TARGET_OBJECTS:ibcs_api>)
    target_include_directories(ibcs_stop_test PRIVATE src include)
    target_compile_definitions(ibcs_stop_test PRIVATE ${IBCS_CONFIG_DEFINITIONS})
    target_link_libraries(ibcs_stop_test PRIVATE ibcs_core GTest::gtest_main)
    target_link_options(ibcs_stop_test PRIVATE "LINKER:--wrap=write")
    ibcs_enable_project_warnings(ibcs_stop_test)

    # 契约测试只经 ibcs 的 PUBLIC include 获得公开头并链接共享库；
    # 不向消费方暴露 src/ 或 ibcs_core。
    add_executable(ibcs_contract_tests tests/contract/lifetime.cpp
                                          tests/contract/stream.cpp
                                          tests/contract/stream_queue.cpp
                                          tests/contract/rpc.cpp
                                          tests/contract/server.cpp
                                          tests/contract/arguments.cpp)
    target_sources(ibcs_contract_tests PRIVATE tests/support/rpc_test.cpp)
    target_include_directories(ibcs_contract_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(ibcs_contract_tests PRIVATE ibcs GTest::gtest_main)
    ibcs_enable_project_warnings(ibcs_contract_tests)
  endif()

  # 集成测试：IBCS 角色经公开头与共享库，对端为独立构建、不链接 ibcs
  # 的 cppzmq 可执行文件 ibcs_peer。最小限额树只构建 Frame 边界用例，不编译
  # 依赖默认上限大载荷的 Wire 用例。
  if(NOT IBCS_ORDERED_RESULT_TREE)
    if(IBCS_SMALL_LIMIT_TREE)
      add_executable(ibcs_integration_tests tests/integration/frame.cpp
                                              tests/support/peer_process.cpp)
    else()
      add_executable(ibcs_integration_tests tests/integration/wire.cpp
                                              tests/integration/frame.cpp
                                              tests/integration/fault.cpp
                                              tests/integration/budget.cpp
                                              tests/integration/rebuild.cpp
                                              tests/integration/concurrency.cpp
                                              tests/integration/stream_queue.cpp
                                              tests/support/ports.cpp
                                              tests/support/peer_process.cpp
                                              tests/support/delay_peer.cpp)
    endif()
    target_sources(ibcs_integration_tests PRIVATE tests/support/rpc_test.cpp)
    target_include_directories(ibcs_integration_tests PRIVATE
                               ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(ibcs_integration_tests PRIVATE ibcs GTest::gtest_main)
    target_compile_definitions(
      ibcs_integration_tests PRIVATE
      "IBCS_PEER_PATH=\"$<TARGET_FILE:ibcs_peer>\"")
    add_dependencies(ibcs_integration_tests ibcs_peer)
    if(NOT IBCS_SMALL_LIMIT_TREE)
      target_link_libraries(ibcs_integration_tests PRIVATE ${CMAKE_DL_LIBS})
      add_dependencies(ibcs_integration_tests ibcs_fault_shim)
    endif()
    ibcs_enable_project_warnings(ibcs_integration_tests)
  endif()

  enable_testing()

  if(NOT IBCS_SMALL_LIMIT_TREE AND NOT IBCS_ORDERED_RESULT_TREE)
    add_test(
      NAME T001
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/contract/deps.py
              --prefix "${CMAKE_PREFIX_PATH}"
              --probe $<TARGET_FILE:ibcs_peer>)
    set_tests_properties(T001 PROPERTIES TIMEOUT 180)

    add_test(
      NAME T002
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/contract/config.py
              --source "${CMAKE_CURRENT_SOURCE_DIR}"
              --prefix "${CMAKE_PREFIX_PATH}"
              --cc "${CMAKE_C_COMPILER}"
              --cxx "${CMAKE_CXX_COMPILER}")
    set_tests_properties(T002 PROPERTIES TIMEOUT 300)

    add_test(
      NAME T003
      COMMAND $<TARGET_FILE:ibcs_unit_tests>
              --gtest_filter=IBCS_ENDPOINT_T.*)
    set_tests_properties(T003 PROPERTIES TIMEOUT 120)

    add_test(
      NAME T004
      COMMAND $<TARGET_FILE:ibcs_unit_tests>
              --gtest_filter=IBCS_DEADLINE_T.*)
    set_tests_properties(T004 PROPERTIES TIMEOUT 120)

    add_test(
      NAME T005
      COMMAND $<TARGET_FILE:ibcs_unit_tests>
              --gtest_filter=Context.*)
    set_tests_properties(T005 PROPERTIES TIMEOUT 120)

    add_test(
      NAME T006
      COMMAND $<TARGET_FILE:ibcs_unit_tests>
              --gtest_filter=SocketOpen.*)
    set_tests_properties(T006 PROPERTIES TIMEOUT 120)

    add_test(
      NAME T007
      COMMAND $<TARGET_FILE:ibcs_contract_tests>
              --gtest_filter=Lifetime.*)
    set_tests_properties(T007 PROPERTIES TIMEOUT 120)

    add_test(
      NAME T008
      COMMAND $<TARGET_FILE:ibcs_contract_tests>
              --gtest_filter=Stream.*)
    set_tests_properties(T008 PROPERTIES TIMEOUT 120)

    add_test(
      NAME T009
      COMMAND $<TARGET_FILE:ibcs_contract_tests>
              --gtest_filter=Rpc.*)
    set_tests_properties(T009 PROPERTIES TIMEOUT 120)
    add_test(NAME T401 COMMAND $<TARGET_FILE:ibcs_contract_tests>
             --gtest_filter=Server.*)
    set_tests_properties(T401 PROPERTIES TIMEOUT 30)
    add_test(NAME T401Stop COMMAND $<TARGET_FILE:ibcs_stop_test>)
    set_tests_properties(T401Stop PROPERTIES TIMEOUT 10)

    add_test(
      NAME T010
      COMMAND $<TARGET_FILE:ibcs_contract_tests>
              --gtest_filter=Arguments.*)
    set_tests_properties(T010 PROPERTIES TIMEOUT 120)

    # T103：M8 固定槽位消息环单元测试（O(1) 覆盖、FIFO、移动语义）。
    add_test(
      NAME T103
      COMMAND $<TARGET_FILE:ibcs_unit_tests>
              --gtest_filter=StreamQueueRing.*)
    set_tests_properties(T103 PROPERTIES TIMEOUT 120)

    # T105：B07 Stream 队列公开契约（配置校验、默认兼容、TX/RX 丢旧入新）。
    add_test(
      NAME T105
      COMMAND $<TARGET_FILE:ibcs_contract_tests>
              --gtest_filter=StreamQueue.*)
    set_tests_properties(T105 PROPERTIES TIMEOUT 120)

    add_test(
      NAME T011
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/contract/install.py
              --source "${CMAKE_CURRENT_SOURCE_DIR}"
              --build-dir "${CMAKE_CURRENT_BINARY_DIR}"
              --deps-prefix "${CMAKE_PREFIX_PATH}"
              --cc "${CMAKE_C_COMPILER}"
              --cxx "${CMAKE_CXX_COMPILER}")
    set_tests_properties(T011 PROPERTIES TIMEOUT 300)

    add_test(
      NAME T304
      COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/tests/contract/sdk.py
              --build-dir "${CMAKE_CURRENT_BINARY_DIR}"
              --deps-prefix "${CMAKE_PREFIX_PATH}")
    set_tests_properties(T304 PROPERTIES TIMEOUT 120)

    add_test(
      NAME T012
      COMMAND $<TARGET_FILE:ibcs_integration_tests>
              --gtest_filter=Wire.*)
    set_tests_properties(T012 PROPERTIES TIMEOUT 120)

    # T014：仅在 WSL 测试子进程通过 LD_PRELOAD 加载故障 shim；其余调用转发
    # 给真实 libzmq。
    add_test(
      NAME T014
      COMMAND ${CMAKE_COMMAND} -E env
              "LD_PRELOAD=$<TARGET_FILE:ibcs_fault_shim>"
              $<TARGET_FILE:ibcs_integration_tests>
              --gtest_filter=Fault.*)
    set_tests_properties(T014 PROPERTIES TIMEOUT 120
                         FAIL_REGULAR_EXPRESSION
                         "Running 0 tests|SKIPPED|DISABLED")

    # T015：仅在 WSL 测试子进程通过 LD_PRELOAD 加载故障 shim，注入 poll
    # 中断、提前返回 0、虚假就绪与发送 EAGAIN 延迟；产品目标不链接 shim。
    add_test(
      NAME T015
      COMMAND ${CMAKE_COMMAND} -E env
              "LD_PRELOAD=$<TARGET_FILE:ibcs_fault_shim>"
              $<TARGET_FILE:ibcs_integration_tests>
              --gtest_filter=Budget.*)
    set_tests_properties(T015 PROPERTIES TIMEOUT 120
                         FAIL_REGULAR_EXPRESSION
                         "Running 0 tests|SKIPPED|DISABLED")

    # T016：仅在 WSL 测试子进程通过 LD_PRELOAD 加载故障 shim，验证迟到请求、
    # 旧应答隔离与重建失败；时序夹具仅用于故障实验，不作直连证据。
    add_test(
      NAME T016
      COMMAND ${CMAKE_COMMAND} -E env
              "LD_PRELOAD=$<TARGET_FILE:ibcs_fault_shim>"
              $<TARGET_FILE:ibcs_integration_tests>
              --gtest_filter=Rebuild.*)
    set_tests_properties(T016 PROPERTIES TIMEOUT 120
                         FAIL_REGULAR_EXPRESSION
                         "Running 0 tests|SKIPPED|DISABLED")

    # T017：并发通道隔离，纯公开头与共享库运行 CTRL/JOB/RESULT 并发与重开；
    # 不加载故障 shim，不进入最小限额树。
    add_test(
      NAME T017
      COMMAND $<TARGET_FILE:ibcs_integration_tests>
              --gtest_filter=Concurrency.*)
    set_tests_properties(T017 PROPERTIES TIMEOUT 120
                         FAIL_REGULAR_EXPRESSION
                         "Running 0 tests|SKIPPED|DISABLED")

    # T018：场景事件协议夹具与两进程 loop 驱动；CTest 直接调用驱动脚本，
    # 外层在运行场景前显式构建两个场景目标（verify.sh 已包含）。
    add_test(
      NAME T018
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/run_pair.py
              --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
              --case loop
              --protocol-binary $<TARGET_FILE:ibcs_unit_tests>)
    set_tests_properties(T018 PROPERTIES TIMEOUT 120)

    # T019：单次定位及取帧反例（S01）；CTest 直接调用驱动脚本，外层在运行
    # 场景前显式构建两个场景目标（verify.sh 已包含）。
    add_test(
      NAME T019
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/run_pair.py
              --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
              --case S01)
    set_tests_properties(T019 PROPERTIES TIMEOUT 120)

    # T020：启停、查询和未决操作（S03 与 S06 子例）；CTest 直接调用驱动脚本，
    # 外层在运行场景前显式构建两个场景目标（verify.sh 已包含）。
    add_test(
      NAME T020
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/run_pair.py
              --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
              --case S03
              --case S06)
    set_tests_properties(T020 PROPERTIES TIMEOUT 120)

    # T021：连续观测与有效空结果（S02 与 S05 子例）；CTest 直接调用驱动
    # 脚本，外层在运行场景前显式构建两个场景目标（verify.sh 已包含）。
    add_test(
      NAME T021
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/run_pair.py
              --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
              --case S02
              --case S05)
    set_tests_properties(T021 PROPERTIES TIMEOUT 120)

    # T022：主控供数往返（S04）；CTest 直接调用驱动脚本，外层在运行场景前
    # 显式构建两个场景目标（verify.sh 已包含）。
    add_test(
      NAME T022
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/run_pair.py
              --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
              --case S04)
    set_tests_properties(T022 PROPERTIES TIMEOUT 120)

    # T024：重启隔离（S08）；CTest 直接调用驱动脚本，由驱动重启卡端进程并
    # 核对双端事件；外层在运行场景前显式构建两个场景目标（verify.sh 已包含）。
    add_test(
      NAME T024
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/run_pair.py
              --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
              --case S08)
    set_tests_properties(T024 PROPERTIES TIMEOUT 120)

    # T025：安装消费方四场景与回归。install.py 在干净安装树构建 C11/C++17
    # 消费方并经 run_pair.py 驱动同一卡端走通 S01–S04 与本地配对发送；
    # 外层在运行 CTest 前显式构建两个场景目标（verify.sh 已包含）。
    add_test(
      NAME T025
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/contract/install.py
              --source "${CMAKE_CURRENT_SOURCE_DIR}"
              --build-dir "${CMAKE_CURRENT_BINARY_DIR}"
              --deps-prefix "${CMAKE_PREFIX_PATH}"
              --cc "${CMAKE_C_COMPILER}"
              --cxx "${CMAKE_CXX_COMPILER}"
              --t025)
    set_tests_properties(T025 PROPERTIES TIMEOUT 300)

    # T106：Stream 丢旧入新真实 TCP 集成与生命周期（含多帧工作线程错误）。
    add_test(
      NAME T106
      COMMAND $<TARGET_FILE:ibcs_integration_tests>
              --gtest_filter=StreamQueueIo.*)
    set_tests_properties(T106 PROPERTIES TIMEOUT 120
                         FAIL_REGULAR_EXPRESSION
                         "Running 0 tests|SKIPPED|DISABLED")

    # T107：丢旧入新 TX 入队对照应用层 std::deque 拷贝再 send 的性能基准。
    add_test(
      NAME T107
      COMMAND $<TARGET_FILE:ibcs_integration_tests>
              --gtest_filter=StreamQueuePerf.*)
    set_tests_properties(T107 PROPERTIES TIMEOUT 180
                         FAIL_REGULAR_EXPRESSION
                         "Running 0 tests|SKIPPED|DISABLED")
  endif()

  # T023：双配置慢消费与背压（S07）；默认树与 ordered 树分别配置并显式构建
  # 各自场景目标后运行本用例，ordered 树仅注册并执行本项。
  if(NOT IBCS_SMALL_LIMIT_TREE)
    add_test(
      NAME T023
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/support/run_pair.py
              --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
              --case S07)
    set_tests_properties(T023 PROPERTIES TIMEOUT 120)
  endif()

  if(NOT IBCS_ORDERED_RESULT_TREE)
    add_test(
      NAME T013
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/contract/small_limit.py
              --build-dir "${CMAKE_CURRENT_BINARY_DIR}"
              --binary $<TARGET_FILE:ibcs_integration_tests>)
    set_tests_properties(T013 PROPERTIES TIMEOUT 180)
  endif()
endif()

# T018 场景程序：仅包含公开头并链接共享库 ibcs，不依赖 GTest，不接触内部头。
# 关闭测试时排除在默认构建外。M=38 最小限额树
# 只保留原始帧边界用例，不声明依赖 46 字节业务头的场景目标。
if(NOT IBCS_SMALL_LIMIT_TREE)
  add_executable(ibcs_scenario_host EXCLUDE_FROM_ALL
                 tests/scenarios/host.cpp
                 tests/scenarios/server.cpp
                 tests/scenarios/locate.cpp
                 tests/scenarios/control.cpp
                 tests/scenarios/result.cpp
                 tests/scenarios/binary.cpp
                 tests/scenarios/wire.cpp
                 tests/support/delay_peer.cpp)
  target_include_directories(ibcs_scenario_host PRIVATE
                             ${CMAKE_CURRENT_SOURCE_DIR}/tests)
  target_link_libraries(ibcs_scenario_host PRIVATE ibcs)
  ibcs_enable_project_warnings(ibcs_scenario_host)

  add_executable(ibcs_scenario_card EXCLUDE_FROM_ALL
                 tests/scenarios/card.cpp
                 tests/scenarios/server.cpp
                 tests/scenarios/locate.cpp
                 tests/scenarios/control.cpp
                 tests/scenarios/result.cpp
                 tests/scenarios/binary.cpp
                 tests/scenarios/wire.cpp
                 tests/support/delay_peer.cpp)
  target_include_directories(ibcs_scenario_card PRIVATE
                             ${CMAKE_CURRENT_SOURCE_DIR}/tests)
  target_link_libraries(ibcs_scenario_card PRIVATE ibcs)
  ibcs_enable_project_warnings(ibcs_scenario_card)
  if(IBCS_BUILD_TESTS)
    # A normal build must be ready for ctest, including two-process cases.
    set_target_properties(ibcs_scenario_host ibcs_scenario_card PROPERTIES EXCLUDE_FROM_ALL OFF)
  endif()
endif()
