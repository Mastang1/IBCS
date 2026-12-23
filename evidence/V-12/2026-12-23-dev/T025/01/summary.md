# T025 安装消费方四场景与回归 · V-12 证据索引

- 任务：T025（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `a8b75fa7e20cd1fc3f2ee2a0c751fcee1e85f335`（`T024 重启隔离`）；本项仅主机预验证，V-12 保持“未执行”
- 共享原件：[evidence/V-03/2026-12-23-dev/T025/01/](../../../../V-03/2026-12-23-dev/T025/01/summary.md)

## 共享原件内容

V-12 的证据与 V-03 共用 [V-03/T025/01/summary.md](../../../../V-03/2026-12-23-dev/T025/01/summary.md) 及同目录 `environment.txt`、`git-state.txt`、`red.log`、`green.log`、`consumer-install.log`、`inspect.log`、`verify.log`、`self-test.log` 与 `consumer/` 工件：

- 方案 A 契约主机预验证片段：C11/C++17 独立消费方仅经公开头与五个公开函数操作，主控按合法角色实际调用 open、call、recv、close（S01/S03/S04 RPC_CLIENT；S02 先 STREAM_RX 后 RPC_CLIENT），本地配对 STREAM_TX（bind 服务端）/STREAM_RX 执行 send/recv；卡端按 RPC_SERVER/STREAM_TX 合法角色实际调用 open、recv、send、close；每条 RPC 一问一答、独立通道/S02 双通道使用、句柄由打开者关闭；保持无运行时 QoS 接口与私有消息头，运行库导出恰五符号。
- 证据范围：默认与覆盖干净安装树消费方各走通 S01–S04 与 local，`CASE Consumer.Paths` 断言 `paths_c == paths_cpp == {"S01","S02","S03","S04"}` 且 `failed == skipped == 0`；`CONSUMER_CONFIG` 记录默认/覆盖宏值、`CONSUMER_OPS` 合法角色调用计数、`nm -D --undefined-only` 恰五公开符号与 `ldd` 安装库/依赖库；初始红灯、基线通过及七类负对照；默认树 25/25、`build/m38` 仅 `T013`、`build/ordered` 仅 `T023`、`verify.sh` 与 `--self-test` 均通过。

## 说明与边界

- 本证据仅为 V-12 方案 A 契约中独立安装消费方、五函数角色操作、句柄独占与无运行时 QoS 接口的主机预验证片段；四角色 STATE 矩阵、非法顺序、并发与故障注入等既有 T007–T017 主机证据不改变 V-12 “未执行”状态。
- 未验证双板、PCIe 虚拟网卡、真实算法或 R-25/V-19 门禁；未修改 `src/`、`include/`、`cmake/` 或需求/设计/计划。
