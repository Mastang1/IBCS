# T023 双配置慢消费与背压 · V-10 证据

- 任务：T023（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `7a2f31e11236d79787e6b2811592bc2d646eb0e1`（`T022 主控供数往返`）；工作区含本项修改未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC；环境快照时间约 15:25Z）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `7a2f31e`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀与固定版本校验值、变更源文件与默认/顺序构建产物 SHA-256
- [red.log](red.log)：初始红灯（占位复用 S02 行为、缺少 S07 暂停/压力/策略反馈，`check_case T023` 退出 8，报缺失背压/标记/覆盖/暂停/策略等断言）与 `/tmp/ibcs-t023-negctl` 临时副本基线和八类负对照：基线 `host_build=0 host_check=0 ordered_build=0 ordered_check=0`；八类变异均 `build_exit=0` 且 `check_exit=8` 并由对应断言检出：`latest_pick_oldest`（每轮采信最旧，报 `latest round ... adopted ... is not newest`）、`old_result_rewrites_state`（旧值回写，报 `accepted_seq == sorted(set(accepted_seq))` 与严格递增失败）、`ordered_reuse_duplicate`（顺序模式重复采信，报 `accepted_seq == sorted(set(accepted_seq))` 失败）、`ordered_silent_drop_no_overload`（顺序模式静默丢弃且无过载/暂停/重试，报 `sequential explicit overload feedback missing`、`sequential sent seqs ... != 1..25` 等）、`no_pressure_claim`（载荷降为 32 B 且跳过等待反馈仍继续，报背压/压力标记缺失与 `pressure failed marker exists` 等）、`rpc_missing_reply`（`producerDone` 后查询回复 `REJECTED`，报 `SlowConsumer.Order assertion rpc_missing == 0 failed` 于 host/ordered 两树）、`cross_batch_mix`（seq 7 混入批次 2 且跳过 run 校验，报 `host invalid observation recv count 1 != 0` 与 header 失败）、`timeout_zero_dropped`（CMake 丢弃显式超时 0 定义，`check_case T002` 退出 8 并报 `显式 0 覆盖编译单元构建失败`）；临时副本已恢复并删除
- [green.log](green.log)：`build_pair build/host`、`check_case T023`（默认树 CTest 恰 1 项，约 0.90 s）、`build_pair build/ordered`、`check_case T023 build/ordered`（顺序树仅注册并执行 `T023`，约 0.72 s）、`pair S07`、`pair S07 build/ordered`、带 `--artifacts-dir` 两次运行、两树 `ctest -R '^T023$' --repeat until-fail:5` 各 5/5 通过、`check_case T002`（含 `Config.TimeoutZero`，17.26 s）、`regress_host` 23/23（`T001`–`T023`，`T013` 最后注册）、`build/m38` 仅注册并运行 `T013`（1 项、3.36 s）
- [inspect.log](inspect.log)：`libibcs.so` 恰导出 `ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage` 五符号；`ibcs_scenario_host`/`ibcs_scenario_card` 直接 `NEEDED` 仅 `libibcs.so`、`libstdc++.so.6`、`libgcc_s.so.1`、`libc.so.6`（无 GTest），`ldd` 经 `libibcs.so` 加载依赖前缀 `libzmq.so.5`；场景源禁用引用（GTest/ZeroMQ 头/内部 `src/`/`ibcs_core`）计数 0；默认树 23 项、`build/ordered` 仅 `T023`、`build/m38` 仅 `T013` 且 `m38_scenario_target_refs=0`；顺序树 `build.ninja` 含 `IBCS_RESULT_PREFER_LATEST=0` 定义 20 处而默认树 0 处，缓存策略分别 `0` 与空默认值，缓存目录分别 `build/ordered` 与 `build/host`，场景程序与库摘要均不同；受保护路径相对 HEAD 无差异（Windows 宿主 git）
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `EXIT_CODE=0`（53 个 C/C++ 源文件基础规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、显式构建场景目标、23 个 CTest 全部执行通过）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `EXIT_CODE=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA、工作区状态、差异统计与受保护路径无差异检查
- [s07-default/](s07-default/)：默认树最终 `pair S07 --artifacts-dir` 双端工件——[profile.txt](s07-default/profile.txt)（`case=S07`、`source=1`、`count=25`、`input_bytes=12`、`output_bytes=40`、零时序、`pause_at=-1`、控制请求模板与共享校验向量）、[profile.txt.host.events](s07-default/profile.txt.host.events)（581 行，含共享解码记录）、[profile.txt.card.events](s07-default/profile.txt.card.events)（405 行）、[pair.log](s07-default/pair.log)、`profile.txt.card.ready` 与 `profile.txt.s07.{started,pressure,done,control_done}` 标记及 host/card stdout/stderr 日志
- [s07-ordered/](s07-ordered/)：顺序树最终 `pair S07 --artifacts-dir` 双端工件——[profile.txt](s07-ordered/profile.txt)、[profile.txt.host.events](s07-ordered/profile.txt.host.events)（459 行）、[profile.txt.card.events](s07-ordered/profile.txt.card.events)（330 行）、[pair.log](s07-ordered/pair.log)、就绪与 S07 标记及日志

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| `SlowConsumer.Order` 默认策略与有限批次择新 | 同一批次 run 1 先产生 seq 1–5 小观测（32 B 载荷），再按 seq 升级压力载荷 256 KiB（6–8）、512 KiB（9–12）、1 MiB（13–16）、2 MiB（17–20）、3 MiB（21–25）；主控暂停消费至背压证据与 CTRL 反馈可见后按每轮至多 4 条择新 | 暂停期间不消费；恢复后每轮只采信最新有效观测，旧观测记入 `supersede` 与缺口；最终状态为收到的最新观测、旧值不回写；`accepted_seq == sorted(set(accepted_seq))`、`rpc_missing == 0`；记录缺口、拒绝、等待、内存峰值与 CTRL 延迟 | 通过：本次暂停等待 131 ms、暂停期间 33 次 CTRL 查询（全程 168 次查询）；`accepted_seq=[4, 8, 12, 17, 19, 20, 21, 22, 23, 24, 25]`，严格递增唯一，`superseded=13`、`gaps=14`、`rejections=0`、`rpc_missing=0`；每轮采纳序号等于该轮有效接收最大序号（轮内旧观测均记 `supersede` 且小于采纳值），最终当前序号 25 等于收到最大序号；见 [s07-default/pair.log](s07-default/pair.log)、[s07-default/profile.txt.host.events](s07-default/profile.txt.host.events) |
| 默认策略卡端覆盖与不撤回已提交值 | seq 15 的 1 MiB 发送在暂停背压期间 `ibcsSendMessage` 返回 `TIMEOUT`；卡端应用仅替换尚未提交的待发旧值，记录 `overwrite` | 只覆盖发送超时未提交的旧待发值，旧序号无成功发送记录、不宣称撤回已交给传输层的数据；新序号继续发送并成为最新 | 通过：card `send` seq 15 状态 `-3`（1 次背压命中），`overwrite` 记录旧 seq 15 → 新 seq 16；成功发送序号为 `1..14,16..25`（24 条），生成 25 条，seq 15 无成功发送记录；`done` 记录发送数 24；见 [s07-default/profile.txt.card.events](s07-default/profile.txt.card.events)、[s07-default/card.stdout.log](s07-default/card.stdout.log) |
| 顺序策略不跳过、上游暂停、显式过载反馈与连续交付 | `build/ordered`（`IBCS_RESULT_PREFER_LATEST=0`）运行同一 S07；seq 15 发送超时；卡端暂停生成并重试同一序号；CTRL 回复携带背压/过载/暂停/重试/覆盖计数 | 不覆盖旧待发值；暂停上游并保留已承诺任务归属，重试同一序号；CTRL 显式反馈过载且主控暂停期间可见；恢复后逐条连续接受 `1..25`，零缺口、零拒绝、`accepted_seq == sorted(set(accepted_seq))`、`rpc_missing == 0` | 通过：card `send` seq 15 状态 `-3`；`overload`、`pause_upstream`、`retry` 各 1 次（seq 15），`overwrite=0`；随后 seq 15 重试成功并发送至 25（25/25）；host `accepted_seq=[1..25]` 连续，`gaps=0`、`superseded=0`、`rejections=0`；暂停等待 133 ms、暂停期间 34 次 CTRL 查询（全程 129 次），最终查询回复计数与卡端事件一致；见 [s07-ordered/pair.log](s07-ordered/pair.log)、[s07-ordered/profile.txt.card.events](s07-ordered/profile.txt.card.events) |
| 两种构建策略不同、RPC 完整与 CTRL 延迟 | 默认树与 `build/ordered` 分别显式构建场景目标；主控控制线程在暂停与接收期间并行 QUERY 并在结果结束后发送最终 QUERY 与 STOP；卡端在收到主控控制完成标记后关闭 CTRL | 策略记录与构建 `CMakeCache.txt` 一致且两构建不同；所有控制请求获得匹配回复，`rpc_missing == 0`；记录查询延迟与请求/回复计数 | 通过：默认树 host/card policy=1、`build/ordered` host/card policy=0，均与缓存策略一致；默认树 CTRL 发送 170/接收 170、卡端接收 170/回复 170、查询记录 168，峰值延迟 2682 us、均值 773.0 us；顺序树 131/131/131/131、查询记录 129，峰值延迟 2558 us、均值 764.3 us；两树均 `rpc_missing=0` 且无关联失败；见 [s07-default/pair.log](s07-default/pair.log)、[s07-ordered/pair.log](s07-ordered/pair.log)、[inspect.log](inspect.log) |
| 缺口、拒绝、等待、间隔与内存峰值记录（不虚构跨板帧龄） | 双端事件记录本地单调时间、序号与 VmHWM；主控暂停/恢复记录等待；无跨进程可比采集/消费时钟 | 记录缺口、拒绝、等待/到达间隔、CTRL 延迟与双端内存峰值，不把本地时间伪称为帧龄；不设无依据的达标阈值 | 通过：默认树等待 131 ms、到达间隔最大 43.965 ms/均值 13.811 ms、峰值 RSS host 24252 KiB/card 22344 KiB（VmHWM）；顺序树等待 133 ms、到达间隔最大 40.704 ms/均值 13.550 ms、峰值 RSS host 24280 KiB/card 22428 KiB；`no_cross_board_clock=true`，仅记录本地间隔与序号；见 [s07-default/pair.log](s07-default/pair.log)、[s07-ordered/pair.log](s07-ordered/pair.log) |
| 暂停实效与背压证据 | 压力载荷按序号升级直到发送超时；未触发则写 `pressure_failed` 且不宣称通过；主控等待 `.s07.pressure` 与 CTRL 反馈（默认需背压+覆盖，顺序需背压+过载+暂停）；`.s07.control_done` 确认 STOP 回复已被主控接收后再关闭 | 必须有真实发送超时背压证据与标记，暂停窗口内无不采信观测消费，失败路径不得静默通过；标记与握手只属测试夹具 | 通过：两树均在 seq 15 取得 1 次发送 `TIMEOUT` 并生成压力标记、done 标记与 control_done 标记；默认暂停等待谓词要求覆盖反馈、顺序要求过载与暂停反馈，暂停期间无观测接收记录；见 [inspect.log](inspect.log) 标记清单与 [s07-default/profile.txt.host.events](s07-default/profile.txt.host.events) |
| `IBCS_DEFAULT_TIMEOUT_MS` 显式 0 与配置策略（T002） | `tests/contract/config.py` 新增仅 `-DIBCS_DEFAULT_TIMEOUT_MS=0` 的独立 CMake 构建检查；并保留既有默认/覆盖矩阵、显式双零编译单元 `Config.ZeroOverride` 与覆盖构建 | 显式 0 不被当作空值丢弃，CMake 缓存保留 `0` 并传播到 6 个产品编译单元，策略缓存仍为空默认且不误建双零覆盖目标；C11/C++17 与两种覆盖方式默认值与零覆盖一致 | 通过：`check_case T002` 退出 0，输出 `CASE Config.TimeoutZero: 仅显式 IBCS_DEFAULT_TIMEOUT_MS=0 保留并传播到 6 个产品编译单元，策略仍为默认值`；既有 `Config.Defaults`、`Config.Matrix`（36 组）、`Config.Expressions`、`Config.Reject`、`Config.MissingHeader`、`Config.ZeroOverride`、`Config.CMakeOverride` 均保持通过；见 [green.log](green.log) |
| 红灯、负对照与断言检出 | 初始占位复用 S02 行为；`/tmp/ibcs-t023-negctl` 临时副本基线与八类变异 | 初始红与每类变异由对应断言检出而非构建/路径错误；基线默认树与顺序树均退出 0 | 通过：初始红灯 `check_case T023` 退出 8，缺少 S07 策略/背压/暂停/标记等断言失败；基线 `host_check=0 ordered_check=0`；八类变异均构建成功且对应检查退出 8，详见 [red.log](red.log) |
| 构建、隔离与验证入口 | `build_pair`、`check_case T023`、`pair S07`、重复运行、`regress_host`、`build/m38`、`./scripts/verify.sh`、`--self-test` | 场景程序仅公开头/共享库/测试夹具，无 GTest；`libibcs.so` 恰五符号；默认树 23/23；`build/ordered` 仅 `T023`；`build/m38` 仅 `T013` 且无场景目标；验证与自测退出 0 | 通过：`green.log` 全部 `EXIT_CODE=0`（默认与顺序 `check_case T023`、`pair S07` 两构建、稳定性各 5/5、`regress_host` 23/23、`build/m38` 的 `T013`）；`verify.log`/`self-test.log` 退出 0；`inspect.log` 恰五符号、NEEDED 无 GTest、禁用引用 0、`ordered_policy_defs=20`/`host_policy_zero_defs=0`、二进制摘要不同、`m38_scenario_target_refs=0`、受保护路径无差异 |

## 夹具与语义说明

- S07 观测、控制、策略、标记与计数器均为测试夹具（R-29），只存在于 `tests/scenarios/result.{hpp,cpp}` 的 Event 载荷与事件记录中，未进入 IBCS 接口或线协议；IBCS 仅透传单帧字节，库不读取 `IBCS_RESULT_PREFER_LATEST` 或 `IBCS_DEFAULT_TIMEOUT_MS`。场景程序只包含公开头并链接共享库 `ibcs`，不依赖 GTest、内部头或直接链接 ZeroMQ。
- S07 观测业务载荷为 8 字节头（版本 2、标志 0、保留 0、目标数 1）加网络序目标 `1000+seq`，后接确定性填充字节 `(seq + offset) & 0xFF`；载荷大小 1–5 为 32 B，6–8 为 256 KiB，9–12 为 512 KiB，13–16 为 1 MiB，17–20 为 2 MiB，21–25 为 3 MiB。主控逐字节校验长度、目标与填充并据此判定拒绝；事件日志只保存小 meta 与长度，不把 MiB 级帧十六进制写入工件。
- 卡端与主控各有两个独占所有者线程：卡端分别持有 RESULT `STREAM_TX` 与 CTRL `RPC_SERVER`，主控分别持有 RESULT `STREAM_RX` 与 CTRL `RPC_CLIENT`；通道关闭由打开者执行，未新增库内线程或运行时 QoS。S07 控制请求复用 12 字节公共请求编码，应答为 112 字节载荷（8 字节头加 13 个网络序 u64：命令号、实例、批次、查询计数、背压、过载、上游暂停、覆盖、重试、生成、发送、最后序号、峰值 RSS）。
- 阶段标记（`<profile>.s07.started/pressure/pressure_failed/done/control_done`）与 `.card.ready` 仅用于两测试进程同步；`.s07.control_done` 让卡端控制线程在主机确认收到最终 STOP 回复后再关闭 CTRL，避免测试进程退出与尾条回复竞争（仅夹具清理，不代表产品关闭送达保证）。超时、等待与内存常量只用于夹具时限与记录，不构成产品阈值或达标值。
- 默认策略逻辑：暂停消费等待压力与覆盖反馈；恢复后每轮至多接收 4 条（首条等待 200 ms、轮内等待间隔 3 ms），在轮内校验实例/批次/来源/序号/状态/载荷，拒绝旧序号与重复序号，只采信最大有效序号并将其他有效旧观测记 `supersede`；卡端仅在发送超时未提交时覆盖待发值，已成功入队的数据不撤回。
- 顺序策略逻辑：主控不跳过、不重排，对收到的每条有效观测按连续序号采信并记录缺口上报；卡端发送超时后不覆盖、不推进生成，暂停上游并重试同一序号同一帧，同时在 CTRL 回复中显式报告背压、过载、暂停与重试计数。两种策略均不承诺断线补发，`rpc_missing == 0` 表示控制 RPC 请求与匹配回复完整。
- 初始红灯复用了 S02 夹具行为（缺少 S07 策略、暂停、压力与过载反馈），构建成功但 `check_case T023` 退出 8 并由 S07 断言检出；随后实现 S07 夹具与驱动断言。测试夹具发现并处理了卡端早退导致最终 STOP 回复丢失的夹具竞争，未修改产品代码。

## 说明与边界

- 本轮未修改 `src/`、`include/`、`cmake/`、`scripts/`、版本脚本、需求、设计规格、实施计划或追溯矩阵；`docs/requirements/04-trace.md` 未改动。修改范围为 `tests/scenarios/result.{hpp,cpp}`、`tests/scenarios/host.cpp`、`tests/scenarios/card.cpp`、`tests/support/run_pair.py`、`tests/contract/config.py`、根 `CMakeLists.txt`、文档与状态、证据。
- V-10 要求暂停消费并记录内存峰值与超时、容量与越界边界；本证据提供 S07 暂停慢消费、缺口语义、内存峰值与超时等待的主机预验证片段，入站 M+1、容量与句柄边界另有 T013/T010 等片段，未测量板端内存/背压定值。
- V-13 要求同一批次产生 1 至 5 后恢复消费、默认可跳过旧观测且已可见更新值不得被旧值覆盖、顺序配置校验已接收序列与过载反馈、两种构建均核对 RPC 无误跳并记录缺口、内存与等待；本证据仅覆盖主机回环 TCP、测试夹具模拟双进程预验证。
- V-21 要求默认版与宏覆盖版的实际生效消息上限、高水位、等待默认值与 RESULT 策略及非法值拒绝、显式 0 与五函数声明不变；本证据覆盖 `IBCS_RESULT_PREFER_LATEST=0` 顺序树的策略记录/构建定义及 T002 的显式 `IBCS_DEFAULT_TIMEOUT_MS=0` 独立检查，未执行板端配置测量。
- 本证据不代表双板、真实算法、PCIe 虚拟网卡、业务负载量级、允许帧龄/内存/控制时延阈值或 R-25/V-19 门禁已通过；未建立跨板可比时钟，未把本地时间相减当作帧龄，也未虚构任何达标值。

## 结论

- T023 主机预验证通过：S07 在默认树（策略 1）下暂停消费至真实发送超时背压与 CTRL 覆盖反馈后按有限批次择新，保留最新状态、跳过旧观测并记录缺口/覆盖/拒绝，旧结果不回写当前状态；`build/ordered` 顺序树（策略 0）不覆盖、暂停上游、重试同一任务并经 CTRL 回复显式反馈过载，连续接受 `1..25` 且无静默丢失。两种构建策略记录不同、RPC 均完整（`rpc_missing == 0`）、`accepted_seq == sorted(set(accepted_seq))`，并记录等待、CTRL 延迟与双端 VmHWM 内存；`Config.TimeoutZero` 验证显式超时 0 在 CMake 缓存与产品编译定义中保留。
- `build_pair`、`check_case T023`（默认树与 `build/ordered`）、`pair S07` 两构建、稳定性重复、`check_case T002`、`regress_host` 23/23、`build/m38` 的 `T013`、`./scripts/verify.sh` 与 `--self-test` 均退出 0；`libibcs.so` 仍恰导出五个 C 符号，场景程序无 GTest 依赖，受保护路径无差异。
- 本证据仅覆盖 V-10/V-13/V-21 的主机预验证片段，三项仍为“未执行”。
