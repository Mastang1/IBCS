# T022 主控供数往返 · V-03 证据

- 任务：T022（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `bda0aa2cf51c11beecaa6781351effbacb41d277`（`T021 连续观测与有效空结果`）；工作区含本项新增与修改未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC；原件时间戳约 14:41–14:53Z）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `bda0aa2`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀与固定版本校验值、变更/新增源文件与构建产物 SHA-256
- [red.log](red.log)：初始 TDD 红灯（反向占位实现返回原输入，`check_case T022` 退出 8，`Binary.Reverse` 断言 `reply.data == bytes.fromhex("42 FF 00 41") and reply.op == request.op` 失败，data 为 `4100ff42`）与 `/tmp/ibcs-t022-negctl3` 临时副本基线与八类负对照：基线 `baseline build_exit=0 check_exit=0`；八类变异 `build_exit=0` 且 `check_exit=8`：`accept_length_mismatch`（移除声明长度/上限校验并继续计算，非法帧被执行为 execute）、`string_read`（按首个 `00` 截断计算）、`compute_invalid_dims`（零维度/相乘溢出/超限仍计算并回成功）、`empty_returns_ok`（空输入回成功空段而非约定拒绝）、`reuse_old_response`（不同长度请求复用旧响应）、`truncate_output`（反转输出截断少 1 字节）、`overwrite_sentinel`（`callChannel` 在 `TOO_SMALL` 时改写调用方接收区哨兵）、`cyclic_wrong_order`（逆序循环改为正序循环）；临时副本已恢复并删除
- [green.log](green.log)：`build_pair build/host && check_case T022` 退出 0（CTest `T022` 注册且恰执行 1 项，约 0.18–0.23 s，输出 `Binary.Reverse` 等断言）；`pair S04` 退出 0；带 `--artifacts-dir` 工件运行退出 0；`pair S04` 稳定性重复 3 次均退出 0；`ctest -R '^T022$' --repeat until-fail:5` 5/5 通过；`regress_host` 22/22 通过（`T001`–`T022`，`T013` 最后注册）；`build/m38` 重新配置构建后仅注册并运行 `T013`（7/7、CTest 1 项）且 `m38_scenario_target_refs=0`
- [inspect.log](inspect.log)：`libibcs.so` 恰导出 `ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage` 五符号；`ibcs_scenario_host`/`ibcs_scenario_card` 直接 `NEEDED` 仅 `libibcs.so`、`libstdc++.so.6`、`libgcc_s.so.1`、`libc.so.6`（无 GTest），`ldd` 经 `libibcs.so` 加载依赖前缀 `libzmq.so.5`；场景源禁用引用（GTest/ZeroMQ 头/内部 `src/`/`libzmq`）计数 0；默认树 CTest 22 项（`T001`–`T022` 与 `T013`）；`build/m38` 仅 `T013` 且 `build.ninja` 无场景目标或以 `binary.cpp` 引用；受保护路径相对 HEAD 无差异（Windows 宿主 git）；S04 原件清单、事件计数（host 68 行、card 66 行）
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与退出 0（53 个 C/C++ 源文件基础规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、显式构建场景目标、CTest 22 个用例全部执行并通过）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与退出 0（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA、工作区状态、差异统计与受保护路径无差异检查
- [s04/](s04/)：最终 `pair S04 --artifacts-dir` 双端工件——[profile.txt](s04/profile.txt)（`case=S04`、`source=1`、`count=19`、`input_bytes=4`、`output_bytes=10`、零时序、`pause_at=-1`、载荷 `4100ff42` 与共享校验向量）、[profile.txt.host.events](s04/profile.txt.host.events)（68 行，含 6 条共享解码记录）、[profile.txt.card.events](s04/profile.txt.card.events)（66 行）、[pair.log](s04/pair.log)、`profile.txt.card.ready` 与 host/card stdout/stderr 日志

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| `Binary.Reverse` 核心向量与长度/关联 | 主控 `ibcsCallChannel` 发送 `41 00 FF 42`；Event 头 46 字节，data_len=4，整帧 50 字节，数据段 4 字节 | 卡端完整反转数据段输出 `42 FF 00 41`，整帧 50 字节；`reply.data == bytes.fromhex("42 FF 00 41")` 且 `reply.op == request.op`，实例/批次/来源/序号原样关联；不得按字符串在 `00` 截断 | 通过：seq 1 请求帧 50 字节、data_len 4，host recv 与 decision 数据 `42ff0041`、`reply_op=0x42524556`、`request_op=0x42524556`；card execute 数据 `42ff0041`、reply 帧 50 字节、status 0（见 [s04/pair.log](s04/pair.log)、[s04/profile.txt.host.events](s04/profile.txt.host.events)、[s04/profile.txt.card.events](s04/profile.txt.card.events)） |
| 空数据段约定 | seq 5 反向空段（帧 46 字节）；seq 15 循环元数据后空输入（帧 62 字节） | 本夹具约定空输入为非法：回带任务号业务拒绝 `REJECTED`（`Event.status=1`，空数据），卡端记录 `EMPTY_INPUT`(4) 且不得 execute | 通过：seq 5/15 host decision status=1、recv 46 字节空数据；card 记录 reject status=4、seq/op 原样关联并回 REJECTED；execute seq 列表不含 5/15；空输入约定在 `binary.hpp` 与 `binary.cpp` 注释及本证据明确为拒绝 |
| 容量相等与比所需容量少 1 | seq 1/2/4/12/20 回复容量等于所需长度；seq 3 主控回复容量 49 对所需 50（预填 `0xA5` 哨兵）；seq 11 卡端接收容量 49 对整帧 50（预填哨兵） | 等长成功；容量少 1 分别返回 `IBCS_TOO_SMALL`、准确所需长度 50、哨兵全部不变且不可重取；卡端接收不足回约定无任务号通用拒绝，随后通道仍可用 | 通过：seq 1/2/4/12/20 decision OK（长度 50/48/49/49/48）；seq 3 host status -4、recv len 50、哨兵不变、decision=3（`REPLY_TOO_SMALL`），不重取旧回复且 seq 4 新向量 `302010` 成功；seq 11 card recv status -4、actualLen 50、哨兵不变、reject 10 并回通用拒绝 `GENERIC_REJECT`（op=0、seq=0、46 字节），seq 12 `7f007e` 成功恢复；seq 13 余量容量 64 对 56，尾部 8 字节哨兵不变 |
| 本地最大输入大 1（M+1） | seq 19 主控构造整帧 `M+1` = 4194305 字节（默认 M=4194304）的合法 Event 形状探测帧，预填 50 字节回复区哨兵 | 本地 `LIMIT`（-5），不提交、不进入计算，长度 0、哨兵不变；卡端事件无该请求；随后 seq 20 正常 | 通过：host send len 4194305、status -5、frame_hex 为空（不归档超大帧）；recv len 0、decision=4（`LOCAL_LIMIT`）；card 事件无 seq 19 且无 4194305 字节记录；seq 20 `6655` 成功（见 [s04/profile.txt.host.events](s04/profile.txt.host.events)、[s04/profile.txt.card.events](s04/profile.txt.card.events)） |
| 非法头、截断、长度混淆与通用拒绝 | seq 6 截短为 45 字节短头；seq 7 声明长度比剩余大 1；seq 8 声明 `0xFFFFFFFF`；seq 9 声明 `0xFFFFFFD6`（46+该值在 32 位回绕）；seq 10 未知操作 `0x42444144` | 短头无法取得任务号回无任务号通用拒绝（op=0、seq=0）；声明长度不符/溢出/回绕与未知操作回带任务号业务拒绝；全部不得 execute | 通过：seq 6 generic status=2、op=0、seq=0、reject `HEADER_TOO_SHORT`(1)；seq 7–9 reject `LENGTH_INVALID`(2)，reply 回显 op=`0x42524556`、原 seq；seq 10 reject `UNKNOWN_OP`(9)，reply 回显 op=`0x42444144`、seq 10；以上均无 execute（见 card 事件与 host decision status 2/1） |
| 维度相乘边界与超限不计算 | seq 16 行=0；seq 17 行=列=元素字节=`0xFFFFFFFF`（乘积上溢）；seq 18 行=列=4096、元素=1024（目标 16 GiB 超上限）；均带非空输入 | 先校验维度非零、64 位相乘不溢出且目标不超过帧内最大载荷；失败回业务拒绝且不进入算法计算 | 通过：seq 16 reject `ZERO_DIM`(6)、seq 17 `DIM_OVERFLOW`(7)、seq 18 `DIM_TOO_LARGE`(8)，均回带任务号 REJECTED（status=1、46 字节空数据），execute seq 列表不含 16–18 |
| 非等长逆序循环已知算法与主控独立重算 | seq 13 输入 `41 00 FF 42`（4 字节），元数据行 2、列 5、元素 1 字节（目标 10）；seq 14 输入 `01 02 03 04 05`（5 字节），行 3、列 1、元素 1（目标 3） | 非空输入按逆序循环取字节直到目标长度；主控按索引独立重算并核对；输出长度与内容逐字节一致 | 通过：seq 13 输出 `42ff004142ff004142ff`（10 字节）、reply 帧 56 字节；seq 14 输出 `050403`（3 字节）、reply 帧 49 字节；host decision 与 card execute/reply 数据一致；主控 `hostExpectedOutput` 使用 `j % N` 索引公式独立计算，卡端使用逆序外循环填充 |
| 合法请求后不同长度向量不复用旧响应 | 顺序 seq 1（4 字节）→ seq 2（2 字节 `AA 00`）；seq 3 容量不足 → seq 4（3 字节）；seq 19 超限 → seq 20（2 字节） | 每次回复对应当前请求的长度与内容，不得复用先前响应 | 通过：seq 1 `42ff0041`（50 字节）、seq 2 `00aa`（48 字节）、seq 4 `302010`（49 字节）、seq 12 `7f007e`（49 字节）、seq 20 `6655`（48 字节）；host 断言 seq 2 数据不同且长度 48，card execute seq 列表为 `[1,2,3,4,12,13,14,20]` |
| 红灯、负对照与断言检出 | 初始占位算法；临时副本基线与八类变异 | 初始红由行为缺失导致且 `Binary.Reverse` 断言失败；基线退出 0；每类变异构建成功且 `check_case T022` 退出 8 并命中对应断言 | 通过：初始红 `check_exit=8`，`Binary.Reverse` 报 data `4100ff42`；基线 `check_exit=0`；八类负对照（见 [red.log](red.log)）均 `build_exit=0`、`check_exit=8`：接受长度不符→操作序列/非法帧 execute 检出；按零截断→host recv/决策与 `Binary.Reverse` 检出；非法/超限维度计算→操作序列 execute 检出；空段成功→操作序列与空段约定检出；复用旧响应→host step 2 send/recv/决策检出；输出截断→host recv/决策与 `Binary.Reverse` 检出；覆盖哨兵→host step 3 decision 5 != 3 与 `reply capacity one less` 检出；循环正序→host step 13/14 与 card execute/reply 检出 |
| 构建、隔离与验证入口 | `build_pair`、`check_case T022`、`pair S04`、重复运行、`regress_host`、`build/m38`、`./scripts/verify.sh`、`--self-test` | 场景目标仅公开头/共享库/测试夹具，无 GTest；`libibcs.so` 恰五符号；默认树 22/22；`build/m38` 仅 `T013` 且无场景目标；验证与自测退出 0 | 通过：`build_pair` 0、`check_case T022` 0、`pair S04` 0、稳定性 3/3 与 `--repeat until-fail:5` 5/5、`regress_host` 22/22、`build/m38` 仅 `T013` 7/7 且 `m38_scenario_target_refs=0`；`verify.log` 53 源文件/9 代码块/22 CTest 全部通过；`self-test.log` 50/50；`libibcs.so` 恰五符号，场景 NEEDED 无 GTest，禁用引用 0，受保护路径无差异 |

