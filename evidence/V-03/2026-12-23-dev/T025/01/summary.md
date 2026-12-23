# T025 安装消费方四场景与回归 · V-03 证据

- 任务：T025（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `a8b75fa7e20cd1fc3f2ee2a0c751fcee1e85f335`（`T024 重启隔离`）；工作区含本项修改未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-24（UTC；环境快照见 [environment.txt](environment.txt)）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `a8b75fa`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀与校验值、变更源文件与默认/最小限额/顺序树产物 SHA-256
- [red.log](red.log)：初始红灯（T025 用例与断言先行、占位消费方缺场景行为，`check_case T025` 退出 8、`paths_c=[] failed=24`）与 `/tmp/ibcs-t025-negctl` 临时副本基线及七类负对照
- [green.log](green.log)：`build_pair build/host`、`check_case T025`、带 `--t025-artifacts` 的干净安装树消费方运行、`pair loop`/`S01`–`S08`、`build/m38` 仅 `T013`、`build/ordered` 仅 `T023` 与 `pair S07 build/ordered`、`regress_host` 25/25 全部退出 0
- [consumer-install.log](consumer-install.log)：`install.py --t025 --t025-artifacts` 完整输出（布局/导出/库/消费方/直接链接/覆盖构建/默认与覆盖消费方四场景、`CASE Consumer.Paths` 与证据文件生成）
- [inspect.log](inspect.log)：`libibcs.so` 恰导出五符号、场景程序与消费方 NEEDED/源 include 扫描、消费方未定义符号/`ldd`/编译命令/宏值、干净安装树清单、默认树 25 项/`build/m38` 仅 `T013`/`build/ordered` 仅 `T023`、业务载荷复用同库与七项裁剪检查
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `VERIFY_RC=0`（53 个 C/C++ 源文件基础规则/格式/编码规范机检、9 个设计文档代码块、默认树 25 个 CTest 全部通过、外层最小限额树 `T013` 与顺序策略树 `T023` 各 1 个用例通过且显式构建场景目标）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `SELFTEST_RC=0`（57 / 57）
- [git-state.txt](git-state.txt)：Git SHA、工作区状态、差异统计与受保护路径检查（`protected_diff_exit=0`，脚本差异仅 `scripts/verify.sh` 与 `scripts/selftest_verify.py`）
- [consumer/](consumer/)：最终干净安装树消费方工件——`consumer-paths.txt`（`paths_c=['S01','S02','S03','S04']`、`paths_cpp=['S01','S02','S03','S04']`、`failed=0`、`skipped=0`、四组 `local_ok=True`）、`install-files-default.txt`/`install-files-override.txt`（仅两个公开头、`libibcs.so` 与 IBCS 包配置共 6 文件）、`exports-default.txt`/`exports-override.txt`（恰五符号）、`consumer-symbols-*-*.txt`（`nm -D --undefined-only` 恰引用五公开函数）、`ldd-*-*.txt`（仅安装前缀 `libibcs.so` 与依赖前缀 `libzmq.so.5`，无 GTest/core/shim）、`compile-commands-*.json`（默认无 `-D`、覆盖五个宏定义、`-isystem` 仅安装前缀 include）、`default/` 与 `override/` 下 `c11`/`cpp` 的 `local`、`S01`、`S02`、`S03`、`S04` 子目录（各含 PROFILE、卡端事件、卡端与消费方 stdout/stderr 日志）

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| `Consumer.Paths` 与四场景路径 | C11 `ibcs_consumer_c`、C++17 `ibcs_consumer_cpp` 各在默认与覆盖干净安装树，经 `run_pair.py --consumer-bin ... --consumer-lang ... --card-ld-library-path ...` 驱动同一 `ibcs_scenario_card` 运行 `local` 与 S01–S04 | `assert paths_c == {"S01","S02","S03","S04"}`；`assert paths_cpp == {"S01","S02","S03","S04"}`；`assert failed == 0`；`assert skipped == 0`；四组本地发送正例均 OK | 通过：默认与覆盖树各消费方 `paths=['S01','S02','S03','S04'] local=OK failed=0 skipped=0`；`CASE Consumer.Paths: paths_c=['S01','S02','S03','S04'] paths_cpp=['S01','S02','S03','S04'] failed=0 skipped=0`；见 [green.log](green.log)、[consumer/consumer-paths.txt](consumer/consumer-paths.txt) |
| 主控合法角色 API 调用 | S01/S03/S04 RPC 客户端（`ibcsOpenChannel`/`ibcsCallChannel`/`ibcsCloseChannel`），S02 先 `STREAM_RX` 后 RPC 客户端（`open`/`call`/`recv`/`close`），`local` 为本地配对 STREAM_TX（bind 服务端）与 STREAM_RX | 主控实际调用 open/call/recv/close；`CONSUMER_OPS` 与合法角色计数一致；主控请求句柄不调用 send（S01–S04 `send=0`）；本地配对由服务端句柄执行 `send=1` | 通过：S01 `open=1 call=13 recv=0 close=1 send=0`；S02 `open=2 call=4 recv=12 close=2 send=0`（11 条观测+120 ms 超时探针）；S03 `open=1 call=26 recv=0 close=1 send=0`；S04 `open=1 call=20 recv=0 close=1 send=0`；`local open=2 call=0 recv=1 close=2 send=1` 且 `CONSUMER_LOCAL status=OK bytes=4`；见各子目录 `consumer.stdout.log` 与 [consumer/](consumer/) |
| 卡端合法角色操作 | `ibcs_scenario_card` 按 S01–S04 合法角色（RPC_SERVER 与 S02 STREAM_TX）经同一协议响应 | 卡端实际调用 open、recv、send、close；事件计数与状态核对通过且无 unexpected | 通过：驱动核对卡端事件 `S01 open=1 recv=13 reply=13 close=1`、`S02 open_ctrl=1 open_result=1 recv=4 reply=4 generate=11 send=11 close_result=1 close_ctrl=1`、`S03 open=1 recv=26 reply=26 close=1`、`S04 open=1 recv=19 reply=19 close=1`（另各含 6 条共享 decode 向量记录，S04 接收容量少 1 步 `recv status=-4` 为预期），全部 `card_exit=0 consumer_exit=0`；见 [green.log](green.log) 各 `T025.ConsumerCheck` |
| 本地配对服务端正例 | 每种语言在干净安装树执行 `local`：STREAM_TX bind、STREAM_RX connect，发送 `41 00 FF 42` 四字节并接收核对 | 服务端发送成功、接收四字节一致、双句柄关闭、`send=1` 且未在主控请求句柄发送 | 通过：C11/C++17 默认与覆盖树 `CONSUMER_LOCAL lang=... status=OK bytes=4`、`open=2 call=0 recv=1 close=2 send=1`；见 [consumer/](consumer/) 各 `local/consumer.stdout.log` |
| 符号、头来源、库加载、默认与覆盖值 | `cmake --install` 到默认及覆盖干净前缀；`nm -D --defined-only` 安装库；`nm -D --undefined-only` 消费方；检查消费方编译/链接命令与运行时 `CONSUMER_CONFIG`；`ldd` | 安装库导出恰五符号；消费方引用恰五公开函数；编译头搜索仅安装前缀；默认宏值 4194304/4/4/1000/1、覆盖 8388608/2/3/0/0；`ldd` 仅安装 `libibcs.so` 与依赖 `libzmq.so.5`，无 GTest/core/shim | 通过：默认与覆盖安装库 `nm` 均恰五符号且 `exports_same=1`；消费方未定义符号均含五 `ibcs*`；编译命令默认 `-isystem <stage-default>/include` 无 `-D`，覆盖 `-DIBCS_DEFAULT_TIMEOUT_MS=0 -DIBCS_MAX_MESSAGE_BYTES=8388608 -DIBCS_RCVHWM=3 -DIBCS_RESULT_PREFER_LATEST=0 -DIBCS_SNDHWM=2 -isystem <stage-override>/include`；`ldd` 解析安装前缀库与 `/home/tangyp/ibcs-deps/host/lib/libzmq.so.5`，禁止项计数 0；见 [inspect.log](inspect.log)、[consumer/](consumer/) |
| 干净安装树布局与库产物 | 默认树与覆盖构建各安装到全新临时前缀 | 仅 `include/ibcs.h`、`include/ibcs_config.h`、`lib/libibcs.so`、`lib/cmake/IBCS/{IBCSConfig,IBCSTargets,IBCSTargets-debug}.cmake` 六个文件；头与源码一致；覆盖库摘要不同于默认 | 通过：两树均 6 文件且头/库检查通过；默认 `installed_sha256=a2b80416…`、覆盖 `installed_sha256=a16a369d…` 不同；见 [consumer-install.log](consumer-install.log)、[consumer/install-files-*.txt](consumer/) |
| 初始红灯与负对照 | 初始占位消费方缺场景/报告行为；`/tmp/ibcs-t025-negctl` 临时副本基线与七类变异（见 [red.log](red.log)） | 初始红为缺失行为断言失败而非构建/路径错误；基线退出 0；七类变异均构建成功且 `check_case T025` 退出 8、由对应断言检出 | 通过：初始红 `check_case T025` 退出 8、`FAIL: T025 case=local ...`/`missing CONSUMER_OPS`/`path report mismatch` 等并报 `paths_c=[] paths_cpp=[] failed=24`；临时副本基线 `build_exit=0 check_exit=0`；七类变异均 `build_exit=0 check_exit=8`：`missing_binding` 报消费方引用缺 `ibcsSendMessage`、`missing_scenario` 报 paths 缺 S04、`skipped_case` 报 paths 缺 S03 且 `skipped=4`、`failed_case` 报 `paths_cpp` 缺 S02、`header_origin` 报头搜索含源 `include`、`macro_override` 报实际 `-DIBCS_SNDHWM=7`、`library_load` 报链接命令含构建树路径；临时副本已删除 |
| 全量回归、隔离树与统一入口 | `pair loop`、`pair S01`–`S08`、`pair S07 build/ordered`、`configure_host build/m38 -DIBCS_MAX_MESSAGE_BYTES=38` 与 `check_case T013 build/m38`、`configure_host build/ordered -DIBCS_RESULT_PREFER_LATEST=0` 与 `check_case T023 build/ordered`、`regress_host`、`./scripts/verify.sh`、`--self-test` | 各命令退出 0；默认树 25 项全部执行；m38 仅 `T013`；ordered 仅 `T023`；统一入口外层调度独立树、核对数量与跳过拒绝嵌套，自测含新条目 | 通过：`green.log` 全部步骤 `exit=0`（`regress_host` 25/25、`build/m38` 仅 `T013`、`build/ordered` 仅 `T023`）；`verify.log` 默认 25/25、m38 1/1、ordered 1/1、`VERIFY_RC=0`；`self-test.log` 57/57、`SELFTEST_RC=0`；见 [green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log) |
| 测试计划数量、业务载荷复用与七项裁剪 | 默认/特殊树 `ctest -N`、`nm`/`ldd`/源扫描、`inspect.log` | 实际 25 项与 `T001`–`T025` 一致；S01 定位与 S04 二进制两类业务载荷共用同一安装库；导出仅五函数、无运行时 QoS/日志 API/私有消息头/库内业务线程，场景夹具业务载荷不进入库；无 GTest/shim/core/ZeroMQ 直接依赖 | 通过：默认 25 项、m38 仅 `T013`、ordered 仅 `T023`、`m38_scenario_target_refs=0`、`m38_consumer_refs=0`；S01 与 S04 消费方均链接同一安装 `libibcs.so`（`ldd` 工件）；`export_count=5`、`public_header_exported_functions=5`、`public_header_runtime_qos_tokens=0`、`public_header_log_api_tokens=0`、`src_scenario_payload_identifiers=0`、`src_runtime_threads=0`；`scenario_needed_forbidden=0`、`consumer_include_forbidden=0`、`scenario_include_forbidden=0`；见 [inspect.log](inspect.log) |

