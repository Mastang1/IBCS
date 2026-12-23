# T019 单次定位及取帧反例 · V-04 证据

- 任务：T019（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `94e3b4ae707228cd47e52a440b6d27bdb009047b`；工作区含本项新增与修改未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC；原件时间戳约 13:38–13:40Z）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `94e3b4a`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀与固定版本校验值、变更/未变源文件与构建产物 SHA-256、`libibcs.so` 五符号导出、场景程序直接 `NEEDED` 与 `ldd`、场景源文件包含与编译命令扫描
- [red.log](red.log)：初始 TDD 红灯（仅按到达次序/忽略触发边界的卡端选择误收缓存 81，`check_case T019` 失败）与 `/tmp/ibcs-t019-negctl` 临时副本基线和三类负对照。基线副本通过（`baseline_build_exit=0`、`baseline_check_case_exit=0`）；三类变异均构建成功（`mutation_build_exit=0`）且 `check_case T019` 退出 8：`arrival_only`（卡端按到达次序/忽略采集时基边界，缓存 81 被误选，78 条断言失败）、`reuse_old_pose`（主控在拒绝与空集合时沿用旧位姿，9 条断言失败，B 沿用 A 的 `[201,202]` 被 `Locate.Trigger` 断言检出）、`ignore_artifact_switch`（主控跳过工件切换校验，2 条断言失败，采纳旧工件回复 `[801,802]` 被检出）；临时副本与临时脚本已删除
- [green.log](green.log)：`build_pair build/host` 退出 0；`check_case T019` 退出 0（CTest 1 项，约 0.20 s）；`pair S01` 退出 0；带 `--artifacts-dir` 的 `pair S01` 退出 0；`ctest -R '^T019$' --repeat until-fail:5` 5/5 通过（约 0.78 s）；`regress_host` 19/19 通过（`T001`–`T019`，约 38.8 s）；`build/m38` 仅注册并运行 `T013`（1 项 CTest 通过，约 3.4 s）且 `m38_scenario_target_refs=0`
- [inspect.log](inspect.log)：`libibcs.so` 恰导出 `ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage` 五符号；`ibcs_scenario_host`/`ibcs_scenario_card` 直接 `NEEDED` 仅 `libibcs.so`、`libstdc++.so.6`、`libgcc_s.so.1`、`libc.so.6`（无 GTest），编译命令仅 `-I.../include`（公开头）且链接 `libibcs.so`；场景源码不含内部头/GTest/ZeroMQ 引用；默认树 CTest 19 项（`T001`–`T019`，CTest 列表中 `T013` 位于最后），`build/m38` 仅 `T013` 且 `build.ninja` 无场景目标；受保护路径（`include`、`src`、`cmake`、需求、设计规格、实施计划、`scripts`）相对 HEAD 无差异（`protected_diff_exit=0`）；S01 原件清单、PROFILE、事件计数与关键事件行
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（47 个 C/C++ 源文件基础规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、显式构建场景目标、CTest 19 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA、工作区状态、差异统计与受保护路径无差异检查
- [s01/](s01/)：最终 `pair S01 --artifacts-dir` 运行的双端工件——[profile.txt](s01/profile.txt)（案例/源/次数/输入输出字节/间隔/处理时长/暂停点/12 字节请求模板与共享校验向量）、[profile.txt.host.events](s01/profile.txt.host.events)、[profile.txt.card.events](s01/profile.txt.card.events)、`profile.txt.card.ready`、host/card stdout/stderr 日志

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| `Locate.Trigger` A/B 关键断言（V-04 主机预验证片段） | 主控经 JOB 依次发送 13 个操作；A（操作号 `0x4C4F4341`，策略要求新采集）注入触发前缓存帧 81（捕获 tick 10）与触发后合格流帧 82，B（操作号 `0x4C4F4342`）触发新采帧 83 且目标集合为空 | `a.op != b.op and b.targets == [] and b.ok`；A 有目标、B 成功空集合且不沿用 A 位姿；`stale_only.status == UNAVAILABLE`；业务拒绝时 `call` 仍为 `OK` | 通过：A `op=0x4c4f4341`、状态 `OK`、采纳目标 `[201,202]`、观测 82；B `op=0x4c4f4342`、状态 `OK`、`ok=true`、目标 `[]`、观测 83；双端事件与决策一致，`a.op != b.op` 且 B 决策目标为空（未沿用 A 的 `[201,202]`）；`stale_only` 状态 `UNAVAILABLE`、`ok=false`、目标 `[]`；见 [green.log](green.log)、[s01/profile.txt.card.events](s01/profile.txt.card.events)、[s01/profile.txt.host.events](s01/profile.txt.host.events) |
| 四种卡端注入与采集时基/可靠标记核对（V-23 候选对照） | 同一卡端采集时钟：缓存帧 81 `capture_tick=10`；每请求记录触发边界 `trigger_tick`，缓存推理故意延迟到触发后完成（`inference_tick > trigger_tick` 且事件顺序在触发之后）；流帧 82/84/…/90 与触发新采帧 82–90 均记录同一时钟捕获 tick；触发新采带可靠标记 `triggerMarker=请求操作号`；仅缓存、触发后流帧、触发新采、无合格帧四种模式 | 要求新采集时仅接受 `capture_tick >= trigger_tick` 的合格观测；缓存 81 的推理完成时间/到达次序不能使其冒充新采；仅缓存（`stale_only`）与无合格帧返回 `UNAVAILABLE`；触发新采帧标记等于 B 操作号；`ALLOW_HISTORY` 分支单列有效域候选 | 通过：A 触发 tick 11、缓存推理 tick 12、流帧 82 捕获 tick 13，A 选 82 而非 81；缓存 81 被 `PRE_TRIGGER` 拒绝；`stale_only` 触发 tick 23、缓存推理 tick 24，仍拒绝 81 并返回 `UNAVAILABLE`；`no_qualified` 无候选返回 `UNAVAILABLE`；B 触发新采帧 83 `capture_tick=17 > trigger=15`、标记 `0x4c4f4342` 等于 B 操作号、目标 `[]`；`history_candidate` 策略 `ALLOW_HISTORY` 且 `validForHistory=true` 时接受缓存 81（捕获 tick 10 < 触发 tick 43）得到 `[8101]`，输出 `candidate_only=true status=pending`；见 [green.log](green.log)、[inspect.log](inspect.log)、[s01/profile.txt.card.events](s01/profile.txt.card.events) |
| 工件切换、模型未就绪与推理失败（禁止沿用旧位姿） | 预置非空位姿后：工件从 1 切到 2 发请求（回复工件 2），调用返回后主控切到当前工件 3 再判定；模型未就绪注入；推理失败帧 88（`inference_ok=0`）；无合格帧注入 | 工件切换时回复属于请求操作但当前工件已切换，主控拒绝且清空旧位姿；模型未就绪与推理失败分别编码为不同业务状态、`call` 状态仍为 `OK`、不采纳且清空旧位姿；`stale_only`/`no_qualified` 同样清空旧位姿 | 通过：工件事件 `1→2`（发送前）与 `2→3`（接收后、判定前），判定记录 `request_artifact=2`、`current_artifact=3`、`reply_artifact=2`、原因 `ARTIFACT_SWITCH`、`adopt=false`、位姿 `[]`；模型未就绪状态 `MODEL_NOT_READY`、推理失败状态 `INFERENCE_FAILED`，`call` 通信状态均为 0（`OK`），`adopt=false`、位姿 `[]`（此前种子位姿 `[401,402]`/`[501,502]`/`[601,602]`/`[701,702]` 均被清空）；见 [green.log](green.log)、[s01/profile.txt.host.events](s01/profile.txt.host.events) |
| 红灯与负对照 | 初始卡端仅按到达次序/忽略触发边界选择；临时副本三类变异：`arrival_only`、`reuse_old_pose`、`ignore_artifact_switch` | 初始红与三类负对照均须被对应断言检出；基线副本通过；场景程序与产品源码不改 | 通过：初始红 `check_case T019` 失败（164 条失败行，含 A/B 误选 81、`stale_only` 误返回 OK）；临时副本基线 `check_case T019` 退出 0；三类负对照构建退出 0 且 `check_case T019` 退出 8（分别 78/9/2 条失败行），其中 `arrival_only` 被选择/回复/决策与 `Locate.Trigger` 断言检出，`reuse_old_pose` 被 B 沿用 A 位姿 `[201,202]` 与失败位姿断言检出，`ignore_artifact_switch` 被采纳 `[801,802]` 断言检出；见 [red.log](red.log) |
| 构建、隔离与验证入口 | `build_pair build/host && check_case T019`；`pair S01`；重复运行；`regress_host`；`build/m38`；`./scripts/verify.sh` 与 `--self-test` | 场景目标仅公开头/共享库，无 GTest；`libibcs.so` 仍恰五符号；默认树 19/19；`build/m38` 仅 `T013` 且无场景目标；验证与自测退出 0 | 通过：`build_pair`、`check_case T019`、`pair S01`、重复 5/5、产物运行、`regress_host` 19/19、`build/m38` 仅 `T013`（内部 7/7）、`verify.sh`（47 源文件、19 CTest）与 `--self-test`（50/50）均退出 0；`libibcs.so` 恰五符号，场景直接 `NEEDED` 无 GTest，受保护路径无差异；见 [green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log)、[inspect.log](inspect.log) |

