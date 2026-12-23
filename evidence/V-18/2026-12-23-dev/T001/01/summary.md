# T001 主机依赖与测试入口 · V-18 证据索引

- 任务：T001（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-03 共享原件 summary](../../../../V-03/2026-12-23-dev/T001/01/summary.md)：main 分支基准提交 `bd66bfab19c3965d566ec660cfe1c4b288f84319`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 03:59–04:00）

## 共享原件（位于 V-03 目录）

- [environment.txt](../../../../V-03/2026-12-23-dev/T001/01/environment.txt)：依赖提交、安装路径、SHA-256、系统包与网络快照
- [green.log](../../../../V-03/2026-12-23-dev/T001/01/green.log)：配置、CTest `T001` 与回归输出
- [deps-inspect.log](../../../../V-03/2026-12-23-dev/T001/01/deps-inspect.log)：ELF、SONAME、NEEDED、`ldd` 与探针输出
- [verify.log](../../../../V-03/2026-12-23-dev/T001/01/verify.log)、[self-test.log](../../../../V-03/2026-12-23-dev/T001/01/self-test.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T001/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 构建依赖版本 | 只使用固定版本 libzmq v4.3.5（`622fc6d…`）、cppzmq v4.10.0（`c94c207…`）、GTest v1.14.0（`f8d7d77…`），`CONFIG EXACT` + `NO_DEFAULT_PATH` | 配置输出 `IBCS dependency: ZeroMQ 4.3.5`、`cppzmq 4.10.0`、`GTest 1.14.0`，解析目录均在 `/home/tangyp/ibcs-deps/host` 前缀内；见 [green.log](../../../../V-03/2026-12-23-dev/T001/01/green.log) |
| 依赖来源隔离 | 不将 `refs/` 用于构建或复制进产物 | 依赖从上游固定标签独立克隆至 `/home/tangyp/ibcs-deps/src`，提交已核对；CMakeCache 中无 `refs/` 路径 |
| 头文件与传递链接 | 使用 cppzmq 的 `zmq.hpp`；cppzmq 目标传递链接 `libzmq` | `CMakeLists.txt` 核对 `zmq.hpp`、`zmq.h` 位于前缀内，`cppzmq` 的 `INTERFACE_LINK_LIBRARIES` 为 `libzmq` |
| ELF 与实际链接 | `libzmq.so.5` 为 x86_64 ELF 共享库，探针实际 NEEDED 并加载到该库 | `readelf`：ELF64、X86-64、SONAME `libzmq.so.5`；`ibcs_peer` NEEDED `libzmq.so.5`，RUNPATH 指向前缀 `lib`，`ldd` 显示 `libzmq.so.5 => /home/tangyp/ibcs-deps/host/lib/libzmq.so.5`；见 [deps-inspect.log](../../../../V-03/2026-12-23-dev/T001/01/deps-inspect.log) |
| 实际通信 | 经 cppzmq 在本地 TCP 收发 `41 00 42` | `probe ok: 41 00 42 via tcp://127.0.0.1:35941`，CTest `T001` 通过 |

## 结论

- 主机层技术栈依赖、头文件来源、ELF 架构、传递/动态链接与实际 cppzmq→libzmq→TCP 通信通过预验证。
- 本证据不覆盖 V-18 要求的双板请求应答与连续推送、双端 TCP 端点/连接及 PCIe 虚拟网卡路由证据；`docs/requirements/03-verification.md` 中 V-18 保持“未执行”，未修改追溯矩阵，V-19 门禁未通过。
