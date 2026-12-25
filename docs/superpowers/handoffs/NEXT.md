# IBCS · 新会话与阶段提示词

新会话先读根目录 [AGENTS.md](../../../AGENTS.md)、[STATUS.md](STATUS.md) 和 [协作约定](../../conventions.md)，核实实际文件、版本与用户决定后再行动。所有任务遵守[强制离线规则](../../conventions.md#offline)，Git 同步保留。以下提示词可复制使用，按需替换任务细节。

## 性能测试指令

收到“性能快测”“性能全测”“性能回归”“建立性能基线”“RPC 性能测试”“Stream 性能测试”“队列性能测试”“并发性能测试”、“性能长稳测试 1h”、“复核大包内存”或“主控加速卡性能测试”时，直接查[命令表](../../performance.md)，在 Ubuntu-22.04 的仓库根执行对应命令。回归优先用正式基线，缺少时仅可显式引用指南中冻结的候选样本并标明试比较。默认按 same 核验同版，用户明确要求跨版才使用 cross。长稳后用 audit 复核同一目录并汇报线程、FD 和 RSS 趋势。业务报告分开列出控制 RTT、任务 RTT、结果帧龄、超周期数和缺口。先看退出码和失败原因，再报告主要指标、相对 TCP 比值、异常项和证据目录。收到“分析最近一次性能回归”只读取最近一次 regression 目录，失败也保留，不回退到较早的成功结果。

## 通用接手提示词

```text
请先读 AGENTS.md、docs/superpowers/handoffs/STATUS.md 与 docs/conventions.md（§5 指向唯一编码规范 docs/coding-standard.md），核对当前阶段、断点、审批记录和工作区状态；按 STATUS.md 的下一步与我的任务进入对应主题文档。只做本次授权范围，不覆盖已批准需求、设计或 ADR。所有阶段与子代理须遵循 docs/conventions.md 强制离线规则、§5 与唯一编码规范 docs/coding-standard.md。结束后更新 STATUS.md，运行 ./scripts/verify.sh --offline，并报告检查范围与退出码。
```

<a id="step"></a>
## 一次生成完整开发计划表，按「下一步」逐项执行

在 IBCS 工作区发送 **下一步** 即可。新会话先按 [STATUS.md](STATUS.md) 当前断点定位。下表给出各阶段的提示词和生成计划时必须覆盖的内容，实际开发按获批计划的任务编号执行。

| 步骤 | 收到「下一步」时执行的动作 | 本轮结束条件 |
|---|---|---|
| D1 设计复核 | 对照 B05、ADR、编码规范 §5 和评审单，复核 02–06 修订及 06 §12。列出 DR-30 日志范围的选项、影响和建议 | 给出复核结论，保留用户裁决权 |
| D2 采集边界 | 对照 S01 核对 R-30、V-23 的取帧条件与异常退路 | 列出已确认和候选项 |
| D3 参数核对 | 对照 03 §6、06 §8 和实际负载，核对消息上限、队列、内存、帧龄与时间预算 | 列出实测缺口和需要批准的设计版本、范围 |
| P1 生成计划 | 核实相关设计已明确获批后，运行下方整段提示词，一次写全计划表和逐项任务说明 | 返回计划路径及任务数，停在计划审阅 |
| P2 计划复核 | 检查依赖顺序、需求覆盖、测试可执行性和板端条件。报告遗漏及建议 | 报告复核结果，待计划获批后下次进入 T |
| T 逐项开发 | 按获批计划一次只取一个任务，执行下方单步约定 | 报告本项结果并停止，后续任务留到下次消息 |
| F 最终复核 | 全部任务有结果后核对规格、代码质量、回归和验收证据，列出未执行项 | 满足[收尾条件](#close)才结束 |

**生成完整计划表的提示词（P1）**

```text
@Superpowers 使用 superpowers:writing-plans，依据获批的 IBCS 设计、B05 和 ADR，一次生成完整开发计划表及各任务明细，直接保存至 docs/superpowers/plans/YYYY-MM-DD-ibcs-implementation.md。先查已有版本，避免重复生成或覆盖已审版本。本轮只写计划。
按依赖顺序给每个可独立验收的任务分配稳定编号 T001 起。总表列出编号、交付行为、前置任务、涉及文件、R/S/V、验收条件和环境。每项明细写清接口、测试输入与断言、预期失败、最小实现、重构及回归命令、预期结果和证据路径。Global Constraints、任务说明与评审提示词均引用 docs/conventions.md §5 与唯一编码规范 docs/coding-standard.md。
按下表逐项核对覆盖。把构建、配置和文档配到需要它们的任务，按可验证行为拆分，不能把一整组当成一步。检查无遗漏、无循环依赖，标出未决分支和板端依赖。将计划路径、版本和待审状态写回 docs/superpowers/handoffs/STATUS.md，运行 ./scripts/verify.sh --offline，报告结果后停止。
```

**计划覆盖表**　依据 [06 详细设计](../specs/2026-12-22-ibcs-06-detailed-design.md) §9、§12 和[验收清单](../../requirements/03-verification.md)核对。每一组可拆为多个任务。

| 覆盖组 | 计划应给出的可观察结果 | 关联验证 |
|---|---|---|
| 工程与依赖 | WSL2 Ubuntu-22.04 能按固定版本构建、测试和安装，核对实际链接与依赖隔离 | V-03、V-18 |
| 配置与端点 | M7 默认值、覆盖和非法值可区分，M4 拒绝非法端点 | V-12、V-21 |
| 时间与资源 | M5 零预算、分片和中断共享截止点，M6 共享上下文，独立句柄关闭重开互不影响 | V-08、V-09 |
| 公开契约 | M1 五个 V2 入口（统一打开、借用输入输出描述符）可由独立 C/C++ 消费方调用，M2 校验角色、阶段、参数与输出，核对导出符号 | V-12、V-17、V-26、V-27 |
| 单帧传输 | M3 与独立对端核对原始字节，覆盖空消息、容量不足、超限、多帧和关闭失败 | V-08、V-10、V-22 |
| 故障与恢复 | S05、S06、S08 覆盖并发隔离、超时重建、迟答、重建失败、重启隔离和禁止自动重放 | V-08、V-09、V-11、V-20 |
| 主机业务路径 | WSL 本地 IP 经 TCP 两进程分别验证 S01 定位、S02 连续结果、S03 控制、S04 二进制往返，另测 S07 慢消费、双配置和空结果 | V-04 至 V-07 预验证、V-13、V-14 |
| 真实双板 | 核对主控与 TPU 卡实际依赖、PCIe 虚拟网卡路由和负载。四条业务各自留证，四项均通过才汇总 V-19 | V-02 至 V-07、V-17 至 V-19 |
| 评审与追溯 | 核对精简原则、分层职责、输入语义及矩阵。保留已有证据，采集候选项单列 | V-01、V-15、V-16、V-20、V-23 |

**单步约定（每次发送「下一步」自动适用）**

- 先核对分支、改动、审批记录和断点。一次只处理一个步骤或一个已批准的 T 编号。已有计划时按路径和版本续做。用户的「下一步」不代替设计批准、计划批准或业务裁决。缺少必需决定时只报告需要决定的事项。
- 开发时将 `superpowers:executing-plans` 的本轮范围限制为当前任务。用 `superpowers:test-driven-development` 先写测试，亲自确认因预期行为缺失而失败，再最小实现、复测、重构、回归，按[实现与验证](#implement)留证。纯评审或实测任务按验收条件核验。
- 失败、中断或缺少设备时保留当前编号和具体断点，再次收到「下一步」先恢复本项。已完成项不重做。不创建 worktree；提交与 push 按 [conventions.md](../../conventions.md) “每步提交与推送”执行。
- 进度只记入 [STATUS.md](STATUS.md)，保留计划版本、当前编号、已完成项、证据、阻塞和下次动作。每次变更后运行 `./scripts/verify.sh --offline`（含自测）。每轮验证通过后写入 `<git-dir>/ibcs-step.json`（`task`/`title`/`features`/`evidence`），由 Claude Code Stop hook（`.claude/settings.json` + `.claude/hooks/step_commit.py`）自动验证、提交并 push；其他 Agent 按同一格式显式提交并 push。每轮报告本项、改动、实际检查与退出码、提交/推送结果、下一项，然后停止。主机模拟与真实双板结论分列。

<a id="d01"></a>
## D01 设计评审

```text
请按 docs/superpowers/README.md 阅读D01 设计稿及 06 详细设计（顶部 status: approved）、当前需求基线和 ADR，并遵循 docs/conventions.md（§5 指向唯一编码规范 docs/coding-standard.md）；评审意见按 docs/requirements/audit-B01.md 的记录方式落盘；不改变 现有规格确认等级，不写入 产品验证项通过结论；除非我明确要求修订，否则不改设计正文结论。首轮问题单已关闭。详细评审见 docs/superpowers/reviews/2026-12-23-06-detailed-design-review.md，按当前处理状态接续；处理时按单内“处理流程”逐项核实并更新状态，保留原意见，需用户裁决项先询问。完成后更新 STATUS.md 并运行 ./scripts/verify.sh --offline。
```

<a id="plan"></a>
## 实施计划

```text
确认相关 D01 设计已由我明确批准（规格顶部 status: approved 并记录批准日期与范围）后，使用 superpowers:writing-plans 在 docs/superpowers/plans/ 编写实施计划，引用获批的 R、S、V 与设计版本，写明要修改的文件、测试动作、期望结果和板端依赖；Global Constraints 须引用 docs/conventions.md 强制离线规则、§5 与唯一编码规范 docs/coding-standard.md；未决事项保留分支。计划需另行交我审阅，获批前不写产品代码或构建配置。完成后更新 STATUS.md 并运行 ./scripts/verify.sh --offline。
```

<a id="implement"></a>
## 实现与验证

```text
仅在实施计划获批后执行。按计划实现，并按 docs/requirements/03-verification.md 记录证据（时间、代码版本、平台、输入、预期、实际、结论），证据路径写入清单。使用 Superpowers 执行时，任务 brief、实现子代理与评审子代理提示词须携带 docs/conventions.md 强制离线规则、§5 与唯一编码规范 docs/coding-standard.md，评审须按规范 §10 清单及全文逐项核对符合性。把实际构建与测试接入 ./scripts/verify.sh，同步更新 docs/build.md 与 docs/testing.md；报告时分开说明实际通过、失败、跳过与未执行范围，不得删减测试。完成后更新 STATUS.md 并运行 ./scripts/verify.sh --offline。
```

<a id="close"></a>
## 收尾

```text
确认全部 V 项已按 docs/requirements/03-verification.md 记录证据且无未决项后，把 STATUS.md 阶段表状态改为“已结束”，整理交接历史，遵循 docs/conventions.md §5 与唯一编码规范 docs/coding-standard.md 复查结果，运行 ./scripts/verify.sh --offline，并报告检查范围与退出码。
```
