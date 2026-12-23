# T017 并发通道隔离 · V-08 证据

- 任务：T017（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `d2e3d30276030cbc86de171c80531cd17c7882a8`；工作区含本项新增与修改未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `d2e3d30`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀、变更/未变/构建产物 SHA-256、libibcs 五符号与 shim 控制/拦截符号摘要
- [red.log](red.log)：`/tmp/ibcs-t017-negctl` 临时副本基线（2 个 `Concurrency.*` GTest 通过）与四类负对照。四类均构建成功（`mutation_build_exit=0`）且 `check_case T017` 退出 8：`context_shutdown_on_close`（`closeChannel` 调用 `getContext().shutdown()`）使 CTRL/JOB 返回 `IO`（-6）并被查询状态、回复内容、批次与完成标志断言检出；`cross_thread_close`（`closeOwned` 在临时线程执行 `ibcsCloseChannel`）被 `ownerViolation` 与打开/关闭线程标识不等断言检出；`stop_clear_on_close`（关闭 RESULT 接收端时模拟隐式 STOP 并清除运行状态）被 `running`/`stops` 与 `implicit_stops==2` 断言检出；`batch_mix`（发送端将后续批次全部标为批次 0 的旧 token）被逐帧批次/代次/token 断言检出；临时副本已恢复并删除
- [green.log](green.log)：`configure_host build/host` 与构建（exit 0）、`check_case T017`（exit 0，2 个 GTest：`Concurrency.Reopen` 56 ms、`Concurrency.RebindBusy` 2 ms）、`ctest -R '^T017$' --repeat until-fail:5`（exit 0）、`regress_host`（17/17，exit 0）、`build/m38` 重新配置构建且 `check_case T013`（7/7，exit 0）
- [inspect.log](inspect.log)：`libibcs.so` 仍恰导出 `ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage` 五符号（`GLOBAL DEFAULT FUNC`、内部符号隐藏）；`ibcs_integration_tests` NEEDED 仅 `libibcs.so` 与系统库，无 shim/测试夹具；`src/`、`include/`、`cmake/` 无 `concurrency`/`ports`/`fault_shim`/`delay_peer` 引用；安装前缀仅公开头、`libibcs.so` 与包配置，无测试夹具/GTest；`build/m38` 仅注册 `T013` 且 `build.ninja` 无 concurrency/ports 目标；受保护路径（`include`、`src`、`docs/requirements`、`docs/superpowers/specs`、`docs/superpowers/plans`、`scripts`）相对 HEAD 无差异；`src/channel.cpp` closeChannel 仅释放本句柄并置空槽、`src/context.cpp` 常驻且无 `zmq_ctx_term` 调用
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（40 个 C/C++ 源文件基础规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T017` 17 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA、工作区状态与受保护文件无差异检查

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 并发 CTRL/JOB/RESULT 与精确断言（`Concurrency.Reopen`） | 六个独占线程分别拥有 CTRL/JOB/RESULT 的客户端/接收端与模拟算法服务端/发送端句柄；三通道 token 分别为 CTRL `4354xxxx`、JOB `4A4F4201`、RESULT `5253xxyy`；JOB 服务端收请求后扣住，CTRL 在 JOB 等待及 RESULT 关闭窗口持续查询；RESULT 接收线程收到本地退出标志后由所有者关闭并按有界重试重开 | 关闭 RESULT 不影响 CTRL/JOB；JOB 等待时可查询；所有 CTRL 查询 `status==OK`、`replyToken==token`、实例 `494E5354`、`running==true`、`stops==0`；`ctrl_reply==ctrl_token`、`result_token!=ctrl_reply`、`implicit_stops==0`；无隐式 STOP、共享 context 不终止 | 通过：`channels ctrl=tcp://127.0.0.1:49489 job=tcp://127.0.0.1:41701 result_initial=tcp://127.0.0.1:44833 result_final=tcp://127.0.0.1:44833 result_initial_port=44833 result_final_port=44833 generation=3`；`ctrl queries=13 closed_window_queries=5 token=43540001 reply=43540001 implicit_stops=0`；关闭窗口查询 seq 1/2/7/8/9 均 `status=0`、`job_blocked=true result_closed=true`、延迟约 139–251 us；`job token=4A4F4201 reply=4A4F4201 block_us=2762 call_us=3653 status=0`；`result_token=52530200 ctrl_reply=43540001`；见 [green.log](green.log)、[red.log](red.log) |
| RESULT 所有者关闭重开与各轮重绑耗时/通道标识 | RESULT 接收线程在本地退出标志后自行关闭并按当前地址有界重试重开；发送端在允许屏障后关闭监听地址并以同址优先、显式 IO 有界重试、耗尽后改选新地址的策略重开；每轮记录耗用、尝试、IO、地址、代次与实例 | 每个句柄仅由打开者关闭/重开；三批结果按批次隔离且不串包；记录各轮耗时、地址/端口与实例；`address_changed` 与端口一致；代次递增；接收端目标地址等于发送端新地址 | 通过：round 0 `old_uri/new_uri=tcp://127.0.0.1:44833 address_changed=false sender_attempts=1 sender_io=0 sender_close_us=15 sender_rebind_us=125 receiver_attempts=1 receiver_io=0 receiver_close_us=13 receiver_reopen_us=26 generation=2 instance=494E5354`；round 1 `old_uri/new_uri=tcp://127.0.0.1:44833 address_changed=false sender_attempts=1 sender_io=0 sender_close_us=12 sender_rebind_us=104 receiver_attempts=1 receiver_io=0 receiver_close_us=10 receiver_reopen_us=37 generation=3 instance=494E5354`；三批 `batch=0/1/2 frames=3` token `52530000..02`、`52530100..02`、`52530200..02`，逐帧核对批次、序号、代次、token 与实例；见 [green.log](green.log)、[red.log](red.log) |
| 快速重绑显式 `IBCS_IO` 与有界重试（`Concurrency.RebindBusy`） | 快速关闭监听端后由另一 `STREAM_TX` 监听占用同址端口；再次打开应返回显式 `IBCS_IO` 且输出槽为空；释放占用后以有界重试重开同址 | 显式 `IBCS_IO`、输出为空；释放后同址有界重试成功；记录尝试次数、IO 次数与耗时 | 通过：`rebind_busy uri=tcp://127.0.0.1:51627 port=51627 blocker_attempts=2 busy_status=-6 retry_attempts=1 retry_io=0 retry_us=76`；见 [green.log](green.log)（`red.log` 基线另一次运行记录 `blocker_attempts=1 busy_status=-6 retry_attempts=1`；断言允许 1–40 次重试与 IO 计数小于尝试数） |
| 所有者归属与无跨线程销毁断言 | 每个句柄记录 open/use/reopen/close 线程，六个所有者线程互异且主线程不持有句柄；临时副本将关闭移到临时线程 | 所有句柄仅由所有者线程操作/关闭/重开；无 ownerViolation；临时副本跨线程关闭被检出 | 通过：`owners ctrl_server=551329331453881628 ctrl_client=919595805702695892 job_server=9058331705583117066 job_client=10345738793268660416 result_sender=8189624761074027624 result_receiver=381145510038075236 main=9807390701321483911`；`expectOwnership` 断言全部通过；`cross_thread_close` 负对照被 `Value of: log.ownerViolation Expected: false` 与打开/关闭线程不等检出；见 [green.log](green.log)、[red.log](red.log) |
| 关闭隔离与共享 context 负对照 | 临时副本 `closeChannel` 调用 `getContext().shutdown()`，企图模拟关闭一路终止共享 context | 测试必须检出其他通道失败；正常实现不调用 | 通过：负对照构建成功且 `check_case T017` 退出 8，CTRL/JOB 返回 `-6`（`IBCS_IO`）并被查询状态/回复内容/批次与完成标志断言检出；正常实现 `src/channel.cpp`/`src/context.cpp` 源码审计与正例均确认无共享 context 终止、关闭仅处理本句柄；见 [red.log](red.log)、[inspect.log](inspect.log) |
| 关闭隐式 STOP/清除状态与新旧批次混用负对照 | 临时副本在 RESULT 关闭时模拟 `stopCount++`/`running=false`；另一副本将后续批次帧全部标为批次 0 旧 token | 测试必须检出隐式 STOP/状态清除与批次混用 | 通过：`stop_clear_on_close` 被 `running`/`stops` 与 `implicit_stops==2`（期望 0）断言检出；`batch_mix` 被批次/代次/token 逐帧断言检出；两者均构建成功且 `check_case T017` 退出 8；见 [red.log](red.log) |
| 回归与隔离检查 | 运行 `check_case T017`、重复 5 次、`regress_host`、`build/m38` 的 `T013`、`verify.sh`、`--self-test`；检查导出、安装与受保护路径 | 全部退出 0；默认树 17/17；`m38` 仅 `T013`；`libibcs.so` 仅五符号；测试夹具不进入产品/安装；受保护路径无差异 | 通过：见 [green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log)、[inspect.log](inspect.log) |

