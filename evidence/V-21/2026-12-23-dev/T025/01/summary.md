# T025 安装消费方四场景与回归 · V-21 证据索引

- 任务：T025（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `a8b75fa7e20cd1fc3f2ee2a0c751fcee1e85f335`（`T024 重启隔离`）；本项仅主机预验证，V-21 保持“未执行”
- 共享原件：[evidence/V-03/2026-12-23-dev/T025/01/](../../../../V-03/2026-12-23-dev/T025/01/summary.md)

## 共享原件内容

V-21 的证据与 V-03 共用 [V-03/T025/01/summary.md](../../../../V-03/2026-12-23-dev/T025/01/summary.md) 及同目录 `environment.txt`、`git-state.txt`、`red.log`、`green.log`、`consumer-install.log`、`inspect.log`、`verify.log`、`self-test.log` 与 `consumer/` 工件：

- 预处理配置主机预验证片段：默认与覆盖（`IBCS_MAX_MESSAGE_BYTES=8388608`、`IBCS_SNDHWM=2`、`IBCS_RCVHWM=3`、`IBCS_DEFAULT_TIMEOUT_MS=0`、`IBCS_RESULT_PREFER_LATEST=0`）干净安装树分别构建 C11/C++17 消费方；默认消费方编译命令无 `-D` 且运行时 `CONSUMER_CONFIG` 报告 4194304/4/4/1000/1，覆盖消费方编译命令与导出目标含五个匹配定义且运行时报告 8388608/2/3/0/0；两种语言五函数声明绑定与 ABI 不变，S01–S04 与 local 均走通；`macro_override` 负对照（额外 `IBCS_SNDHWM=7`）被编译定义传播断言检出。
- 证据范围：`compile-commands-default.json`、`compile-commands-override.json`、默认与覆盖安装库摘要、`consumer-install.log` 中导出目标宏定义与六产品编译单元传播、`CASE Consumer.Paths` 与负对照；更完整的非法域/预定义/显式 0 立即尝试矩阵见既有 `T002` 证据。

## 说明与边界

- 本证据仅为 V-21 宏默认/覆盖值传播与消费方可观察生效值的主机预验证片段；双板/目标编译器实际生效配置与非法域构建失败仍以 T002 与 T026–T033 记录为准，V-21 保持“未执行”。
- 未修改 `include/ibcs_config.h`、`cmake/`、`src/` 或其他产品源码。
