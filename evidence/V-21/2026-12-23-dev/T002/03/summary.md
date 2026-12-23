# T002 公开头与预处理配置 · V-21 证据（运行 03：唯一编码规范 V0.3 与接口迁移）

- 任务：用户 U12 / IN-47（唯一编码规范 V0.3 与接口迁移；覆盖 T002 公开头与配置交付物）
- 现场：main 分支，基准提交 `e71192876167fa1da83136c0e46c061a470d384f`；工作区含本项改动未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 06:30–07:05）
- 平台：WSL2 Ubuntu 22.04.5（x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`
- 候选版本标识：`dev`（开发工作树，基于 `e711928`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀与新的 `.clang-format` 快照
- [standard-checks.log](standard-checks.log)：设计文档代码块检查、编码规范机检、clang-format 检查全部通过（exit 0）
- [headers-sync.log](headers-sync.log)：`include/ibcs.h`、`include/ibcs_config.h` 与设计文档 03 §1/§6、06 §6.1 逐字 `MATCH`
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（12 轮 / 47 输入 / 30 规格 / 23 验证；5 个源码基础规则/格式/编码规范机检通过；9 个设计代码块格式通过；CTest `T001`/`T002` 2 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA 与工作区状态

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 唯一编码规范 | 附件《辰至半导体嵌入式软件编程规范 V0.3》；用户选择规范优先、改设计接口、规范格式基线、文档流程加 verify 机检 | 规范全文入库并替换 conventions §5 旧通用规则，Superpowers 各阶段与提示词引用 | 新增 `docs/coding-standard.md`（全文）；`docs/conventions.md` §5、`AGENTS.md`、NEXT、`docs/superpowers/README.md`、计划 Global Constraints/评审提示词、`docs/build.md`、`docs/testing.md` 同步 |
| 接口与内部命名 | 规范 Rule 2.6/2.7/2.9/7.18、Rule 2.5、Rule 2.13 | 函数无下划线动宾 camelCase、类型 `_T`/`_E`、常量与宏全大写模块前缀并带 U 后缀、不使用裸基本类型 | 公开接口改为 `ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage`、`IBCS_CHANNEL_T`/`IBCS_ROLE_E`/`IBCS_STATUS_E`（enum typedef）、长度 `uint32_t`；内部 `parseEndpoint`/`getContext`/`openChannel` 等、`IBCS_ENDPOINT_MAX_LEN`、`IBCS_CONFIG_E`、`IBCS_DEADLINE_T`/`IBCS_SOCKET_T`；配置宏加括号与 U 后缀；设计 01–06/计划/需求同步 |
| 排版与注释 | 规范 §2/§3；`.clang-format` 改为 4 空格/80 列/Allman/无 TAB；注释全英文并补文件头/函数头 | 5 个自写源文件与 9 个设计代码块格式化通过，注释无中文 | `standard-checks.log` 与 `headers-sync.log` 全部通过；源码文件头/函数头注释与英文注释完成 |
| 机检强制 | 规范 Rule 3.3/4.2/9.6/9.8 与 MISRA 19.2 | `verify.sh` 新增 `check_coding_standard.py` 与扩展 `check_doc_code_format.py`，任一项违规失败 | 自测新增 5 项（机检通过、行宽、printf、union、C 文件 `//`），自测 45→50 项通过；`verify.log` 显示编码规范机检与设计代码块通过 |
| 需求基线 | U12/IN-47 需接入需求基线 | 01-input 追加原话与输入；R-23/R-26 补输入依据；矩阵重建 | 12 轮 / 47 输入 / 30 规格 / 23 验证；`check.py` 通过 |
| 回归 | 新头文件、新格式、新规则下运行全部主机检查 | CTest `T001`/`T002` 全部通过 | `verify_exit=0`，2 个用例全部执行 |

## 结论

- 用户选择的《辰至半导体嵌入式软件编程规范 V0.3》已作为唯一编码规范纳入仓库，原 conventions §5 通用规则已替换；公开接口、内部命名、类型、排版、注释与机检规则按规范迁移并通过主机验证；Superpowers 阶段/子代理提示与实施计划约束已携带该规范引用。
- 本证据为 V-21/V-17 相关公开头、配置与规范机检的主机预验证部分；V-12、V-17、V-21 仍为“未执行”。未执行双板验证；未修改验证清单状态或追溯中历史评审/旧证据。
- 说明：规范中 C 专用条目（MISRA C、C 代码 `//` 限制）按 conventions §5 项目适用解释适用于 C 代码，C++17 实现按同一命名、类型、排版、注释与安全原则执行；其余非机检规则由评审按规范 §10 清单核对。
