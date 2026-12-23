# T005 共享 context · V-18 证据索引

- 任务：T005（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-08 共享原件 summary](../../../../V-08/2026-12-23-dev/T005/01/summary.md)：main 分支基准提交 `72e6e335865ccf5ba3091bbe3cd180c622ab211e`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 08:09–08:13）

## 共享原件（位于 V-08 目录）

- [summary.md](../../../../V-08/2026-12-23-dev/T005/01/summary.md)、[environment.txt](../../../../V-08/2026-12-23-dev/T005/01/environment.txt)、[red.log](../../../../V-08/2026-12-23-dev/T005/01/red.log)、[green.log](../../../../V-08/2026-12-23-dev/T005/01/green.log)、[core-inspect.log](../../../../V-08/2026-12-23-dev/T005/01/core-inspect.log)、[verify.log](../../../../V-08/2026-12-23-dev/T005/01/verify.log)、[self-test.log](../../../../V-08/2026-12-23-dev/T005/01/self-test.log)、[git-state.txt](../../../../V-08/2026-12-23-dev/T005/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 技术链 cppzmq 单元边界 | M6 仅通过 cppzmq 的 `zmq::context_t` 接触 ZeroMQ；`ibcs_core` 私有链接 `cppzmq`（传递链接 `libzmq`），`getContext` 符号隐藏 | 通过；见 [green.log](../../../../V-08/2026-12-23-dev/T005/01/green.log) 与 [core-inspect.log](../../../../V-08/2026-12-23-dev/T005/01/core-inspect.log) |
| 实际网络通信调用链 | 通过 cppzmq 的 `zmq.hpp` 完成请求应答与连续推送、链接 libzmq、记录 TCP 端点与路由 | 未在本项执行（M6 仅提供共享 context，不含收发与网络操作）；留待 M3 与场景测试 |

## 结论

- 本证据只证明 M6 上下文单元使用 cppzmq 头与私有链接配置，属 V-18 的主机预验证部分。
- V-18 要求的实际通信调用链（cppzmq 的 `zmq.hpp` 完成实际通信、链接 libzmq、双板请求应答与连续推送、TCP 端点/连接/PCIe 路由证据）未在本项执行；`docs/requirements/03-verification.md` 中 V-18 保持“未执行”。未修改追溯矩阵，未执行双板验证。
