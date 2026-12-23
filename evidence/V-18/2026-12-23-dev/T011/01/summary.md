# T011 安装与独立链接 · V-18 证据索引

- 任务：T011（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-03 共享原件 summary](../../../../V-03/2026-12-23-dev/T011/01/summary.md)：main 分支基准提交 `4ed797df70992c7d7a45cd2f35e3c6a5d2cc7e6d`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 10:22–10:25）

## 共享原件（位于 V-03 目录）

- [summary.md](../../../../V-03/2026-12-23-dev/T011/01/summary.md)、[environment.txt](../../../../V-03/2026-12-23-dev/T011/01/environment.txt)、[red.log](../../../../V-03/2026-12-23-dev/T011/01/red.log)、[green.log](../../../../V-03/2026-12-23-dev/T011/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T011/01/inspect.log)、[verify.log](../../../../V-03/2026-12-23-dev/T011/01/verify.log)、[self-test.log](../../../../V-03/2026-12-23-dev/T011/01/self-test.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T011/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 固定依赖与技术链 | 安装库实际 NEEDED `libzmq.so.5` 并链接 libzmq；独立消费方只链接 `libibcs.so`、不暴露 cppzmq/libzmq；运行时加载器解析到依赖前缀固定版本 | 通过：默认与覆盖安装库 `readelf -d` NEEDED 均为 `libzmq.so.5`、`libstdc++.so.6`、`libgcc_s.so.1`、`libc.so.6`；消费方 NEEDED 仅 `libibcs.so`、`libc.so.6`，链接命令不含 `libzmq`/`cppzmq`；`ldd` 在 `LD_LIBRARY_PATH=<prefix>/lib:$HOST_DEPS/lib` 下解析 `libzmq.so.5 => /home/tangyp/ibcs-deps/host/lib/libzmq.so.5`；见 [inspect.log](../../../../V-03/2026-12-23-dev/T011/01/inspect.log) |
| 产品构建与安装隔离 | 安装前缀只含两个公开头、`libibcs.so` 与 `IBCS::ibcs` 包配置；无内部头、`ibcs_core`、shim 或 GTest；安装前缀库可供独立 C11/C++17 消费方加载 | 通过：前缀恰 6 个文件、`forbidden_artifact_count=0`；消费方 `ldd` 解析 `<prefix>/lib/libibcs.so`，无 GTest/core/shim；见 [green.log](../../../../V-03/2026-12-23-dev/T011/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T011/01/inspect.log) |
| 依赖来源与环境清理 | 依赖来自 `HOST_DEPS` 固定前缀；独立消费方移除源码树与依赖搜索路径后完成配置/构建/运行；库不内嵌构建树或依赖前缀 RPATH | 通过：`install.py` 清除 `CMAKE_PREFIX_PATH`、`LD_LIBRARY_PATH`、`CPATH`、`LIBRARY_PATH`、`CFLAGS` 等；消费方编译命令仅安装前缀 `-isystem`，链接命令仅安装库；安装库无 RPATH/RUNPATH，运行时由 `LD_LIBRARY_PATH` 提供安装库与依赖前缀 libzmq；见 [green.log](../../../../V-03/2026-12-23-dev/T011/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T011/01/inspect.log) |
| 显式调用路径与双板请求应答/连续推送 | 实际调用路径经 cppzmq → libzmq → TCP；双板执行请求应答与连续推送并记录 TCP 端点、连接及 PCIe 虚拟网卡路由 | 主机安装/链接/加载证据已取得（库 NEEDED libzmq.so.5，C11/C++17 消费方运行通过）；双板请求应答、连续推送、TCP 端点/连接与 PCIe 路由未在本项执行，留待 T026/T027、T028/T029、T034 与 V-19 门禁；V-18 保持“未执行” |

## 结论

- 本证据只证明 V-18 中固定依赖前缀、`libibcs.so` 的 `NEEDED libzmq.so.5`、安装前缀隔离（无 GTest/core/shim）、清理环境后的独立消费方加载与 `ldd` 解析等主机预验证部分。
- V-18 要求的双板请求应答/连续推送、TCP 端点与 PCIe 虚拟网卡路由实测未在本项完成；`docs/requirements/03-verification.md` 中 V-18 保持“未执行”，未修改追溯矩阵，未执行双板验证。