## 采集时基、标记与有效域说明

- 卡端测试夹具使用一个共享逻辑采集时钟：缓存帧 81 捕获于 tick 10；每个请求触发边界、缓存推理完成、新观测捕获与推理完成依次推进同一时钟。缓存 81 每次注入均在触发之后记录推理完成事件（事件顺序与 `time_ns` 均在触发之后，`inference_tick > trigger_tick`），因此只按到达次序或推理完成时间选择会误收 81；卡端与实际驱动均以 `capture_tick >= trigger_tick`（及历史有效域标记）筛选。
- 触发新采观测携带可靠标记 `trigger_marker = 请求操作号`；驱动核对采集/推理/拒绝/选择/回复/判定各记录中的 tick、标记、帧号与业务状态一致，并核对回复与请求的操作号、序号、实例、批次、来源相同。
- `ALLOW_HISTORY` 分支仅作为 V-23 候选对照：夹具有效域条件为 `policy=ALLOW_HISTORY`、工件一致且观测带 `validForHistory` 标记；未引入或推定任何产品帧龄阈值，也不代表 R-30 或取帧要求已获批。
- S01 业务载荷、时钟、标记与事件均仅存在于测试夹具 `tests/scenarios/locate.{hpp,cpp}` 及 `run_pair.py`，不进入 IBCS 接口或线协议（R-29）；场景程序仅包含公开头并链接 `libibcs.so`，不依赖 GTest、cppzmq、内部头或 `ibcs_core`。

