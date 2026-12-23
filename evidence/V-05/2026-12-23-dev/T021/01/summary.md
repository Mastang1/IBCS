# T021 连续观测与有效空结果 · V-05 证据

- 任务：T021（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `2f49341127c7113995c67a79ddad4dd1b5d460e7`；工作区含本项新增与修改未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC；原件时间戳约 14:20–14:35Z）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `2f49341`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀与固定版本校验值、变更/新增源文件与构建产物 SHA-256
- [red.log](red.log)：初始 TDD 红灯（业务失败被误当作成功空帧，`check_case T021` 退出 8，`Result.Empty` 断言 counts 为 `[2,0,0,3,0]`、seq 为 `[100,101,102,103,104]`、`stale_deliveries` 非零）与 `/tmp/ibcs-t021-negctl` 临时副本基线与八类负对照：基线 `baseline build_exit=0 check_exit=0`；八类变异 `build_exit=0` 且 `check_exit=8`：`forge_empty_failure`（失败观测改成功空帧）、`reuse_seq`（空结果复用 seq 101）、`fabricate_timeout_empty`（超时伪造空帧并采信）、`stale_distributed`（撤销后仍采信并分发旧批次 seq 106）、`adopt_pre_start`（START 生效前采信 seq 99）、`ignore_source`（忽略来源校验采信 source 2）、`open_ctrl_first`（先打开 CTRL 后打开 RESULT）、`s05_no_close_queries`（跳过关闭窗口查询等待，窗口内查询 0 < 3）；临时副本已恢复并删除
- [green.log](green.log)：`build_pair build/host` 退出 0；`check_case T021` 退出 0（CTest `T021` 运行 S02 与 S05，约 0.61–0.63 s）；`pair S02` 与 `pair S05` 退出 0；两场景稳定性重复各 3 次均为 0；`ctest -R '^T021$' --repeat until-fail:5` 5/5 通过（约 0.61 s/次）；带 `--artifacts-dir` 的 `pair S02`/`pair S05` 退出 0；`regress_host` 21/21 通过（`T001`–`T021`，含 `T013` 约 3.34 s）；`build/m38` 重新配置构建，仅注册并运行 `T013`（1 项 CTest 通过），`m38_scenario_target_refs=0`
- [inspect.log](inspect.log)：`libibcs.so` 恰导出 `ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage` 五符号；`ibcs_scenario_host`/`ibcs_scenario_card` 直接 `NEEDED` 仅 `libibcs.so`、`libstdc++.so.6`、`libgcc_s.so.1`、`libc.so.6`（无 GTest），`ldd` 经 `libibcs.so` 加载依赖前缀 `libzmq.so.5`；场景源文件禁用引用（GTest/ZeroMQ 头/内部 `src/`/`ibcs_core`）计数 0；默认树 CTest 21 项（`T001`–`T021`，`T013` 位于最后），`build/m38` 仅 `T013` 且 `build.ninja` 无场景目标；受保护路径相对 HEAD 无差异；S02/S05 原件清单、PROFILE、事件计数
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `EXIT_CODE=0`（51 个 C/C++ 源文件基础规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、显式构建场景目标、CTest 21 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `EXIT_CODE=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA、工作区状态、差异统计与受保护路径无差异检查
- [s02/](s02/)：最终 `pair S02 --artifacts-dir` 双端工件——[profile.txt](s02/profile.txt)（`case=S02`、`source=1`、`count=4`、`input_bytes=12`、`output_bytes=40`、零时序、`pause_at=-1`、请求载荷模板 `010100000000000000000000` 与共享校验向量）、[profile.txt.host.events](s02/profile.txt.host.events)（60 行，含 6 条共享解码记录）、[profile.txt.card.events](s02/profile.txt.card.events)（41 行）、[timeline.host.txt](s02/timeline.host.txt)、[timeline.card.txt](s02/timeline.card.txt)、[payloads.host.txt](s02/payloads.host.txt)、[payloads.card.txt](s02/payloads.card.txt)、`profile.txt.card.ready`、[pair.log](s02/pair.log) 与 host/card stdout/stderr 日志
- [s05/](s05/)：最终 `pair S05 --artifacts-dir` 双端工件——[profile.txt](s05/profile.txt)（`case=S05`、`source=1`、`count=0`、`input_bytes=12`、`output_bytes=40`、零时序、`pause_at=-1`、模板与共享向量）、[profile.txt.host.events](s05/profile.txt.host.events)（150 行，含 6 条共享解码记录）、[profile.txt.card.events](s05/profile.txt.card.events)（101 行）、[timeline.host.txt](s05/timeline.host.txt)、[timeline.card.txt](s05/timeline.card.txt)、[payloads.host.txt](s05/payloads.host.txt)、[payloads.card.txt](s05/payloads.card.txt)、`profile.txt.s05.started`、`profile.txt.s05.batch6.started`、`profile.txt.card.ready`、[pair.log](s05/pair.log) 与 host/card stdout/stderr 日志

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| `Result.Empty` 关键断言（S02 正常负载） | START 生效后卡端依次发送目标数 2、0、0、3 的四次观测，两个空集合分别携带新序号 | `counts == [2,0,0,3]`；`seq[1] != seq[2]`；`stale_deliveries == 0`；两个成功空集合保留成功语义且带不同新序号 | 通过：host `adopt` 依次为 run 5/seq 100 targets `[11,12]`、seq 101 `[]`、seq 102 `[]`、seq 103 `[31,32,33]`；`counts == [2,0,0,3]`、`seq == [100,101,102,103]`、`seq[1] != seq[2]`（101 != 102）、严格递增；`stale_deliveries == 0`；summary `batch1Adopted=4`、`batch1EmptyAdopted=2`；输出见 [s02/pair.log](s02/pair.log)，事件见 [s02/profile.txt.host.events](s02/profile.txt.host.events)、[s02/profile.txt.card.events](s02/profile.txt.card.events) |
| S02 启动前观测与无逐帧请求 | 主控先打开 RESULT 再打开 CTRL；卡端在 START 前发送旧批次 run 4/seq 99；CTRL 仅用于 START/STOP/START/STOP | 启动答复生效前的观测不用于决策；主控逐帧 `recv` 而非逐帧请求；CTRL 请求恰 4 次 | 通过：host 事件顺序 `open_result`→`open_ctrl`→`recv(seq 99)`→`reject_pre_start`→`send(START cmd 0)`；卡端 `generate` 11 次、RESULT `send` 11 次，CTRL `recv`/`reply` 各 4 次（START、STOP、START、STOP，commandId 0–3），host CTRL `send`/`recv` 各 4 次且帧逐字节一致；无逐帧 RESULT 请求；见 [s02/timeline.card.txt](s02/timeline.card.txt)、[s02/timeline.host.txt](s02/timeline.host.txt) |
| 失败、停止与接收超时注入 | 卡端发送业务失败观测（seq 104、`Event.status=1`）、错误来源观测（seq 105、source 2）、接收空闲窗口、STOP 后旧批次（seq 106）、新批次 START 后切换期旧批次（seq 107） | 失败作为业务错误拒绝而非成功空帧；超时必须为 `TIMEOUT` 且不伪造空帧/心跳；STOP 或切换前撤销原批次资格并拒绝旧批次，不分发给观察者 | 通过：host `reject_failure` seq 104（status 1）、`reject_source` seq 105（source 2）、`reject_stale` seq 106/107（run 5）各 1 次；120 ms 短预算 `recv` 返回 `-3` 并记录 `timeout`，卡端在 seq 105 与 STOP 之间无 `generate`（无心跳帧），超时前后无 `adopt`/`observe`；每次 STOP 前依次记录 `revoke` run 5/6（索引早于对应 CTRL STOP send），`revoke` 后无 run 5 观察者分发；summary `failureRejected=1`、`staleRejected=2`、`preStartRejected=1`、`sourceRejected=1`、`seqRejected=0`、`timeoutEvents=1`、`revokes=2`；见 [s02/timeline.host.txt](s02/timeline.host.txt)、[s02/payloads.host.txt](s02/payloads.host.txt) |
| 双本地观察者分发与批次切换 | 每次合格观测采信后分发给两个本地观察者；新批次 run 6 发送 2、0 目标并混入旧批次 seq 107 | 单一 RESULT 接收者接收，应用内分发给两个观察者；无过期批次覆盖，观察者与采信记录一致 | 通过：host `adopt=6`、`observe_a=6`、`observe_b=6`，两个观察者逐帧与 adopt 一致且各 6 次；batch2 采纳 run 6/seq 200 targets `[41,42]` 与 seq 201 `[]`（`batch2Adopted=2`）；观察者仅收到 batch1 run 5 与 batch2 run 6，无 seq 106/107；见 [s02/timeline.host.txt](s02/timeline.host.txt) |
| S05 RESULT 独立重开与 CTRL 持续查询 | 控制线程与结果线程分别独占 CTRL 与 RESULT；结果线程采信 2 条批次一观测后置退出标志并由所有者 close，关闭窗口内控制线程持续 QUERY 至少 3 次，再由结果线程 reopen | 关闭/重开不关闭 CTRL，控制回复均属于各自查询，远端算法不被隐式停止；重开后核对批次恢复接收，无串包；所有者只关闭自身句柄 | 通过：host 事件 `open_ctrl=1`、`close_ctrl=1` 属主线程一致；`open_result=2`、`close_result=2` 属另一属主线程且与 CTRL 属主互异；`close_result`#1 < 关闭窗口内 `query` 事件（窗口内 3 次、总查询 28 次）< `open_result`#2；全部查询回复与 commandId/实例/运行批次关联一致、无 mismatch，关闭窗口回复均为 `RUNNING/run 5`；卡端 `recv`/`reply` 32 次、`starts=2`、`stops=2`，第二通道所有者与 CTRL 所有者互异；关闭窗口内无 STOP 请求（首个 STOP commandId 大于全部窗口查询 commandId）；结果线程重开前无 adopt，重开后 batch1 继续采信（关闭前 2 条 + 重开后 2 条，seq 100–103，缺口 `[1,1,1]`）；见 [s05/timeline.host.txt](s05/timeline.host.txt)、[s05/timeline.card.txt](s05/timeline.card.txt) |
| S05 批次切换与旧批次隔离 | 批次一结束后撤销资格并 STOP/START 批次二；卡端晚到批次一 seq 104–109 与旧批次 seq 900 在批次二期间到达；批次二发送 2、0 目标 | 切换前撤销原批次资格；旧批次不覆盖新批次，过期批次不分发 | 通过：host `revoke` run 5/run 6 均早于对应 STOP send；批次二启动后 `reject_stale` 7 次（晚到 run 5/seq 104–109 与 run 5/seq 900），均在 `activate` run 6 之后且无观察者分发；batch2 采纳 seq 200 `[41,42]`、seq 201 `[]`；卡端生成/发送各 13 次（批一次 10、旧批次 1、批二次 2），发送状态均 0；`stale_deliveries == 0`、summary `staleDeliveries=0`、`observerADeliveries=6`、`observerBDeliveries=6`；见 [s05/timeline.host.txt](s05/timeline.host.txt) |
| 红灯与负对照 | 初始红色夹具把业务失败当作成功空帧；临时副本基线与八类变异 | 初始红与每类变异都被对应断言检出，不仅靠退出码 | 通过：初始红 `check_case T021` 退出 8，`Result.Empty` counts 失败为 `[2,0,0,3,0]`；临时副本基线 `check_exit=0`；八类负对照均 `build_exit=0`、`ctest -N` 单个 T021、`check_exit=8` 且由对应断言检出（详见 [red.log](red.log)） |
| 构建、隔离与验证入口 | `build_pair`、`check_case T021`、`pair S02`/`pair S05`、重复运行、`regress_host`、`build/m38`、`./scripts/verify.sh`、`--self-test` | 场景目标仅公开头/共享库/测试夹具，无 GTest；`libibcs.so` 恰五符号；默认树 21/21；`build/m38` 仅 `T013` 且无场景目标；验证与自测退出 0 | 通过：`build_pair` 0、`check_case T021` 0、`pair S02`/`pair S05` 0、稳定性各 3/3 与 `--repeat until-fail:5` 5/5、`regress_host` 21/21、`build/m38` 仅 `T013` 且 `m38_scenario_target_refs=0`；`verify.log` 51 源文件/9 代码块/21 CTest 全部通过；`self-test.log` 50/50；`libibcs.so` 恰五符号，场景 NEEDED 无 GTest，禁用引用计数 0，受保护路径无差异 |

## 夹具与语义说明

- S02/S05 观测、控制、决策、标记与本地观察者均为测试夹具（R-29），只存在于 `tests/scenarios/result.{hpp,cpp}` 的 Event 载荷与事件记录中，未进入 IBCS 接口或线协议；IBCS 只透传单帧字节。
- S02 `counts` 为初始批次（run 5）全部成功采信观测的目标数列表；失败帧 `Event.status=1` 由主控按业务错误拒绝，不进入 `adopt`/观察者，也不伪造成功空帧。`stale_deliveries` 独立由观察者事件中不在预期合格集合（或位于撤销/非活动窗口）的条目计算，并与 summary 字段及零过期要求交叉核对。
- S05 在批次一重开后、切换前，卡端仍按固定 8 ms 节奏发送完批次一 10 条；host 在重开后采信 2 条后进入批次切换撤销，余下晚到批次一（seq 104–109）与旧批次 seq 900 按旧批次拒绝（`reject_stale` 7 次），未进入观察者；因此 `batch1Adopted=4`、`staleRejected=7`、`batch2StaleRejected=7`（均为批次二活动期间退休批次拒绝），`staleDeliveries=0`。S05 关闭窗口的缺口按 S07 判定：本次重开后 seq 100–103 连续无缺口（`[1,1,1]`），断言只要求重开前后各至少 2 条且严格递增，不假定无丢帧。
- 场景程序只为测试应用创建控制/结果所有者线程（每个句柄单线程独占），不向 IBCS 库加入业务线程、QoS、私有消息头、业务重放或日志接口；`src/`、`include/`、`cmake/`、`scripts/` 未修改。

## 说明与边界

- 本轮未修改 `src/`、`include/`、`cmake/`、版本脚本、`scripts/`、需求、设计规格或实施计划；`docs/requirements/04-trace.md` 未改动。修改范围为 `tests/scenarios/result.{hpp,cpp}`、`tests/scenarios/host.cpp`、`tests/scenarios/card.cpp`、`tests/support/run_pair.py`、根 `CMakeLists.txt`、文档与状态、证据。
- V-05 要求真实主控 + TPU 卡经 PCIe 虚拟网卡持续推送并记录字节数、平均/峰值频率和持续时长；V-08/V-14/V-20 还分别要求双板并发与生命周期、无目标语义及分层职责走查。本证据仅提供主机回环 TCP、模拟结果生产与控制服务预验证，不代表双板、真实算法、PCIe 链路或负载量级已通过。
- 未执行双板链路、真实算法、板端负载/内存/时延测量与 R-25/V-19 四场景门禁；V-05、V-08、V-14、V-20 均保持“未执行”（仅主机预验证）。

## 结论

- T021 主机预验证通过：S02 先打开 RESULT 再 START，正常负载产生 2、0、0、3 个目标且两次成功空集合带不同新序号，失败/错误来源/超时/停止后旧批次/切换期旧批次均按语义拒绝且不分发，无逐帧请求；S05 由控制与结果所有者线程独立关闭重开 RESULT，关闭窗口内 CTRL 持续查询且卡端保持运行，切换批次无跨批次覆盖。`Result.Empty` 断言 `counts == [2,0,0,3]`、`seq[1] != seq[2]`、`stale_deliveries == 0` 通过；初始红灯与八类临时副本负对照均被对应断言检出。
- `build_pair build/host`、`check_case T021`、`pair S02`/`pair S05`（含稳定性与工件运行）、`regress_host` 21/21、`build/m38` 的 `T013`、`./scripts/verify.sh` 与 `--self-test` 均退出 0；`libibcs.so` 仍恰导出五个 C 符号，场景程序无 GTest 依赖，受保护路径无差异。
- 本证据仅覆盖 V-05/V-08/V-14/V-20 的主机预验证片段，四项仍为“未执行”。