## 说明与边界

- `tests/support/ports.hpp`/`ports.cpp` 解除对内部 `endpoint.hpp`/`parseEndpoint` 的依赖（保留文本端口分配与格式化辅助，新增 `parseLoopbackPort`），`tests/unit/socket_open.cpp` 改为本地内部端点包装；`ibcs_integration_tests` 默认树加入 `tests/support/ports.cpp` 与 `tests/integration/concurrency.cpp`，仅通过 `tests/` 与公开头使用端口辅助，不引入 `src/` 内部头或 `ibcs_core` 依赖；最小限额树不变。
- `Concurrency.Reopen` 的模拟算法服务端/发送端线程与客户端/接收端线程同处一个测试进程，使用真实回环 TCP 与公开 C ABI；它验证本项并发隔离、所有者开关重开与共享 context 存续，不构成 V-18/V-19 的独立进程或双板直连证据。JOB 服务端在释放后保持句柄打开直至结束屏障，避免回复与关闭竞态。
- 本轮同址重绑自然路径未出现显式 IO（`sender_attempts=1`、`sender_io=0`），代码在有界重试内处理显式 IO 并在耗尽后改选新地址；`Concurrency.RebindBusy` 单独覆盖端口占用时的显式 `IBCS_IO` 与有界重试恢复。
- `src/channel.cpp` 经源码审计（`closeChannel` 仅释放本句柄并置空槽，无全局状态或共享 context 终止；`getContext` 常驻且各句柄独立）及全部断言与四类负对照验证无需修改；未修改设计、需求、文档基线、追溯矩阵、公开头、版本脚本与 `src/` 产品 C++ 源码。
- V-08 另要求双板两线程实际控制/结果通道、真实 PCIe 虚拟网卡与算法状态核对；V-02 要求双板 CPU/系统/进程/路由核对；V-12 要求方案 A 完整契约与独立通道并行双板复核。本项仅提供对应主机预验证片段，真实双板与四场景门禁未执行，V-02、V-08、V-12 保持“未执行”（仅主机预验证）。

## 结论

- T017 主机预验证通过：`Concurrency.Reopen` 与 `Concurrency.RebindBusy` 2 个 GTest 通过并 `--repeat until-fail:5` 5/5 通过；CTRL/JOB/RESULT 不同标记并发、JOB 扣住时 CTRL 于 RESULT 关闭窗口持续查询且 `ctrl_reply==ctrl_token`、`result_token!=ctrl_reply`、`implicit_stops==0`，RESULT 接收线程由所有者关闭重开、发送端两轮同址有界重绑并记录耗时/尝试/IO/地址/代次/实例，三批结果逐帧核对不串包，所有句柄仅由所有者操作且共享 context 不终止；明确快速重绑占用端口返回 `IBCS_IO` 并有界重试恢复；四类临时副本负对照均被对应断言检出；`regress_host` 17/17、`build/m38` 的 `T013` 7/7、`verify.sh` 与 `--self-test` 均退出 0。
- 本证据仅覆盖 V-02/V-08/V-12 的主机预验证片段，不改变三项“未执行”状态，也不代表双板或四场景门禁通过。
