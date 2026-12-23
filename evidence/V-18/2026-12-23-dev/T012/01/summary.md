# T012 独立对端核对透明传输 · V-18 证据索引

- 任务：T012（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-03 共享原件 summary](../../../../V-03/2026-12-23-dev/T012/01/summary.md)：main 分支基准提交 `911c8bb95f55842957f0d3c9e7df2baefbe6a935`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 10:30–10:43）

## 共享原件（位于 V-03 目录）

- [summary.md](../../../../V-03/2026-12-23-dev/T012/01/summary.md)、[environment.txt](../../../../V-03/2026-12-23-dev/T012/01/environment.txt)、[red.log](../../../../V-03/2026-12-23-dev/T012/01/red.log)、[green.log](../../../../V-03/2026-12-23-dev/T012/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T012/01/inspect.log)、[verify.log](../../../../V-03/2026-12-23-dev/T012/01/verify.log)、[self-test.log](../../../../V-03/2026-12-23-dev/T012/01/self-test.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T012/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 独立对端技术链 | 独立测试对端 `ibcs_peer` 直接使用 cppzmq（`zmq.hpp`）并链接固定版本 libzmq，不链接 `ibcs`；IBCS 侧只经公开头 `ibcs.h` 与共享库 `libibcs.so` 消费，不暴露 `src/` 或直接 cppzmq/libzmq 链接 | 通过：`tests/tools/peer.cpp` 直接包含 `<zmq.hpp>`，`readelf -d build/host/ibcs_peer` NEEDED 为 `libzmq.so.5`/`libstdc++.so.6`/`libgcc_s.so.1`/`libc.so.6`，无 `libibcs.so`；`ibcs_integration_tests` NEEDED `libibcs.so` 等，链接行仅 `libibcs.so` 与 `libgtest_main.a`/`libgtest.a`，编译包含 `tests/` 与公开 `include/` 且无 `src/`；`<zmq.hpp>` 仅出现在 `src/context.hpp`、`src/transport.cpp` 与 `tests/tools/peer.cpp`；见 [green.log](../../../../V-03/2026-12-23-dev/T012/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T012/01/inspect.log) |
| 实际请求应答与连续推送调用路径 | 请求应答与单向流经 `IBCS → cppzmq → libzmq → TCP` 真实传递；IBCS 角色与独立 cppzmq 对端在本地回环 TCP 端点上互操作，字节、长度与 MORE 一致 | 主机通过：`Wire.NoEnvelope`/`Wire.RpcInjectedReply`/`Wire.RpcServerWithPeerClient`（RPC 双向）与 `Wire.StreamTxWithPeerPull`/`Wire.StreamRxWithPeerPush`（流双向）使用本地 IPv4 动态端口真实 TCP 完成；peer 依赖固定前缀 `libzmq.so.5`；见 [green.log](../../../../V-03/2026-12-23-dev/T012/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T012/01/inspect.log) |
| 实库路径与 TCP 端点/连接 | 记录 TCP 端点、连接与板端 PCIe 虚拟网卡路由；核对两端实际库与进程 | 主机已记录动态回环端点与实际库加载（`ldd` 解析 `libzmq.so.5` 至依赖前缀）；双板部署、实际库摘要比对、TCP 端点/连接清单与 PCIe 虚拟网卡路由未在本项执行，留待 T026/T027、T028/T029、T034 与 V-19 门禁；V-18 保持“未执行” |

## 结论

- 本证据只证明 V-18 中独立 cppzmq 对端技术链、`ibcs_peer` 不链接 `ibcs` 但仍链接固定版本 `libzmq.so.5`、IBCS 集成测试仅经公开头与共享库消费，以及本地 TCP 上 RPC 双向与流双向的字节透明主机预验证部分。
- V-18 要求的双板请求应答与连续推送、两端实际库/进程核对、TCP 端点/连接与 PCIe 虚拟网卡路由实测未在本项完成；`docs/requirements/03-verification.md` 中 V-18 保持“未执行”，未修改追溯矩阵，未执行双板验证。