## 夹具与语义说明

- S04 的请求/应答、维度元数据、业务状态与拒绝原因均为测试夹具（R-29），只存在于 `tests/scenarios/binary.{hpp,cpp}` 的 Event 帧与事件记录中，未进入 IBCS 接口或线协议；IBCS 仅透传单帧字节。Event 头为固定 46 字节网络序元数据，`data_len` 等于剩余字节；`wire.{hpp,cpp}` 的 `decodeHeader`/`validateEventFrame` 为测试夹具辅助，先校验最小头长，再校验声明长度等于剩余并经 64 位算术确认 `46 + data_len` 不溢出且不超过 M。
- 业务协议：`op=0x42524556` 为反向操作，`Event.data` 为原始张量字节，空输入按约定拒绝 `EMPTY_INPUT`；`op=0x42435943` 为逆序循环非等长操作，`Event.data` 为 16 字节应用元数据（版本 1、保留 3 字节、行、列、元素字节数，网络序 u32）加非空输入张量，目标长度 `rows * cols * elementBytes` 在计算前做零维度、溢出与最大载荷校验；空输入同样拒绝 `EMPTY_INPUT`；未知操作返回业务拒绝。成功回复为 `Event.status=0` 并原样回显 op/instance/run/source/seq 与输出字节。
- 拒绝语义：非法请求（空输入、未知操作、声明长度不符/溢出/回绕、维度为零/溢出/超限）返回带任务号的业务拒绝 `REJECTED`（`Event.status=1`，空数据，调用方 `call` 仍为 `OK`）；无法取得内容时（短头不足 46 字节或卡端接收区容量不足 `TOO_SMALL` 已丢弃请求）返回双方预先约定的无任务号通用拒绝 `GENERIC_REJECT`（`Event.status=2`，op=0、seq=0、空数据），发起方凭唯一在途请求关联，随后通道继续可用。
- 容量与哨兵：主控回复区在 `TOO_SMALL` 与本地 `LIMIT` 时全部预填哨兵字节并由 host 逐字节验证不变；回复容量大于实际长度时仅写入实际长度，尾部哨兵保持不变；卡端接收容量少 1 时 `actualLen` 为完整所需长度且接收区哨兵不变，随后发送通用拒绝；本地 M+1 主控缓冲为 4194305 字节的合法 Event 形状帧，事件日志仅记录长度与状态（不归档超大十六进制帧）。
- 场景程序只为测试应用打开 JOB RPC 通道（主控 `RPC_CLIENT`、卡端 `RPC_SERVER`），单线程顺序操作并在退出前关闭；不向 IBCS 库加入业务线程、QoS、私有消息头、业务重放或日志接口；`src/`、`include/`、`cmake/`、`scripts/` 未修改。

