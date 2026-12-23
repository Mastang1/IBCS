# IBCS 项目协作指南

适用于本项目根目录及子目录。接手先读[进度与交接](docs/superpowers/handoffs/STATUS.md)与[协作约定](docs/conventions.md)；规则正文只在原始位置维护，本页只做导航与阶段摘要，阶段变化时同步更新。以最新用户指示、已记录决策、获批规格和实际验证证据为准。

## 当前阶段 · 实施计划已批准 / 实现与验证（2026-12-23）

**方案 A 已确认；六份设计文档（01–06，含[详细设计说明书](docs/superpowers/specs/2026-12-22-ibcs-06-detailed-design.md)）经用户 2026-12-23 批准（`status: approved`）；[IBCS 实施计划 v1.0](docs/superpowers/plans/2026-12-23-ibcs-implementation.md)（T001–T036）经 P2 复核后由用户 2026-12-23 批准，按 [NEXT.md 单步约定](docs/superpowers/handoffs/NEXT.md#step) 从 T001 逐项进入实现。** 见 [D01 设计文档地图](docs/superpowers/README.md)。独立评审 [D01 评审问题单](docs/superpowers/reviews/2026-12-22-d01-design-review.md) DR-01 至 DR-11 已于 2026-12-22 关闭，[06 详细设计评审](docs/superpowers/reviews/2026-12-23-06-detailed-design-review.md) 21 项全部关闭（DR-30 随批准 06 当前版本关闭）。B01 五项[审核意见](docs/requirements/audit-B01.md)已完成勘误复核。T001 已建立主机依赖前缀、CMake 构建与主机测试入口（主机探针通过；V-03、V-18 仅完成主机预验证，尚未通过）；T002 已创建公开头 `ibcs.h`、`ibcs_config.h`、M7 配置常量视图及配置矩阵主机测试（主机预验证通过；V-12、V-17、V-21 尚未通过）；T003 已实现 M4 端点解析与复制、隐藏 PIC 的 `ibcs_core` 静态库及单元测试（主机预验证通过；V-02、V-12、V-18 尚未通过）；T004 已实现 M5 单调等待预算 `IBCS_DEADLINE_T` 及单元测试（主机预验证通过；V-09、V-21 尚未通过）；T005 已实现 M6 共享 context `getContext` 及并发首用/独立 socket 单元测试（主机预验证通过；V-08、V-12、V-18 尚未通过）；T006 已实现 M3 四角色 socket 创建与回滚 `IBCS_SOCKET_T::open`/`closeNormal`/`closeFailure`/析构、端口辅助与 `SocketOpen.*` 单元测试（主机预验证通过；V-08、V-12、V-18、V-21 尚未通过）；T007 已实现 M2 句柄开关 `src/channel.hpp`/`src/channel.cpp`、M1 C ABI 保护 `src/api.cpp`、共享库 `ibcs`（`src/ibcs.map` 五名导出白名单）与 `Lifetime.*` 契约测试 `tests/contract/lifetime.cpp`（主机预验证通过；V-08、V-12、V-17 尚未通过）；T008 已实现 M3 单帧流收发与预算等待 `IBCS_SOCKET_T::send`/`recv`、M2 流方向和阶段 `sendMessage`/`recvMessage`、M1 `ibcsSendMessage`/`ibcsRecvMessage` 与 `Stream.*` 契约测试 `tests/contract/stream.cpp`（主机预验证通过；V-05、V-09、V-10、V-12、V-22 尚未通过）；T009 已实现 M2 `callChannel`（RPC 客户端单预算往返、提交后超时丢弃旧 REQ 与重建、回复 `TOO_SMALL` 已消费）、REP `sendMessage`/`recvMessage` 待收/待答阶段、M1 `ibcsCallChannel` 与 `Rpc.*` 契约测试 `tests/contract/rpc.cpp`（主机预验证通过；V-04、V-06、V-07、V-09、V-10、V-12 尚未通过）；T010 已建立参数与后置条件矩阵 `tests/contract/arguments.cpp`（M1 句柄/长度槽/非零长度空数据指针守卫、四角色非法操作与阶段保持、合法缓冲 `M+1` 本地 `LIMIT`、零容量/相等/少 1 表驱动、需重建阶段错误后合法重建；经矩阵与源码核对现有 `src/api.cpp`/`src/channel.cpp` 守卫完整、未修改产品源码；主机预验证通过；V-10、V-12、V-17 尚未通过）；T011 已实现安装与独立链接（`cmake/IBCSConfig.cmake.in` 导出 `IBCS::ibcs`，`tests/contract/install.py` 与 `tests/contract/consumer/` 验证全新前缀仅含公开头、`libibcs.so` 与包配置，导出恰五符号，C11/C++17 经导出包与直接链接运行通过，覆盖构建宏定义传播；主机预验证通过；V-03、V-17、V-18、V-21 尚未通过）；T012 已实现独立对端核对透明传输（不链接 `ibcs` 的独立 cppzmq 对端 `ibcs_peer ROLE ENDPOINT MODE` 并保留 T001 无参探针入口，`tests/integration/wire.cpp` 与 `tests/support/peer_process.hpp`/`peer_process.cpp` 将四角色分别与独立对端对接，核对 0/1/255/256/300 字节及含 `00` 向量的长度、内容与 MORE，独立对端返回值多一字节的负对照被断言拒绝；主机预验证通过；V-03、V-18、V-22 尚未通过）；T013 已实现容量边界与多帧污染（`tests/tools/peer.cpp` 扩展 `multipart`/`oversize` 模式并显式设置大于最小 M 的对端限额，`tests/integration/frame.cpp` 与 `tests/contract/small_limit.py` 在默认树按当前 M 核对 0、M、M+1 及完整/未完成多帧，独立 `build/m38` 树在 M=38 下核对 0、38、39、最小握手、38 对容量 37 的 `TOO_SMALL` 与整条消费、本地 39 `LIMIT` 与入站 39 不交付及多帧失效仅可关闭；经临时副本负对照确认 M3 校验顺序与对端 MORE 标志被测试检出，产品源码未修改；主机预验证通过；V-10、V-21、V-22 尚未通过）；T014 已实现关闭及分配故障注入（测试专用 `ibcs_fault_shim` 仅由 WSL CTest 子进程 `LD_PRELOAD` 加载，按符号、线程、阶段、序号与 socket 选择一次故障并记录命中进程/线程/阶段/符号/序号/次数/errno；`tests/integration/fault.cpp` 覆盖正常关闭 LINGER 失败返回 `IO` 且清槽、初次 `zmq_socket` ENOMEM→`NOMEM`/EFAULT→`IO` 且输出空、`zmq_msg_recv` 故障映射、同进程独立 CTRL 继续工作、重复关闭空槽 `OK`、待答 REP 的 `zmq_send` 一次 EAGAIN 在零预算下 `TIMEOUT` 后仅可关闭及关闭不覆盖先前错误；主机预验证通过；V-08、V-09、V-20 尚未通过）；T015 已实现离线与单预算验证（`tests/support/fault_shim.cpp` 扩展 `zmq_poll`/`zmq_connect` 拦截、EINTR/提前返回 0/虚假就绪/延迟注入与调用事件日志，`tests/integration/budget.cpp` 的 8 个 `Budget.*` 用例覆盖离线不排队且仅新请求 B 被 REP 收到、100 ms 预算中发送占用约 70 ms 后接收仅用剩余约 30 ms、正预算 EINTR/提前返回 0/虚假就绪回到原截止点、0/1 ms、发送成功无回复、长分片时钟算术与真实调度偏差及 REQ `IMMEDIATE` 在 connect 前生效；`check_case T015`、`regress_host` 15/15、`build/m38` T013 7/7 与临时副本负对照均通过，产品源码未修改；主机预验证通过；V-09、V-12、V-20 尚未通过）；T016 已实现迟到请求、旧应答与重建验证（新增 `tests/support/delay_peer.{hpp,cpp}` 双连接 ZMTP 时序夹具与 `tests/integration/rebuild.cpp` 的 `Rebuild.*` 4 个用例，覆盖延迟 A 请求/回复、`reply_b==id_b`、`executions_a==1`、未决标志保留、重建 ENOMEM→`NOMEM`/EFAULT→`IO` 且 B 未提交、A 未重发及重建计入 B 预算，`ibcs_fault_shim` 增加延迟直通模式；`check_case T016`、`regress_host` 16/16、`build/m38` T013 7/7 与临时副本六类负对照均通过，产品源码未修改；主机预验证通过；V-06、V-09、V-20 尚未通过）；T017 已实现并发通道隔离验证（新增 `tests/integration/concurrency.cpp` 与 CTest `T017`，`tests/support/ports.hpp`/`ports.cpp` 解除对内部端点的依赖以供集成测试复用端口辅助，`Concurrency.Reopen` 以六个独占线程运行 CTRL/JOB/RESULT 不同标记：JOB 被扣住期间 CTRL 持续查询并核对 `ctrl_reply==ctrl_token`、`result_token!=ctrl_reply`、`implicit_stops==0`；RESULT 接收线程收到本地退出标志后自行关闭重开，发送端监听地址经两轮同址有界重绑并记录耗时/尝试/IO/地址/代次/实例，新旧三批结果逐帧核对不串包、所有句柄仅由所有者操作，`Concurrency.RebindBusy` 在占用端口上检出显式 `IBCS_IO` 并经有界重试同址恢复；临时副本负对照检出关闭导致共享 context 关闭、跨线程销毁、关闭触发 STOP/清除状态与新旧批次混用，产品源码未修改；主机预验证通过；V-02、V-08、V-12 尚未通过）；T018 已实现场景协议与两进程驱动（测试夹具 `tests/scenarios/wire.{hpp,cpp}` 定义 46 字节固定网络序头、`Event`/`Bytes` 编解码与共享负载/事件记录辅助，`tests/unit/wire.cpp` 的 `Fixture.Decode` 覆盖含 `00` 往返及伪造长度大 1、截短头与溢出维度拒绝；`tests/scenarios/host.cpp`/`card.cpp` 仅含公开头并链接 `ibcs` 提供 `CASE CTRL JOB RESULT PROFILE` CLI；`tests/support/run_pair.py` 创建 PROFILE、分配三个互异回环端口并有界重选、等待卡端就绪后启动主控、核对双端独立事件文件与二进制一致性、超时回收子进程并清理，`loop` 收发一条合法 Event；两场景目标为 `EXCLUDE_FROM_ALL` 且不进入 `build/m38`，`verify.sh` 在 CTest 前显式构建；临时副本负对照检出缺失解码、接受伪造长度、错误字节序、卡端判定不一致与卡端挂起超时回收，产品源码未修改；主机预验证通过；V-03、V-07、V-18、V-20、V-22 尚未通过）；T019 已实现 S01 单次定位及取帧反例（测试夹具 `tests/scenarios/locate.{hpp,cpp}` 定义 S01 业务载荷、共享采集时基、可靠触发标记与事件记录，`tests/scenarios/host.cpp`/`card.cpp` 扩展 `S01` 分支，`tests/support/run_pair.py` 增加 `--case S01` 驱动；覆盖触发前缓存帧 81（推理延迟到触发后完成）、触发后合格流帧、触发新采与无合格帧，A 有目标、B 成功空集合且不沿用旧位姿，缓存不能冒充新采，`stale_only.status == UNAVAILABLE`；工件切换、模型未就绪与推理失败时 `call` 仍为 `OK` 且清空旧位姿；允许历史观测的有效域分支单列为 V-23 候选对照；临时副本负对照检出仅按到达次序误收 81、失败/空集合沿用旧位姿与跳过工件切换校验，产品源码未修改；主机预验证通过；V-04 保持未执行、V-23 保持待评审）；T020 已实现启停、查询和未决操作（测试夹具 `tests/scenarios/control.{hpp,cpp}` 定义 S03/S06 控制业务载荷、服务观测快照、未决操作与决策记录，`tests/scenarios/host.cpp`/`card.cpp` 扩展 `S03`/`S06` 分支，`tests/support/delay_peer.{hpp,cpp}` 增加固定端口与业务应答钩子以复用 T016 延迟逻辑；`Control.Pending` 断言 `accepted != running`、`pending_a` 保留且 `conflicting_starts == 0`；S03 覆盖立即成功、先受理再生效、未就绪拒绝、不可抢占停止中、先受理待生效时空闲采样及执行后回包超时，分别保存服务观测与未决操作、阻止冲突命令并拒绝旧批次观测进入下一批次；S06 子例覆盖延迟请求到达、旧连接断开后延迟回复与执行后回包超时，记录提交/到达/执行/回复/重建次序，旧回复不串入 B、空闲采样不清除未决且不自动重发；临时副本六类负对照均被对应断言检出，产品源码未修改；主机预验证通过；V-06、V-09、V-20 尚未通过）；T021 已实现连续观测与有效空结果（测试夹具 `tests/scenarios/result.{hpp,cpp}` 定义 S02/S05 观测与决策载荷、双本地观察者与事件记录，`host.cpp`/`card.cpp` 扩展 `S02`/`S05` 分支，`run_pair.py` 增加 `S02`/`S05` 驱动与 `Result.Empty` 等断言；S02 先打开 RESULT 再发 START，正常负载依次产生 2、0、0、3 个目标、两次成功空集合带各自新序号，注入推理失败、错误来源、接收超时、停止后旧批次与切换时旧批次，无逐帧请求且旧批次不分发；S05 让 RESULT 由所有者线程独立关闭重开而 CTRL 持续查询，记录各所有者线程、关闭窗口内查询与卡端运行状态，切换批次无跨批次覆盖；临时副本八类负对照均被对应断言检出，产品源码未修改；主机预验证通过；V-05、V-08、V-14、V-20 尚未通过）；T022 已实现主控供数往返（测试夹具 `tests/scenarios/binary.{hpp,cpp}` 定义 S04 业务载荷、维度元数据与反转/逆序循环算法，`host.cpp`/`card.cpp` 扩展 `S04` 分支，`wire.{hpp,cpp}` 增加 `decodeHeader`/`validateEventFrame`，`run_pair.py` 增加 S04 驱动与 `Binary.Reverse` 断言；输入 `41 00 FF 42` 整帧 50 字节反转输出 `42 FF 00 41` 且 `reply.op == request.op`，覆盖空段按约定拒绝、等长与少 1 容量、本地 M+1 `LIMIT` 不计算、短头/长度不符/溢出/回绕、未知操作、服务端接收区不足通用拒绝、维度相乘零/上溢/超限拒绝与主控独立按索引重算的逆序循环非等长算法，容量不足预填哨兵保持不变；临时副本八类负对照均被对应断言检出，产品源码未修改；主机预验证通过；V-03、V-07、V-10、V-22 尚未通过）；T023 已实现双配置慢消费与背压（测试夹具 `tests/scenarios/result.{hpp,cpp}` 的 S07 慢消费载荷与双所有者线程，`host.cpp`/`card.cpp` 的 `S07` 分支，`run_pair.py` 的 S07 驱动与 `SlowConsumer.Order` 断言；默认树按有限批次择新并记录缺口/覆盖/拒绝与旧值不回写，`build/ordered` 顺序树不跳过、暂停上游、重试同一任务并经 CTRL 回复显式反馈过载，并行 CTRL 查询记录延迟与内存且 `rpc_missing == 0`；`tests/contract/config.py` 增加仅显式超时 0 的 CMake 传播检查；临时副本八类负对照均由对应断言检出；主机预验证通过；V-10、V-13、V-21 尚未通过）；T024 已实现重启隔离（`tests/scenarios/control.{hpp,cpp}` 的 S08 控制载荷与主机状态机、`tests/scenarios/result.{hpp,cpp}` 的 S08 记录/观测资格与双端夹具、`host.cpp`/`card.cpp` 的 `S08` 分支、`run_pair.py` 的 S08 驱动与 `Restart.Instance` 断言及根 CMake 注册 CTest `T024`；两相位覆盖 X 执行后回复前退出与无控制操作静默退出，驱动以整型实例代号 X=`0x58303031`、Y=`0x59303032`（符号标签 X/Y）重启卡端并复用 run 7 与 seq 7；发现前窗口单列，恢复前拒绝采信，Y 未就绪/批次或归属不符先拒绝，核验新实例 Y/7 后才采信 Y 样本并拒绝旧 X/7，保留旧操作结果未知且 `replay_count == 0`；临时副本九类负对照均由对应断言检出，产品源码未修改；主机预验证通过，V-11、V-20 尚未通过）；T025 已完成（安装消费方四场景与回归：C11/C++17 独立主控最小客户端驱动同一卡端走通 S01–S04 并以本地配对 STREAM_TX 服务端执行 send，`install.py --t025` 在默认与覆盖干净安装树核验五函数引用/头来源/库加载/宏值并断言 `paths_c == paths_cpp == {"S01","S02","S03","S04"}`、`failed == skipped == 0`；初始红灯与七类负对照由对应断言检出；`verify.sh` 外层调度 m38/ordered 独立树与递归守卫，自测 57 项；`regress_host` 25/25 通过，产品源码未修改；主机预验证通过，V-03、V-12、V-17、V-18、V-20、V-21 尚未通过）；S01–S08 主机场景夹具均已创建；双板产品测试尚未创建；仅 V-15、V-16 文档核对通过，尚未验证通信功能、性能或双板运行。

**P0（R-01 至 R-03）** 先满足功能，杜绝过度设计，公开 API 尽量精简。增加接口、线程或配置前，先说明删掉它会导致哪项已确认业务无法完成，或哪个具体错误无法避免。

- **已确认**　主控与 TPU 卡均为 A53 + Linux，通过 PCIe 虚拟网卡点对点通信。传感器和视觉推理在卡端。IBCS 封装 ZeroMQ，算法含义由上层定义。每端一个应用进程，多个业务线程按需开关跨板通道，应用自行分发结果。
- **首版必须覆盖**　单次视觉推理、持续视觉结果回传、算法启停与状态查询、主控提交二进制输入并取得推理结果（R-07 至 R-12）。
- **方案 A**　R-16、R-17、R-23、R-24、R-26、R-27 固定五函数 C ABI、C++ 与 cppzmq → libzmq → TCP、四角色、两种模式、句柄独占与无运行时 QoS 配置。七项裁剪见[架构 §3.1](docs/superpowers/specs/2026-12-22-ibcs-02-architecture-design.md)。R-25 要求四场景实测全部通过，V-19 尚未执行。
- **第二轮**　[ADR-0005](docs/adr/0005-observation-and-recovery.md) 记录 R-13 至 R-15、R-18、R-19 的决定。允许模拟算法，双板真实链路、流程与数据量级须匹配。R-28 统一预处理配置，R-29 首版不加私有消息头。
- **待核对**　定位采集条件、实际载荷及内存与时间预算。见[固定版本引用](docs/requirements/references-B05.md)。

## 接手入口

1. 读 [STATUS.md](docs/superpowers/handoffs/STATUS.md) 顶部阶段表与当前断点，核对分支、工作区修改和审批记录。
2. 从 [NEXT.md](docs/superpowers/handoffs/NEXT.md) 复制通用或阶段提示词；交接方法见 [handoffs/README.md](docs/superpowers/handoffs/README.md)。
3. 工作规则、红线与编码规范见 [conventions.md](docs/conventions.md)；审批与规格状态见 [architecture.md](docs/architecture.md)。

## 需求交接

- 需求基线入口：[docs/requirements/README.md](docs/requirements/README.md)。原话只追加，编号稳定；变更沿 U ↔ IN ↔ R ↔ V 核对影响后按流程重建矩阵。
- 六份设计文档已获用户批准（`status: approved`，2026-12-23）；[IBCS 实施计划 v1.0](docs/superpowers/plans/2026-12-23-ibcs-implementation.md) 经 P2 复核后由用户 2026-12-23 批准（范围 T001–T036），按 [NEXT.md 单步约定](docs/superpowers/handoffs/NEXT.md#step) 逐项执行（T001–T025 已完成，下次 T026）；每项只做获批任务范围。
- R-30 为定位取帧建议。不得把示例宏值和产品预算混同。

## 需求参考必读

- [01-input.md](docs/requirements/01-input.md) 用户原话与强度 · [02-spec.md](docs/requirements/02-spec.md) 规格与确认程度 · [03-verification.md](docs/requirements/03-verification.md) 验收与证据 · [04-trace.md](docs/requirements/04-trace.md) 追溯矩阵（生成物）
- [D01 设计文档地图](docs/superpowers/README.md) · [ADR-0001](docs/adr/0001-communication-boundary.md) · [ADR-0002](docs/adr/0002-point-to-point-channels.md) · [ADR-0003](docs/adr/0003-ibcs-api-and-tcp-stack.md) · [ADR-0004](docs/adr/0004-channel-contract-and-boundaries.md) · [GLOSSARY.md](GLOSSARY.md)
- [review-B05.md](docs/requirements/review-B05.md) 最新复核 · [review-B04.md](docs/requirements/review-B04.md) 历史核对 · [review-B01.md](docs/requirements/review-B01.md) B01 文档核对 · [audit-B01.md](docs/requirements/audit-B01.md) 审核单

## 文档地图

| 要查什么 | 入口 |
|---|---|
| 进度、当前阶段与交接历史 | [handoffs/STATUS.md](docs/superpowers/handoffs/STATUS.md) |
| 交接指南、新会话/阶段提示词 | [handoffs/README.md](docs/superpowers/handoffs/README.md) · [NEXT.md](docs/superpowers/handoffs/NEXT.md) |
| 协作约定、红线与编码规范 | [conventions.md](docs/conventions.md) · [coding-standard.md](docs/coding-standard.md) |
| 需求与设计审批流程 | [architecture.md](docs/architecture.md) |
| 验证入口、依赖与退出码 | [build.md](docs/build.md) |
| 当前检查范围与后续产品测试 | [testing.md](docs/testing.md) |
| 需求、架构、接口、场景与详细设计 | [D01 设计文档地图](docs/superpowers/README.md) |
| D01 设计评审问题单（首轮已关闭） | [reviews/2026-12-22-d01-design-review.md](docs/superpowers/reviews/2026-12-22-d01-design-review.md) |
| 06 详细设计评审（21 项全部关闭） | [详细评审问题单](docs/superpowers/reviews/2026-12-23-06-detailed-design-review.md) |
| 实施计划（已批准，T001–T036） | [plans/README.md](docs/superpowers/plans/README.md) |

## 常见任务

| 任务 | 入口 | 完成判据 |
|---|---|---|
| 接手 / 了解当前状态 | [STATUS.md](docs/superpowers/handoffs/STATUS.md) · [conventions.md](docs/conventions.md) | 能说明当前阶段、下一步与阻塞 |
| 评审 D01 设计 | [设计文档地图](docs/superpowers/README.md) | 意见落盘，不改变确认等级 |
| 答复或追加需求 | [需求基线入口](docs/requirements/README.md) | 追加 U、IN、R、V，语义核对后重建矩阵并复查通过 |
| 修改设计初稿 | [设计文档地图](docs/superpowers/README.md) | 规格、场景、验证与导航同步 |
| 编写实施计划（D01 批准后） | [plans 目录](docs/superpowers/plans/README.md) | 引用已批准 R、S、V，写明文件、测试与板端依赖 |
| 会话收尾 | [conventions.md](docs/conventions.md) | 更新 STATUS、运行 ./scripts/verify.sh、说明未执行项 |

## 工作边界

- 每完成一个步骤/任务且验证通过后，按用户 2026-12-23 授权提交并 push 到 origin（commit 含功能与基线信息，见 [conventions.md](docs/conventions.md) 与 NEXT.md 单步约定）；不得 force push、合并、更改 Git 配置或创建 worktree，除非另行明确要求。
- 不写入密钥；不为通过检查而删减测试；验证通过只代表 Harness 检查通过，不代表设计已批准或产品通过。
- 设计或计划获批前，不创建产品代码、构建配置或空模块；不读取或复制相邻项目来补全需求。
- 外部参考源码（如 `refs/`）与上游资料只作参考，不自动成为已批准需求；细则见 [conventions.md](docs/conventions.md)。
- 只执行当前任务授权范围；只读查询无需更新状态。

## 验证与变更

- 设计文档（`docs/superpowers/specs/`）遵循 Superpowers 约束：保留 `date` 与唯一 `status` 元数据，只写设计职责内内容，不包含后续计划、任务清单、进度/交接或实施计划；生成或修改后运行 `./scripts/verify.sh`（含设计文档元数据与职责边界检查），细节见 [conventions.md](docs/conventions.md)。
- 唯一验证入口为仓库根目录 Bash：`./scripts/verify.sh`；改动验证逻辑后运行 `./scripts/verify.sh --self-test`。报告检查范围与退出码，并与产品测试分开说明。
- 代码格式为强制规则（[conventions.md](docs/conventions.md) §5）：唯一编码规范为[辰至半导体嵌入式软件编程规范 V0.3](docs/coding-standard.md)，自写 C/C++ 源文件与设计文档 C/C++ 代码块须符合仓库根 `.clang-format`（4 空格、80 列、Allman、无 TAB），由 `./scripts/verify.sh` 强制检查格式与可机检规则（缺 clang-format 退出 2）；公开头与设计文档代码块同步维护。
- Superpowers 各阶段及子代理（计划、实现、评审）须参考 [conventions.md](docs/conventions.md) §5 与唯一编码规范[辰至半导体嵌入式软件编程规范 V0.3](docs/coding-standard.md)；实施计划 Global Constraints、任务 brief 与子代理/评审提示词须携带该引用，评审按规范 §10 清单逐项核对。
- 测试环境：所有测试用例的开发、构建与模拟测试运行在当前 Windows 主机的 WSL2 `Ubuntu-22.04` 内完成，模拟测试通过本地网络 IP 经 TCP 通信；环境快照与边界见 [testing.md](docs/testing.md)。
- 需求或文档变更沿 U ↔ IN ↔ R ↔ V 核对影响，保留历史编号与旧证据；追溯矩阵由 `python docs/requirements/check.py` 校验，仅在核对语义后按 [requirements/README.md](docs/requirements/README.md) 重建，不手改。
- 每步提交：完成后更新 STATUS.md、写入 `<git-dir>/ibcs-step.json`（`task`/`title`/`features`/`evidence`）；Claude Code 由 `.claude/settings.json` 的 Stop hook 调用 `.claude/hooks/step_commit.py` 自动验证、提交并 push，其他 Agent 按 [conventions.md](docs/conventions.md)“每步提交与推送”同格式显式执行。