## 夹具与语义说明

- 场景业务载荷、事件、PROFILE 与双端模拟仍为 R-29 测试夹具，只在 `tests/scenarios/` 与 `tests/contract/consumer/` 内以字节载荷传递，未进入 IBCS 公开接口、安装库或私有线协议；消费方只包含安装前缀公开头 `ibcs.h`/`ibcs_config.h` 并链接安装库，不复制产品源码。
- 消费方 `main.c`（C11，禁用 `//`/printf/assert/union，行宽≤80）与 `main.cpp`（C++17）独立实现同一最小协议与检查：无参数模式保留 T011 精确五函数绑定与确定性入口状态检查；`CASE CTRL JOB RESULT PROFILE` 模式读取 PROFILE `source`，按合法角色执行场景；`local` 模式使用 STREAM_TX bind（服务端发送侧）与 STREAM_RX connect 本地配对验证 send/recv，主控请求句柄从不调用 `ibcsSendMessage`。
- 默认与覆盖干净安装树均以 `install.py --t025` 构建并运行消费方；`--card-ld-library-path` 让测试夹具 `ibcs_scenario_card` 加载默认构建树库，安装在覆盖前缀的消费方加载覆盖库。覆盖运行验证了安装库导出、消费方头来源/编译宏、运行时宏值与四场景互通；未修改产品源码。
- 本证据覆盖 V-03 的“两种业务载荷复用同一接口/安装库、应用不直接操作底层 socket”主机预验证片段，以及 V-12/V-17/V-18/V-20/V-21 中符号、头/接口、独立 C/C++ 消费方、加载路径、宏默认/覆盖与七项裁剪的主机预验证片段；未验证真实双板、PCIe 虚拟网卡、真实算法、性能量级或 R-25/V-19 门禁。

