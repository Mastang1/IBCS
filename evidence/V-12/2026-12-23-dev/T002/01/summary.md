# T002 公开头与预处理配置 · V-12 证据索引

- 任务：T002（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-21 共享原件 summary](../../../../V-21/2026-12-23-dev/T002/01/summary.md)：main 分支基准提交 `abebeb7a586e7979eaec6ca6839db07008d23223`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 05:50–06:16）

## 共享原件（位于 V-21 目录）

- [summary.md](../../../../V-21/2026-12-23-dev/T002/01/summary.md)、[green.log](../../../../V-21/2026-12-23-dev/T002/01/green.log)、[red.log](../../../../V-21/2026-12-23-dev/T002/01/red.log)、[headers-inspect.log](../../../../V-21/2026-12-23-dev/T002/01/headers-inspect.log)、[override-detail.log](../../../../V-21/2026-12-23-dev/T002/01/override-detail.log)、[verify.log](../../../../V-21/2026-12-23-dev/T002/01/verify.log)、[self-test.log](../../../../V-21/2026-12-23-dev/T002/01/self-test.log)、[git-state.txt](../../../../V-21/2026-12-23-dev/T002/01/git-state.txt)、[environment.txt](../../../../V-21/2026-12-23-dev/T002/01/environment.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 公开头与方案 A 接口一致 | `ibcs.h` 只含 C 类型、角色与错误常量及五函数声明，自动包含 `ibcs_config.h`，无新增运行时 QoS 参数 | `include/ibcs.h` 与 03 §1 正文逐字一致；`include/ibcs_config.h` 与 03 §6 正文逐字一致，只有五个编译期宏，无运行时配置入口；见 [headers-inspect.log](../../../../V-21/2026-12-23-dev/T002/01/headers-inspect.log) |
| 公开头 C11/C++17 可用 | 两语言均可编译最小包含并核对宏合法域 | 默认、覆盖、显式 0 与非法域矩阵在 C11/C++17 下判定一致；见 [green.log](../../../../V-21/2026-12-23-dev/T002/01/green.log) |

## 结论

- 本证据只证明公开头文件文本与预处理配置符合已批准 03 §1/§6，属 V-12 的主机预验证部分。
- V-12 要求的四角色合法操作与非法顺序 `STATE`、端点 `INVALID`、REQ/REP 与 PUSH/PULL 方向、线程独占、并行通道隔离及“没有新增运行时 QoS 接口”（运行层面）未在本项执行；`docs/requirements/03-verification.md` 中 V-12 保持“未执行”。未执行双板验证。
