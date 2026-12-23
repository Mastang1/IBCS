# IBCS · 检查范围与测试

2026-12-23 · 当前阶段为实施计划（六份设计文档已获用户批准，`status: approved`），项目尚无产品源码、构建配置与产品测试。本页记录测试环境、当前检查范围、尚未验证的事项与缺口，以及后续产品测试的接入方式。

## 测试环境

按用户 2026-12-23 指示，所有测试用例（含模拟场景）的开发、构建与模拟测试运行均在当前 Windows 主机的 WSL 内完成，单台主机内的各角色进程通过本地网络 IP 经 TCP 通信：

- **环境**：WSL2 `Ubuntu-22.04`（内核 `6.18.58.1-microsoft-standard-WSL2`）；仓库在 WSL 中的路径为 `/mnt/c/tangyapeng/wsl_workspace/ibcs`（对应 Windows 路径 `C:\tangyapeng\wsl_workspace\ibcs`）。
- **通信方式**：模拟测试通过本地网络 IP 经 TCP 通信，使用回环地址（`127.0.0.1`）或 WSL 本地网卡 IP（2026-12-23 快照：`eth0 172.18.58.243/20`），不依赖物理双板或 PCIe 虚拟网卡。IP 为当日快照，WSL 重启后可能变化；用例使用测试辅助分配的空闲端口，不写死 IP 或端口（与[06 详细设计 §9.1](superpowers/specs/2026-12-22-ibcs-06-detailed-design.md)一致）。
- **工具链快照（2026-12-23 核对）**：GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1；系统 GoogleTest 已安装（`libgtest-dev` 1.11.0-3，`/usr/include/gtest/gtest.h`），与 06 §4 要求独立准备的 1.14.0 EXACT 有差异；`libzmq3-dev`、`cppzmq-dev`、`clang-format` 未安装，系统头路径尚无 `zmq.hpp`。详细设计（2026-12-23 获批）指定 GCC ≥ 9 / C++17 / CMake ≥ 3.16、cppzmq v4.10.0、libzmq v4.3.5。
- **边界**：WSL 模拟测试用于开发、构建与预验证，不能替代 R-25 / V-19 要求的真实主控 + TPU 卡经 PCIe 虚拟网卡的四场景实测门禁；WSL 环境运行结果不得作为 V-19 通过证据。

## 当前检查范围（./scripts/verify.sh）

1. 必需文档存在且非空：`AGENTS.md`、`CLAUDE.md`、`.cursor/rules/project.mdc`、`docs/architecture.md`、`docs/conventions.md`、`docs/build.md`、`docs/testing.md`、`docs/superpowers/README.md`、`docs/superpowers/handoffs/STATUS.md`、`docs/superpowers/handoffs/README.md`、`docs/superpowers/handoffs/NEXT.md`、`docs/requirements/README.md`、`docs/requirements/01-input.md`、`docs/requirements/02-spec.md`、`docs/requirements/03-verification.md`、`docs/requirements/check.py`。
2. `AGENTS.md` 不超过 100 行。
3. `CLAUDE.md` 只写一行 `@AGENTS.md`；`.cursor/rules/project.mdc` 设置 `alwaysApply: true` 且只引用仓库根目录 `AGENTS.md`。
4. 若 `docs/superpowers/plans/` 存在 `README.md` 以外的文件，则 `docs/superpowers/specs/*.md` 中必须至少有一份文件顶部元数据含唯一的 `status: approved`。正文示例、草稿和已替代版本不计。
5. 设计文档（`docs/superpowers/specs/*.md`）元数据与职责边界检查：顶部元数据须含 `date` 与唯一 `status`（`draft`/`approved`/`superseded`）；不得包含后续计划、任务清单、进度/交接、评审要点等设计职责外内容（代码块内示例除外）。规则见 [conventions.md](conventions.md) “编写或修改设计文档（Superpowers 规范）”。
6. 发现自写 C/C++ 源码时检查基础静态规则：禁止 TAB；禁止定义以 `__` 或 `_` 加大写字母开头的保留宏名。排除 `.git/`、`refs/`、`build/`、`third_party/`、`third-party/`、`3rdparty/`、`vendor/`、`external/`、`generated/`、`node_modules/`、`dist/`、`out/`、缓存目录及生成代码文件（`*.generated.*`、`*_generated.*`、`*.g.*`、`*.pb.*`）。当前无自写 C/C++ 源码，跳过。
7. 需求追溯检查 `python docs/requirements/check.py`：只校验记录、引用与矩阵一致性。
8. 自测 `./scripts/verify.sh --self-test`：在临时目录模拟文件缺失、错误引用、参数错误、不同审批状态、设计文档元数据与职责边界、C/C++ 静态规则与排除目录。

脚本只能检查状态标记与结构；执行前仍须人工核实用户批准记录、规格类型、版本，以及计划与设计的对应关系。

## 当前验证状态

- V-15、V-16 文档核对通过（见[验证清单](requirements/03-verification.md)）。
- V-01 至 V-14、V-17 至 V-22 未执行。V-23 为 Q3 采集条件评审。
- 无产品测试；零测试、全部禁用或全部跳过不能作为产品测试通过的证据。

## 四场景产品门禁与职责检查

[R-25](requirements/02-spec.md) 要求同一候选版本的单次视觉、持续结果、算法控制、主控供数四项在目标双板分别实测。V-04 至 V-07 全部有有效通过证据后，才允许 V-19 通过。算法可模拟，业务流程与数据量级必须匹配。需按[验证清单](requirements/03-verification.md)给出各场景量级来源和实测对照。当前无产品证据，不能放行。

方案 A 另按 V-12 核对通道约束，V-17 验收 C ABI，V-18 核对技术链，V-20 走查职责。依据见[验证清单](requirements/03-verification.md)。文档检查不执行上述产品验证。

## 尚未验证与缺口

- 通信功能、性能、双板运行与真实算法联调均未验证。
- 方案 A 已确定 C ABI 与 C++ 实现；工具链与依赖版本见 [06 详细设计](superpowers/specs/2026-12-22-ibcs-06-detailed-design.md)（已获批）；尚无构建、静态分析与产品测试流水线。
- V-13、V-14 分别测试慢消费双配置和有效空集合。V-21、V-22 复核宏覆盖与透明传输。
- Harness 检查通过不代表设计已批准或产品通过。

## 后续接入产品测试

1. 设计批准并明确构建步骤后，按获批验收条件（[03-verification.md](requirements/03-verification.md) 中的 V 项）选择测试方式和工具，把实际构建与测试接入 `./scripts/verify.sh`，同步更新 [build.md](build.md) 与本页。
2. 新增或改变行为时补充能检出回归的测试；不得为通过检查而删减测试或跳过范围。
3. 分别报告实际通过、失败、跳过和未执行的范围；记录环境、代码版本、平台、输入、预期、实际与证据路径。
4. 按验证清单登记证据，状态未满足前不得标记已通过。
