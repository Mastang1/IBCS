if(NOT IBCS_ORDERED_RESULT_TREE)
  add_executable(ibcs_peer tools/peer.cpp)
  target_link_libraries(ibcs_peer PRIVATE cppzmq)
  ibcs_enable_project_warnings(ibcs_peer)
endif()

# T014：仅测试构建的 LD_PRELOAD 故障注入 shim；单独链接 dl 以转发真实
# libzmq 符号，不链接、不安装进产品或安装前缀。
if(NOT IBCS_SMALL_LIMIT_TREE AND NOT IBCS_ORDERED_RESULT_TREE)
  add_library(ibcs_fault_shim SHARED support/fault_shim.cpp)
  target_include_directories(ibcs_fault_shim PRIVATE
                             ${CMAKE_CURRENT_SOURCE_DIR}
                             ${ZeroMQ_INCLUDE_DIR})
  target_link_libraries(ibcs_fault_shim PRIVATE ${CMAKE_DL_LIBS})
  ibcs_enable_project_warnings(ibcs_fault_shim)
endif()

# T002：显式 0 覆盖的专用编译单元。仅当两个宏被显式覆盖为 0 时定义，其静态断言要求
# 两者为 0；config.py 以覆盖缓存变量配置独立构建并运行 Config.ZeroOverride。
if("${IBCS_RESULT_PREFER_LATEST}" STREQUAL "0"
   AND "${IBCS_DEFAULT_TIMEOUT_MS}" STREQUAL "0")
  add_executable(ibcs_config_override_tests unit/config.cpp)
  target_include_directories(ibcs_config_override_tests PRIVATE
                             ${IBCS_ROOT}/include
                             ${IBCS_ROOT}/src)
  target_link_libraries(ibcs_config_override_tests PRIVATE GTest::gtest_main)
  target_compile_definitions(ibcs_config_override_tests PRIVATE
                             ${IBCS_CONFIG_DEFINITIONS})
  ibcs_enable_project_warnings(ibcs_config_override_tests)
endif()

if(NOT IBCS_SMALL_LIMIT_TREE AND NOT IBCS_ORDERED_RESULT_TREE)
  # Link M1 directly only here so --wrap can fault M8 through ibcsOpen.
  add_executable(ibcs_unit_tests $<TARGET_OBJECTS:ibcs_api>
                                 unit/endpoint.cpp
                                 unit/deadline.cpp
                                 unit/context.cpp
                                 support/ports.cpp
                                 unit/socket_open.cpp
                                 unit/stream_queue.cpp
                                 unit/wire.cpp
                                 scenarios/wire.cpp)
  target_include_directories(ibcs_unit_tests PRIVATE
                             ${IBCS_ROOT}/src
                             ${IBCS_ROOT}/include
                             ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(ibcs_unit_tests PRIVATE ibcs_core GTest::gtest_main
                                               cppzmq)
  target_compile_definitions(ibcs_unit_tests PRIVATE ${IBCS_CONFIG_DEFINITIONS})
  # WSL x86_64 单元测试专用，按线程注入 M8 槽位分配失败。
  target_link_options(ibcs_unit_tests PRIVATE "LINKER:--wrap=_Znwm")
  ibcs_enable_project_warnings(ibcs_unit_tests)

  # Isolate wakeup injection from all other tests and the installed library.
  add_executable(ibcs_stop_test unit/server_stop.cpp $<TARGET_OBJECTS:ibcs_api>)
  target_include_directories(ibcs_stop_test PRIVATE "${IBCS_ROOT}/src" "${IBCS_ROOT}/include")
  target_compile_definitions(ibcs_stop_test PRIVATE ${IBCS_CONFIG_DEFINITIONS})
  target_link_libraries(ibcs_stop_test PRIVATE ibcs_core GTest::gtest_main)
  target_link_options(ibcs_stop_test PRIVATE "LINKER:--wrap=write")
  ibcs_enable_project_warnings(ibcs_stop_test)

  # 契约测试只经 ibcs 的 PUBLIC include 获得公开头并链接共享库；
  # 不向消费方暴露 src/ 或 ibcs_core。
  add_executable(ibcs_contract_tests contract/lifetime.cpp
                                        contract/stream.cpp
                                        contract/stream_queue.cpp
                                        contract/rpc.cpp
                                        contract/server.cpp
                                        contract/arguments.cpp)
  target_sources(ibcs_contract_tests PRIVATE support/rpc_test.cpp)
  target_include_directories(ibcs_contract_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(ibcs_contract_tests PRIVATE ibcs GTest::gtest_main)
  ibcs_enable_project_warnings(ibcs_contract_tests)
endif()

# 集成测试：IBCS 角色经公开头与共享库，对端为独立构建、不链接 ibcs
# 的 cppzmq 可执行文件 ibcs_peer。最小限额树只构建 Frame 边界用例，不编译
# 依赖默认上限大载荷的 Wire 用例。
if(NOT IBCS_ORDERED_RESULT_TREE)
  if(IBCS_SMALL_LIMIT_TREE)
    add_executable(ibcs_integration_tests integration/frame.cpp
                                            support/peer_process.cpp)
  else()
    add_executable(ibcs_integration_tests integration/wire.cpp
                                            integration/frame.cpp
                                            integration/fault.cpp
                                            integration/budget.cpp
                                            integration/rebuild.cpp
                                            integration/concurrency.cpp
                                            integration/stream_queue.cpp
                                            support/ports.cpp
                                            support/peer_process.cpp
                                            support/delay_peer.cpp)
  endif()
  target_sources(ibcs_integration_tests PRIVATE support/rpc_test.cpp)
  target_include_directories(ibcs_integration_tests PRIVATE
                             ${CMAKE_CURRENT_SOURCE_DIR})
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

if(NOT IBCS_SMALL_LIMIT_TREE)
  add_subdirectory(scenarios)
endif()
