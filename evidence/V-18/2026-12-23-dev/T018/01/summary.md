# T018 场景协议与两进程驱动 · V-18 证据索引

- 任务：T018（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-03 共享原件 summary](../../../../V-03/2026-12-23-dev/T018/01/summary.md)：main 分支基准提交 `cbb93c8eccbde60dcc1ebfe05ee2da13abc85767`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）；候选版本标识 `dev`。
- 时间：2026-12-23（UTC）

## 共享原件（位于 V-03 目录）

- [summary.md](../../../../V-03/2026-12-23-dev/T018/01/summary.md)、[environment.txt](../../../../V-03/2026-12-23-dev/T018/01/environment.txt)、[red.log](../../../../V-03/2026-12-23-dev/T018/01/red.log)、[green.log](../../../../V-03/2026-12-23-dev/T018/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T018/01/inspect.log)、[verify.log](../../../../V-03/2026-12-23-dev/T018/01/verify.log)、[self-test.log](../../../../V-03/2026-12-23-dev/T018/01/self-test.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T018/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 技术栈调用路径（R-24 预验证片段） | 场景程序仅包含公开头并链接 `ibcs`，经 `IBCS → cppzmq → libzmq → TCP` 完成通信；不直接接触 ZeroMQ 类型或内部头 | 通过：`ibcs_scenario_host`/`ibcs_scenario_card` 编译命令仅 `-I.../include`（公开头），无 `src/`、`gtest`、`cppzmq`/`zmq.hpp`；链接仅 `libibcs.so`；`readelf -d` 直接 `NEEDED` 仅 `libibcs.so`、`libstdc++.so.6`、`libgcc_s.so.1`、`libc.so.6`；`ldd` 加载构建树 `libibcs.so` 与依赖前缀 `libzmq.so.5`；见 [inspect.log](../../../../V-03/2026-12-23-dev/T018/01/inspect.log) |
| 依赖与导出边界 | 固定版本依赖前缀解析成功；`libibcs.so` 仍仅导出五个公开 C 符号；场景程序无 GTest 依赖 | 通过：环境记录 libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0 校验值与二进制 SHA-256；`libibcs_export_count=5`（`ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage`）；`host_direct_gtest_refs=0`、`card_direct_gtest_refs=0`；见 [environment.txt](../../../../V-03/2026-12-23-dev/T018/01/environment.txt)、[inspect.log](../../../../V-03/2026-12-23-dev/T018/01/inspect.log) |
| 双板请求应答/连续推送、PCIe 虚拟网卡与加载路径（V-18 主体） | 在同一候选版本的真实双板上核对两端头、导出、实际库、调用路径与通信路由 | 本项未执行；当前仅为本机 WSL2 回环 TCP 的两独立进程预验证，未交叉构建、未核对目标板加载路径与 PCIe 路由，不作 V-18 通过依据 |

## 说明与边界

- V-18 要求目标板与双板技术栈验收；本索引仅复用 T018 主机预验证中场景程序依赖与调用层次的片段，V-18 保持“未执行”。
- 共享原件与结论见 [V-03 summary](../../../../V-03/2026-12-23-dev/T018/01/summary.md)；本索引不改变验证状态。