## 说明与边界

- 本轮未修改 `src/`、`include/`、`cmake/`、版本脚本、`scripts/`、需求、设计规格或实施计划；`docs/requirements/04-trace.md` 未改动。修改范围为 `tests/scenarios/locate.{hpp,cpp}`、`tests/scenarios/host.cpp`、`tests/scenarios/card.cpp`、`tests/support/run_pair.py`、根 `CMakeLists.txt`、文档与状态、证据。
- V-04 要求真实主控 + TPU 卡经 PCIe 虚拟网卡的单次定位实测，含业务量级与四场景门禁；本证据仅为主机环回 TCP、模拟卡端采集/推理管线与 13 步脚本化请求的预验证，不替代双板与真实算法条件。V-04 保持“未执行”。
- V-23 为采集条件评审（R-30 候选）；本证据提供四种注入对照与 `ALLOW_HISTORY` 候选分支，不改变 V-23“待评审”状态，不推定取帧要求已获批。
- 主机证据不代表双板通信性能、内存或 R-25/V-19 四场景门禁通过。

## 结论

- T019 主机预验证通过：S01 单次定位以同一采集时基与可靠触发标记核对触发前缓存帧 81（延迟推理）、触发后合格流帧、触发新采与无合格帧；A 有目标 `[201,202]`（选 82 而非 81）、B 成功空集合且不沿用 A 位姿（触发新采 83、标记等于 B 操作号）、`stale_only.status == UNAVAILABLE`；工件切换、模型未就绪与推理失败均以 `call` 状态 `OK` 返回业务结果且清空旧位姿；允许历史观测分支单列为 V-23 候选对照。初始红灯与临时副本三类负对照均被对应断言检出；`check_case T019`、`pair S01`、重复运行、`regress_host` 19/19、`build/m38` 的 `T013`、`./scripts/verify.sh` 与 `--self-test` 均通过；`libibcs.so` 仍恰导出五个 C 符号，场景程序无 GTest 依赖，产品源码未修改。
- 本证据仅覆盖 V-04/V-23 的主机预验证片段，V-04 仍为“未执行”，V-23 仍为“待评审”。
