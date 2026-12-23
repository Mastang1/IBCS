# T001 主机依赖与测试入口 · V-03 证据

- 任务：T001（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `bd66bfab19c3965d566ec660cfe1c4b288f84319`；工作区未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 03:59–04:00）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `bd66bfa`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖提交与安装文件 SHA-256、网络与系统包快照
- [red.log](red.log)：实现前缺少工程时 `python3 tests/contract/deps.py` 失败（exit 1）
- [green.log](green.log)：`configure_host build/host`、`check_case T001`、`regress_host` 全部 exit 0
- [deps-inspect.log](deps-inspect.log)：CMake 包目录、ELF/SONAME/NEEDED、`ldd`、探针直接运行、clang-format 检查
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 exit 0
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 exit 0（40 / 40）
- [git-state.txt](git-state.txt)：Git SHA 与工作区状态

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 反向配置 `Deps.Exact` | 空依赖前缀目录；系统无 `ZeroMQConfig.cmake`/`zmq.hpp`，系统 GTest 1.11.0-3 | CMake 配置失败，且失败原因是缺少 ZeroMQ 包配置 | exit 非 0，输出 `ZeroMQ` 缺包错误；见 [green.log](green.log) |
| 正向配置 `Deps.Exact` | `CMAKE_PREFIX_PATH=/home/tangyp/ibcs-deps/host` | 配置成功，精确解析 ZeroMQ 4.3.5、cppzmq 4.10.0、GTest 1.14.0，路径均位于前缀内 | configure exit 0；CMakeCache 三个 `_DIR` 均在前缀内，无 `refs/` 路径 |
| 固定版本依赖核对 | 独立前缀安装文件 | libzmq `SONAME libzmq.so.5`、ELF x86_64；cppzmq 提供 `zmq.hpp` 且传递链接 `libzmq` | CMake 配置内断言通过；`readelf`、`ldd` 见 [deps-inspect.log](deps-inspect.log) |
| 探针 `ibcs_peer` | cppzmq PUSH/PULL，本地 TCP `tcp://127.0.0.1:*`，载荷 `41 00 42` | 有限等待内收到恰好 3 字节且逐字节一致 | `probe ok: 41 00 42 via tcp://127.0.0.1:35941`；CTest `T001` Passed（[green.log](green.log)） |
| 构建与测试入口 | `verify.sh` 接入主机构建与 CTest 用例计数 | 注册 1 个用例并实际执行通过；缺依赖退出 2，零用例/跳过失败 | [verify.log](verify.log) exit 0 且 “主机构建与测试通过 (1 个用例全部执行)”；[self-test.log](self-test.log) 40 / 40 |

## 结论

- T001 主机依赖与测试入口通过：依赖前缀解析、正反配置断言、cppzmq 实际 TCP 收发探针、主机构建/CTest 计数与 `verify.sh` 接入均满足验收条件。
- 本证据仅覆盖 V-03 的依赖准备与主机探针预验证，不证明“两种不同业务载荷复用同一接口”等完整 V-03 验收；`docs/requirements/03-verification.md` 中 V-03 保持“未执行”，未修改追溯矩阵。
- 未执行双板、真实算法或性能验证。
