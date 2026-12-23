# T003 端点解析与复制 · V-18 证据索引

- 任务：T003（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-12 共享原件 summary](../../../../V-12/2026-12-23-dev/T003/01/summary.md)：main 分支基准提交 `9f0beb8c6de9c2409dc7451c1392c79cea8abe8c`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 07:11–07:17）

## 共享原件（位于 V-12 目录）

- [summary.md](../../../../V-12/2026-12-23-dev/T003/01/summary.md)、[environment.txt](../../../../V-12/2026-12-23-dev/T003/01/environment.txt)、[red.log](../../../../V-12/2026-12-23-dev/T003/01/red.log)、[green.log](../../../../V-12/2026-12-23-dev/T003/01/green.log)、[core-inspect.log](../../../../V-12/2026-12-23-dev/T003/01/core-inspect.log)、[verify.log](../../../../V-12/2026-12-23-dev/T003/01/verify.log)、[self-test.log](../../../../V-12/2026-12-23-dev/T003/01/self-test.log)、[git-state.txt](../../../../V-12/2026-12-23-dev/T003/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| `ibcs_core` 构建属性 | 默认隐藏符号的 PIC 静态库，PRIVATE include `src/`/`include/` | 编译命令含 `-fPIC -fvisibility=hidden -fvisibility-inlines-hidden`；`readelf` 显示 `parseEndpoint` 为 `GLOBAL HIDDEN`；见 [core-inspect.log](../../../../V-12/2026-12-23-dev/T003/01/core-inspect.log) |
| 编译定义一致性 | `ibcs_core` 与直接链接它的内部单测使用相同配置定义 | 覆盖构建中两目标均收到五个 `-D`（含显式 0）；见 [core-inspect.log](../../../../V-12/2026-12-23-dev/T003/01/core-inspect.log) |
| 实际通信链路（cppzmq → libzmq → TCP） | 核对实际调用路径、链接与运行库 | 未在本项执行（M4 端点单元不接触 ZeroMQ）；cppzmq/libzmq 接入留待 M3/M6 |

## 结论

- 本证据只证明 `ibcs_core` 目标已按 06 §3.3/§3.4 建立隐藏 PIC 静态库并传播配置定义，属 V-18 的主机构建预验证部分。
- V-18 要求的 cppzmq/libzmq 实际调用路径与动态链接、双板运行库及 TCP 路由未在本项执行；`docs/requirements/03-verification.md` 中 V-18 保持“未执行”。未执行双板验证。
