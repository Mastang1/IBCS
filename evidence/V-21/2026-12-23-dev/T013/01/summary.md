# T013 容量边界与多帧污染 · V-21 证据索引

- 任务：T013（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-10 共享原件 summary](../../../../V-10/2026-12-23-dev/T013/01/summary.md)：main 分支基准提交 `7cd4e1a6a114e94d9fcdbb8017f6b526374e1b92`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 10:45–11:05）

## 共享原件（位于 V-10 目录）

- [summary.md](../../../../V-10/2026-12-23-dev/T013/01/summary.md)、[environment.txt](../../../../V-10/2026-12-23-dev/T013/01/environment.txt)、[red.log](../../../../V-10/2026-12-23-dev/T013/01/red.log)、[green.log](../../../../V-10/2026-12-23-dev/T013/01/green.log)、[inspect.log](../../../../V-10/2026-12-23-dev/T013/01/inspect.log)、[verify.log](../../../../V-10/2026-12-23-dev/T013/01/verify.log)、[self-test.log](../../../../V-10/2026-12-23-dev/T013/01/self-test.log)、[git-state.txt](../../../../V-10/2026-12-23-dev/T013/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 最小消息上限 M=38 的覆盖构建 | 以 `-DIBCS_MAX_MESSAGE_BYTES=38` 独立配置构建，记录实际生效上限；库、边界测试与消费方获得同源定义，独立测试对端不受 IBCS 上限约束 | 通过：`build/m38/CMakeCache.txt` 记录 `IBCS_MAX_MESSAGE_BYTES:STRING=38`；`build.ninja` 中 `src/transport.cpp.o`、`src/channel.cpp.o`、`src/api.cpp.o`、`tests/integration/frame.cpp.o` 的 DEFINES 均含 `-DIBCS_MAX_MESSAGE_BYTES=38`，`tests/tools/peer.cpp.o` DEFINES 为 `<none>`；m38 树只定义产品、`ibcs_peer` 与 `frame.cpp` 集成目标并只注册 CTest `T013`；见 [inspect.log](../../../../V-10/2026-12-23-dev/T013/01/inspect.log) |
| 最小 M 下的握手与 0、M、M+1 边界 | M=38 时四角色握手成功；流与 RPC 双向核对 0、38、39：0/38 整条收发，39 本地 `LIMIT`，入站 39 仅 `IO`/`TIMEOUT` 且不交付；容量 37 返回 `TOO_SMALL`、所需长度 38、哨兵不变 | 通过：`check_case T013 build/m38` 退出 0，`Frame.*` 7/7 通过（含 `Frame.MinimumHandshake`），`StreamSizes`/`RpcClientSizes`/`RpcServerSizes`/`TooSmallConsumes` 在 M=38 下覆盖 0/38/39 与 38 对容量 37；默认树 6/6 通过；见 [green.log](../../../../V-10/2026-12-23-dev/T013/01/green.log)、[inspect.log](../../../../V-10/2026-12-23-dev/T013/01/inspect.log) |
| 透明传输与多帧/超限行为 | 多帧优先判 `PROTOCOL`、长度清零、输出不变；部分首段未完成按预算 `TIMEOUT`；完整多帧失效仅可关闭；对端限额大于 38 时可注入 39 字节帧 | 通过：`Frame.MoreFirst`/`Frame.PartialFirstWait` 及负对照（M3 容量优先误报 `TOO_SMALL`、对端不置 MORE）均按预期；peer 显式 `maxmsgsize=64 MiB`；见 [green.log](../../../../V-10/2026-12-23-dev/T013/01/green.log)、[red.log](../../../../V-10/2026-12-23-dev/T013/01/red.log)、[inspect.log](../../../../V-10/2026-12-23-dev/T013/01/inspect.log) |
| 默认与覆盖版实际值记录、板端容量量级 | 记录实际生效宏；非法值构建失败、显式 0 立即尝试、五函数声明不变；板端测量内存/背压用于产品定值 | 默认/覆盖（含 38）宏定义与编译传播已在本项与 T002/T011 主机预验证中记录；T002 覆盖非法域/表达式/显式 0 构建矩阵，T011 覆盖默认及显式覆盖（含 0）宏传播。板端内存峰值、背压与业务量级未在本项执行，留待 T023/T033 与双板验证；V-21 保持“未执行” |

## 结论

- 本证据证明 V-21 在主机范围内：最小 M=38 的独立覆盖构建实际生效于产品与边界测试、独立 peer 不受约束；M=38 握手成功且流/RPC 的 0、38、39 与容量 37 行为正确；运行失败、跳过、禁用均为 0，`verify.sh` 与 `--self-test` 退出 0。
- 未执行板端内存峰值/背压/慢消费测量与真实双板配置核对，`docs/requirements/03-verification.md` 中 V-21 保持“未执行”，未修改追溯矩阵，未执行双板验证。
