if(NOT IBCS_SMALL_LIMIT_TREE AND NOT IBCS_ORDERED_RESULT_TREE)
  add_test(
    NAME T001
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/contract/deps.py
            --prefix "${CMAKE_PREFIX_PATH}"
            --probe $<TARGET_FILE:ibcs_peer>)
  set_tests_properties(T001 PROPERTIES TIMEOUT 180)

  add_test(
    NAME T002
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/contract/config.py
            --source "${IBCS_ROOT}"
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
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/contract/install.py
            --source "${IBCS_ROOT}"
            --build-dir "${CMAKE_CURRENT_BINARY_DIR}"
            --deps-prefix "${CMAKE_PREFIX_PATH}"
            --cc "${CMAKE_C_COMPILER}"
            --cxx "${CMAKE_CXX_COMPILER}")
  set_tests_properties(T011 PROPERTIES TIMEOUT 300)

  add_test(
    NAME T304
    COMMAND ${Python3_EXECUTABLE} -B ${CMAKE_CURRENT_SOURCE_DIR}/contract/sdk.py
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
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/support/run_pair.py
            --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
            --case loop
            --protocol-binary $<TARGET_FILE:ibcs_unit_tests>)
  set_tests_properties(T018 PROPERTIES TIMEOUT 120)

  # T019：单次定位及取帧反例（S01）；CTest 直接调用驱动脚本，外层在运行
  # 场景前显式构建两个场景目标（verify.sh 已包含）。
  add_test(
    NAME T019
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/support/run_pair.py
            --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
            --case S01)
  set_tests_properties(T019 PROPERTIES TIMEOUT 120)

  # T020：启停、查询和未决操作（S03 与 S06 子例）；CTest 直接调用驱动脚本，
  # 外层在运行场景前显式构建两个场景目标（verify.sh 已包含）。
  add_test(
    NAME T020
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/support/run_pair.py
            --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
            --case S03
            --case S06)
  set_tests_properties(T020 PROPERTIES TIMEOUT 120)

  # T021：连续观测与有效空结果（S02 与 S05 子例）；CTest 直接调用驱动
  # 脚本，外层在运行场景前显式构建两个场景目标（verify.sh 已包含）。
  add_test(
    NAME T021
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/support/run_pair.py
            --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
            --case S02
            --case S05)
  set_tests_properties(T021 PROPERTIES TIMEOUT 120)

  # T022：主控供数往返（S04）；CTest 直接调用驱动脚本，外层在运行场景前
  # 显式构建两个场景目标（verify.sh 已包含）。
  add_test(
    NAME T022
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/support/run_pair.py
            --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
            --case S04)
  set_tests_properties(T022 PROPERTIES TIMEOUT 120)

  # T024：重启隔离（S08）；CTest 直接调用驱动脚本，由驱动重启卡端进程并
  # 核对双端事件；外层在运行场景前显式构建两个场景目标（verify.sh 已包含）。
  add_test(
    NAME T024
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/support/run_pair.py
            --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
            --case S08)
  set_tests_properties(T024 PROPERTIES TIMEOUT 120)

  # T025：安装消费方四场景与回归。install.py 在干净安装树构建 C11/C++17
  # 消费方并经 run_pair.py 驱动同一卡端走通 S01–S04 与本地配对发送；
  # 外层在运行 CTest 前显式构建两个场景目标（verify.sh 已包含）。
  add_test(
    NAME T025
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/contract/install.py
            --source "${IBCS_ROOT}"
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
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/support/run_pair.py
            --bin-dir "${CMAKE_CURRENT_BINARY_DIR}"
            --case S07)
  set_tests_properties(T023 PROPERTIES TIMEOUT 120)
endif()

if(NOT IBCS_ORDERED_RESULT_TREE)
  add_test(
    NAME T013
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/contract/small_limit.py
            --build-dir "${CMAKE_CURRENT_BINARY_DIR}"
            --binary $<TARGET_FILE:ibcs_integration_tests>)
  set_tests_properties(T013 PROPERTIES TIMEOUT 180)
endif()
