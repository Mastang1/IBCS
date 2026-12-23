# T002 公开头与预处理配置 · V-17 证据索引

- 任务：T002（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-21 共享原件 summary](../../../../V-21/2026-12-23-dev/T002/01/summary.md)：main 分支基准提交 `abebeb7a586e7979eaec6ca6839db07008d23223`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 05:50–06:16）

## 共享原件（位于 V-21 目录）

- [summary.md](../../../../V-21/2026-12-23-dev/T002/01/summary.md)、[headers-inspect.log](../../../../V-21/2026-12-23-dev/T002/01/headers-inspect.log)、[green.log](../../../../V-21/2026-12-23-dev/T002/01/green.log)、[override-detail.log](../../../../V-21/2026-12-23-dev/T002/01/override-detail.log)、[verify.log](../../../../V-21/2026-12-23-dev/T002/01/verify.log)、[self-test.log](../../../../V-21/2026-12-23-dev/T002/01/self-test.log)、[git-state.txt](../../../../V-21/2026-12-23-dev/T002/01/git-state.txt)、[environment.txt](../../../../V-21/2026-12-23-dev/T002/01/environment.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 公开头类型、角色值、状态码与五函数声明 | 与 03 §1 唯一定义一致，不增删公开入口 | 从 03 §1 代码块提取的正文与 `include/ibcs.h` 逐字节一致（guard `IBCS_H`、两个类型别名、四角色、九个状态码、五函数声明）；见 [headers-inspect.log](../../../../V-21/2026-12-23-dev/T002/01/headers-inspect.log) |
| 头文件可由 C11 与 C++17 消费方包含 | 两种语言编译通过，声明可用 | 配置矩阵在 C11/C++17 下均编译通过（含 `config.hpp` 的 M7 常量断言）；见 [green.log](../../../../V-21/2026-12-23-dev/T002/01/green.log) |

## 结论

- 本证据只证明公开头文件内容与获批接口设计一致，属 V-17 的文本与编译预验证部分。
- V-17 要求的独立 C11/C++17 调用方链接共享库、五个导出符号清单、走通四条主业务尚未执行（T007、T011、T025 起）；`docs/requirements/03-verification.md` 中 V-17 保持“未执行”。未修改追溯矩阵，未执行双板验证。
