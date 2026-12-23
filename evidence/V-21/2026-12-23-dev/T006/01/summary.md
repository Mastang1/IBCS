# T006 四角色创建与回滚 · V-21 证据索引

- 任务：T006（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-08 共享原件 summary](../../../../V-08/2026-12-23-dev/T006/01/summary.md)：main 分支基准提交 `bfd9e8f422b26a982d557443bc631657bcda9006`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 08:37–08:41）

## 共享原件（位于 V-08 目录）

- [summary.md](../../../../V-08/2026-12-23-dev/T006/01/summary.md)、[environment.txt](../../../../V-08/2026-12-23-dev/T006/01/environment.txt)、[red.log](../../../../V-08/2026-12-23-dev/T006/01/red.log)、[green.log](../../../../V-08/2026-12-23-dev/T006/01/green.log)、[core-inspect.log](../../../../V-08/2026-12-23-dev/T006/01/core-inspect.log)、[verify.log](../../../../V-08/2026-12-23-dev/T006/01/verify.log)、[self-test.log](../../../../V-08/2026-12-23-dev/T006/01/self-test.log)、[git-state.txt](../../../../V-08/2026-12-23-dev/T006/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| M7 配置常量接入 M3 | `open` 在 bind/connect 前先设 `LINGER=0`，再以 `IBCS_CONFIG_MAX_MESSAGE_BYTES`（转 `int64_t`）、`IBCS_CONFIG_SNDHWM`（`int`）、`IBCS_CONFIG_RCVHWM`（`int`）设置选项 | 源码检查一致；见 [core-inspect.log](../../../../V-08/2026-12-23-dev/T006/01/core-inspect.log) |
| 宏覆盖下 socket 实际取值 | 覆盖 M/HWM 构建后核对 socket 选项实际生效值 | 未在本项执行（T006 使用默认配置构建，测试无法从公开/内部接口读取 socket 选项）；配置头与覆盖传播见 T002 证据，容量与双配置运行时核对留待 T013/T023 |

## 结论

- 本证据只证明 M3 按获批设计消费 M7 类型化配置常量设置 socket 选项的顺序与调用点，属 V-21 的主机预验证部分。
- V-21 要求的默认/宏覆盖构建实际生效消息上限、高水位、等待默认值与 RESULT 策略及无效值构建失败未在本项重新执行（T002 已有覆盖验证，socket 选项运行时效果待后续）；`docs/requirements/03-verification.md` 中 V-21 保持“未执行”。未修改追溯矩阵，未执行双板验证。
