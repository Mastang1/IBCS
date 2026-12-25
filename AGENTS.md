# IBCS 项目协作指南

适用于本项目根目录及子目录。接手先读[进度与交接](docs/superpowers/handoffs/STATUS.md)与[协作约定](docs/conventions.md)；规则正文只在原始位置维护，本页只做导航与阶段摘要，阶段变化时同步更新。以最新用户指示、已记录决策、获批规格和实际验证证据为准。

## 当前阶段 · 实现与验证（2026-12-25）

**当前为 B09 API V3（U15 方案二）。** [ADR-0008](docs/adr/0008-rpc-server.md) 与[接口设计](docs/superpowers/specs/2026-12-22-ibcs-03-interface-design.md) 确定七个 C 符号。卡端用 ibcsSetRequestHandler 注册后 ibcsStartServer 异步启动，ibcsClose 等待回收。ibcsSend 和 ibcsRecv 仅供 Stream。客户端继续使用 ibcsCall。统一 ibcsOpen，库名 libibcs_v3.so。见[迁移计划](docs/superpowers/plans/2026-12-24-ibcs-rpc-server.md)。主机结果不替代双板门禁。

**强制离线（U18、U19）**　IBCS 是私有独立专用库。研发、构建、测试、应用集成与运行全程离线。只用[仓内依赖](third_party/README.md)与预置的本地环境。允许回环与双板业务链路。每步提交前运行 `./scripts/verify.sh --offline`，失败不得降级。Git 提交与推送流程保留。见[强制规则](docs/conventions.md#offline)与[构建入口](docs/build.md)。

**工程交付**　[私有 SDK](docs/adr/0009-private-sdk.md) 采用独立产品与测试工程。产品用 `cmake -S .`，主机测试用 `cmake -S tests`。见 [T601](docs/superpowers/plans/2026-12-25-ibcs-private-sdk.md)。[T301 至 T304](docs/superpowers/plans/2026-12-24-ibcs-sdk.md) 覆盖 [API 复核](docs/superpowers/reviews/2026-12-24-t301-api-v2.md)、[主机 SDK 构建](docs/build.md)、[四个示例](sdk/examples)、[快速接入](sdk/docs/quick-start.md)和[接口手册](sdk/docs/api-reference.md)。

**P0（R-01 至 R-03）** 先满足功能，杜绝过度设计，公开 API 尽量精简。增加接口、线程或配置前，先说明删掉它会导致哪项已确认业务无法完成，或哪个具体错误无法避免。

- **已确认**　主控与 TPU 卡均为 A53 + Linux，通过 PCIe 虚拟网卡点对点通信。传感器和视觉推理在卡端。IBCS 封装 ZeroMQ，算法含义由上层定义。每端一个应用进程，多个业务线程按需开关跨板通道，应用自行分发结果。
- **首版必须覆盖**　单次视觉推理、持续视觉结果回传、算法启停与状态查询、主控提交二进制输入并取得推理结果（R-07 至 R-12）。
- **方案 A**　R-16、R-17、R-23、R-24、R-26、R-27 固定五个公开通信函数 C ABI、C++ 与 cppzmq → libzmq → TCP、四角色、两种模式、句柄独占与无通用运行时 QoS 配置；B08 通过 ibcsOpen 统一选择 B07/R-33 队列策略。七项裁剪见[架构 §3.1](docs/superpowers/specs/2026-12-22-ibcs-02-architecture-design.md)。R-25 要求四场景实测全部通过，V-19 尚未执行。
- **B07 Stream 队列**　[ADR-0006](docs/adr/0006-stream-queue-policy.md)：方案 B 本地固定深度队列，满时丢旧入新；TX/RX 各自独立，只保证已到达本地 IBCS 队列的最近 N 条，不撤回传输链路数据；消息所有权移动 O(1)，仅 Stream 角色可选且默认/RPC 行为不变。
- **第二轮**　[ADR-0005](docs/adr/0005-observation-and-recovery.md) 记录 R-13 至 R-15、R-18、R-19 的决定。允许模拟算法，双板真实链路、流程与数据量级须匹配。R-28 统一预处理配置，R-29 首版不加私有消息头。
- **待核对**　定位采集条件、实际载荷及内存与时间预算。见[固定版本引用](docs/requirements/references-B05.md)。

## 接手入口

1. 读 [STATUS.md](docs/superpowers/handoffs/STATUS.md) 顶部阶段表与当前断点，核对分支、工作区修改和审批记录。
2. 从 [NEXT.md](docs/superpowers/handoffs/NEXT.md) 复制通用或阶段提示词；交接方法见 [handoffs/README.md](docs/superpowers/handoffs/README.md)。
3. 工作规则、红线与编码规范见 [conventions.md](docs/conventions.md)；审批与规格状态见 [architecture.md](docs/architecture.md)。

## 需求交接

- 需求基线入口：[docs/requirements/README.md](docs/requirements/README.md)。原话只追加，编号稳定；变更沿 U ↔ IN ↔ R ↔ V 核对影响后按流程重建矩阵。
- 六份设计文档已获用户批准（`status: approved`，2026-12-23；2026-12-24 并入 B07、B08、B09）；[IBCS Stream 队列增强实施计划 v1.0](docs/superpowers/plans/2026-12-24-ibcs-stream-queue.md)（T101–T108）已执行完毕，旧计划已删除；每项只做获批任务范围，真实双板验证待后续计划。
- R-30 为定位取帧建议。不得把示例宏值和产品预算混同。

## 需求参考必读

- [01-input.md](docs/requirements/01-input.md) 用户原话与强度 · [02-spec.md](docs/requirements/02-spec.md) 规格与确认程度 · [03-verification.md](docs/requirements/03-verification.md) 验收与证据 · [04-trace.md](docs/requirements/04-trace.md) 追溯矩阵（生成物）
- [D01 设计文档地图](docs/superpowers/README.md) · [ADR-0001](docs/adr/0001-communication-boundary.md) · [ADR-0002](docs/adr/0002-point-to-point-channels.md) · [ADR-0003](docs/adr/0003-ibcs-api-and-tcp-stack.md) · [ADR-0004](docs/adr/0004-channel-contract-and-boundaries.md) · [ADR-0005](docs/adr/0005-observation-and-recovery.md) · [ADR-0006](docs/adr/0006-stream-queue-policy.md) · [GLOSSARY.md](GLOSSARY.md)
- [review-B07.md](docs/requirements/review-B07.md) B07 核对 · [review-B05.md](docs/requirements/review-B05.md) B05 复核 · [review-B04.md](docs/requirements/review-B04.md) 历史核对 · [review-B01.md](docs/requirements/review-B01.md) B01 文档核对 · [audit-B01.md](docs/requirements/audit-B01.md) 审核单

## 文档地图

| 要查什么 | 入口 |
|---|---|
| 进度、当前阶段与交接历史 | [handoffs/STATUS.md](docs/superpowers/handoffs/STATUS.md) |
| 交接指南、新会话/阶段提示词 | [handoffs/README.md](docs/superpowers/handoffs/README.md) · [NEXT.md](docs/superpowers/handoffs/NEXT.md) |
| 协作约定、红线与编码规范 | [conventions.md](docs/conventions.md) · [coding-standard.md](docs/coding-standard.md) |
| 需求与设计审批流程 | [architecture.md](docs/architecture.md) |
| 独立构建、验证与 Yocto 接入 | [build.md](docs/build.md) · [yocto.md](docs/yocto.md) |
| 当前检查范围与后续产品测试 | [testing.md](docs/testing.md) |
| 需求、架构、接口、场景与详细设计 | [D01 设计文档地图](docs/superpowers/README.md) |
| D01 设计评审问题单（首轮已关闭） | [reviews/2026-12-22-d01-design-review.md](docs/superpowers/reviews/2026-12-22-d01-design-review.md) |
| 06 详细设计评审（21 项全部关闭） | [详细评审问题单](docs/superpowers/reviews/2026-12-23-06-detailed-design-review.md) |
| B07 实施计划（T101–T108 已执行） | [plans/README.md](docs/superpowers/plans/README.md) |

## 按需性能测试

收到“性能快测 / 性能全测 / 性能回归 / 建立性能基线 / 性能长稳测试 / 复核大包内存 / 主控加速卡性能测试”时，按[性能操作指南](docs/performance.md)和 [NEXT](docs/superpowers/handoffs/NEXT.md) 在 WSL2 执行。只测量时不改基线、不提交，报告退出码、实测范围和证据路径。

## 常见任务

| 任务 | 入口 | 完成判据 |
|---|---|---|
| 接手 / 了解当前状态 | [STATUS.md](docs/superpowers/handoffs/STATUS.md) · [conventions.md](docs/conventions.md) | 能说明当前阶段、下一步与阻塞 |
| 评审 D01 设计 | [设计文档地图](docs/superpowers/README.md) | 意见落盘，不改变确认等级 |
| 答复或追加需求 | [需求基线入口](docs/requirements/README.md) | 追加 U、IN、R、V，语义核对后重建矩阵并复查通过 |
| 修改设计初稿 | [设计文档地图](docs/superpowers/README.md) | 规格、场景、验证与导航同步 |
| 编写实施计划（D01 批准后） | [plans 目录](docs/superpowers/plans/README.md) | 引用已批准 R、S、V，写明文件、测试与板端依赖 |
| 会话收尾 | [conventions.md](docs/conventions.md) | 更新 STATUS、运行 ./scripts/verify.sh --offline、说明未执行项 |

## 工作边界

- 每完成一个步骤/任务且验证通过后，按用户 2026-12-23 授权提交并 push 到 origin（commit 含功能与基线信息，见 [conventions.md](docs/conventions.md) 与 NEXT.md 单步约定）；不得 force push、合并、更改 Git 配置或创建 worktree，除非另行明确要求。
- 不写入密钥；不为通过检查而删减测试；验证通过只代表 Harness 检查通过，不代表设计已批准或产品通过。
- 设计或计划获批前，不创建产品代码、构建配置或空模块；不读取或复制相邻项目来补全需求。
- 外部参考源码（如 `refs/`）与上游资料只作参考，不自动成为已批准需求；细则见 [conventions.md](docs/conventions.md)。
- 只执行当前任务授权范围；只读查询无需更新状态。

## 验证与变更

- 设计文档（`docs/superpowers/specs/`）遵循 Superpowers 约束：保留 `date` 与唯一 `status` 元数据，只写设计职责内内容，不包含后续计划、任务清单、进度/交接或实施计划；生成或修改后运行 `./scripts/verify.sh --offline`（含设计文档元数据与职责边界检查），细节见 [conventions.md](docs/conventions.md)。
- 提交门禁为仓库根目录 Bash `./scripts/verify.sh --offline`，已包含常规验证与 `--self-test`。报告检查范围与退出码，并与产品测试分开说明。
- 代码格式为强制规则（[conventions.md](docs/conventions.md) §5）：唯一编码规范为[辰至半导体嵌入式软件编程规范 V0.3](docs/coding-standard.md)，自写 C/C++ 源文件与设计文档 C/C++ 代码块须符合仓库根 `.clang-format`（4 空格、80 列、Allman、无 TAB），由 `./scripts/verify.sh` 强制检查格式与可机检规则（缺 clang-format 退出 2）；公开头与设计文档代码块同步维护。
- Superpowers 各阶段及子代理（计划、实现、评审）须参考 [conventions.md](docs/conventions.md) §5 与唯一编码规范[辰至半导体嵌入式软件编程规范 V0.3](docs/coding-standard.md)；实施计划 Global Constraints、任务 brief 与子代理/评审提示词须携带该引用，评审按规范 §10 清单逐项核对。
- 测试环境：所有测试用例的开发、构建与模拟测试运行在当前 Windows 主机的 WSL2 `Ubuntu-22.04` 内完成，模拟测试通过本地网络 IP 经 TCP 通信；环境快照与边界见 [testing.md](docs/testing.md)。
- 需求或文档变更沿 U ↔ IN ↔ R ↔ V 核对影响，保留历史编号与旧证据；追溯矩阵由 `python docs/requirements/check.py` 校验，仅在核对语义后按 [requirements/README.md](docs/requirements/README.md) 重建，不手改。
- 每步提交：完成后更新 STATUS.md、写入 `<git-dir>/ibcs-step.json`（`task`/`title`/`features`/`evidence`）；Claude Code 由 `.claude/settings.json` 的 Stop hook 调用 `.claude/hooks/step_commit.py` 自动验证、提交并 push，其他 Agent 按 [conventions.md](docs/conventions.md)“每步提交与推送”同格式显式执行。
