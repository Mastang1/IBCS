# T004 单调等待预算 · V-21 证据索引

- 任务：T004（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-09 共享原件 summary](../../../../V-09/2026-12-23-dev/T004/01/summary.md)：main 分支基准提交 `eb1f639eda5bde0e5a50f17f908ea133f2e02aad`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 07:24–07:28）

## 共享原件（位于 V-09 目录）

- [summary.md](../../../../V-09/2026-12-23-dev/T004/01/summary.md)、[environment.txt](../../../../V-09/2026-12-23-dev/T004/01/environment.txt)、[red.log](../../../../V-09/2026-12-23-dev/T004/01/red.log)、[green.log](../../../../V-09/2026-12-23-dev/T004/01/green.log)、[verify.log](../../../../V-09/2026-12-23-dev/T004/01/verify.log)、[self-test.log](../../../../V-09/2026-12-23-dev/T004/01/self-test.log)、[git-state.txt](../../../../V-09/2026-12-23-dev/T004/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 显式 0 预算与正预算耗尽的区分 | `timeoutMs == 0` 由 `immediate()` 标识，起点即到期且剩余 0；正预算到期前后 `immediate()` 均为假，到期为 0 | 通过；见 [green.log](../../../../V-09/2026-12-23-dev/T004/01/green.log) |
| 取整、截断与饱和 | 剩 1 ns 向上取整为 1 ms、恰好到期为 0；`UINT32_MAX` 毫秒截到 `INT_MAX`；`UINT64_MAX−5` 起点饱和不回绕 | 通过；见 [green.log](../../../../V-09/2026-12-23-dev/T004/01/green.log) |
| 显式 0 立即尝试的运行时行为与库内等待默认值实际生效 | 由 M2/M3 集成与场景测试验证（显式 0 仍立即尝试；`IBCS_DEFAULT_TIMEOUT_MS` 仅作为应用实参，库不改写） | 未在本项执行（M5 仅提供预算算术）；留待 M2/M3 任务与场景测试 |

## 结论

- 本证据只证明 M5 预算单元在显式 0 区分与饱和/取整算术方面符合 06 §5.6，属 V-21 的主机预验证部分。
- V-21 要求的等待默认值与策略实际生效值、显式 0 仍立即尝试的运行时等待行为、五函数声明不变中的运行时部分未在本项执行；`docs/requirements/03-verification.md` 中 V-21 保持“未执行”。未修改追溯矩阵，未执行双板验证。