## 说明与边界

- 本轮未修改 `src/`、`include/`、`cmake/`、版本脚本、`scripts/`、需求、设计规格或实施计划；`docs/requirements/04-trace.md` 未改动。修改范围为 `tests/scenarios/binary.{hpp,cpp}`、`tests/scenarios/host.cpp`、`tests/scenarios/card.cpp`、`tests/scenarios/wire.{hpp,cpp}`、`tests/support/run_pair.py`、根 `CMakeLists.txt`、文档与状态、证据。
- V-03 要求主控与 TPU 卡在真实链路、业务量级与独立运行方式下验证；V-07 要求真实双板二进制往返（含不同长度、含零字节输入与卡端测试算法可预测输出）；V-10 还要求容量相等/小 1、超限入站、服务端待答与暂停消费内存峰值等实测；V-22 要求透明传输与无额外信封的双板核对。本证据仅覆盖主机回环 TCP、测试夹具模拟 S04 主机/卡端预验证，不代表双板、真实算法、PCIe 链路、负载量级、内存峰值或 V-19 四场景门禁已通过。
- 未执行板端链路、真实算法与负载/内存/时延测量；V-03、V-07、V-10、V-22 均保持“未执行”（仅主机预验证）。

## 结论

- T022 主机预验证通过：S04 主控经 `ibcsCallChannel` 发送 50 字节 Event（`41 00 FF 42`，数据段 4 字节），卡端校验头、声明长度与维度边界后完整反转输出 `42 FF 00 41` 并原样关联 `op`；空段按约定拒绝，容量相等/少 1/余量哨兵、本地 M+1 `LIMIT` 不计算、短头与长度不符/溢出/回绕、未知操作、接收区不足通用拒绝、维度为零/相乘溢出/超限拒绝、逆序循环非等长主控独立重算与不同长度向量不复用旧响应均按预期；`Binary.Reverse` 断言与 `check_case T022` 通过；初始红灯与八类临时副本负对照均由对应断言检出。
- `build_pair build/host`、`check_case T022`、`pair S04`（含稳定性与工件运行）、`ctest --repeat until-fail:5`、`regress_host` 22/22、`build/m38` 的 `T013`、`./scripts/verify.sh` 与 `--self-test` 均退出 0；`libibcs.so` 仍恰导出五个 C 符号，场景程序无 GTest 依赖，受保护路径无差异。
- 本证据仅覆盖 V-03/V-07/V-10/V-22 的主机预验证片段，四项仍为“未执行”。
