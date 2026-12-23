# T006 四角色创建与回滚 · V-18 证据索引

- 任务：T006（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-08 共享原件 summary](../../../../V-08/2026-12-23-dev/T006/01/summary.md)：main 分支基准提交 `bfd9e8f422b26a982d557443bc631657bcda9006`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 08:37–08:41）

## 共享原件（位于 V-08 目录）

- [summary.md](../../../../V-08/2026-12-23-dev/T006/01/summary.md)、[environment.txt](../../../../V-08/2026-12-23-dev/T006/01/environment.txt)、[red.log](../../../../V-08/2026-12-23-dev/T006/01/red.log)、[green.log](../../../../V-08/2026-12-23-dev/T006/01/green.log)、[core-inspect.log](../../../../V-08/2026-12-23-dev/T006/01/core-inspect.log)、[verify.log](../../../../V-08/2026-12-23-dev/T006/01/verify.log)、[self-test.log](../../../../V-08/2026-12-23-dev/T006/01/self-test.log)、[git-state.txt](../../../../V-08/2026-12-23-dev/T006/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 技术链与依赖边界 | 仅 M3/M6 接触 cppzmq `zmq.hpp`；M3 通过 cppzmq 的 `socket_t`/`sockopt` 创建与配置 socket，不绕过层次 | 通过；见 [core-inspect.log](../../../../V-08/2026-12-23-dev/T006/01/core-inspect.log) |
| 隐藏符号与链接 | `IBCS_SOCKET_T` 实现在隐藏符号 PIC 的 `ibcs_core` 中；测试可执行文件链接隔离前缀的 `libzmq.so.5` | 通过；`readelf` 显示 `GLOBAL HIDDEN`，`ldd` 解析到依赖前缀；见 [core-inspect.log](../../../../V-08/2026-12-23-dev/T006/01/core-inspect.log) |
| 实际通信调用链 | 通过 cppzmq 的 `zmq.hpp` 完成请求应答与连续推送、记录 TCP 端点/连接/PCIe 路由 | 未在本项执行（T006 仅创建/关闭 socket，未收发）；留待 T008、T012 与场景/双板测试 |

## 结论

- 本证据只证明 M3 传输单元通过 cppzmq 头与隐藏核心库完成 socket 创建、配置与关闭，且测试链接前缀内 libzmq，属 V-18 的主机预验证部分。
- V-18 要求的实际通信调用链（请求应答、连续推送、双板 TCP 端点/连接/PCIe 路由证据）未在本项执行；`docs/requirements/03-verification.md` 中 V-18 保持“未执行”。未修改追溯矩阵，未执行双板验证。