## 说明与边界

- 本轮未修改 `src/`、`include/`、`cmake/`、`docs/requirements/`、设计规格、实施计划或 `docs/requirements/04-trace.md`；`git-state.txt` 记录受保护路径无差异，脚本差异仅计划允许的 `scripts/verify.sh` 与 `scripts/selftest_verify.py`。修改范围：`tests/contract/consumer/main.c`、`tests/contract/consumer/main.cpp`、`tests/contract/install.py`、`tests/support/run_pair.py`、`CMakeLists.txt`（注册 CTest `T025`）、`scripts/verify.sh`、`scripts/selftest_verify.py`、文档、状态与证据。
- V-03、V-12、V-17、V-18、V-20、V-21 均保持“未执行”（仅主机预验证）；不修改追溯矩阵。

## 结论

- T025 主机预验证通过：独立 C11 与 C++17 消费方在默认与覆盖干净安装树均走通 S01–S04 且本地配对服务端正例执行 send，`Consumer.Paths` 断言 `paths_c == paths_cpp == {"S01","S02","S03","S04"}`、`failed == skipped == 0`；符号、头来源、库加载、默认/覆盖宏值与卡端合法角色操作核对通过。
- 初始红灯与临时副本基线和七类负对照均由对应断言检出；全量回归（默认 25 项、`pair loop`/`S01`–`S08`、`build/m38` `T013`、`build/ordered` `T023`、`regress_host` 25/25）、`./scripts/verify.sh` 与 `--self-test`（57 项）均退出 0，产品源码未修改。
- 本证据仅为主机预验证片段，六项 V 保持“未执行”。
