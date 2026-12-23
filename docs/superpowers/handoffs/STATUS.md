# IBCS 进度与交接（STATUS）

本页是跨会话进度与交接的唯一来源。接手时先读本页“阶段表”与“当前断点”，核对分支、工作区修改和对应审批记录；再读[交接指南](README.md)与[提示词](NEXT.md)，核实实际文件、版本和用户决定。进度只在本页维护；交接历史、旧提示词和 Git 最新提交不能单独决定接手阶段。

## 阶段表

| 阶段 | 状态 | 移交依据 / 产物 |
|---|---|---|
| B05 需求基线 | 已记录 | [需求基线](../../requirements/README.md) 共 11 轮、46 输入、30 规格、23 验证。V-15、V-16 文档核对通过 |
| [D01 设计评审](NEXT.md#d01) | **当前** | [四份设计初稿](../README.md)与[06 详细设计说明书](../specs/2026-12-22-ibcs-06-detailed-design.md)（均 `status: draft`）；[评审问题单](../reviews/2026-12-22-d01-design-review.md) DR-01 至 DR-11 已于 2026-12-22 关闭（保留为历史评审记录）；[06 详细评审](../reviews/2026-12-23-06-detailed-design-review.md) 20 项关闭，DR-30 待用户决定；审核单 A-01 至 A-05 已关闭 |
| [实施计划](NEXT.md#plan) | 等待 | 前置：相关 D01 设计获批并标记 `status: approved`；产物目录 `docs/superpowers/plans/` |
| [实现与验证](NEXT.md#implement) | 等待 | 前置：实施计划获批；当前无源码、构建配置与产品测试 |
| [收尾](NEXT.md#close) | 等待 | 全部验证项有证据后改为“已结束” |

## 当前断点

- 更新日期：2026-12-23 · 负责人：用户（决策与批准）、当前 Agent 会话（文档与验证维护）
- 当前阶段：D01 设计评审。方案 A 已确认，四份设计文档与 [06 详细设计说明书](../specs/2026-12-22-ibcs-06-detailed-design.md) 均为 draft；首轮 11 项已关闭。06 详细评审 21 项中 20 项已按设计修订关闭，DR-30 日志范围保留为待决定提案；详细设计已完成工具链、依赖组织、单元设计与函数签名、资源生命周期基线、配置、测试工程框架及代码分层与设计模式指导；函数流程图、结构体、存储结构等实现级细节不在详细设计阶段单列，后续开发中直接实现；未进入实现。

**已完成**
- [x] 2026-12-23 依据用户输入补充 [06 §12 代码分层与设计模式](../specs/2026-12-22-ibcs-06-detailed-design.md#code-guide)，对齐 M3 读取 M4 端点的依赖。
- [x] 按用户 2026-12-23 指示，将编码规范（[conventions.md](../../conventions.md) §5）加入所有 Superpowers 阶段与子代理的必读参考：更新 conventions.md、AGENTS.md、docs/superpowers/README.md、plans/README.md 与 handoffs（NEXT.md、README.md）；未改需求、设计或验证状态。
- [x] 2026-12-23 按 [06 详细评审](../reviews/2026-12-23-06-detailed-design-review.md) 修订 02–06，保留五函数声明、B05、ADR 及现有验收状态。

- [x] 按用户 2026-12-23 指示记录测试环境信息：所有测试用例的开发、构建与模拟测试运行在当前 Windows 主机的 WSL2 Ubuntu-22.04 内完成，通过本地网络 IP 经 TCP 通信；更新 [testing.md](../../testing.md)、[build.md](../../build.md) 与 [AGENTS.md](../../../AGENTS.md) 摘要。
- [x] 按用户 2026-12-22 指示清理 [06 详细设计说明书](../specs/2026-12-22-ibcs-06-detailed-design.md) 的职责外内容：移除后续计划、DD 任务清单、实施前置条件、评审要点等，任务清单整体移至本页；新增设计文档 Harness 规则（conventions、AGENTS、verify.sh 元数据/职责边界检查与自测）并同步导航。未创建产品源码、构建配置或测试，未改变规格确认等级或验证状态。
- [x] 编写 [06 详细设计说明书](../specs/2026-12-22-ibcs-06-detailed-design.md)（`status: draft`）：按用户 2026-12-22 确认的推荐基线写入 GCC ≥ 9 / C++17 / CMake ≥ 3.16 工具链，cppzmq v4.10.0 + libzmq v4.3.5 + GoogleTest v1.14.0 测试依赖组织，M1–M7 单元设计与内部函数签名、资源生命周期基线、ibcs_config.h 配置传播和测试工程框架。未创建产品源码、构建配置或测试，未改变规格确认等级或验证状态。
- [x] 处理 D01 评审问题单 DR-01 至 DR-11：按最小设计关闭全部 11 项（高 2 / 中 5 / 低 4），修订设计初稿并同步验证判据；四份设计仍为 draft，未改变确认等级或验证状态。
- [x] D01 独立设计评审：[评审问题单](../reviews/2026-12-22-d01-design-review.md) 形成 DR-01 至 DR-11（高 2 / 中 5 / 低 4，均待处理）；未修改四份设计正文，未改变确认等级或验证状态。
- [x] B05 记录 U11 和 [ADR-0005](../../adr/0005-observation-and-recovery.md)，核对[固定版本源码](../../requirements/references-B05.md)。
- [x] 拉取固定版本参考源码 cppzmq v4.10.0、libzmq v4.3.5 到 `refs/`（来源清单 `refs/README.md`，`.gitignore` 排除源码目录）；新增 [ZeroMQ 帧与协议参考](../specs/2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)（参考文档，`status: draft`，不改变确认等级）。
- [x] B01 需求基线与双向追溯；审核单 A-01 至 A-05 关闭；V-15、V-16 文档核对通过。
- [x] [ADR-0003](../../adr/0003-ibcs-api-and-tcp-stack.md) 固定技术栈与五函数，[ADR-0004](../../adr/0004-channel-contract-and-boundaries.md) 记录方案 A。四场景门禁 R-25 已列入规格。
- [x] 初始两项架构决策：[ADR-0001](../../adr/0001-communication-boundary.md)、[ADR-0002](../../adr/0002-point-to-point-channels.md)。
- [x] D01 四份设计初稿与实施视角复核（DQ-1 至 DQ-3 已按 U11 记录）。
- [x] Harness 协作约定导入：AGENTS.md 导航、STATUS/handoffs、architecture/conventions/build/testing、scripts/verify.sh 与自测、CLAUDE.md 与 Cursor 规则、四份初稿顶部元数据；迁移并移除 docs/progress.md、docs/harness.md。

**下一步**

1. 复核 02–06 的修订，裁决 DR-30 的首版日志范围。
2. 核对 R-30 的定位采集边界和异常退路，见 V-23。
3. 核对接口 §6 编译参数草案与实际产品负载。Q4 按预处理配置设计，不增加运行时 API。
4. 收集需实测参数：单次输入与输出最大字节数、结果峰值频率、最长消费暂停、允许帧龄、控制响应预算。业务给允许值，双板测实测值。
5. 相关设计与详细设计确认并标记 `status: approved` 后：按 [plans 目录说明](../plans/README.md)编写实施计划，再补构建、测试入口与源码护栏。

**未验收事项 / 风险**

- V-01 至 V-14 未执行。
- R-18、R-19 已决，实际输出节奏、内存预算、允许帧龄与测试量级依据待补。
- 双板与真实算法条件未就绪；无通信库源码、构建配置或产品测试。
- 测试环境为 WSL2 Ubuntu-22.04（本地网络 IP 通信）；`libzmq3-dev`、`cppzmq-dev`、`clang-format` 尚未安装，系统 GTest 1.11.0-3 不满足主机测试的 1.14.0 EXACT；WSL 模拟测试不替代 V-19 真实双板门禁。
- V-17 至 V-22 未执行，V-23 待评审，V-19 门禁未通过。C ABI 与 C++ 实现已确定；详细设计草案建议 GCC ≥ 9 / C++17 / CMake ≥ 3.16、cppzmq v4.10.0、libzmq v4.3.5，尚未获批，BSP 兼容性待双板核对。Harness 检查通过不代表设计批准或产品通过。

## 交接历史（最新在顶部）

### 2026-12-23 · 06 代码分层与设计模式

- 依据[用户输入](../../requirements/01-input.md)及[编码规范](../../conventions.md) §5，在 [06 §12](../specs/2026-12-22-ibcs-06-detailed-design.md#code-guide) 补充 M1–M7 的代码归属、头文件依赖和模式取舍，说明请求超时、容量不足和结果积压的处理边界。同步设计入口。
- 核对 §2.2、§5.1 与 §6.3 的依赖方向，保留原评审引用行号。WSL2 Ubuntu-22.04 下 `./scripts/verify.sh` 退出码 0，三份文档相对链接目标与 §12 锚点有效，`git diff --check` 通过。未执行产品测试或双板验证。
- 仍处于 D01，未调整 B05、ADR、评审结论或验证状态。复核 02–06 修订及 §12 指导，DR-30 日志范围仍待用户决定。

### 2026-12-23 · Superpowers 代理参考编码规范

- 背景：用户指出 Superpowers 各阶段与子代理未参考编码规范。按 harness-engineering-zh 的 Context 路由与子代理委派约束补齐：[conventions.md](../../conventions.md) §5 明确适用于全部 Agent（含 Superpowers 各阶段与子代理），要求实施计划 Global Constraints、任务 brief、实现与评审子代理提示词携带该节引用，评审核对符合性。
- 同步更新 [AGENTS.md](../../../AGENTS.md) 验证与变更、[docs/superpowers/README.md](../README.md) 文件维护、[plans/README.md](../plans/README.md)、[handoffs/NEXT.md](NEXT.md) 各阶段提示词与 [handoffs/README.md](README.md)。未修改设计正文、需求基线、ADR 或验证状态；未创建产品源码、构建配置或测试。
- **验证**：WSL2 Ubuntu-22.04 仓库根目录 `./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 75 行、CLAUDE.md 与 Cursor 规则检查通过、尚无实现计划与自写 C/C++ 源码检查跳过、设计文档元数据与职责边界检查通过 6 个、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）；改动文件相对链接目标存在；未运行 `--self-test`（未改验证逻辑）；未运行产品测试或双板验证。
- **下一步**：不变（复核 02–06 修订，裁决 DR-30；R-30 与板端参数待确认；设计与详细设计获批后才编写实施计划）。

### 2026-12-23 · 06 详细评审修订

- **现场与范围**　main 分支 `63ed477`。按用户指示直接修改设计稿并报告。保留原未提交编辑、初评意见与编号。未改变五函数 ABI、需求、ADR、设计审批和产品验证状态。
- **处理**　[DR-12 至 DR-32](../reviews/2026-12-23-06-detailed-design-review.md) 中 20 项按设计修订关闭，包括全部 5 项高优先级意见。02–06 已同步导出与类型、异常和关闭、配置与握手、时序注入、WSL 构建及双板证据边界。
- **验证**　WSL2 Ubuntu-22.04 执行 `./scripts/verify.sh` 退出码 0。必需文档 16 个、AGENTS.md 74 行、入口引用、6 份设计元数据及职责、B05 追溯与矩阵检查通过（11 轮 / 46 输入 / 30 规格 / 23 验证，既有 2 项文档通过）。无实施计划与自写 C/C++，相关检查跳过。另核对 21 项处理记录、相对链接、五函数声明及 `git diff --check`。用 GCC/G++ 从标准输入对配置头与公开头样稿作语法检查，C11、C++17 各 31 组结果符合预期。补齐标准头后，M2/M3/M4/M5/M7 声明片段及类型断言通过 C++17 语法检查，未含依赖 cppzmq 的 M6。未改验证逻辑，未运行 `--self-test`。未执行产品构建、链接、通信、性能或双板验证。
- **下一步**　DR-30 的应用留证方案已写入 06 §5.9，待用户决定。相关设计仍为 draft，需单独批准。

### 2026-12-23 · 06 详细设计独立评审

- **现场与范围**　main 分支 `63ed477`，B05 / D01 设计评审，01–06 均为 draft。保留原有 AGENTS.md、docs/build.md、docs/testing.md 与本页的未提交修改。仅记录评审意见与索引，未修改设计正文、旧评审单、确认等级或验证状态，未提交、未推送。
- **结果**　[06 详细设计评审问题单](../reviews/2026-12-23-06-detailed-design-review.md) 新增 DR-12 至 DR-32 共 21 项（高 5 / 中 14 / 低 2）。对照 01–05、B05 规格和验证清单、ADR-0001 至 ADR-0005、固定版本源码与 WSL2 测试约定。DR-01 至 DR-11 保持关闭。
- **验证**　WSL2 Ubuntu-22.04 仓库根目录 `./scripts/verify.sh` 退出码 0。16 个必需文档、协作入口、6 份设计元数据与职责边界、B05 追溯与矩阵检查通过（11 轮 / 46 输入 / 30 规格 / 23 验证，既有 2 项文档通过）。无实施计划及自写 C/C++，相应检查跳过。另核对问题编号与字段、三份文件相对链接目标及 `git diff --check`。未运行产品、性能或双板测试。未改验证逻辑，未运行 `--self-test`。
- **下一步**　优先处理 DR-12 至 DR-16 的导出、类型、构建、异常和握手问题。DR-30 的首版日志范围待用户决定，其余 20 项待处理。建议修订复审后再申请设计批准。

### 2026-12-23 · 测试环境信息（WSL）

- 按用户 2026-12-23 指示，记录测试环境：所有测试用例的开发、构建与模拟测试运行在当前 Windows 主机的 WSL2 Ubuntu-22.04 内完成，仓库在 WSL 中为 `/mnt/c/tangyapeng/wsl_workspace/ibcs`；单台主机内各角色进程通过本地网络 IP（回环 `127.0.0.1` 或 WSL 本地网卡 IP）经 TCP 通信。
- 更新 [testing.md](../../testing.md) 新增“测试环境”小节（含 2026-12-23 环境与工具链快照、V-19 边界）、[build.md](../../build.md) 测试环境说明、[AGENTS.md](../../../AGENTS.md) 摘要；未修改需求基线、D01 设计正文、ADR 或验证状态；未创建产品源码、构建配置或测试。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 73 行、CLAUDE.md 与 Cursor 规则检查通过、尚无实现计划与自写 C/C++ 源码检查跳过、设计文档元数据与职责边界检查通过 6 个、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）；改动文件相对链接目标存在；未运行 `--self-test`（未改验证逻辑）；未运行产品测试或双板验证。
- **下一步**：R-30 与板端参数待确认；设计与详细设计获批后才编写实施计划。

### 2026-12-22 · 删除详细设计后续任务（DD 清单）

- 按用户 2026-12-22 指示，函数流程图、结构体、存储结构等实现级细节不在详细设计阶段单列，留待后续开发中直接实现；删除本页“详细设计后续任务（DD 清单）”整节（DD-01 至 DD-17），并清理 [AGENTS.md](../../../AGENTS.md)、[docs/superpowers/README.md](../README.md) 与 [NEXT.md](NEXT.md) 中的相关引用及“详细设计补充（DD 任务）”提示词。
- 未修改需求基线、四份 D01 设计正文、06 详细设计说明书正文、ADR 或验证状态；未创建产品源码、构建配置或测试。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 72 行、CLAUDE.md 与 Cursor 规则检查通过、尚无实现计划与自写 C/C++ 源码检查跳过、设计文档元数据与职责边界检查通过 6 个、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）；未运行 `--self-test`（未改验证逻辑）；未运行产品测试或双板验证。
- **下一步**：R-30 与板端参数待确认；设计与详细设计获批后才编写实施计划。

### 2026-12-22 · 详细设计职责边界清理与 Harness 规则

- 按用户 2026-12-22 指示，修改 [06 详细设计说明书](../specs/2026-12-22-ibcs-06-detailed-design.md)：删除职责外内容（后续计划、DD 任务清单、实施前置条件、评审要点及计划/审批衔接表述），改为只保留设计本体；DD-01 至 DD-17 任务清单移入本页“详细设计后续任务（DD 清单）”，同步下一步、风险与 [NEXT.md](NEXT.md) 提示词。
- 新增 Harness 规则：`docs/conventions.md` “编写或修改设计文档（Superpowers 规范）”（Superpowers 元数据约束、设计职责边界、生成后校验）；`AGENTS.md` 增加摘要；`scripts/verify.sh` 新增设计文档元数据与职责外计划/交接类内容检查；`scripts/selftest_verify.py` 同步新增 9 个用例；`docs/build.md`、`docs/testing.md`、`docs/superpowers/README.md` 同步检查范围与规则指引。
- 未修改需求基线、D01 四份设计正文、ADR 或验证状态；未创建产品源码、构建配置或测试。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 72 行、CLAUDE.md 与 Cursor 规则检查通过、尚无实现计划与自写 C/C++ 源码检查跳过、设计文档元数据与职责边界检查通过 6 个、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）；`./scripts/verify.sh --self-test` 退出码 0（35 / 35 通过）；相关文档相对链接检查无断链；未运行产品测试或双板验证。
- **下一步**：后续 Agent 按本页 DD 清单继续详细设计；R-30 与板端参数待确认；设计与详细设计获批后才编写实施计划。

### 2026-12-22 · 详细设计说明书（draft）

- main 分支，保留现有未提交编辑，未提交、未推送。用户 2026-12-22 指示“按照推荐进行”，并要求本轮先创建详细设计文档、完成推荐项与单元设计、函数签名设计，更新状态，把后续详细设计项留给后续 Agent。
- 新增 [06 详细设计说明书](../specs/2026-12-22-ibcs-06-detailed-design.md)（`status: draft`）：确定工具链（GCC ≥ 9、C++17、CMake ≥ 3.16、Ninja/clang-format）、依赖组织（cppzmq v4.10.0、libzmq v4.3.5 共享库、GoogleTest v1.14.0 测试专用）、目录与构建目标、M1–M7 单元设计、公开 C ABI 与内部单元函数签名、资源生命周期基线、`ibcs_config.h` 配置传播、测试工程框架；§11 列出 DD-01 至 DD-17 后续详细设计任务（函数流程图、状态机、结构体、存储数据结构、线程模型及其他必要项）。记录内部提案常量：端点缓冲 32 字节、正常关闭 LINGER 1000 ms、context I/O 线程 1；未新增公开 API、线程或运行时配置。
- 同步导航与交接：[设计入口](../README.md)、[AGENTS.md](../../../AGENTS.md)、[NEXT.md](NEXT.md)（新增“详细设计补充（DD 任务）”提示词）、本页阶段表/断点/下一步/风险与交接历史。未修改四份 D01 设计正文、需求基线、ADR 或验证清单状态；未创建产品源码、构建配置或测试。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 71 行、CLAUDE.md 与 Cursor 规则检查通过、尚无实现计划与自写 C/C++ 源码检查跳过、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）；未运行 `--self-test`（未改验证逻辑）；未运行产品测试或双板验证。
- **下一步**：后续 Agent 按 06 详细设计 §11 完成 DD-01 至 DD-17；用户/评审者评审详细设计草案；R-30 与板端参数仍待确认；设计与详细设计获批后才编写实施计划。

### 2026-12-22 · 处理 D01 评审问题单 DR-01 至 DR-11

- 按用户确认的最小化设计建议与处理顺序关闭全部 11 项（高 2 / 中 5 / 低 4），保留原评审意见，逐项更新[评审问题单](../reviews/2026-12-22-d01-design-review.md)处理状态，顶部状态改为“已关闭（2026-12-22）”。
- 设计修订：需求说明 §2 范围外仅保留 B05 可追溯项；架构 §3/§4/§5 固定共享 context 进程存续、超时销毁并新建 REQ socket、连接端 `ZMQ_IMMEDIATE=1`、内部有限 LINGER、`ZMQ_MAXMSGSIZE = M` 与等待预算算法；接口 §1/§2/§3/§4/§6 明确公开头 `ibcs.h` 包含 `ibcs_config.h`、端点仅 `tcp://<IPv4>:<port>`、错误映射与关闭语义；场景 S01/S05/S06 同步；ZeroMQ 参考 §4.4/§6 同步。验证判据同步 V-09、V-10、V-12、V-17、V-21 并重建追溯矩阵。更新[设计入口](../README.md)与 [AGENTS.md](../../../AGENTS.md)。
- 四份设计仍为 `status: draft`，未改变任何 R/S/V 确认等级，未写入产品验证通过结论，未运行编译、产品或双板测试。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 71 行、CLAUDE.md 与 Cursor 规则检查通过、尚无实现计划与审批标记检查跳过、未发现自写 C/C++ 源码静态规则跳过、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）；未运行 `--self-test`（未改验证逻辑）。未运行产品测试或双板验证。

### 2026-12-22 · D01 独立设计评审

- main 分支，保留现有未提交编辑（含 ZeroMQ 参考源码与中间层协议文档）。按用户要求对四份设计初稿做独立静态评审，对照 B05、ADR-0001 至 ADR-0005 与固定版本 cppzmq v4.10.0、libzmq v4.3.5；新增 [D01 设计评审问题单](../reviews/2026-12-22-d01-design-review.md)（DR-01 至 DR-11，高 2 / 中 5 / 低 4，均待处理），逐项含位置、问题、建议、依据与处理流程。
- 已登记入口：[设计入口](../README.md)、[AGENTS.md](../../../AGENTS.md) 文档地图、[NEXT.md](NEXT.md) D01 提示词、[conventions.md](../../conventions.md) 的评审记录目录约定。未修改四份设计正文，未改变确认等级或任何 V 状态；未运行产品、编译或双板测试。下一步按问题单“处理流程”逐项核实处理。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 71 行、入口引用检查通过、审批标记与 C/C++ 静态规则跳过、`check.py` 通过）；未运行 `--self-test`（未改验证逻辑）。未运行产品测试或双板验证。

### 2026-12-22 · ZeroMQ 参考源码与中间层协议文档

- 按 R-24 / ADR-0003 的依赖链，将 cppzmq v4.10.0（`c94c20743ed7d4aa37835a5c46567ab0790d4acc`）与 libzmq v4.3.5（`622fc6dde99ee172ebaa9c8628d85a7a1995a21d`）浅克隆到 `refs/`；来源清单见 `refs/README.md`，源码目录由 `.gitignore` 排除，不进入主仓库提交、构建与测试。NNG v1.8.0（REF-14）仅作对照且明确不引入，未拉取。
- 新增 `docs/superpowers/specs/2026-12-22-ibcs-05-zmq-framing-protocol-reference.md`（`status: draft` 参考文档），对照固定版本源码说明 TCP、ZMTP 3.1 握手与帧、REQ/REP 空分隔帧信封、PUSH/PULL 与 IBCS 五函数、配置项映射及字节归属；同步 `docs/superpowers/README.md` 导航。不改变 R/S/V 确认等级，未执行产品验证。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 70 行、审批标记与 C/C++ 静态规则跳过、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）。未运行产品测试或双板验证。

### 2026-12-22 · B05 第二轮决定

- main 分支，保留现有未提交编辑。U11 确认 Q2、Q4 至 Q11。Q3 为取帧建议，Q12 给出私有头的必要性准则与首版透明传输结论。
- 规格、架构、接口、S01 至 S08 及验收清单同步。V-19 仍汇总四项，新增模拟流程与量级要求。配置头为接口 §6 评审稿，不代表产品实现或整套设计获批。
- 文档复核见 [review-B05](../../requirements/review-B05.md)，验证入口 ./scripts/verify.sh。未运行产品或双板测试。下一步核对采集条件与量级预算。

### 2026-12-22 · B04 方案 A 与通信职责

- 主分支 main。沿用当前 Harness 与 D01 元数据，保留用户已有改动，未提交、未推送。
- U07 至 U10 纳入技术路线、四场景强制测试门禁和方案 A。用户确认接口与通道方案，未整体批准 D01。架构 §3.1 记录七项裁剪、依据和重新评估条件。
- 文档复核见 [review-B04](../../requirements/review-B04.md)。项目验证入口为 ./scripts/verify.sh，产品和双板测试未执行。
- 下一步继续评审剩余保护设计、R-18、R-19 和 DQ-1 至 DQ-3。禁止从方案 A 直接推导允许丢帧或静默等于算法停止。

### 2026-12-22 · 导入 Harness 协作约定
- **现场**：main 分支；工作区含未提交修改（AGENTS.md 修改，新增 docs/handoffs 等文件），未提交、未推送。
- **批准范围**：用户明确要求导入 Harness 协作约定，并选择：迁移并移除旧 progress/harness、仅给 D01 初稿加元数据、verify.sh 调用 check.py、编码规范改写为语言无关。不改变 B01/D01 确认等级，不改设计结论。
- **进度**：新增 STATUS/handoffs、docs/architecture.md、docs/conventions.md、docs/build.md、docs/testing.md、scripts/verify.sh 与 selftest_verify.py、CLAUDE.md、.cursor/rules/project.mdc；更新 AGENTS.md；四份 D01 初稿加 `status: draft` 元数据；移除 docs/progress.md、docs/harness.md。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 69 行、入口引用检查通过、审批标记与 C/C++ 静态规则跳过、`check.py` 通过）；`./scripts/verify.sh --self-test` 退出码 0（26 / 26 用例通过）。未运行产品测试或双板验证。
- **下一步**：D01 设计评审；业务确认 R-18、R-19。

### 2026-12-22 · B01 需求基线与 D01 设计评审快照
- **现场**：B01 需求基线已建立；D01 四份设计初稿与实施视角复核形成评审快照。
- **批准范围**：B01 记录的需求基线；D01 仅为待评审稿，未批准实现。
- **进度**：完成 B01 追溯矩阵、审核单与两项 ADR；D01 初稿待评审（DQ-1 至 DQ-3 已按 U11 记录）。
- **验证**：`python docs/requirements/check.py` 通过（6 轮 / 28 输入 / 22 规格 / 16 验证，2 项登记通过）；V-15、V-16 文档核对通过；V-01 至 V-14 未执行/待评审/待确认。
- **下一步**：D01 设计评审；业务确认 R-18、R-19。
