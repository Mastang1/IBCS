# T010 参数和后置条件矩阵 · V-17 证据索引

- 任务：T010（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-10 共享原件 summary](../../../../V-10/2026-12-23-dev/T010/01/summary.md)：main 分支基准提交 `e346a6b576c4a3debb734aa947efab7d9469c648`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 10:01–10:03）

## 共享原件（位于 V-10 目录）

- [summary.md](../../../../V-10/2026-12-23-dev/T010/01/summary.md)、[environment.txt](../../../../V-10/2026-12-23-dev/T010/01/environment.txt)、[red.log](../../../../V-10/2026-12-23-dev/T010/01/red.log)、[green.log](../../../../V-10/2026-12-23-dev/T010/01/green.log)、[inspect.log](../../../../V-10/2026-12-23-dev/T010/01/inspect.log)、[verify.log](../../../../V-10/2026-12-23-dev/T010/01/verify.log)、[self-test.log](../../../../V-10/2026-12-23-dev/T010/01/self-test.log)、[git-state.txt](../../../../V-10/2026-12-23-dev/T010/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 五函数 C ABI 与导出集合 | 公开函数恰为 `ibcsOpenChannel`、`ibcsCloseChannel`、`ibcsCallChannel`、`ibcsSendMessage`、`ibcsRecvMessage`；内部 C++ 符号隐藏；`libibcs.so` 仅导出这五个 `GLOBAL DEFAULT` 函数 | 通过（`nm -D --defined-only` 计数 5，`readelf --dyn-syms` 五个 `GLOBAL DEFAULT FUNC`，内部符号 `LOCAL`）；见 [inspect.log](../../../../V-10/2026-12-23-dev/T010/01/inspect.log) |
| 接口参数与角色/错误码 | 四角色非法 call/send/recv 返回 `STATE`；非零长度空数据、缺必填长度槽、空句柄返回 `INVALID`；`M+1` 返回 `LIMIT`；空闲/未连接返回 `TIMEOUT`；容量不足返回 `TOO_SMALL`；失败不写数据且长度槽清零 | 通过（`Arguments.Guard`、`ParameterGuards`、`RoleSequences`、`Limit`、`Capacity`、`RebuildPhase` 6 个 GTest）；见 [green.log](../../../../V-10/2026-12-23-dev/T010/01/green.log) |
| C ABI 消费边界与链接 | 契约测试仅经共享库 `ibcs` 的 PUBLIC include 获得公开头，直接链接 `libibcs.so` 与 `GTest::gtest_main`，不暴露 `src/` 或 core；产品源未改、导出不变 | 通过（编译命令仅 `-I.../include`，链接 `libibcs.so` 与 GTest；`product_source_diff_exit=0`）；见 [inspect.log](../../../../V-10/2026-12-23-dev/T010/01/inspect.log) |
| 五函数真实定义与导出未回退 | T007–T009 已实现五入口，本项只加测试与 CTest `T010`，不新增公开函数、版本脚本项或运行时 QoS 接口 | 通过（`src/ibcs.map`、`include/`、`scripts/` 相对基准无差异；`export_count=5`）；见 [inspect.log](../../../../V-10/2026-12-23-dev/T010/01/inspect.log) |
| C11/C++17 最小调用方与业务走通 | 独立 C/C++ 调用方编译链接并走通四条主业务 | 未在本项执行；留待 T011、T012、T025、T034 与双板任务；V-17 保持“未执行” |

## 结论

- 本证据只证明 V-17 中五函数真实定义、五个 C 符号导出白名单、内部符号隐藏、参数/角色/错误码契约与公开头/共享库消费边界的主机预验证部分，且确认 T010 未新增公开接口或改变 ABI。
- V-17 要求的独立 C11/C++17 最小调用方、安装头与导出包核对及四条主业务走通未在本项执行；`docs/requirements/03-verification.md` 中 V-17 保持“未执行”。未修改追溯矩阵，未执行双板验证。
