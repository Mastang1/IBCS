# T025 安装消费方四场景与回归 · V-17 证据索引

- 任务：T025（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `a8b75fa7e20cd1fc3f2ee2a0c751fcee1e85f335`（`T024 重启隔离`）；本项仅主机预验证，V-17 保持“未执行”
- 共享原件：[evidence/V-03/2026-12-23-dev/T025/01/](../../../../V-03/2026-12-23-dev/T025/01/summary.md)

## 共享原件内容

V-17 的证据与 V-03 共用 [V-03/T025/01/summary.md](../../../../V-03/2026-12-23-dev/T025/01/summary.md) 及同目录 `environment.txt`、`git-state.txt`、`red.log`、`green.log`、`consumer-install.log`、`inspect.log`、`verify.log`、`self-test.log` 与 `consumer/` 工件：

- 公开接口验收主机预验证片段：安装前缀 `include/ibcs.h`/`include/ibcs_config.h` 与 `libibcs.so` 的导出集合恰为 `ibcsOpenChannel`、`ibcsCloseChannel`、`ibcsCallChannel`、`ibcsSendMessage`、`ibcsRecvMessage` 五符号；C11 与 C++17 分别构建并链接安装库，`nm -D --undefined-only` 恰引用五个公开函数；两语言消费方均走通 S01–S04 四条主业务（S01 单次定位、S02 连续观测、S03 控制启停查询、S04 二进制供数往返）与本地配对服务端发送正例。
- 证据范围：`CASE Consumer.Paths` 断言 `paths_c == paths_cpp == {"S01","S02","S03","S04"}`、`failed == skipped == 0`；编译头搜索仅安装前缀 include、链接仅安装库；默认与覆盖宏值、库加载与七类负对照（含缺失符号绑定 `missing_binding` 与额外宏/头/库路径）；未新增或改名公开通信入口。

## 说明与边界

- 本证据仅为 V-17 公开接口验收的 C/C++ 最小调用方与四条业务主路径主机预验证片段；完整双板公开头/可链接接口清单、目标交叉构建与真实运行由 T026/T034 及双板任务完成，V-17 保持“未执行”。
- 未修改 `include/ibcs.h`、`include/ibcs_config.h`、`src/ibcs.map` 或产品源码。
