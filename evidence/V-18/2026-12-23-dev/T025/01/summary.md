# T025 安装消费方四场景与回归 · V-18 证据索引

- 任务：T025（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `a8b75fa7e20cd1fc3f2ee2a0c751fcee1e85f335`（`T024 重启隔离`）；本项仅主机预验证，V-18 保持“未执行”
- 共享原件：[evidence/V-03/2026-12-23-dev/T025/01/](../../../../V-03/2026-12-23-dev/T025/01/summary.md)

## 共享原件内容

V-18 的证据与 V-03 共用 [V-03/T025/01/summary.md](../../../../V-03/2026-12-23-dev/T025/01/summary.md) 及同目录 `environment.txt`、`git-state.txt`、`red.log`、`green.log`、`consumer-install.log`、`inspect.log`、`verify.log`、`self-test.log` 与 `consumer/` 工件：

- 技术栈验收主机预验证片段：安装消费方 `ldd` 仅加载安装前缀 `libibcs.so` 与依赖前缀 `/home/tangyp/ibcs-deps/host/lib/libzmq.so.5`，无 GTest/shim/`ibcs_core` 或直接 ZeroMQ 依赖；消费方源文件仅包含公开头 `ibcs.h` 与标准 C/C++ 头，不直接操作底层 socket；场景卡端/主机夹具经公开头与共享库 `ibcs` 运行，底层实际通信由库内 cppzmq→libzmq→TCP 完成。
- 证据范围：C11/C++17 独立消费方在默认与覆盖干净安装树各驱动 S01–S04 与本地 STREAM_TX/STREAM_RX 配对经 TCP 回环完成；导出五符号、NEEDED/`ldd` 检查、运行宏值、`paths_c == paths_cpp == {"S01","S02","S03","S04"}` 与七类负对照通过；`regress_host` 25/25 与 `verify.sh` 外层独立树调度通过。

## 说明与边界

- 本证据仅为 V-18 技术栈依赖、分层调用路径与动态加载证据的主机回环 TCP 预验证片段；双板真实链路、PCIe 虚拟网卡路由、目标 ABI 与板端加载由 T026–T034 及双板任务取证，V-18 保持“未执行”。
- 未修改 `src/`、`include/`、`cmake/` 或产品源码。
