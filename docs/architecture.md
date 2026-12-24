# IBCS · 需求与设计审批流程

2026-12-22 · 本文规定需求、设计、计划与实现的审批顺序和规格状态约定。需求编号与追溯维护细则见[需求基线变更流程](requirements/README.md)；Agent 工作方式见[协作约定](conventions.md)；当前进度见[STATUS.md](superpowers/handoffs/STATUS.md)。

## 审批流程

1. **需求访谈/讨论**：使用 Superpowers 的 brainstorming。在 `docs/superpowers/specs/` 记录带日期的需求草稿，把用户原意、建议和待澄清问题分开。
2. **范围确认**：对照用户目标逐项确认范围和验收条件，只把用户明确认可的内容写入获批范围。
3. **设计讨论**：需求获批后再讨论设计、约束和取舍；设计须指明所依据的需求版本，并单独交用户审阅。
4. **编写计划**：仅为获批设计编写实现计划（Superpowers writing-plans），在 `docs/superpowers/plans/` 引用对应规格与已确认的 R、S、V 编号，写明文件、测试、期望结果与板端依赖。
5. **计划审阅**：计划另行交用户审阅；按用户批准的范围和执行选择，使用 executing-plans 或 subagent-driven-development 执行。
6. **变更复核**：需求变化时重新核对受影响的设计、计划和测试。

## 规格版本元数据

规格文件开头用一对独占行的 `---` 包围元数据，记录日期和一行 `status:`：

- `draft`：待审；缺失、未知或含糊状态也按待审处理。
- `approved`：仅在用户明确批准该版本后标记，并记录批准日期与范围。
- `superseded`：已被替代，注明新版本路径，不能继续作为实施依据。

批准只对被审阅的版本和范围有效；实质性变更先写成新草稿。需求获批不代表设计或实现计划已获批；单项设计和评审报告的批准范围各自独立。

设计文档的 Superpowers 元数据、职责边界（只写设计职责内内容，不含后续计划、任务清单、进度/交接或实施计划）与生成后校验执行见 [conventions.md](conventions.md) “编写或修改设计文档（Superpowers 规范）”。

## 当前应用

- B05 需求基线见[需求基线入口](requirements/README.md)，由 `check.py` 校验追溯一致性。
- 六份设计文档（01–06）位于 `docs/superpowers/specs/`，顶部元数据为 `status: approved`（用户 2026-12-23 批准；2026-12-24 按用户 B07 指示并入 Stream 队列策略，批准日期与范围见 [STATUS.md](superpowers/handoffs/STATUS.md)）。用户已选择[方案 A](adr/0004-channel-contract-and-boundaries.md)，第二轮决定见 [ADR-0005](adr/0005-observation-and-recovery.md)，B07 Stream 队列选择见 [ADR-0006](adr/0006-stream-queue-policy.md)。
- [IBCS Stream 队列增强实施计划 v1.0](superpowers/plans/2026-12-24-ibcs-stream-queue.md) 经用户 2026-12-24 直接指示执行（范围 T101–T108）；旧 T001–T036 计划已按用户指示删除，历史见 [STATUS.md](superpowers/handoffs/STATUS.md)。

## 校验边界

`./scripts/verify.sh` 只检查规格顶部元数据中的 `status: approved` 标记（要求唯一）。执行前仍须人工核实用户批准记录、规格类型、版本，以及计划与设计的对应关系。
