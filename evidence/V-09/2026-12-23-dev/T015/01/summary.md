# T015 离线与单预算 · V-09 证据

- 任务：T015（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `57f4b92203af55fd24dcc84c1bd0b76cbf0b246a`；工作区含本项新增与修改未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `57f4b92`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀、变更/未变/构建产物 SHA-256、shim 链接与符号摘要
- [red.log](red.log)：/tmp 临时副本红态与负对照。基线副本通过（`baseline_check_case_exit=0`）；`red_observation_only`（仅观测占位 poll 注入）退出 8，`Eintr`/`EarlyZero`/`Spurious`/`Split`/`LongSlice` 失败；`skip_immediate`（省略 REQ `IMMEDIATE`）退出 8，`Offline`/`Eintr`/`ZeroAndOne` 失败（检出离线排队与 `IMMEDIATE` 顺序）；`eintr_timeout`（EINTR 直接返回 TIMEOUT）退出 8，`Eintr` 失败；`reset_budget`（每次等待复用入口剩余预算）退出 8，`Eintr`/`EarlyZero`/`LongSlice` 失败（真实耗时约 171/174/558 ms，等待越过原 100/100/300 ms 截止点）；`early_zero_timeout`（poll 返回 0 直接超时）退出 8，`EarlyZero`/`LongSlice` 失败（约 77/258 ms 提前返回）；`stage_reset`（callChannel 对 recv 新建独立 100 ms 预算）退出 8，`Split`（总耗时约 174 ms 且接收等待为完整 100 ms）与 `ZeroAndOne` 失败；临时副本已删除
- [green.log](green.log)：`configure_host build/host`（exit 0）、`check_case T015`（exit 0，8/8，约 1.14 s）、`ctest --repeat until-fail:10`（exit 0，10/10）、`regress_host`（15/15，exit 0，约 37 s）、`build/m38` 重新配置构建且 `check_case T013 build/m38`（7/7，exit 0，约 3.5 s）
- [inspect.log](inspect.log)：shim 与 `ibcs_integration_tests` 均单独链接 `-ldl`、测试二进制无 shim `NEEDED`；shim 导出 `zmq_socket`/`zmq_setsockopt`/`zmq_send`/`zmq_msg_recv`/`zmq_poll`/`zmq_connect` 与 `ibcs_fault_*` 控制/事件接口；`libibcs.so` 仍恰导出五个公开符号；产品、公开头与安装前缀无 shim；默认树 15 项且 `build/m38` 仅 `T013` 且无 budget/fault 目标；全新安装前缀仅含公开头、`libibcs.so` 与包配置；父环境无 `LD_PRELOAD`；受保护路径相对 HEAD 无差异
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（36 个 C/C++ 源文件静态规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T015` 15 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA、工作区状态与受保护文件无差异检查

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 离线不排队与 `IMMEDIATE`（`Budget.Offline`） | 离线端点打开 `RPC_CLIENT`，以 100 ms 预算发 A；预算耗尽后启动独立 `rep echo`，同一句柄发 B（`timeoutMs=2000`） | A 返回 `IBCS_TIMEOUT`、长度槽 0、缓冲哨兵不变、无 `zmq_msg_recv` 尝试且无重建；REQ 的 `ZMQ_IMMEDIATE=1` 设置先于 `zmq_connect`；B 成功、对端只观察到 B、`received_before_b==0`、`reply_b==id_b`（B 含 `00` 向量） | 通过：`Offline budget_ms=100 elapsed_us=106736 deviation_us=6736 waits=100ms@25us`，事件为 `send@3us=-1,wait@25us=0(100ms)`（未命中、未注入）；8 个 `Budget.*` 全部通过；随后启动 REP 发 B 成功且 `ZMQ_SOCKET` 计数仍为 0；见 [green.log](green.log)、[red.log](red.log) |
| 正预算 poll EINTR 不重置预算（`Budget.Eintr`） | 离线端点 100 ms 预算；在 `CALL` 阶段对首次 `zmq_poll` 注入 `EINTR` 并延迟 70 ms 返回；规则限定当前线程、序号 1 与客户端 socket | 返回 `TIMEOUT`、命中 1 次且命中记录含进程/线程/阶段/符号/序号/socket/errno；首次等待约 100 ms，第二次等待仅约 30 ms；等待结束不越过入口截止点 + 容差；总耗时约 100 ms | 通过：命中 1 次；`Eintr budget_ms=100 elapsed_us=103216 deviation_us=3216 waits=100ms@4us*,28ms@72241us`，事件 `send@1us=-1,wait@4us=-1*(100ms),wait@72241us=0(28ms)`；`polls.size()==2`，第二次 28 ms 在 30±10 ms 内且 `clock+timeout ≤ deadline+10ms`；见 [green.log](green.log)、[red.log](red.log)（`eintr_timeout`/`reset_budget` 检出） |
| poll 提前返回 0 回到原截止点（`Budget.EarlyZero`） | `STREAM_RX` 连接空闲 `push` 对端，100 ms 预算；在 `RECV` 阶段对首次 `zmq_poll` 注入提前返回 0 并延迟 70 ms；后续 poll 透传真实库 | 不因单次返回 0 提前超时或重置预算；第二次等待只用剩余约 30 ms；等待截止不超过原 100 ms 截止点 + 容差；总耗时约 100 ms；接收仅尝试一次 | 通过：命中 1 次；`EarlyZero budget_ms=100 elapsed_us=103129 deviation_us=3129 waits=100ms@8us*,27ms@73601us`，事件 `recv@1us=-1,wait@8us=0*(100ms),wait@73601us=0(27ms)`；`polls.size()==2`，`ZMQ_MSG_RECV` 调用 1 次；见 [green.log](green.log)、[red.log](red.log)（`early_zero_timeout`/`reset_budget` 检出） |
| poll 虚假就绪回到原截止点（`Budget.Spurious`） | `STREAM_RX` 空闲对端，100 ms 预算；对首次 `zmq_poll` 注入虚假就绪（返回就绪但 socket 无消息） | 接收重试（`zmq_msg_recv` 至少 2 次）后回到同一截止点继续等待，最终在约 100 ms 预算耗尽才 `TIMEOUT` | 通过：命中 1 次且命中模式为 `POLL_READY`；`Spurious budget_ms=100 elapsed_us=103807 deviation_us=3807 waits=100ms@6us*,100ms@8us`，事件 `recv@2us=-1,wait@6us=1*(100ms),recv@7us=-1,wait@8us=0(100ms)`；`ZMQ_MSG_RECV` 调用 2 次；见 [green.log](green.log)、[red.log](red.log)（`red_observation_only` 检出） |
| 100 ms 示例的发送 70 ms / 接收约 30 ms（`Budget.Split`） | `rep capture` 对端已监听；`RPC_CLIENT` 100 ms 预算；对首次 `zmq_send` 注入 `EAGAIN` 并延迟 70 ms 返回；第二次发送与接收共享同一截止点；对端不回复 | 首次发送 EAGAIN 后约 70 ms 重试成功并提交；随后接收仅使用剩余约 30 ms；总耗时约 100 ms；对端收到请求 A | 通过：命中 1 次（`ZMQ_SEND`，`EAGAIN`，延迟 70 ms）；`Split budget_ms=100 elapsed_us=102889 deviation_us=2889 waits=30ms@70201us,30ms@70319us`，事件 `send@1us=-1*,wait@70201us=1(30ms),send@70257us=4,recv@70314us=-1,wait@70319us=0(30ms)`；首次发送注入返回 -1、第二次发送返回 4 字节成功，对端观察 A 一致；见 [green.log](green.log)、[red.log](red.log)（`stage_reset` 检出独立接收预算与总耗时 174 ms） |
| 发送成功后立即无回复（`Budget.SendThenNoReply`） | `rep capture` 对端已监听；100 ms 预算单次 `call`，对端接收请求但不回复 | 发送成功入队后仅在剩余预算内等待接收，`TIMEOUT` 时不交付数据且长度槽清零、缓冲不变；对端收到请求 | 通过：无注入；事件含发送成功（4 字节）与接收尝试；`SendThenNoReply budget_ms=100 elapsed_us=104653 deviation_us=4653 waits=100ms@9us,100ms@392us`，事件 `send@2us=-1,wait@9us=1(100ms),send@377us=4,recv@390us=-1,wait@392us=0(100ms)`；对端观察 A；见 [green.log](green.log) |
| 0 ms、1 ms 与已提交零预算（`Budget.ZeroAndOne`） | 离线 0 ms 与 1 ms `call`；已连接 `rep echo` 经一次 2000 ms 预热后发 0 ms `call`（请求 B），随后再发 2000 ms 调用 C | 离线 0 ms 不 poll、不尝试接收且不阻塞；1 ms 向上取整为 1 ms poll；已连接 0 ms 发送成功提交、立即接收超时、旧 REQ 被隔离且下一调用重建成功后返回 C | 通过：`ZeroOffline budget_ms=0 elapsed_us=4 waits=`，事件 `send@0us=-1`（无 poll/无接收，发送 EAGAIN）；`OneOffline budget_ms=1 elapsed_us=1171 deviation_us=171 waits=1ms@3us`，事件 `send@0us=-1,wait@3us=0(1ms)`（poll 值恰为 1）；`ZeroConnected budget_ms=0 elapsed_us=26`，事件 `send@2us=4,recv@4us=-1`（发送 4 字节成功、`zmq_msg_recv` 1 次返回 -1、无 poll、旧 REQ 丢弃）；随后 C 调用成功、`ZMQ_SOCKET` 重建计数 1；见 [green.log](green.log)、[red.log](red.log)（`skip_immediate`/`stage_reset` 检出） |
| 长分片显式时钟算术与调度偏差（`Budget.LongSlice`） | `STREAM_RX` 空闲对端，300 ms 预算；首次 `zmq_poll` 注入延迟 250 ms 后返回 0，第二次等待透传 | 第二次等待仅约 50 ms 且 `clock+timeout ≤ 入口+300 ms+10 ms`；总耗时约 300 ms；记录真实耗时偏差 | 通过：`LongSlice budget_ms=300 elapsed_us=301776 deviation_us=1776 waits=300ms@22us*,35ms@265653us`，事件 `recv@16us=-1,wait@22us=0*(300ms),wait@265653us=0(35ms)`（注入 250 ms 分片在 WSL 下实际约 265.7 ms，剩余 ~34.3 ms 上取整为 35 ms；显式截止检查通过，真实偏差 +1.8 ms）；见 [green.log](green.log)、[red.log](red.log)（`reset_budget`/`early_zero_timeout` 检出） |
| 注入隔离、构建与回归 | `LD_PRELOAD` 仅由 CTest `T015` 子进程设置；检查链接、导出、安装与 `build/m38`；运行 `regress_host`、`verify.sh` 与 `--self-test` | shim 仅测试构建且不链接/不安装进产品；`libibcs.so` 仍仅五导出；`build/m38` 仅 `T013` 且无 budget/fault 目标；15 个默认用例全部通过；验证脚本与自测退出 0 | 通过：见 [inspect.log](inspect.log)、[green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log)；`regress_host` 15/15，`build/m38` 的 `T013` 7/7，`verify_exit=0`，`self_test_exit=0` |

## 说明与边界

- `ibcs_fault_shim` 为仅测试构建的 `SHARED` 目标；T015 扩展拦截 `zmq_poll`/`zmq_connect`，新增规则 `mode`（ERRNO、poll 提前返回 0、poll 虚假就绪）与 `delayMs`（在返回注入结果前延迟，用于模拟 70/250 ms 等待分片），并新增无副作用调用事件日志（单调时间戳、线程、序号、socket、poll 超时/事件掩码或 setsockopt 选项/值、返回结果、是否注入、阶段）及 `ibcs_fault_event_count`/`ibcs_fault_event_at`；既有 T014 规则与命中记录语义保持不变，其他调用经 `RTLD_NEXT` 透传真实 libzmq。
- 测试夹具用显式单调时钟算术（入口时间 + 饱和预算截止点）核对每次 poll 的请求超时，并打印真实耗时与调度偏差；`expectWaitMsAtMost` 仅限制延迟分片后的剩余等待不超过名义剩余 + 10 ms 容差，避免 WSL 调度使注入延迟偏长时误报，同时仍以截止点算术与 10 ms 容差检出预算重置；真实耗时上界使用 100 ms 调度容差，但负对照 `reset_budget`/`stage_reset` 依靠等待截止点与实际总耗时检出。
- 现有 `src/transport.cpp` 与 `src/channel.cpp` 的单调截止点共享、正预算每次等待重算剩余、显式 0 单次非阻塞尝试、EINTR/零返回/虚假就绪重试、`IMMEDIATE` 先于 connect 与已提交超时隔离旧 REQ 实现已满足 T015 断言；经临时副本六类负对照确认测试可检出错误后未修改产品源码。未修改设计、需求文档、追溯矩阵、公开头、版本脚本、`src/` 与验证脚本。
- V-09 另要求延迟请求到达/应答、A 超时后 B 查询不受 A 迟答影响、重建失败可识别、REP 已收 A 后旧连接断开再回复等双连接时序；本项仅覆盖离线预算、单预算分配、EINTR/提前返回 0/虚假就绪、0/1 ms、发送成功无回复与长分片主机片段，上述场景留待 T016/T020/T032 与双板验证，V-09 保持“未执行”（仅主机预验证）。

## 结论

- T015 主机预验证通过：仅测试 `ibcs_fault_shim` 扩展 `zmq_poll`/`zmq_connect` 拦截、poll EINTR/提前返回 0/虚假就绪与延迟注入及调用事件日志；`Budget.*` 8 个 GTest 全部通过并 `--repeat until-fail:10` 10/10 通过；离线 A 不提交且仅 B 被 REP 收到、`reply_b==id_b`；100 ms 预算中发送约 70 ms 后接收只使用剩余约 30 ms；EINTR、提前返回 0 与虚假就绪均回到原截止点；0/1 ms 与长分片显式时钟算术、调度偏差记录通过；REQ `IMMEDIATE=1` 先于 `zmq_connect`；六类临时副本负对照均被检出；`regress_host` 15/15、`build/m38` 的 `T013` 7/7、`verify.sh` 与 `--self-test` 均退出 0。
- 本证据仅覆盖 V-09/V-12/V-20 的主机预验证片段，不改变三项“未执行”状态，也不代表双板或四场景门禁通过。
