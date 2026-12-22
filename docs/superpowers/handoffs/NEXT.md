# IBCS · 新会话与阶段提示词

新会话先读根目录 [AGENTS.md](../../../AGENTS.md)、[STATUS.md](STATUS.md) 和 [协作约定](../../conventions.md)，核实实际文件、版本与用户决定后再行动。以下提示词可复制使用，按需替换任务细节。

## 通用接手提示词

```text
请先读 AGENTS.md、docs/superpowers/handoffs/STATUS.md 与 docs/conventions.md，核对当前阶段、断点、审批记录和工作区状态；按 STATUS.md 的下一步与我的任务进入对应主题文档。只做本次授权范围，不覆盖已批准需求、设计或 ADR。结束后更新 STATUS.md，运行 ./scripts/verify.sh，并报告检查范围与退出码。
```

<a id="d01"></a>
## D01 设计评审

```text
请按 docs/superpowers/README.md 阅读四份 D01 设计初稿（顶部 status: draft）、当前需求基线和 ADR，评审意见按 docs/requirements/audit-B01.md 的记录方式落盘；不改变 现有规格确认等级，不写入 产品验证项通过结论；除非我明确要求修订，否则不改设计正文结论。已有独立评审问题单见 docs/superpowers/reviews/2026-12-22-d01-design-review.md；处理时按单内“处理流程”逐项核实并更新状态，保留原意见，需用户裁决项先询问。完成后更新 STATUS.md 并运行 ./scripts/verify.sh。
```

<a id="plan"></a>
## 实施计划

```text
确认相关 D01 设计已由我明确批准（规格顶部 status: approved 并记录批准日期与范围）后，使用 superpowers:writing-plans 在 docs/superpowers/plans/ 编写实施计划，引用获批的 R、S、V 与设计版本，写明要修改的文件、测试动作、期望结果和板端依赖；未决事项保留分支。计划需另行交我审阅，获批前不写产品代码或构建配置。完成后更新 STATUS.md 并运行 ./scripts/verify.sh。
```

<a id="implement"></a>
## 实现与验证

```text
仅在实施计划获批后执行。按计划实现，并按 docs/requirements/03-verification.md 记录证据（时间、代码版本、平台、输入、预期、实际、结论），证据路径写入清单。把实际构建与测试接入 ./scripts/verify.sh，同步更新 docs/build.md 与 docs/testing.md；报告时分开说明实际通过、失败、跳过与未执行范围，不得删减测试。完成后更新 STATUS.md 并运行 ./scripts/verify.sh 与 ./scripts/verify.sh --self-test。
```

<a id="close"></a>
## 收尾

```text
确认全部 V 项已按 docs/requirements/03-verification.md 记录证据且无未决项后，把 STATUS.md 阶段表状态改为“已结束”，整理交接历史，运行 ./scripts/verify.sh 与 ./scripts/verify.sh --self-test，并报告检查范围与退出码。
```
