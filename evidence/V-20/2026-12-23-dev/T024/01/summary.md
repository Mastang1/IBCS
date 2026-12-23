# T024 重启隔离 · V-20 证据索引

- 任务：T024（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `e60f81965f74385979e7436e59b1408ac0ee29af`（`T023 双配置慢消费与背压`）；本项仅主机预验证，V-20 保持“未执行”
- 共享原件：[evidence/V-11/2026-12-23-dev/T024/01/](../../../../V-11/2026-12-23-dev/T024/01/summary.md)

## 共享原件内容

V-20 的证据与 V-11 共用 [V-11/T024/01/summary.md](../../../../V-11/2026-12-23-dev/T024/01/summary.md) 及同目录 `environment.txt`、`git-state.txt`、`red.log`、`green.log`、`inspect.log`、`verify.log`、`self-test.log` 与 `s08/` 双相位工件（含 `s08/timeline.txt`）：

- 分层职责核对：应用在测试夹具中区分通信状态与业务状态，按实例代号、run 7 与 seq 7 核验新实例 Y、归属与批次后才采信，保留旧 X/7 拒绝与 `execute` 相位旧操作结果未知；IBCS 仅经五个公开 C 函数透传单帧字节，不解析业务载荷、不重放命令、不自动重启算法，`replay_count == 0`。`silent` 相位发现前窗口单列（DQ-2 A），不把实际重启后、主控发现前的旧数据宣称为已排除或恢复后采信。
- 证据范围：两相位双端事件（execute 48/15/36 行、silent 41/18/26 行）、重启/发现/恢复三时刻时间线、`Restart.Instance` 断言 `all(e.instance == "Y" for e in accepted_after_recovery)` 与 `replay_count == 0`、初始红灯与九类负对照、默认树 `T024`、`build/ordered` 仅 `T023`、`build/m38` 仅 `T013`、`regress_host` 24/24、`verify.sh` 与 `--self-test` 均通过。

## 说明与边界

- 本证据仅为 V-20 分层职责走查的主机回环 TCP 场景预验证片段（S08 夹具与双端模拟）；未验证双板、真实算法、PCIe 虚拟网卡、业务量级或 R-25/V-19 门禁，V-20 保持“未执行”。
- 本轮未修改 `src/`、`include/`、`cmake/`、`scripts/`、需求、设计规格、实施计划或 `04-trace.md`；产品所有通信行为均来自既有五个公开入口。
