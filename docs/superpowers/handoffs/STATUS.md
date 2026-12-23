# IBCS 进度与交接（STATUS）

本页是跨会话进度与交接的唯一来源。接手时先读本页“阶段表”与“当前断点”，核对分支、工作区修改和对应审批记录；再读[交接指南](README.md)与[提示词](NEXT.md)，核实实际文件、版本和用户决定。进度只在本页维护；交接历史、旧提示词和 Git 最新提交不能单独决定接手阶段。

## 阶段表

| 阶段 | 状态 | 移交依据 / 产物 |
|---|---|---|
| B05 需求基线 | 已记录 | [需求基线](../../requirements/README.md) 共 12 轮、47 输入、30 规格、23 验证（含 U12/IN-47 编码规范迁移）。V-15、V-16 文档核对通过 |
| [D01 设计评审](NEXT.md#d01) | 已批准 | 六份设计文档（01–06，见[设计入口](../README.md)）经用户 2026-12-23 批准并标记 `status: approved`，均标“已评审”；[评审问题单](../reviews/2026-12-22-d01-design-review.md) DR-01 至 DR-11 已于 2026-12-22 关闭（保留为历史评审记录）；[06 详细评审](../reviews/2026-12-23-06-detailed-design-review.md) 21 项全部关闭（DR-30 随用户批准 06 当前版本关闭）；审核单 A-01 至 A-05 已关闭 |
| [实施计划](NEXT.md#plan) | 已批准 | [IBCS 实施计划 v1.0](../plans/2026-12-23-ibcs-implementation.md) 经 P2 复核（2026-12-23，无阻塞遗漏，6 项非阻塞建议见交接历史）后由用户 2026-12-23 批准，范围 T001–T036 |
| [实现与验证](NEXT.md#implement) | **当前** | T001 已完成（主机依赖前缀、CMake 构建与 T001 CTest/探针；证据见 `evidence/V-03`、`evidence/V-18` 的 `2026-12-23-dev/T001/01/`）；T002 已完成（公开头 `ibcs.h`/`ibcs_config.h`、M7 配置常量与配置矩阵 CTest；证据见 `evidence/V-21` 的 `2026-12-23-dev/T002/01/`，V-12/V-17 同目录索引）；T003 已完成（M4 端点解析与复制、隐藏 PIC 的 `ibcs_core` 静态库与 `IBCS_ENDPOINT_T.*` 单元测试；证据见 `evidence/V-12` 的 `2026-12-23-dev/T003/01/`，V-02/V-18 为同目录索引）；T004 已完成（M5 单调等待预算 `IBCS_DEADLINE_T` 与 `IBCS_DEADLINE_T.*` 单元测试；证据见 `evidence/V-09` 的 `2026-12-23-dev/T004/01/`，V-21 为同目录索引）；T005 已完成（M6 共享 context `getContext`、`Context.*` 单元测试与 `ibcs_core` 私有链接 cppzmq；证据见 `evidence/V-08` 的 `2026-12-23-dev/T005/01/`，V-12/V-18 同目录索引）；T006 已完成（M3 四角色 socket 创建与回滚 `IBCS_SOCKET_T::open`/`closeNormal`/`closeFailure`/析构、端口辅助 `tests/support/ports.hpp`/`ports.cpp` 与 `SocketOpen.*` 单元测试；证据见 `evidence/V-08` 的 `2026-12-23-dev/T006/01/`，V-12/V-18/V-21 同目录索引）；T007 已完成（M2 句柄开关 `openChannel`/`closeChannel`、M1 C ABI 保护 `ibcsOpenChannel`/`ibcsCloseChannel`、共享库 `ibcs` 与 `src/ibcs.map` 导出白名单、`Lifetime.*` 契约测试；证据见 `evidence/V-08` 的 `2026-12-23-dev/T007/01/`，V-12/V-17 同目录索引）；T008 已完成（M3 单帧流收发与预算等待 `IBCS_SOCKET_T::send`/`recv`、M2 流方向/上限/阶段 `sendMessage`/`recvMessage`、M1 `ibcsSendMessage`/`ibcsRecvMessage` 与 `Stream.*` 契约测试；证据见 `evidence/V-05` 的 `2026-12-23-dev/T008/01/`，V-09/V-10/V-12/V-22 为索引）；T009 已完成（M2 `callChannel` RPC 往返与需重建、REP `sendMessage`/`recvMessage` 待收/待答阶段、M1 `ibcsCallChannel` 与 `Rpc.*` 契约测试；证据见 `evidence/V-04` 的 `2026-12-23-dev/T009/01/`，V-06/V-07/V-09/V-10/V-12 为索引）；T010 已完成（参数与后置条件矩阵 `Arguments.*`，经矩阵与源码核对 `src/api.cpp`/`src/channel.cpp` 守卫完整、未修改产品源码；证据见 `evidence/V-10` 的 `2026-12-23-dev/T010/01/`，V-12/V-17 为索引）；设计文档 C/C++ 代码块与公开头已统一格式，`verify.sh` 已强制 clang-format 格式检查（自测 45 项；证据见同目录 `T002/02/`）；已按用户 U12（IN-47）将《辰至半导体嵌入式软件编程规范 V0.3》设为唯一编码规范，公开接口/类型/内部命名与格式按规范迁移，`verify.sh` 增加编码规范机检（自测 50 项；证据见同目录 `T002/03/`）；已按用户 2026-12-23 授权启用每步提交并 push 的 Stop hook；五个公开通信入口均已实现；其余产品测试尚未创建；下次从 T011 开始 |
| [收尾](NEXT.md#close) | 等待 | 全部验证项有证据后改为“已结束” |

## 当前断点

- 更新日期：2026-12-23 · 负责人：用户（决策与批准）、当前 Agent 会话（文档与验证维护）
- 当前阶段：实现与验证（六份设计文档与 [IBCS 实施计划 v1.0](../plans/2026-12-23-ibcs-implementation.md) 均已获用户 2026-12-23 批准；按计划完成 **T001** 主机依赖与测试入口、**T002** 公开头与预处理配置、**T003** 端点解析与复制、**T004** 单调等待预算、**T005** 共享 context、**T006** 四角色创建与回滚及 **T007** 句柄开关与 ABI 保护、**T008** 单帧流与非阻塞等待、**T009** RPC 往返与服务端阶段、**T010** 参数和后置条件矩阵，主机验证通过并留证；用户 2026-12-23 授权每步完成后提交并 push，已实现 Stop hook（`.claude/settings.json` + `.claude/hooks/step_commit.py`）；已按用户 2026-12-23 指示统一设计文档 C/C++ 代码块与公开头格式并在 `verify.sh` 强制 clang-format 检查（自测 45 项）；已按用户 U12（IN-47）采用《辰至半导体嵌入式软件编程规范 V0.3》作为唯一编码规范并完成接口与格式迁移（自测 50 项；格式基线 80 列、Allman）；五个公开通信入口均已实现，其余产品测试尚未创建，下次从 T011 开始）。方案 A 与六份设计文档（01–06）均已批准并标记 `status: approved`，均标“已评审”（2026-12-23）；首轮 DR-01 至 DR-11 与 06 详细评审 21 项（含 DR-30，随批准 06 当前版本按 §5.9 最小日志方案关闭）均已关闭；详细设计给出工具链、依赖组织、单元设计与函数签名、资源生命周期基线、配置、测试工程框架及代码分层与设计模式指导；函数流程图、结构体、存储结构等实现级细节不在详细设计阶段单列，后续开发中直接实现。

- **逐步执行**　收到「下一步」时按 [NEXT.md 单步约定](NEXT.md#step) 只执行一项。设计已批准（2026-12-23），**D1** 已完成 [01–06 P0 复核](../reviews/2026-12-23-d01-p0-review.md)；**P1** 已生成 [IBCS 实施计划 v1.0](../plans/2026-12-23-ibcs-implementation.md)（T001–T036）；**P2** 已完成计划复核（无阻塞性遗漏，6 项非阻塞建议见交接历史）；用户 2026-12-23 批准实施计划 v1.0（范围 T001–T036）。**T001** 已完成（主机依赖前缀、CMake 构建与 T001 CTest/探针；`verify.sh` 已接入主机构建与用例计数）；**T002** 已完成（公开头与预处理配置、配置矩阵 CTest）；**T003** 已完成（M4 端点解析与复制、隐藏 PIC 的 `ibcs_core` 静态库、`IBCS_ENDPOINT_T.*` 单元测试）；**T004** 已完成（M5 单调等待预算 `IBCS_DEADLINE_T`、`IBCS_DEADLINE_T.*` 单元测试）；**T005** 已完成（M6 共享 context `getContext`、`Context.*` 单元测试、`ibcs_core` 私有链接 cppzmq）；**T006** 已完成（M3 四角色 socket 创建与回滚 `IBCS_SOCKET_T`、端口辅助 `tests/support/ports.hpp`/`ports.cpp`、`SocketOpen.*` 单元测试）；**T007** 已完成（M2 句柄开关 `openChannel`/`closeChannel`、M1 `ibcsOpenChannel`/`ibcsCloseChannel` ABI 保护、共享库 `ibcs` 与 `src/ibcs.map` 导出白名单、`Lifetime.*` 契约测试）；**T008** 已完成（M3 单帧流收发与预算等待 `IBCS_SOCKET_T::send`/`recv`、M2 流 `sendMessage`/`recvMessage`、M1 `ibcsSendMessage`/`ibcsRecvMessage`、`Stream.*` 契约测试）；**T009** 已完成（M2 `callChannel` RPC 往返、提交后超时丢弃旧 REQ 与重建、REP `sendMessage`/`recvMessage` 待收/待答阶段、M1 `ibcsCallChannel`、`Rpc.*` 契约测试）；**T010** 已完成（参数与后置条件矩阵 `Arguments.*`，经矩阵与源码核对现有 M1/M2 守卫完整、未修改产品源码），证据见下；下次收到「下一步」时按计划执行 **T011**，每次只执行一个获批编号。R-30 / V-23 与板端实测参数作为未决分支保留。

**已完成**
- [x] 2026-12-23 完成 T010 参数和后置条件矩阵：按获批计划 T010、03 §2–§4/§7、06 §5.2/§5.3/§6.2/§12 新增 `tests/contract/arguments.cpp`（仅公开头与共享库 `ibcs`；`Arguments.Guard` 种子与四角色非法 call/send/recv `STATE`、长度槽预置 99 清零与缓冲哨兵不变、错误后合法操作 `TIMEOUT` 证明阶段保持；`ParameterGuards` 空句柄/必填长度槽/非零长度空数据 `INVALID` 与清零、零长度空指针/零容量空缓冲进入 M2；`RoleSequences` 配对独占线程覆盖 RPC 服务端待收/待答/回待收与客户端就绪非法顺序及流角色非法操作后合法收发；`Limit` 合法 `M+1` 缓冲在四角色按阶段优先返回 `LIMIT`/`STATE`、不提交且待答 `LIMIT` 保持阶段；`Capacity` 流与 RPC 请求/回复零容量/少 1/相等/更大/空帧表驱动、整条消费与哨兵不变；`RebuildPhase` 已提交超时需重建后非法操作保持阶段、下次调用重建并隔离迟到应答），经源码审计与负对照（临时副本移除 `ibcsRecvMessage` 长度槽清零、交换 `sendMessage` 阶段/上限检查顺序、放宽 `recvMessage` 阶段守卫，矩阵分别 6/6、1/6、2/6 失败）确认 `src/api.cpp`/`src/channel.cpp` 现有 M1/M2 守卫完整、未修改产品源码；`CMakeLists.txt` 将 `tests/contract/arguments.cpp` 加入 `ibcs_contract_tests` 并注册 CTest `T010`（`--gtest_filter=Arguments.*`，超时 120 s）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。未修改设计、需求、追溯矩阵、公开头、版本脚本与产品源码；`失效仅可关` 经源码核对 `invalidateChannel` 后仅关闭可用，公开单帧 API 无故障注入时不可确定性到达，留待 T013/T014/T016。证据：`evidence/V-10/2026-12-23-dev/T010/01/` 及 V-12、V-17 索引；V-10、V-12、V-17 仅主机预验证，状态仍“未执行”。
- [x] 2026-12-23 完成 T009 RPC 往返与服务端阶段：按 06 §5.3/§5.6/§7.2、03 §2–§4、§12.3 在 `src/channel.cpp` 新增匿名 `releaseSocket`/`markNeedsRebuild` 并让 `invalidateChannel` 复用，实现 `callChannel`（仅 `RPC_CLIENT`，仅接受 `READY`/`NEEDS_REBUILD`，先检查角色/阶段/`M+1` 本地 `LIMIT`；需重建时经 `IBCS_SOCKET_T::open` 以原端点和选项新建 REQ 并共享同一个入口 `IBCS_DEADLINE_T`，失败以 `NOMEM`/`IO` 失效且不提交新请求；以 M3 `send` 成功为提交分界，未提交 `TIMEOUT` 保持 `READY`，`IO`/`NOMEM` 失效；提交后 `recv` 于 `OK`/`TOO_SMALL` 写 `*replyLen` 并回 `READY`，`TOO_SMALL` 已消费整条回复且缓冲区不变，`TIMEOUT` 以 `closeFailure` 零 LINGER 释放旧 REQ 并置 `NEEDS_REBUILD`，`PROTOCOL`/`IO`/`NOMEM` 失效；不自动重放），扩展 `sendMessage`/`recvMessage` 的 `RPC_SERVER` 分支（待收 `recv` 的 `OK`/`TOO_SMALL` 进待答、`TIMEOUT` 保持待收、`PROTOCOL`/`IO`/`NOMEM` 失效；待答 `send` 的 `OK` 回待收、`TIMEOUT`/`IO`/`NOMEM` 失效，参数/上限错误保持待答；错误角色/阶段本地 `STATE`），在 `src/api.cpp` 实现 `ibcsCallChannel`（`replyLen` 必填并先清零、空通道与非零长度空请求/回复缓冲 `INVALID`、单次构造预算、兜底异常映射）；`CMakeLists.txt` 将 `tests/contract/rpc.cpp` 加入 `ibcs_contract_tests`（仍仅链接 `ibcs` 与 `GTest::gtest_main`、仅经 PUBLIC include 获得公开头）并注册 CTest `T009`（`--gtest_filter=Rpc.*`，超时 120 s）；新增 `tests/contract/rpc.cpp`（`Rpc.ShortRequest`、`Rpc.EntryGuards`、`Rpc.ServerPhase`、`Rpc.ReplyTooSmall`、`Rpc.UnconnectedTimeout`、`Rpc.TimeoutRebuild`，服务端/客户端分属独占线程并以互斥量/条件变量同步打开、迟答释放、客户端完成与收尾关闭，无固定睡眠）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。未修改设计、需求、追溯矩阵、公开头与版本脚本；`libibcs.so` 现导出全部五个 C 符号。规范说明：产品沿用获批设计的 `std::unique_ptr` 托管/重建 socket（动态分配为设计规定），测试使用 `std::thread`/`std::mutex`/`std::condition_variable` 作夹具，其余可机检与自查项符合规范。证据：`evidence/V-04/2026-12-23-dev/T009/01/` 及 V-06、V-07、V-09、V-10、V-12 索引；V-04、V-06、V-07、V-09、V-10、V-12 仅主机预验证，状态仍“未执行”。
- [x] 2026-12-23 完成 T008 单帧流与非阻塞等待：按 06 §5.3/§5.4/§5.6/§6.3/§7.2 在 `src/transport.cpp` 实现 `IBCS_SOCKET_T::send`/`recv`（固定 `dontwait`、`std::array` 可变 poll 项与 `zmq::poll` 的 `std::chrono::milliseconds` 重载、`waitReady` 以同一 `IBCS_DEADLINE_T` 重算 `EAGAIN`/`EINTR`/虚假就绪/分片返回 0、显式 0 每阶段最多一次非阻塞尝试、有值且长度为 0 视为成功、接收先查 `more()` 再比容量仅在成功时复制、`TOO_SMALL` 写所需长度且缓冲区不变、`ENOMEM`/`std::bad_alloc`→`NOMEM` 其余→`IO`）；在 `src/channel.cpp` 实现 `sendMessage`/`recvMessage`（仅 `STREAM_TX` 可发与 `STREAM_RX` 可收，方向/阶段检查后检查 M+1 `LIMIT`，超时保持可发/可收，`PROTOCOL`/`IO`/`NOMEM` 以 `closeFailure` 零 LINGER 关闭、清 socket 并置 `INVALID`，仅 OK/`TOO_SMALL` 写 `*actualLen`）；在 `src/api.cpp` 新增 `ibcsSendMessage`/`ibcsRecvMessage`（校验指针、先清零长度槽、构造一次预算、兜底异常映射）；`CMakeLists.txt` 将 `tests/contract/stream.cpp` 加入 `ibcs_contract_tests` 并注册 CTest `T008`（`--gtest_filter=Stream.*`，超时 120 s）；新增 `Stream.Empty`、`Stream.UnconnectedSend`、`Stream.ImmediateRecvThenPayload`、`Stream.PayloadLengths`、`Stream.TooSmallConsumes`、`Stream.DirectionAndLimits`、`Stream.ThreadedExchange`（两个独占线程经条件变量就绪同步，无固定睡眠）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。未修改设计、需求、追溯矩阵、公开头与版本脚本；`libibcs.so` 当前导出 4 个 C 符号，`ibcsCallChannel` 未定义。证据：`evidence/V-05/2026-12-23-dev/T008/01/` 及 V-09、V-10、V-12、V-22 索引；V-05、V-09、V-10、V-12、V-22 仅主机预验证，状态仍“未执行”。
- [x] 2026-12-23 完成 T007 句柄开关与 ABI 保护：按 06 §3.3/§5.2/§5.3/§7.2 新增 `src/channel.hpp`（全局 `struct IBCS_CHANNEL_T` 仅在库内定义，持有 M4 `IBCS_ENDPOINT_T` 端点副本、角色、内部阶段枚举 `IBCS_CHANNEL_PHASE_E` 与唯一 `std::unique_ptr<IBCS_SOCKET_T>`；声明 M2 五个内部接口）与 `src/channel.cpp`（`openChannel` 校验角色与端点、调用 `parseEndpoint` 解析并复制、以临时句柄托管并经 `IBCS_SOCKET_T::open` 创建唯一 socket，成功才写入 `*out`，失败不改槽并就地映射 `std::bad_alloc`→`NOMEM`、其余异常→`IO`；`closeChannel` 先保存 `closeNormal()` 结果再释放句柄并置空槽，外层空指针 `INVALID`、空槽 `OK`；`callChannel`/`sendMessage`/`recvMessage` 留待 T008/T009，无假成功桩）；新增 `src/api.cpp`（仅定义 `ibcsOpenChannel`、`ibcsCloseChannel` 两个 `extern "C"` 函数并显式 `__attribute__((visibility("default")))`，校验外层空指针、已占用槽与空槽重复关闭，委托 M2 并兜底捕获异常映射 `NOMEM`/`IO`，未实现三入口不定义）；新增 `src/ibcs.map`（ELF 版本脚本仅五个公开符号白名单，其余 `local: *;`）；`CMakeLists.txt` 将 `src/channel.cpp` 加入隐藏 PIC 的 `ibcs_core`，建立默认隐藏 + `VISIBILITY_INLINES_HIDDEN` 的共享库 `ibcs`（`src/api.cpp`，PRIVATE include `src/`、PRIVATE 链接 `ibcs_core`，PUBLIC include `$<BUILD_INTERFACE:.../include>` 与 `$<INSTALL_INTERFACE:include>`，PUBLIC 接收 `IBCS_CONFIG_DEFINITIONS`，链接 `-Wl,--version-script=src/ibcs.map`）与 `ibcs_contract_tests`（`tests/contract/lifetime.cpp`，仅链接 `ibcs` 与 `GTest::gtest_main`、仅经 `ibcs` PUBLIC include 获得公开头，不暴露 `src/`/core），注册 CTest `T007`（`--gtest_filter=Lifetime.*`，超时 120 s）；新增 `tests/contract/lifetime.cpp`（`Lifetime.OpenCloseAllRoles`、`Occupied`、`NullOuter`、`EmptySlot`、`InvalidArguments`、`BindConflict`）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。未修改设计、需求、追溯矩阵与公开头；T007 不安装/不交付共享库（留待 T011）。证据：`evidence/V-08/2026-12-23-dev/T007/01/` 及 V-12、V-17 索引；V-08、V-12、V-17 仅主机预验证，状态仍“未执行”。
- [x] 2026-12-23 完成 T006 四角色创建与回滚：按 06 §5.4/§6.3/§7.2 新增 `src/transport.hpp`（`IBCS_SOCKET_T` §6.3 接口声明，私有前向声明 `zmq::socket_t`，`send`/`recv` 留待 T008）与 `src/transport.cpp`（`open` 经 M6 `getContext` 创建 socket，先 `LINGER=0` 再按 M7 设 `maxmsgsize`、`sndhwm`、`rcvhwm`，仅 `IBCS_RPC_CLIENT` 设 `IMMEDIATE=1`，`RPC_SERVER` REP 绑定、`STREAM_TX` PUSH 绑定、`RPC_CLIENT` REQ 连接、`STREAM_RX` PULL 连接；临时唯一所有者成功才移交 `out`，失败回滚并保持 `out` 为空，`ENOMEM`/`std::bad_alloc` 映射 `NOMEM`、其余 `IO`；`closeNormal` 先设 1000 ms 有限 LINGER，设置失败仍关闭并返回 `IO`，`closeFailure` 沿用零 LINGER，析构清理残留 socket）；新增 `tests/support/ports.hpp`/`ports.cpp`（回环端口由 OS 分配、端点文本格式化；单元测试内 `openFreshEndpoint` 仅在 `IO` 竞争时有界重选且 `NOMEM` 不重试）；新增 `tests/unit/socket_open.cpp`（`SocketOpen.Rollback`、`PortReselect`、`BindRoles`、`ConnectRoles`、`RolePairs`、`FailureRollback`、`CloseCleanup`、`InvalidRole`）；`CMakeLists.txt` 将 `src/transport.cpp` 加入隐藏 PIC 的 `ibcs_core`，`tests/support/ports.cpp` 与 `tests/unit/socket_open.cpp` 加入 `ibcs_unit_tests` 并加入 `tests/` 头文件目录以引用 `tests/support/ports.hpp`，注册 CTest `T006`（`--gtest_filter=SocketOpen.*`，超时 120 s）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。未修改设计、需求、追溯矩阵与公开头。证据：`evidence/V-08/2026-12-23-dev/T006/01/` 及 V-12、V-18、V-21 索引；V-08、V-12、V-18、V-21 仅主机预验证，状态仍“未执行”。
- [x] 2026-12-23 完成 T005 共享 context：按 06 §5.7/§6.3 新增 `src/context.hpp`（`getContext` 声明，含 `<zmq.hpp>`）与 `src/context.cpp`（函数局部静态指针 `new zmq::context_t()` 线程安全惰性创建，成功创建后不删除、不调用 `zmq_ctx_term`，热路径无锁）；`CMakeLists.txt` 将 `src/context.cpp` 加入隐藏 PIC 的 `ibcs_core` 并以 PRIVATE 链接 `cppzmq`（传递链接 `libzmq`），`tests/unit/context.cpp` 加入 `ibcs_unit_tests` 并单独链接 `cppzmq`，注册 CTest `T005`（`--gtest_filter=Context.*`）：`Context.FirstUse` 在独立进程内用屏障同时启动两个线程并发首次 `getContext` 并断言同一稳定引用，`Context.IndependentSockets` 在两个线程各自打开测试 socket、关闭其一后断言引用稳定且 socket 句柄不同；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。规范偏差说明：`getContext` 按获批设计 06 §5.7 使用函数局部静态指针实现线程安全惰性进程单例（C++11 保证仅初始化一次、热路径只读），与 V0.3 Rule 7.5 避免 `static` 局部变量的一般指引不同，按设计规定的线程安全单例机制登记。证据：`evidence/V-08/2026-12-23-dev/T005/01/` 及 V-12、V-18 索引；V-08、V-12、V-18 仅主机预验证，状态仍“未执行”。
- [x] 2026-12-23 完成 T004 单调等待预算：按 06 §5.6/§6.3 新增 `src/deadline.hpp`（`IBCS_DEADLINE_T` 两构造与 `immediate`/`expired`/`remainingMs`/`nowNs` 声明，私有 `deadlineNs` 与 `immediateOnly`）与 `src/deadline.cpp`（`steady_clock` 转纳秒、饱和加法到 `UINT64_MAX`、`nowNs >= deadlineNs` 判到期后作差、先除 1000000 再按余数上取整并截到 `INT32_MAX`，以 `immediate()` 区分显式 `timeoutMs == 0` 与正预算已耗尽）；`CMakeLists.txt` 将 `src/deadline.cpp` 加入隐藏 PIC 的 `ibcs_core`，`tests/unit/deadline.cpp` 加入 `ibcs_unit_tests` 并注册 CTest `T004`（`IBCS_DEADLINE_T.*`：`Slice` 固定起点剩 1 ns 为 1 ms、恰好到期为 0、30 ms 切片与 `INT_MAX` 截断，`InterruptedSlices` 多次分片与中断共享同一截止点，`ZeroBudget` 显式 0 与正预算耗尽区分，`Saturate` `UINT64_MAX−5` 起点饱和，`MonotonicNow` `nowNs()` 单调换算）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。证据：`evidence/V-09/2026-12-23-dev/T004/01/` 及 V-21 索引；V-09、V-21 仅主机预验证，状态仍“未执行”。
- [x] 2026-12-23 完成 T003 端点解析与复制：按 06 §5.5 新增 `src/endpoint.hpp`（`IBCS_ENDPOINT_MAX_LEN` = 32、`IBCS_ENDPOINT_T` 固定缓冲、`parseEndpoint` 声明）与 `src/endpoint.cpp`（仅接受规范 `tcp://<IPv4>:<port>`，四段 1–3 位十进制无前导零、各段 0–255、首段 1–223、端口 1–5 位 1–65535 无前导零，最多检查 28 字节，先完整验证后复制并 NUL 填充）；`CMakeLists.txt` 建立隐藏符号（`CXX_VISIBILITY_PRESET hidden`、`VISIBILITY_INLINES_HIDDEN ON`）的 PIC 静态库 `ibcs_core`（PRIVATE 接收 `IBCS_CONFIG_DEFINITIONS`）与单元测试目标 `ibcs_unit_tests` 并注册 CTest `T003`（`IBCS_ENDPOINT_T.*`：规范副本独立、篡改输入不变、失败逐字节不变，表驱动空串/通配/主机名/IPv6/首段 0/224/段值 256/端口 0/080/65536/超长未终止/前后缀与回环正例）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。证据：`evidence/V-12/2026-12-23-dev/T003/01/` 及 V-02、V-18 索引；V-02、V-12、V-18 仅主机预验证，状态仍“未执行”。
- [x] 2026-12-23 按用户 U12（IN-47）指示采用《辰至半导体嵌入式软件编程规范 V0.3》作为唯一编码规范并替换 conventions §5：规范全文存于 `docs/coding-standard.md`；公开接口改名与类型调整（`ibcsOpenChannel`、`ibcsCloseChannel`、`ibcsCallChannel`、`ibcsSendMessage`、`ibcsRecvMessage`；`IBCS_CHANNEL_T`、`IBCS_ROLE_E`、`IBCS_STATUS_E`；长度改 `uint32_t`），内部名称（`parseEndpoint`、`getContext`、`openChannel`/`callChannel`/`sendMessage`/`recvMessage`/`closeChannel`、`IBCS_ENDPOINT_MAX_LEN`、`IBCS_CONFIG_*`、`IBCS_DEADLINE_T`、`IBCS_SOCKET_T`）与 M7 枚举、配置宏括号/U 后缀、代码注释改英文并补文件/函数头注释；`include/ibcs.h`/`ibcs_config.h` 与设计代码块同步；设计 01–06、计划、需求 02-spec/03-verification 更新，新增 U12/IN-47 并重建追溯矩阵（12 轮/47 输入/30 规格/23 验证）；`.clang-format` 改为 4 空格/80 列/Allman；`verify.sh` 新增 `scripts/check_coding_standard.py` 与扩展的 `scripts/check_doc_code_format.py`，自测 50 项；更新 conventions/AGENTS/NEXT/README/build/testing/STATUS。证据见 `evidence/V-21/2026-12-23-dev/T002/03/`；未改需求确认等级或 V 项状态（V-12、V-17、V-21 仍为“未执行”）。
- [x] 2026-12-23 按用户指示强制 clang-format 格式规则：设计文档 03、06 中 9 个 C/C++ 代码块与当前 5 个自写 C/C++ 源文件按仓库根 `.clang-format` 格式化，`include/ibcs.h`、`include/ibcs_config.h` 与 03 §1/§6（06 §6.1 同文）逐字同步；`scripts/verify.sh` 增加 clang-format 工具查找（`CLANG_FORMAT`/PATH/`~/.local/bin`，缺失退出 2）、自写源码与设计文档 C/C++ 代码块 `clang-format --dry-run --Werror` 强制检查，新增 `scripts/check_doc_code_format.py`，`scripts/selftest_verify.py` 扩至 45 项；更新 `docs/conventions.md` §5、`AGENTS.md`、`docs/build.md`、`docs/testing.md`。证据见 `evidence/V-21/2026-12-23-dev/T002/02/`；未改设计语义、需求确认等级或 V 项状态。
- [x] 2026-12-23 完成 T002 公开头与预处理配置：按 03 §1/§6 逐字创建 `include/ibcs.h`、`include/ibcs_config.h`（五个宏、预处理与 C11/C++17 静态断言），`src/config.hpp` 提供 M7 `kMaxMessageBytes`/`kSndHwm`/`kRcvHwm`；`CMakeLists.txt` 增加五个配置缓存变量与 `IBCS_CONFIG_DEFINITIONS` 按非空字符串传播（显式 0 保留），仅在显式 0 覆盖构建中定义 `ibcs_config_override_tests`（`tests/unit/config.cpp` GTest `Config.ZeroOverride`）；新增 `tests/contract/config.py` 并注册 CTest `T002`（C11/C++17 默认值、边界矩阵 36 组、合法表达式、特殊拒绝、缺失头文件负例、显式 0 与 CMake 传播）。证据：`evidence/V-21/2026-12-23-dev/T002/01/` 及 V-12、V-17 索引；V-12、V-17、V-21 仅主机预验证，状态仍“未执行”。
- [x] 2026-12-23 按用户指示启用每步提交与推送：用户 2026-12-23 授权每步验证通过后提交并 push；新增 `.claude/settings.json`（Stop hook）与 `.claude/hooks/step_commit.py`（读取 `<git-dir>/ibcs-step.json`，检查 STATUS 更新并运行 `verify.sh`/条件 `--self-test`，提交信息含 `功能:` 与自动生成的 `基线:`，`git push origin HEAD`，失败退出 2 反馈）；更新 `AGENTS.md`、`docs/conventions.md`、`docs/superpowers/handoffs/NEXT.md`；前序设计与计划文档及 T001 改动已作为基线提交 `0fcdd78` 推送至 `origin/main`。
- [x] 2026-12-23 完成 T001 主机依赖与测试入口：在 `/home/tangyp/ibcs-deps/host` 准备固定版本 libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0（独立从上游标签克隆，未用 `refs/`）与 clang-format 14.0.6；新增 `CMakeLists.txt`（`CONFIG EXACT` + `NO_DEFAULT_PATH`，核对路径/版本/SONAME/ELF 架构/传递链接，项目警告）、`.clang-format`、`tests/contract/deps.py`、`tests/tools/deps.cpp`（`ibcs_peer` 探针）；`verify.sh` 接入主机构建、CTest 注册/执行计数与跳过/禁用检测，自测扩至 40 项；更新 `AGENTS.md`、`docs/build.md`、`docs/testing.md` 与 `.gitignore`。证据：`evidence/V-03/2026-12-23-dev/T001/01/`、`evidence/V-18/2026-12-23-dev/T001/01/`；V-03、V-18 仅主机预验证，状态仍“未执行”。
- [x] 2026-12-23 用户明确批准 [IBCS 实施计划 v1.0](../plans/2026-12-23-ibcs-implementation.md)（范围 T001–T036，正文未修订；P2 6 项建议保留为执行期说明）；同步计划头部、plans/README、architecture、docs/superpowers/README、AGENTS.md、build.md、testing.md 与本页，阶段转入实现与验证。批准前未创建产品源码、构建配置或测试。
- [x] 2026-12-23 完成 [IBCS 实施计划 v1.0](../plans/2026-12-23-ibcs-implementation.md) P2 复核：36 个任务锚点与明细一致，依赖顺序无环，R-01 至 R-30、S01 至 S08、V-01 至 V-23 在总表全覆盖，接口索引与 03 §1、06 §6.3 一致；未发现阻塞性遗漏，提出 6 项非阻塞建议（见交接历史）。未修改计划正文、设计、需求或 V 项状态。
- [x] 2026-12-23 依据获批设计生成 [IBCS 实施计划 v1.0](../plans/2026-12-23-ibcs-implementation.md)，含九组覆盖、36 个任务、依赖、验收条件和证据约定。
- [x] 2026-12-23 按用户指示将六份设计文档（01–06）由 `draft` 改为 `status: approved`（已评审、已批准，批准日期与范围见交接历史），可进入实施计划编写；未创建产品源码、构建配置或测试。
- [x] 2026-12-23 按用户指示将 04、06 补标“已评审”，六份设计文档（01–06）评审标记一致；`status` 仍为 draft。
- [x] 2026-12-23 复核六份设计稿，01、02、03、05 已标记“已评审”，04、06 保留原稿状态；随后按用户指示补齐。
- [x] 2026-12-23 保存完整开发计划生成提示词、覆盖表及单步续做约定。
- [x] 2026-12-23 依据用户输入补充 [06 §12 代码分层与设计模式](../specs/2026-12-22-ibcs-06-detailed-design.md#code-guide)，对齐 M3 读取 M4 端点的依赖。
- [x] 按用户 2026-12-23 指示，将编码规范（[conventions.md](../../conventions.md) §5）加入所有 Superpowers 阶段与子代理的必读参考：更新 conventions.md、AGENTS.md、docs/superpowers/README.md、plans/README.md 与 handoffs（NEXT.md、README.md）；未改需求、设计或验证状态。
- [x] 2026-12-23 按 [06 详细评审](../reviews/2026-12-23-06-detailed-design-review.md) 修订 02–06，保留五函数声明、B05、ADR 及现有验收状态。

- [x] 按用户 2026-12-23 指示记录测试环境信息：所有测试用例的开发、构建与模拟测试运行在当前 Windows 主机的 WSL2 Ubuntu-22.04 内完成，通过本地网络 IP 经 TCP 通信；更新 [testing.md](../../testing.md)、[build.md](../../build.md) 与 [AGENTS.md](../../../AGENTS.md) 摘要。
- [x] 按用户 2026-12-22 指示清理 [06 详细设计说明书](../specs/2026-12-22-ibcs-06-detailed-design.md) 的职责外内容：移除后续计划、DD 任务清单、实施前置条件、评审要点等，任务清单整体移至本页；新增设计文档 Harness 规则（conventions、AGENTS、verify.sh 元数据/职责边界检查与自测）并同步导航。未创建产品源码、构建配置或测试，未改变规格确认等级或验证状态。
- [x] 编写 [06 详细设计说明书](../specs/2026-12-22-ibcs-06-detailed-design.md)（`status: draft`）：按用户 2026-12-22 确认的推荐基线写入 GCC ≥ 9 / C++17 / CMake ≥ 3.16 工具链，cppzmq v4.10.0 + libzmq v4.3.5 + GoogleTest v1.14.0 测试依赖组织，M1–M7 单元设计与内部函数签名、资源生命周期基线、ibcs_config.h 配置传播和测试工程框架。未创建产品源码、构建配置或测试，未改变规格确认等级或验证状态。
- [x] 处理 D01 评审问题单 DR-01 至 DR-11：按最小设计关闭全部 11 项（高 2 / 中 5 / 低 4），修订设计初稿并同步验证判据；四份设计仍为 draft，未改变确认等级或验证状态。
- [x] D01 独立设计评审：[评审问题单](../reviews/2026-12-22-d01-design-review.md) 形成 DR-01 至 DR-11（高 2 / 中 5 / 低 4，均待处理）；未修改四份设计正文，未改变确认等级或验证状态。
- [x] B05 记录 U11 和 [ADR-0005](../../adr/0005-observation-and-recovery.md)，核对[固定版本源码](../../requirements/references-B05.md)。
- [x] 拉取固定版本参考源码 cppzmq v4.10.0、libzmq v4.3.5 到 `refs/`（来源清单 `refs/README.md`，`.gitignore` 排除源码目录）；新增 [ZeroMQ 帧与协议参考](../specs/2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)（参考文档，`status: draft`，不改变确认等级）。
- [x] B01 需求基线与双向追溯；审核单 A-01 至 A-05 关闭；V-15、V-16 文档核对通过。
- [x] [ADR-0003](../../adr/0003-ibcs-api-and-tcp-stack.md) 固定技术栈与五函数，[ADR-0004](../../adr/0004-channel-contract-and-boundaries.md) 记录方案 A。四场景门禁 R-25 已列入规格。
- [x] 初始两项架构决策：[ADR-0001](../../adr/0001-communication-boundary.md)、[ADR-0002](../../adr/0002-point-to-point-channels.md)。
- [x] D01 四份设计初稿与实施视角复核（DQ-1 至 DQ-3 已按 U11 记录）。
- [x] Harness 协作约定导入：AGENTS.md 导航、STATUS/handoffs、architecture/conventions/build/testing、scripts/verify.sh 与自测、CLAUDE.md 与 Cursor 规则、四份初稿顶部元数据；迁移并移除 docs/progress.md、docs/harness.md。

**下一步**

1. 收到「下一步」时按 [NEXT.md 单步约定](NEXT.md#step) 执行获批的 [IBCS 实施计划 v1.0](../plans/2026-12-23-ibcs-implementation.md)（2026-12-23 批准，范围 T001–T036）中的 **T011**，每次只执行一个编号；完成一项写回结果、证据与断点。P2 的 6 项非阻塞建议在对应任务执行时落实：第 1、3 项已在 T001 落实（`HOST_DEPS` 缺依赖退出码 2；独立来源克隆与校验值留证），第 2、4、5、6 项留待对应任务；如需修改计划正文须另行确认。
2. 计划中保留未决分支：R-30 定位采集边界与 V-23 待评审；板端实测参数（单次输入与输出最大字节数、结果峰值频率、最长消费暂停、允许帧龄、控制响应预算），业务给允许值、双板测实测值。DR-30 已随批准采用 06 §5.9 最小日志方案。
3. 板端前置：T026 前需 BSP 工具链、sysroot、独立目标依赖前缀与真实双板就绪；T027 起需业务提供负载量级与允许值。未就绪时按计划记录阻塞、保留已完成主机结果。

**未验收事项 / 风险**

- V-01 至 V-14 未执行。
- R-18、R-19 已决，实际输出节奏、内存预算、允许帧龄与测试量级依据待补。
- 双板与真实算法条件未就绪；通信库已实现 M4 端点单元、M5 预算单元、M6 共享 context 单元、M3 四角色 socket 创建与关闭及单帧流 `send`/`recv`、M2 句柄开关、流与服务端阶段 `sendMessage`/`recvMessage` 及 `callChannel`（RPC 客户端往返与需重建）、M1 五个公开入口（`ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage`，`ibcs_core` 静态库与共享库 `ibcs`）与 T010 参数和后置条件矩阵 `Arguments.*`；五个公开通信入口均已实现，剩余产品测试尚未创建；已有公开头 `ibcs.h`/`ibcs_config.h`、M7 配置常量 `src/config.hpp`、CMake 构建配置、T001–T009 主机测试、`ibcs_peer` 探针与 `ibcs_contract_tests`；公开接口/类型与内部命名已按 U12/IN-47 按 V0.3 规范迁移。
- 测试环境为 WSL2 Ubuntu-22.04（本地网络 IP 通信）；主机依赖前缀 `/home/tangyp/ibcs-deps/host` 已按 T001 准备 libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0，clang-format 14.0.6 安装于 `~/.local/bin`；系统 `libzmq3-dev`、`cppzmq-dev` 仍缺且系统 GTest 1.11.0-3 不满足 1.14.0 EXACT，项目配置限定前缀并拒绝回退；WSL 模拟测试不替代 V-19 真实双板门禁。
- V-17 至 V-22 未执行，V-23 待评审，V-19 门禁未通过。C ABI 与 C++ 实现已确定；详细设计已获批（GCC ≥ 9 / C++17 / CMake ≥ 3.16、cppzmq v4.10.0、libzmq v4.3.5，2026-12-23），BSP 兼容性待双板核对。T001 主机证据仅覆盖依赖解析与探针预验证，V-03、V-18 仍未通过；T002 主机证据仅覆盖公开头与预处理配置预验证（含 V0.3 规范迁移后的接口、格式与机检规则），V-12、V-17、V-21 仍未通过；T003 主机证据仅覆盖端点解析语法与固定缓冲复制、隐藏 PIC `ibcs_core` 及配置定义传播预验证，V-02、V-12、V-18 仍未通过；T004 主机证据仅覆盖 M5 预算单元的零预算、向上取整、饱和加法与分片共享截止点预验证，V-09、V-21 仍未通过；T005 主机证据仅覆盖 M6 共享 context 的并发首次调用同一引用、线程安全惰性创建与独立 socket 关闭后引用稳定预验证，V-08、V-12、V-18 仍未通过；T006 主机证据仅覆盖 M3 四角色 socket 创建方向、临时唯一所有者回滚、有限 LINGER 与零 LINGER 关闭、端口辅助有限重选预验证，V-08、V-12、V-18、V-21 仍未通过；T007 主机证据仅覆盖 M2 句柄开关与 M1 open/close ABI 保护、共享库只导出已实现的两个 C 符号及句柄生命周期契约预验证，V-08、V-12、V-17 仍未通过；T008 主机证据仅覆盖 M3 单帧流收发与预算等待、M2 流方向/上限/阶段转换与失效清理代码路径、M1 send/recv ABI 保护及 `Stream.*` 契约（空消息、内嵌零/不同长度、未连接立即/短预算发送超时、空接收立即超时与长度零、`TOO_SMALL` 消费与哨兵、方向/参数/`M+1` 上限、两独占线程就绪同步）主机预验证，`PROTOCOL`/`IO`/`NOMEM` 确定性注入与独立对端原始字节核对未在本项执行，V-05、V-09、V-10、V-12、V-22 仍未通过；T009 主机证据仅覆盖 RPC 客户端单预算往返、未提交/已提交超时与旧 REQ 丢弃及重建、迟到应答隔离、REP 待收/待答阶段与容量不足仍待答、待答参数/上限错误保持阶段与合法换答、回复容量小 1 不可重取、五个 C 符号导出及 `Rpc.*` 契约主机预验证，`PROTOCOL`/`IO`/`NOMEM` 确定性注入、重建失败注入、独立对端原始字节核对与多帧/多进程场景未在本项执行，V-04、V-06、V-07、V-09、V-10、V-12 仍未通过；T010 主机证据仅覆盖 M1 句柄/长度槽/非零长度空数据指针守卫与长度槽清零、四角色非法 call/send/recv `STATE` 与阶段保持、合法 `M+1` 缓冲本地 `LIMIT`/`STATE` 优先级、待答 `LIMIT` 保持阶段、流与 RPC 请求/回复零容量/少 1/相等/更大/空帧表驱动、需重建阶段错误后合法重建及负对照检出能力主机预验证，`PROTOCOL`/`IO`/`NOMEM` 故障注入、独立对端多帧与 `失效仅可关` 状态的确定性到达未在本项执行（留待 T013/T014/T016），V-10、V-12、V-17 仍未通过。Harness 检查通过不代表产品通过；设计获批不代表已验证通信功能、性能或双板运行。

## 交接历史（最新在顶部）

### 2026-12-23 · T010 参数和后置条件矩阵

- **现场**　main 分支，基准提交 `e346a6b576c4a3debb734aa947efab7d9469c648`；工作区含本项新增与修改，未提交、未推送。
- **处理**　按获批计划 T010：新增 `tests/contract/arguments.cpp`（仅公开头与共享库 `ibcs`；`Arguments.Guard` 种子 `ibcsRecvMessage(tx, buf, 4, &n, 0)` 返回 `STATE`、长度槽 99 清零、缓冲哨兵 `0xA5` 不变，并以四角色表驱动非法 call/send/recv `STATE` 及错误后合法操作 `TIMEOUT` 证明阶段保持；`Arguments.ParameterGuards` 覆盖空句柄、必填长度槽、非零长度空数据指针 `INVALID` 与长度槽清零，零长度空指针/零容量空缓冲进入 M2；`Arguments.RoleSequences` 以两个独占线程经互斥量/条件变量同步，覆盖 RPC 服务端待收/待答/回待收、客户端就绪及流角色非法顺序后合法收发；`Arguments.Limit` 以合法 `M+1` 缓冲覆盖四角色 `LIMIT`/`STATE` 优先级、不提交与待答 `LIMIT` 保持阶段；`Arguments.Capacity` 表驱动覆盖流与 RPC 请求/回复零容量/少 1/相等/更大/空帧与整条消费；`Arguments.RebuildPhase` 覆盖已提交超时需重建后非法操作保持阶段、下次调用重建并隔离迟到应答；所有输出缓冲预填哨兵并校验失败不写数据）；`CMakeLists.txt` 将 `tests/contract/arguments.cpp` 加入 `ibcs_contract_tests`（仍仅链接 `ibcs` 与 `GTest::gtest_main`、只经 PUBLIC include 获得公开头）并注册 CTest `T010`（`--gtest_filter=Arguments.*`，超时 120 s）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。经逐项核对 03 §2–§4/§7 与 06 §5.2/§5.3/§6.2/§12，现有 `src/api.cpp`/`src/channel.cpp` 已具备全部 M1 指针/长度槽/空句柄检查与 M2 角色/阶段守卫，无需修改产品源码；未修改设计、需求、追溯矩阵、公开头与版本脚本。
- **红灯与复测**　按执行约定 #2 不破坏正确实现制造假红：先在未修改树运行 `check_case T010` 确认 `Arguments.*` 6 个 GTest 全部通过（基线记录于 `red.log`），再在 `/tmp` 临时副本进行负对照：移除 `src/api.cpp` `ibcsRecvMessage` 的长度槽清零后 `Arguments.*` 6/6 失败；交换 `src/channel.cpp` `sendMessage` 阶段/上限检查顺序后 `Arguments.Limit` 失败（返回 `LIMIT` 而非 `STATE`）；放宽 `recvMessage` 角色/阶段守卫接受 `STREAM_TX` 后 `Arguments.Guard` 与 `Arguments.RoleSequences` 失败；三组均编译链接正常，仅行为断言失败（`mutation_*_ctest_exit=8`），临时副本已删除，产品源码未改。最终 `check_case T010` 退出 0（`Arguments.*` 6 个 GTest 通过），`ctest -R '^T010$' --repeat until-fail:20 --output-on-failure` 20 次通过，`regress_host` 10/10 通过（`T001`–`T010`）。`./scripts/verify.sh` 退出码 0（26 个自写 C/C++ 源文件基础规则/格式/编码规范机检通过、9 个设计文档代码块通过、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T010` 10 个用例全部执行）；`./scripts/verify.sh --self-test` 退出码 0（50 / 50）。`nm -D --defined-only` 与 `readelf --dyn-syms` 确认 `libibcs.so` 仅导出五个 `GLOBAL DEFAULT` C 符号、内部 C++ 符号均为 local；`ibcs_contract_tests` 编译命令仅含 `include/` 且链接 `libibcs.so`；`src/api.cpp`/`src/channel.cpp` 与基准提交无差异；`失效仅可关` 经源码核对 `invalidateChannel` 后仅可关闭，公开单帧 API 无故障注入时不可确定性到达，留待 T013/T014/T016。未运行双板验证。
- **证据**　`evidence/V-10/2026-12-23-dev/T010/01/`（`summary.md`、`environment.txt`、`red.log`、`green.log`、`inspect.log`、`verify.log`、`self-test.log`、`git-state.txt`），`evidence/V-12/2026-12-23-dev/T010/01/summary.md` 与 `evidence/V-17/2026-12-23-dev/T010/01/summary.md` 为共享原件索引。V-10、V-12、V-17 仍为“未执行”（仅主机预验证）。
- **下一步**　按 NEXT.md 单步约定执行 T011；每次只执行一个获批编号。

### 2026-12-23 · T009 RPC 往返与服务端阶段

- **现场**　main 分支，基准提交 `bbe363e5866da6b14c0e6c38f84cbdc18b332d91`；工作区含本项新增与修改，未提交、未推送。
- **处理**　按获批计划 T009：在 `src/channel.cpp` 新增匿名 `releaseSocket`（以 `closeFailure` 零 LINGER 关闭并释放）与 `markNeedsRebuild` 并让 `invalidateChannel` 复用；新增 `callChannel`（仅 `RPC_CLIENT`，仅接受 `READY`/`NEEDS_REBUILD`，先检查角色/阶段/`M+1` 本地 `LIMIT`；需重建时经 `IBCS_SOCKET_T::open` 以原端点和选项新建 REQ，与后续发送/接收共享入口 `IBCS_DEADLINE_T`，重建失败以 `NOMEM`/`IO` 失效且不提交新请求；以 M3 `send` 成功为提交分界，未提交 `TIMEOUT` 保持 `READY`，`IO`/`NOMEM` 失效；提交后 `recv` 的 `OK`/`TOO_SMALL` 写 `*replyLen` 并回 `READY`，`TOO_SMALL` 已消费整条回复且缓冲区不变，`TIMEOUT` 用 `closeFailure` 释放旧 REQ 并置 `NEEDS_REBUILD`，`PROTOCOL`/`IO`/`NOMEM` 失效；不自动重放）；扩展 `sendMessage` 支持 `STREAM_TX` 可发与 `RPC_SERVER` 待答（待答 `OK` 回待收、`TIMEOUT`/`IO`/`NOMEM` 失效，`INVALID`/`LIMIT` 保持待答，错误顺序本地 `STATE`），扩展 `recvMessage` 支持 `STREAM_RX` 可收与 `RPC_SERVER` 待收（`OK`/`TOO_SMALL` 进待答、`TIMEOUT` 保持待收、`PROTOCOL`/`IO`/`NOMEM` 失效；待答重复接收 `STATE`）；在 `src/api.cpp` 实现 `ibcsCallChannel`（`replyLen` 必填并先清零、空通道与非零长度空请求/回复缓冲 `INVALID`、单次构造预算、兜底异常映射）；`CMakeLists.txt` 将 `tests/contract/rpc.cpp` 加入 `ibcs_contract_tests`（仍仅链接 `ibcs` 与 `GTest::gtest_main`、只经 PUBLIC include 获得公开头）并注册 CTest `T009`（`--gtest_filter=Rpc.*`，超时 120 s）；新增 `tests/contract/rpc.cpp`（`Rpc.ShortRequest`、`Rpc.EntryGuards`、`Rpc.ServerPhase`、`Rpc.ReplyTooSmall`、`Rpc.UnconnectedTimeout`、`Rpc.TimeoutRebuild`；服务端与客户端分属两个独占线程，以互斥量与条件变量同步打开、迟答释放、客户端完成与收尾，无固定睡眠；服务端在末次回复后等待客户端完成再关闭，避免依赖关闭后的末条送达）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。未修改设计、需求、追溯矩阵、公开头与版本脚本；`libibcs.so` 现导出 `ibcsOpenChannel`、`ibcsCloseChannel`、`ibcsCallChannel`、`ibcsSendMessage`、`ibcsRecvMessage` 五个 C 符号。规范说明：产品沿用获批设计的 `std::unique_ptr` 托管/重建 socket（动态分配为设计规定），测试使用 `std::thread`/`std::mutex`/`std::condition_variable` 作夹具（不在产品库内），其余可机检与自查项符合规范。
- **红灯与复测**　实现前以 `src/channel.cpp` 的 `callChannel` 与 `src/api.cpp` 的 `ibcsCallChannel` 占位实现（恒返回 `IBCS_IO`，REP 分支仍按 T008 拒绝）运行 `check_case T009` 失败（`check_case_exit=8`，`Rpc.*` 6 个 GTest 全部因行为断言失败，编译与链接正常，非依赖/路径/框架错误；见 `red.log`）；实现后 `check_case T009` 退出 0（`Rpc.*` 6 个 GTest 通过），`ctest -R '^T009$' --repeat until-fail:20 --output-on-failure` 20 次通过，`regress_host` 9/9 通过（`T001`–`T009`）。`./scripts/verify.sh` 退出码 0（25 个自写 C/C++ 源文件基础规则/格式/编码规范机检通过、9 个设计文档代码块通过、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T009` 9 个用例全部执行）；`./scripts/verify.sh --self-test` 退出码 0（50 / 50）。`nm -D --defined-only` 与 `readelf --dyn-syms` 确认 `libibcs.so` 仅导出上述五个 `GLOBAL DEFAULT` C 符号，内部 C++ 符号均为 local；`ibcs_contract_tests` 编译命令仅含 `include/` 且链接 `libibcs.so`；`PROTOCOL`/`IO`/`NOMEM` 失效清理与重建路径已实现并源码核对，重建失败注入、`PROTOCOL`/`IO`/`NOMEM` 确定性注入与独立对端原始字节核对未在本项执行。未运行双板验证。
- **证据**　`evidence/V-04/2026-12-23-dev/T009/01/`（`summary.md`、`environment.txt`、`red.log`、`green.log`、`inspect.log`、`verify.log`、`self-test.log`、`git-state.txt`），`evidence/V-06/2026-12-23-dev/T009/01/summary.md`、`evidence/V-07/2026-12-23-dev/T009/01/summary.md`、`evidence/V-09/2026-12-23-dev/T009/01/summary.md`、`evidence/V-10/2026-12-23-dev/T009/01/summary.md` 与 `evidence/V-12/2026-12-23-dev/T009/01/summary.md` 为共享原件索引。V-04、V-06、V-07、V-09、V-10、V-12 仍为“未执行”（仅主机预验证）。
- **下一步**　按 NEXT.md 单步约定执行 T010；每次只执行一个获批编号。

### 2026-12-23 · T008 单帧流与非阻塞等待

- **现场**　main 分支，基准提交 `58f7d8f25d6e4b4bcc002e0b5e72d7f2db93a3eb`；工作区含本项新增与修改，未提交、未推送。
- **处理**　按获批计划 T008：在 `src/transport.cpp` 新增匿名等待辅助 `waitReady`（`std::array<zmq::pollitem_t, 1>` 可变 poll 项、`zmq::poll` 的 `std::chrono::milliseconds` 重载，按同一 `IBCS_DEADLINE_T` 重算 `EINTR` 与分片返回 0）并实现 `IBCS_SOCKET_T::send`/`recv`（`send_flags::dontwait`/`recv_flags::dontwait`、有值且长度为 0 视为成功、`EAGAIN`/`EINTR`/虚假就绪回到同一预算、显式 0 每阶段最多一次尝试；接收先查 `more()` 得 `PROTOCOL` 再比容量得 `TOO_SMALL`，仅 OK 复制、仅 OK/`TOO_SMALL` 写 `actualLen`，`ENOMEM`/`std::bad_alloc`→`NOMEM`、其余→`IO`）；在 `src/channel.cpp` 新增 `invalidateChannel`（以 `closeFailure` 零 LINGER 关闭并置 `INVALID`）并实现 `sendMessage`/`recvMessage`（仅 `STREAM_TX` 可发与 `STREAM_RX` 可收，方向/阶段检查后检查 M+1 `LIMIT`，超时保持阶段，`PROTOCOL`/`IO`/`NOMEM` 失效，仅 OK/`TOO_SMALL` 写 `*actualLen`）；在 `src/api.cpp` 新增 `ibcsSendMessage`/`ibcsRecvMessage`（校验指针、`ibcsRecvMessage` 先清零非空长度槽、每次入口构造一次预算、兜底异常映射）；`CMakeLists.txt` 将 `tests/contract/stream.cpp` 加入 `ibcs_contract_tests`（仍仅链接 `ibcs` 与 `GTest::gtest_main`、只经 PUBLIC include 获得公开头）并注册 CTest `T008`（`--gtest_filter=Stream.*`，超时 120 s）；新增 `tests/contract/stream.cpp`（7 个 GTest，含两独占线程与条件变量就绪同步，无固定睡眠）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。未修改设计、需求、追溯矩阵、公开头与版本脚本；`libibcs.so` 新增导出 `ibcsSendMessage`、`ibcsRecvMessage`（当前共 4 个 C 符号，`ibcsCallChannel` 仍未定义）。规范说明：未新增产品动态分配或库内线程；测试使用 `std::thread`/`std::mutex`/`std::condition_variable` 作夹具（不在产品库内），其余可机检与自查项符合规范。
- **红灯与复测**　实现前以 `src/transport.cpp`/`src/channel.cpp`/`src/api.cpp` 占位实现（六个流函数恒返回 `IBCS_IO`）运行 `check_case T008` 失败（`check_case_exit=8`，`Stream.*` 7 个 GTest 全部因行为断言失败，非依赖/路径/框架错误；见 `red.log`）；实现后 `check_case T008` 退出 0（`Stream.*` 7 个 GTest 通过），连续重复 20 次通过，`regress_host` 8/8 通过（`T001`–`T008`）。`./scripts/verify.sh` 退出码 0（24 个自写 C/C++ 源文件基础规则/格式/编码规范机检通过、9 个设计文档代码块通过、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T008` 8 个用例全部执行）；`./scripts/verify.sh --self-test` 退出码 0（50 / 50）。`nm -D --defined-only` 与 `readelf --dyn-syms` 确认 `libibcs.so` 仅导出 `ibcsOpenChannel`、`ibcsCloseChannel`、`ibcsSendMessage`、`ibcsRecvMessage` 四个 `GLOBAL DEFAULT` C 符号，`ibcsCallChannel` 无定义，内部 C++ 符号均为 local；`ibcs_contract_tests` 编译命令仅含 `include/` 且链接 `libibcs.so`；`PROTOCOL`/`IO`/`NOMEM` 失效清理已实现并源码核对，确定性注入与独立对端原始字节核对未在本项执行。未运行双板验证。
- **证据**　`evidence/V-05/2026-12-23-dev/T008/01/`（`summary.md`、`environment.txt`、`red.log`、`green.log`、`inspect.log`、`verify.log`、`self-test.log`、`git-state.txt`），`evidence/V-09/2026-12-23-dev/T008/01/summary.md`、`evidence/V-10/2026-12-23-dev/T008/01/summary.md`、`evidence/V-12/2026-12-23-dev/T008/01/summary.md` 与 `evidence/V-22/2026-12-23-dev/T008/01/summary.md` 为共享原件索引。V-05、V-09、V-10、V-12、V-22 仍为“未执行”（仅主机预验证）。
- **下一步**　按 NEXT.md 单步约定执行 T009；每次只执行一个获批编号。

### 2026-12-23 · T007 句柄开关与 ABI 保护

- **现场**　main 分支，基准提交 `1ea755a4da1f93d66f2a34debaf45c705746b1bd`；工作区含本项新增与修改，未提交、未推送。
- **处理**　按获批计划 T007：新增 `src/channel.hpp`（全局 `struct IBCS_CHANNEL_T` 仅在库内定义，持有端点副本、角色、内部阶段枚举 `IBCS_CHANNEL_PHASE_E` 与唯一 `std::unique_ptr<IBCS_SOCKET_T>`，声明 M2 五个接口）与 `src/channel.cpp`（`openChannel` 校验角色与端点、解析复制端点、经 `IBCS_SOCKET_T::open` 创建唯一 socket，临时句柄成功后才移交 `*out`，失败不改槽并就地映射 `std::bad_alloc`→`NOMEM`、其余异常→`IO`；`closeChannel` 先保存 `closeNormal()` 结果再释放句柄并清槽，空槽返回 `OK`，外层空指针 `INVALID`；`callChannel`/`sendMessage`/`recvMessage` 留待 T008/T009，无假成功桩）；新增 `src/api.cpp`（仅定义 `ibcsOpenChannel`、`ibcsCloseChannel` 两个 `extern "C"` 函数并显式 `__attribute__((visibility("default")))`，检查外层空指针、已占用槽与空槽重复关闭，委托 M2 并兜底异常映射 `NOMEM`/`IO`，未实现三入口不定义）；新增 `src/ibcs.map`（版本脚本仅五个公开名称白名单，其余 `local: *;`）；`CMakeLists.txt` 将 `src/channel.cpp` 加入 `ibcs_core`，建立默认隐藏 + `VISIBILITY_INLINES_HIDDEN` 的共享库 `ibcs`（`src/api.cpp`，PRIVATE include `src/`、PRIVATE 链接 `ibcs_core`，PUBLIC include 构建/安装接口与 `IBCS_CONFIG_DEFINITIONS`，链接版本脚本）与 `ibcs_contract_tests`（`tests/contract/lifetime.cpp`，仅链接 `ibcs` 与 `GTest::gtest_main`，仅经 `ibcs` PUBLIC include 使用公开头、不暴露 `src/`），注册 CTest `T007`（`--gtest_filter=Lifetime.*`，超时 120 s）；新增 `tests/contract/lifetime.cpp`（`Lifetime.OpenCloseAllRoles`、`Occupied`、`NullOuter`、`EmptySlot`、`InvalidArguments`、`BindConflict`）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。未修改设计、需求、追溯矩阵与公开头；T007 不安装/不交付共享库（安装留待 T011）。规范说明：按 06 设计使用 `std::unique_ptr` 托管句柄与 socket（动态分配为设计规定，异常在 `noexcept` 内捕获映射），与 V0.3 MISRA Dir 4.12 禁用动态内存分配的通用要求不同，按获批设计登记（同 T006）；其余可机检与自查项符合规范。
- **红灯与复测**　实现前以 `src/api.cpp`/`src/channel.cpp` 占位实现（两 C 入口与两个 M2 函数恒返回 `IBCS_IO`）运行 `check_case T007` 失败（`check_case_exit=8`，`Lifetime.*` 6 个 GTest 全部因行为断言失败，非依赖/路径/框架错误；见 `red.log`）；实现后 `check_case T007` 退出 0（`Lifetime.*` 6 个 GTest 通过），`regress_host` 7/7 通过（`T001`–`T007`）。`./scripts/verify.sh` 退出码 0（23 个自写 C/C++ 源文件基础规则/格式/编码规范机检通过、9 个设计文档代码块通过、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T007` 7 个用例全部执行）；`./scripts/verify.sh --self-test` 退出码 0（50 / 50）。`nm -D --defined-only` 与 `readelf --dyn-syms` 确认 `libibcs.so` 仅导出 `ibcsOpenChannel`、`ibcsCloseChannel` 两个 `GLOBAL DEFAULT` C 符号，内部 C++ 符号均为 local 且不进入动态符号表，未实现三入口无定义；`ibcs_core` 中 `openChannel`/`closeChannel` 为 `GLOBAL HIDDEN`；`readelf -d` 显示 `NEEDED libzmq.so.5`；契约测试编译命令仅含 `include/` 而不含 `src/`。未运行双板验证。
- **证据**　`evidence/V-08/2026-12-23-dev/T007/01/`（`summary.md`、`environment.txt`、`red.log`、`green.log`、`exports-inspect.log`、`verify.log`、`self-test.log`、`git-state.txt`），`evidence/V-12/2026-12-23-dev/T007/01/summary.md` 与 `evidence/V-17/2026-12-23-dev/T007/01/summary.md` 为共享原件索引。V-08、V-12、V-17 仍为“未执行”（仅主机预验证）。
- **下一步**　按 NEXT.md 单步约定执行 T008（单帧流与非阻塞等待）；每次只执行一个获批编号。

### 2026-12-23 · T006 四角色创建与回滚

- **现场**　main 分支，基准提交 `bfd9e8f422b26a982d557443bc631657bcda9006`；工作区含本项新增与修改，未提交、未推送。
- **处理**　按获批计划 T006：新增 `src/transport.hpp`（按 06 §6.3 声明 `IBCS_SOCKET_T`，私有前向声明 `zmq::socket_t`，`send`/`recv` 留待 T008）与 `src/transport.cpp`（`open` 经 M6 `getContext` 创建 socket，先设 `LINGER=0` 再设 `maxmsgsize`（M 转 `int64_t`）、`sndhwm`、`rcvhwm`（`int`），仅 `IBCS_RPC_CLIENT` 设 `IMMEDIATE=true`；REP/PUSH 绑定、REQ/PULL 连接；临时 `unique_ptr` 唯一所有者仅在全部成功后移交 `out`，失败回滚并保持 `out` 为空；`ENOMEM`/`std::bad_alloc` → `NOMEM`，其余 → `IO`；`closeNormal` 先设 1000 ms 有限 LINGER，设置失败仍关闭并返回 `IO`；`closeFailure` 沿用零 LINGER；析构清理残留 socket）；新增 `tests/support/ports.hpp`（声明）与 `tests/support/ports.cpp`（实现，头文件只放声明）：OS 回环空闲端口分配与固定缓冲端点格式化；`tests/unit/socket_open.cpp` 内 `openFreshEndpoint` 仅在 `IO` 竞争时按上限重选端口、`NOMEM` 停止（有意重复绑定不重选），含 `SocketOpen.Rollback`、`PortReselect`、`BindRoles`、`ConnectRoles`、`RolePairs`、`FailureRollback`、`CloseCleanup`、`InvalidRole`；`CMakeLists.txt` 将 `src/transport.cpp` 加入隐藏 PIC 的 `ibcs_core`，`tests/support/ports.cpp` 与 `tests/unit/socket_open.cpp` 加入 `ibcs_unit_tests` 并加入 `tests/` 头文件目录以引用 `tests/support/ports.hpp`，注册 CTest `T006`（`--gtest_filter=SocketOpen.*`，超时 120 s）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。未修改设计、需求、追溯矩阵与公开头。规范偏差说明：按获批设计 06 §6.3/§12.2 以 `std::unique_ptr` 托管临时唯一所有者与 socket（动态分配为设计规定，异常在 `open` 内捕获、映射与回滚），与 V0.3 MISRA Dir 4.12 禁用动态内存分配的通用要求不同，按获批设计登记；其余可机检与自查项符合规范。
- **红灯与复测**　实现前以 `open` 恒返回 `IBCS_IO` 的占位实现运行 `check_case T006` 失败（`check_case_exit=8`，`SocketOpen.*` 8 个 GTest 中 6 个打开类用例因返回 `IO` 而行为断言失败，`PortReselect`/`InvalidRole` 通过；见 `red.log`）；实现后 `check_case T006` 退出 0（`SocketOpen.*` 8 个 GTest 通过），`regress_host` 6/6 通过（`T001`–`T006`）。`./scripts/verify.sh` 退出码 0（19 个自写 C/C++ 源码基础规则/格式/编码规范机检通过、9 个设计文档代码块通过、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T006` 6 个用例全部执行）；`./scripts/verify.sh --self-test` 退出码 0（50 / 50）。`readelf` 显示 `IBCS_SOCKET_T::open`/`closeNormal`/`closeFailure`/析构为 `GLOBAL HIDDEN`；核心库无 `send`/`recv` 定义；仅 M3/M6 源码包含 `<zmq.hpp>`；`ldd` 解析 `libzmq.so.5` 至依赖前缀。未运行双板验证。
- **证据**　`evidence/V-08/2026-12-23-dev/T006/01/`（`summary.md`、`environment.txt`、`red.log`、`green.log`、`core-inspect.log`、`verify.log`、`self-test.log`、`git-state.txt`），`evidence/V-12/2026-12-23-dev/T006/01/summary.md`、`evidence/V-18/2026-12-23-dev/T006/01/summary.md` 与 `evidence/V-21/2026-12-23-dev/T006/01/summary.md` 为共享原件索引。V-08、V-12、V-18、V-21 仍为“未执行”（仅主机预验证）。
- **下一步**　按 NEXT.md 单步约定执行 T007（句柄开关与 ABI 保护）；每次只执行一个获批编号。

### 2026-12-23 · T005 共享 context

- **现场**　main 分支，基准提交 `72e6e335865ccf5ba3091bbe3cd180c622ab211e`；工作区含本项新增与修改，未提交、未推送。
- **处理**　按获批计划 T005：新增 `src/context.hpp`（M6 `getContext` 声明，包含 `<zmq.hpp>`）与 `src/context.cpp`（按 06 §5.7/§6.3 用函数局部静态指针 `new zmq::context_t()` 线程安全惰性创建进程级 context，使用无参构造沿用默认 1 个 I/O 线程与 socket 限额，成功后不删除、不调用 `zmq_ctx_term`，热路径无锁）；`CMakeLists.txt` 将 `src/context.cpp` 加入隐藏 PIC 的 `ibcs_core` 并以 PRIVATE 链接 `cppzmq`（传递链接 `libzmq`），`tests/unit/context.cpp` 加入 `ibcs_unit_tests` 并单独链接 `cppzmq`，注册 CTest `T005`（`--gtest_filter=Context.*`）：`Context.FirstUse`（独立进程内两线程经屏障并发首次调用并断言同一稳定引用）、`Context.IndependentSockets`（两线程各自打开测试 socket、关闭其一后引用稳定且 socket 句柄不同）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。规范偏差说明：`getContext` 按获批设计 06 §5.7 使用函数局部静态指针实现线程安全惰性进程单例（C++11 保证仅初始化一次、热路径只读），与 V0.3 Rule 7.5 避免 `static` 局部变量的一般指引不同，按设计规定的线程安全单例机制登记。未修改设计、需求与追溯矩阵。
- **红灯与复测**　实现前以线程本地 context 占位实现运行 `check_case T005` 失败（`check_case_exit=8`，`Context.FirstUse` 与 `Context.IndependentSockets` 均因两线程地址不同断言失败；见 `red.log`）；实现后 `check_case T005` 退出 0（`Context.*` 2 个 GTest 通过），`regress_host` 5/5 通过（`T001`–`T005`）。`./scripts/verify.sh` 退出码 0（14 个自写 C/C++ 源码基础规则/格式/编码规范机检通过、9 个设计文档代码块通过、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T005` 5 个用例全部执行）；`./scripts/verify.sh --self-test` 退出码 0（50 / 50）。`ibcs_core` 的 `getContext` 符号为 `GLOBAL HIDDEN`，核心静态库无全局收发锁或共享 socket 符号；未运行双板验证。
- **证据**　`evidence/V-08/2026-12-23-dev/T005/01/`（`summary.md`、`environment.txt`、`red.log`、`green.log`、`core-inspect.log`、`verify.log`、`self-test.log`、`git-state.txt`），`evidence/V-12/2026-12-23-dev/T005/01/summary.md` 与 `evidence/V-18/2026-12-23-dev/T005/01/summary.md` 为共享原件索引。V-08、V-12、V-18 仍为“未执行”（仅主机预验证）。
- **下一步**　按 NEXT.md 单步约定执行 T006（四角色创建与回滚）；每次只执行一个获批编号。

### 2026-12-23 · T004 单调等待预算

- **现场**　main 分支，基准提交 `eb1f639eda5bde0e5a50f17f908ea133f2e02aad`；工作区含本项新增与修改，未提交、未推送。
- **处理**　按获批计划 T004：新增 `src/deadline.hpp`（`IBCS_DEADLINE_T` 两构造、`immediate`/`expired`/`remainingMs`/`nowNs` 声明，私有 `deadlineNs` 与 `immediateOnly`）与 `src/deadline.cpp`（按 06 §5.6/§6.3：`steady_clock` 转纳秒、饱和加法到 `UINT64_MAX`、`nowNs >= deadlineNs` 判到期后作差、先除 1000000 再按余数上取整、截到 `INT32_MAX`；显式 `timeoutMs == 0` 由 `immediate()` 区分于正预算耗尽）；`CMakeLists.txt` 将 `src/deadline.cpp` 加入隐藏 PIC 的 `ibcs_core`，新增 `tests/unit/deadline.cpp` 到 `ibcs_unit_tests` 并注册 CTest `T004`（`--gtest_filter=IBCS_DEADLINE_T.*`）；新增 `Slice`（固定起点剩 1 ns 为 1 ms、恰好到期为 0、30 ms 切片与 `INT_MAX` 截断）、`InterruptedSlices`（多次分片与中断共享同一截止点）、`ZeroBudget`（显式 0 预算与正预算耗尽区分）、`Saturate`（`UINT64_MAX−5` 起点饱和）、`MonotonicNow`（`nowNs()` 单调且可直接构造预算）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。未修改设计、需求与追溯矩阵。
- **红灯与复测**　实现前以占位实现（`deadlineNs` 不含预算、`remainingMs` 与 `nowNs` 返回 0）运行 `check_case T004` 失败（`check_case_exit=8`，`IBCS_DEADLINE_T.*` 5 个用例全部失败，均为行为断言失败；见 `red.log`）；实现后 `check_case T004` 退出 0（`IBCS_DEADLINE_T.*` 5 个 GTest 通过），`regress_host` 4/4 通过（`T001`–`T004`）。`./scripts/verify.sh` 退出码 0（11 个自写 C/C++ 源码基础规则/格式/编码规范机检通过、9 个设计文档代码块通过、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T004` 4 个用例全部执行）；`./scripts/verify.sh --self-test` 退出码 0（50 / 50）。未运行双板验证。
- **证据**　`evidence/V-09/2026-12-23-dev/T004/01/`（`summary.md`、`environment.txt`、`red.log`、`green.log`、`verify.log`、`self-test.log`、`git-state.txt`），`evidence/V-21/2026-12-23-dev/T004/01/summary.md` 为共享原件索引。V-09、V-21 仍为“未执行”（仅主机预验证）。
- **下一步**　按 NEXT.md 单步约定执行 T005（共享 context）；每次只执行一个获批编号。

### 2026-12-23 · T003 端点解析与复制

- **现场**　main 分支，基准提交 `9f0beb8c6de9c2409dc7451c1392c79cea8abe8c`；工作区含本项新增与修改，未提交、未推送。
- **处理**　按获批计划 T003：新增 `src/endpoint.hpp`（`IBCS_ENDPOINT_MAX_LEN` = 32、`IBCS_ENDPOINT_T` 固定缓冲 32 字节含终止符、`parseEndpoint` 声明）与 `src/endpoint.cpp`（按 06 §5.5 严格解析 `tcp://<IPv4>:<port>`，最多检查 28 字节；IPv4 四段 1–3 位十进制、0–255、无前导零、首段 1–223；端口 1–5 位、1–65535、无前导零；完整验证通过后才复制并 NUL 填充）；`CMakeLists.txt` 新增隐藏符号（`CXX_VISIBILITY_PRESET hidden`、`VISIBILITY_INLINES_HIDDEN ON`）的 PIC 静态库 `ibcs_core`（当前仅 `src/endpoint.cpp`，PRIVATE include `src/`/`include/`，PRIVATE 接收 `IBCS_CONFIG_DEFINITIONS`）与单元测试目标 `ibcs_unit_tests`（链接 `ibcs_core` 与 `GTest::gtest_main`，接收相同配置定义），注册 CTest `T003` 运行 `--gtest_filter=IBCS_ENDPOINT_T.*`；新增 `tests/unit/endpoint.cpp`（`IBCS_ENDPOINT_T.Copy`、`RejectTable`、`AcceptTable`，表驱动覆盖空串、通配、主机名、IPv6、首段 0/224、段值 256、端口 0/080/65536、超长/未终止、前后缀与回环正例，失败逐字节比对输出不变）；同步 `docs/build.md`、`docs/testing.md`、`AGENTS.md`。未修改设计、需求与追溯矩阵。
- **红灯与复测**　实现前以返回 `false` 的占位实现运行 `check_case T003` 失败（`check_case_exit=8`，`IBCS_ENDPOINT_T.Copy` 与 `AcceptTable` 因 `parseEndpoint` 返回 `false` 失败；见 `red.log`）；实现后 `check_case T003` 退出 0（`IBCS_ENDPOINT_T.*` 3 个 GTest 通过），`regress_host` 3/3 通过。`./scripts/verify.sh` 退出码 0（8 个自写 C/C++ 源码基础规则/格式/编码规范机检通过、9 个设计文档代码块通过、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`/`T002`/`T003` 3 个用例全部执行）；`./scripts/verify.sh --self-test` 退出码 0（50 / 50）。`ibcs_core` 编译命令含 `-fPIC -fvisibility=hidden -fvisibility-inlines-hidden`，对象符号 `parseEndpoint` 为 `GLOBAL HIDDEN`；覆盖构建中 `ibcs_core` 与 `ibcs_unit_tests` 均收到五个 `-D` 配置定义（含显式 0）。未运行双板验证。
- **证据**　`evidence/V-12/2026-12-23-dev/T003/01/`（`summary.md`、`environment.txt`、`red.log`、`green.log`、`core-inspect.log`、`verify.log`、`self-test.log`、`git-state.txt`），`evidence/V-02/2026-12-23-dev/T003/01/summary.md` 与 `evidence/V-18/2026-12-23-dev/T003/01/summary.md` 为共享原件索引。V-02、V-12、V-18 仍为“未执行”（仅主机预验证）。
- **下一步**　按 NEXT.md 单步约定执行 T004（单调等待预算）；每次只执行一个获批编号。

### 2026-12-23 · 唯一编码规范 V0.3 与接口迁移

- **现场**　main 分支，基准提交 `e71192876167fa1da83136c0e46c061a470d384f`；工作区含本项新增与修改，未提交、未推送。
- **指示与选择**　用户 2026-12-23 提供《辰至半导体嵌入式软件编程规范 V0.3》，要求结合 Superpowers 将其作为唯一编码规范、强制开发 LLM 遵循并替换原规范；用户选择：规范优先于既有设计/接口并修改设计接口；格式基线改为规范风格并重新格式化；文档流程 + verify 机检强制。
- **处理**　新增 `docs/coding-standard.md`（完整 V0.3 文本），`docs/conventions.md` §5 整体替换为唯一规范引用、项目适用解释与强制机制；`AGENTS.md`、`docs/superpowers/handoffs/NEXT.md`、`docs/superpowers/README.md`、实施计划 Global Constraints 与评审提示词、`docs/build.md`、`docs/testing.md` 同步；`docs/requirements/01-input.md` 追加 U12/IN-47，`02-spec.md` R-23/R-26 补 IN-47，`03-verification.md` V-17 更新函数名，重建 `04-trace.md`（12 轮/47 输入/30 规格/23 验证）。公开接口改名与类型调整：`ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage`，`IBCS_CHANNEL_T`/`IBCS_ROLE_E`/`IBCS_STATUS_E`（角色/状态改为 enum typedef），长度改 `uint32_t`；内部 `parseEndpoint`/`getContext`/`openChannel`/`callChannel`/`sendMessage`/`recvMessage`/`closeChannel`、`IBCS_ENDPOINT_MAX_LEN`、`IBCS_CONFIG_E` 枚举、`IBCS_DEADLINE_T`/`IBCS_SOCKET_T`、`closeNormal`/`closeFailure`/`remainingMs`/`nowNs`；`ibcs_config.h` 宏加括号与 U 后缀；全部自写源码补文件头/函数头注释并改英文注释；`.clang-format` 改为 4 空格/80 列/Allman 大括号/禁止 TAB（`IndentExternBlock: NoIndent`），重新格式化 5 个源文件与 9 个设计代码块并同步公开头与设计代码块；`verify.sh` 新增 `scripts/check_coding_standard.py`（行宽 ≤80、禁止直接 printf/assert、禁止 union、C 文件禁止 // 注释）与扩展 `check_doc_code_format.py`（同样机检），`selftest_verify.py` 扩至 50 项。
- **边界**　按用户选择修改已批准设计/计划/需求正文中的命名、类型、排版与规范引用（业务语义与范围不变）；`01-input.md` 原话只追加未改写；历史评审、旧证据与旧交接记录保留原貌；V-12、V-17、V-21 保持“未执行”，仅主机预验证；未执行双板；C 专用 MISRA C 规则适用于 C 代码，C++17 实现按同一命名/类型/排版/注释/安全原则执行（见 conventions §5 项目适用解释）。
- **验证**　WSL2 Ubuntu-22.04 下 `./scripts/verify.sh` 退出码 0（12 轮 / 47 输入 / 30 规格 / 23 验证、5 个源码基础规则/格式/编码规范机检通过、9 个设计文档代码块格式通过、CTest `T001`/`T002` 2 个用例全部执行）；`./scripts/verify.sh --self-test` 退出码 0（50 / 50）；公开头与 03 §1/§6、06 §6.1 逐字 `MATCH`；源码与设计代码块无中文注释。未运行双板验证。
- **证据**　`evidence/V-21/2026-12-23-dev/T002/03/`（`summary.md`、`environment.txt`、`selftest.log`、`verify.log`、`headers-sync.log`、`standard-checks.log`、`git-state.txt`）。
- **下一步**　按 NEXT.md 单步约定执行 T003（端点解析与复制；签名与命名按新规范 `parseEndpoint`/`IBCS_ENDPOINT_T` 等）；每次只执行一个获批编号。

### 2026-12-23 · 强制 clang-format 格式规则

- **现场**　main 分支，基准提交 `c3f761ec472759205552398839b282219a63e468`；工作区含本项修改，未提交、未推送。
- **指示**　用户 2026-12-23：“更新设计文档和当前所有代码中的格式，都没有强制遵循 conventions，在 harness 中将其设置为强制规则”。
- **处理**　以仓库根 `.clang-format`（Google 风格基础、4 空格、100 列、无 TAB）格式化设计文档 `docs/superpowers/specs/` 中全部 9 个 C/C++ 代码块（03 §1/§6 各 1 个、06 §6.1/§6.3 共 7 个）及全部 5 个自写 C/C++ 源文件（`include/ibcs.h`、`include/ibcs_config.h`、`src/config.hpp`、`tests/tools/deps.cpp`、`tests/unit/config.cpp`）；`include/ibcs.h`、`include/ibcs_config.h` 从格式化后的 03 §1/§6 代码块逐字同步，06 §6.1 与 03 §1 一致。`scripts/verify.sh` 新增 clang-format 查找（`CLANG_FORMAT`、PATH、`~/.local/bin`，缺失 `TOOL-MISSING` 退出 2）与强制格式检查：自写 C/C++ 源码逐个 `clang-format --dry-run --Werror`；设计文档 C/C++ 代码块经新增 `scripts/check_doc_code_format.py` 检查。`scripts/selftest_verify.py` 复制 `.clang-format` 与校验脚本到临时仓库并新增 5 项（源码格式合规/不合规、设计文档代码块合规/不合规、缺少 clang-format 返回 2），自测 40→45 项。`docs/conventions.md` §5 将格式规则标为强制并补充工具链已冻结的现状，`AGENTS.md`、`docs/build.md`、`docs/testing.md` 同步强制规则、检查范围与退出码。仅调整格式与同步位置，不改设计语义、接口签名、需求确认等级或 V 项状态；已批准设计文档仍为 `status: approved`。
- **红灯与复测**　新增自测用例后旧验证逻辑 40 / 45 通过（5 项新用例失败）；加入 verify.sh 检查后自测 45 / 45 通过；格式统一前 `verify.sh` 在真实仓库失败（2 个公开头、9 个设计文档代码块格式不合规）；格式化并同步后 `verify.sh` 退出 0（自写源码格式 5 个文件、设计文档代码块 9 个通过；CTest `T001`/`T002` 2 个用例全部执行）。`git diff` 核对设计文档仅代码块空白/换行变化。
- **验证**　WSL2 Ubuntu-22.04 下 `./scripts/verify.sh` 退出码 0；`./scripts/verify.sh --self-test` 退出码 0（45 / 45）；`clang-format --dry-run --Werror` 对 5 个源文件退出 0；`check_doc_code_format.py` 退出 0（9 个代码块）；公开头与设计代码块逐字比对 `MATCH`。未运行双板验证；未修改追溯矩阵。
- **证据**　`evidence/V-21/2026-12-23-dev/T002/02/`（`summary.md`、`environment.txt`、`selftest-red.log`、`verify-format-red.log`、`headers-sync.log`、`verify.log`、`self-test.log`、`git-state.txt`）。
- **下一步**　按 NEXT.md 单步约定执行 T003（端点解析与复制）；每次只执行一个获批编号。

### 2026-12-23 · T002 公开头与预处理配置

- **现场**　main 分支，基准提交 `abebeb7a586e7979eaec6ca6839db07008d23223`；工作区含本项新增与修改，未提交、未推送。
- **处理**　按获批计划 T002：按 03 §1/§6 逐字创建 `include/ibcs.h`、`include/ibcs_config.h`（五个宏、预处理与 C11/C++17 静态断言；与设计正文逐字一致，未对其运行 clang-format）；新增 `src/config.hpp` 提供 M7 `kMaxMessageBytes`/`kSndHwm`/`kRcvHwm`；`CMakeLists.txt` 增加五个配置缓存变量、按非空字符串收集的 `IBCS_CONFIG_DEFINITIONS`（显式 `"0"` 保留），仅在 `-DIBCS_RESULT_PREFER_LATEST=0 -DIBCS_DEFAULT_TIMEOUT_MS=0` 覆盖构建中定义 `ibcs_config_override_tests`（`tests/unit/config.cpp` 的 GTest `Config.ZeroOverride`）；新增 `tests/contract/config.py` 并注册 CTest `T002`：C11/C++17 默认值（含 M7 常量）、边界矩阵 36 组（M 37/38/2147483647/2147483648，SNDHWM/RCVHWM 各 0/1/2147483646/2147483647，超时 0/4294967295/4294967296，策略 0/1/2；首次包含前定义与命令行 `-D` 两种方式）、合法表达式、未定义标识符与 `2 & 1` 拒绝、缺失头文件负例、显式 0 直接编译运行、独立覆盖构建核对编译定义与 `Config.ZeroOverride`。同步 `AGENTS.md`、`docs/build.md`、`docs/testing.md`。
- **Ruling**　① 显式 0 静态断言无法在默认配置目标中编译，新增仅测试用的覆盖编译目标 `ibcs_config_override_tests`（不在默认构建定义、不安装），由 `config.py` 以覆盖缓存变量配置独立构建运行；若改回并入通用单测目标，需处理未来单测在极值覆盖下编译的耦合。② 公开头保持与获批 03 正文逐字一致，不套用 clang-format（内部 `src/config.hpp`、`tests/unit/config.cpp` 已格式化并通过 `clang-format --dry-run --Werror`）。
- **红灯与复测**　实现前 `check_case T002` 失败（exit 8，默认配置编译因缺少 `include/ibcs.h`）；实现后 `configure_host build/host && check_case T002` 退出 0（`PASS: T002 公开头与预处理配置`，矩阵 36 组、覆盖构建与 GTest 通过），`regress_host` 2/2 通过。`./scripts/verify.sh` 退出码 0（C/C++ 源码静态规则 5 个文件通过；主机构建与 CTest 2 个用例全部执行）；`./scripts/verify.sh --self-test` 退出码 0（40 / 40）。未修改验证逻辑与追溯来源。
- **证据**　`evidence/V-21/2026-12-23-dev/T002/01/`（`summary.md`、`environment.txt`、`red.log`、`green.log`、`override-detail.log`、`headers-inspect.log`、`verify.log`、`self-test.log`、`git-state.txt`），`evidence/V-12/2026-12-23-dev/T002/01/summary.md` 与 `evidence/V-17/2026-12-23-dev/T002/01/summary.md` 为共享原件索引。V-12、V-17、V-21 仍为“未执行”（仅主机预验证）。
- **下一步**　按 NEXT.md 单步约定执行 T003（端点解析与复制）；每次只执行一个获批编号。

### 2026-12-23 · 每步提交与推送 Stop hook

- **现场**　main 分支；按用户指示先将前序设计/计划文档与 T001 改动作为基线提交 `0fcdd78` 并 push 至 `origin/main`（基准 `bd66bfa`）。随后实现本项并提交推送。
- **处理**　用户 2026-12-23 授权每个步骤/任务完成并验证通过后提交并 push（含功能与基线信息）。新增 `.claude/settings.json`（Stop hook：Git Bash/Linux shell 探测 `python`/`python3`，超时 600 s）与 `.claude/hooks/step_commit.py`：无 `.git/ibcs-step.json` 或 `stop_hook_active=true` 静默退出；有 marker 时要求 `STATUS.md` 已更新，经 WSL（Windows 宿主）或本机运行 `./scripts/verify.sh`，本步改动 `scripts/verify.sh`/`scripts/selftest_verify.py` 或 marker `self_test=true` 时追加 `--self-test`；失败退出 2 不提交并反馈原因；成功后使用 `git -c core.autocrlf=true` 执行 `git add -A`、提交（`功能:` 来自 marker，`基线:` 自动解析获批计划版本、T 任务 R/S/V、基线提交、验证结果、证据路径）并 `git push origin HEAD`，删除 marker；push 失败保留本地提交并报告。更新 `AGENTS.md`、`docs/conventions.md`、`docs/superpowers/handoffs/NEXT.md`，记录授权、marker 字段与各 Agent 执行方式。
- **验证**　`python .claude/hooks/step_commit.py --self-test` 10/10 通过（WSL `python3` 与 Windows Python 3.12）；临时仓库集成测试全部通过（WSL/Linux 与 Windows 路径经 WSL 验证）：无 marker 静默、循环保护、STATUS 未更新拒绝、验证失败不提交、成功提交/push 与信息字段、verify 脚本变更触发 `--self-test`；`./scripts/verify.sh` 退出码 0；`./scripts/verify.sh --self-test` 退出码 0（40/40）。
- **下一步**　不变：收到「下一步」执行 T002，按新约定完成后自动提交并 push。

### 2026-12-23 · T001 主机依赖与测试入口

- **现场**　main 分支，基准提交 `bd66bfa`；工作区含前序未提交修改（设计批准、计划 v1.0、P1/P2 交接）与本项新增/修改。未提交、未推送。
- **处理**　按获批计划 T001 准备隔离主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5 `622fc6dde99ee172ebaa9c8628d85a7a1995a21d`、cppzmq 4.10.0 `c94c20743ed7d4aa37835a5c46567ab0790d4acc`、GTest 1.14.0 `f8d7d77c06936315286eb55f8de22cd23c188571`，独立从上游标签克隆，未使用 `refs/`；clang-format 14.0.6 安装于 `~/.local/bin`）。新增 `CMakeLists.txt`（`CONFIG EXACT` + `NO_DEFAULT_PATH`，核对包目录/头文件/库在前缀内、SONAME、ELF 架构与 cppzmq→libzmq 传递链接；项目源码警告 `-Wall -Wextra -Wpedantic -Werror`）、`.clang-format`、`tests/contract/deps.py`（`Deps.Exact` 正反配置检查）、`tests/tools/deps.cpp`（`ibcs_peer` PUSH/PULL 本地 TCP 探针）；`.gitignore` 忽略 `/build/`；`verify.sh` 在存在 `CMakeLists.txt` 时接入主机构建与 CTest 计数/跳过检测（缺依赖退出码 2），自测扩至 40 项；同步 `AGENTS.md`、`docs/build.md`、`docs/testing.md`。
- **红灯与复测**　实现前 `python3 tests/contract/deps.py` 在缺少工程时失败（exit 1）；实现后 `configure_host build/host && check_case T001` 通过（exit 0，注册 `Total Tests: 1`，T001 用例通过；空前缀配置被拒绝、合法前缀配置通过、探针 `41 00 42` 成功），`regress_host` 通过。
- **验证**　WSL2 Ubuntu-22.04 下 `./scripts/verify.sh` 退出码 0（16 个必需文档、AGENTS.md ≤100 行、6 份 approved 设计、设计元数据与职责边界 6 个、C/C++ 静态规则 1 个文件、追溯检查通过、主机构建与测试 1 个用例全部执行）；`./scripts/verify.sh --self-test` 退出码 0（40/40）；`clang-format --dry-run --Werror tests/tools/deps.cpp` 通过；`ldd build/host/ibcs_peer` 将 `libzmq.so.5` 解析至依赖前缀；`readelf` 核对 ELF64 x86_64 与 SONAME `libzmq.so.5`。未修改设计、需求或 V 项状态；V-03、V-18 仍未通过（仅主机预验证）。
- **证据**　`evidence/V-03/2026-12-23-dev/T001/01/`（`summary.md`、`environment.txt`、`red.log`、`green.log`、`verify.log`、`self-test.log`、`deps-inspect.log`、`git-state.txt`），`evidence/V-18/2026-12-23-dev/T001/01/summary.md` 为共享原件索引。
- **下一步**　按 NEXT.md 单步约定执行 T002（公开头与预处理配置）；每次只执行一个获批编号。

### 2026-12-23 · 批准实施计划 v1.0

- **现场**　main 分支，基准提交 `bd66bfa`；工作区含前序未提交修改（六份设计批准状态、计划 v1.0、P1/P2 交接）。未提交、未推送。
- **批准范围**　用户 2026-12-23 指示“批准计划”。批准对象为 [IBCS 实施计划 v1.0](../plans/2026-12-23-ibcs-implementation.md) 当前版本（P2 已复核，无阻塞遗漏），范围 **T001–T036**。批准不含对计划正文的修订；P2 的 6 项非阻塞建议保留为执行期说明，如需改正文须另行确认。批准前未创建产品源码、构建配置或测试。
- **处理**　计划头部标记“已批准（2026-12-23，范围 T001–T036）”；同步 [plans/README.md](../plans/README.md)、[architecture.md](../../architecture.md)、[docs/superpowers/README.md](../README.md)、[AGENTS.md](../../../AGENTS.md) 当前阶段摘要与日期、[build.md](../../build.md)、[testing.md](../../testing.md) 与本页阶段表/断点/下一步。阶段由实施计划转入实现与验证（下步 T001）；未修改设计、需求或 V 项状态。
- **验证**　WSL2 Ubuntu-22.04 下 `./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 行数检查、6 份设计 `status: approved`、设计元数据与职责边界 6 个、追溯 11 轮 / 46 输入 / 30 规格 / 23 验证、2 项登记通过）；`git diff --check` 通过；计划相对链接核对无断链。未运行产品测试或双板验证（尚无产品源码与构建配置）。
- **下一步**　收到「下一步」时按 NEXT.md 执行 T001（主机依赖与测试入口），每次只执行一个获批编号。

### 2026-12-23 · P2 实施计划复核

- **现场**　main 分支，基准提交 `bd66bfa`；工作区保留 P1 未提交修改（计划 v1.0 与导航、STATUS）。本轮只读复核，未修改计划、设计、需求或 V 项状态。
- **复核对象**　[IBCS 实施计划 v1.0](../plans/2026-12-23-ibcs-implementation.md)（T001–T036）。
- **结果**　未发现阻塞性遗漏。36 个任务锚点与明细一一对应；所有前置任务编号小于本任务，依赖无环；R-01 至 R-30、S01 至 S08、V-01 至 V-23 在总表全覆盖；相对链接可解析；接口索引与获批 03 §1、06 §6.3 一致；抽查 T002–T024 用例断言与 03/04/06 关键后置条件一致；七组多前置任务（T006、T020、T021、T023、T025、T032、T035）与其他任务衔接一致；证据目录与 `check.py` 只读→语义核对→`--write` 流程符合要求；R-30/V-23 与板端参数保留为未决分支。
- **建议（非阻塞，6 项，待用户决定是否在批准前修订计划）**
  1. T001 · `verify.sh` 接入产品构建后如何取得 `HOST_DEPS`（环境变量或固定路径）、缺依赖时的行为与退出码未约定；“自测覆盖缺依赖”需据此明确。
  2. T026 · 目标依赖前缀（libzmq 4.3.5、cppzmq 4.10.0 用 BSP 工具链交叉构建）的准备步骤与留证未归属任务，仅列为 T026 前置核验；BSP 工具链、sysroot 与目标 ABI 尚未提供。
  3. T001 · WSL 快照缺 `libzmq3-dev`、`cppzmq-dev`、`clang-format`，系统 GTest 1.11.0-3 不满足 1.14.0，`refs/` 禁止用于构建；固定版本源码获取途径（网络或离线归档）与校验值记录未写明。
  4. T013/T023 · `build/m38`、`build/ordered` 独立构建树由“外层”调度，但未指名外层脚本与调用顺序；build/host 同名 CTest 的职责边界与复测命令序列建议写明。
  5. T024 · `Restart.Instance` 断言 `e.instance == "Y"` 为字符串，与 T018 Event 的 u64 编码及 T024 实现的整型实例代号不一致，建议改为整型常量。
  6. T011 或 T036 · 06 §9.2 主机层“源码依赖扫描”（产品源码仅 M3/M6 接触 cppzmq/libzmq）未显式归属主机任务（T034 已含板端扫描），建议补一次主机源码/包含扫描并留证。
- **验证**　WSL2 Ubuntu-22.04 下 `./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 75 行、6 份设计 `status: approved`、设计元数据与职责边界 6 个、追溯 11 轮 / 46 输入 / 30 规格 / 23 验证、2 项登记通过）；另以只读 Python 脚本核对计划 36 个锚点与明细、相对链接、R/S/V 总表覆盖与前置顺序。未运行产品测试或双板验证。
- **下一步**　等待用户明确批准计划版本和范围；批准后按 NEXT.md 从 T001 起逐项执行。复核建议由用户决定是否在批准前修订计划。

### 2026-12-23 · P1 完整实施计划

- main 基准提交 `bd66bfa`，开始时工作区干净。核实 01–06 均已于 2026-12-23 获批。按 B05、ADR-0001 至 ADR-0005 与 [单步约定](NEXT.md#step) 编写 [IBCS 实施计划 v1.0](../plans/2026-12-23-ibcs-implementation.md)。计划待审，未获得执行批准。
- T001–T025 是主机开发及模拟，T026 交叉构建，T027–T034 真实双板，T035–T036 门禁和交付复核。保留 R-30/V-23 与板端预算分支。未创建产品代码、构建配置或测试，未修改设计、需求和 V 项状态。
- 自查总表与明细编号一一对应、依赖无环，覆盖 R-01 至 R-30、S01 至 S08、V-01 至 V-23。WSL2 Ubuntu-22.04 的 `./scripts/verify.sh` 退出码 0，文档结构、六份设计审批标记和 B05 追溯检查通过。相对链接及 `git diff --check` 通过。未运行产品测试或双板验收。
- 下次执行 P2。计划复核后等待用户批准，再按授权范围逐项执行。

### 2026-12-23 · 设计文档批准（status: approved）

- **现场**　main 分支，工作区含本日前面未提交修改（P0 评审与评审标记），未提交、未推送。
- **批准范围**　用户 2026-12-23 指示“将设计文档都标为评审通过，可开发状态”。批准对象为六份设计文档当前版本：[01 需求说明](../specs/2026-12-22-ibcs-01-requirements-design.md)、[02 架构设计](../specs/2026-12-22-ibcs-02-architecture-design.md)、[03 接口设计](../specs/2026-12-22-ibcs-03-interface-design.md)、[04 关键场景详细设计](../specs/2026-12-22-ibcs-04-scenarios-design.md)、[05 ZeroMQ 帧与协议参考](../specs/2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)、[06 详细设计说明书](../specs/2026-12-22-ibcs-06-detailed-design.md)。批准日期 2026-12-23；批准不改变 B05 需求基线确认等级，不改变任何 V 项验收状态，不代表产品测试或双板验证通过。
- **处理**　六份文档 `status: draft` → `approved`，元数据记录 `approved: 2026-12-23`，标题标“已评审、已批准”；06 §5.9 / §11.2 最小日志方案随当前版本获批，DR-30 在[06 详细评审](../reviews/2026-12-23-06-detailed-design-review.md)关闭；同步设计入口、[architecture.md](../../architecture.md)、[plans/README.md](../plans/README.md)、[build.md](../../build.md)、[testing.md](../../testing.md)、[NEXT.md](NEXT.md)、[AGENTS.md](../../../AGENTS.md) 与本页阶段表。阶段由 D01 设计评审转入实施计划（P1 待执行）；未创建产品源码、构建配置或测试。
- **验证**　WSL2 Ubuntu-22.04 下 `./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 75 行、设计文档元数据与职责边界检查 6 个通过、追溯检查通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）；`git diff --check` 通过；未执行产品测试或双板验证。
- **下一步**　按 NEXT.md P1 生成实施计划并交审；计划获批前不写产品代码或构建配置。未决分支：R-30 / V-23、板端实测参数。

### 2026-12-23 · 设计文档补标“已评审”

- 按用户 2026-12-23 指示将 04 场景设计与 06 详细设计说明书补标 `review: 已评审`，与 01、02、03、05 一致；六份设计文档现均标记“已评审”（2026-12-23）。
- `status` 仍为 `draft`：评审标记不等于设计批准，DR-30 日志范围仍待用户决定，R-30 / V-23 等待核对项不变。未修改设计正文、需求基线、ADR 或验证状态；未进入实施计划。
- **验证**：WSL2 Ubuntu-22.04 下 `./scripts/verify.sh` 退出码 0（文档、结构、B05 追溯检查通过）；未执行产品测试或双板验证。

### 2026-12-23 · D01 六份草稿 P0 复核

- 以 `0b3f13d` 为基准，对照 B05、ADR-0001 至 ADR-0005、验收清单和固定版本源码完成 [P0 评审](../reviews/2026-12-23-d01-p0-review.md)，未发现 P0 问题。更新设计入口与四份文档的评审标记，保留正文与历史行号。
- 六份设计的审批字段仍为 `status: draft`。未变更原评审单、需求和验证结论，未进入实施计划。D1 接续既有裁决项。
- WSL2 Ubuntu-22.04 下 `./scripts/verify.sh` 退出码 0，文档、结构和 B05 追溯检查通过。已核对五函数声明与本地链接目标，`git diff --check` 通过。未执行产品测试或双板验收。

### 2026-12-23 · 「下一步」逐项推进

- 按用户要求在 [NEXT.md](NEXT.md#step) 保存一次生成完整开发计划表的提示词与单步规则。每次仅执行一个步骤或一个获批任务，失败保留断点。
- 当前仍在 D01，六份文档均为草稿。下次从 D1 开始。未生成正式实施计划，未更改设计、审批或产品验证状态。
- WSL2 Ubuntu-22.04 下 `./scripts/verify.sh` 退出码 0，文档、结构及追溯检查通过。已核对两份文档的相对链接和单步入口，`git diff --check` 通过。未运行产品测试。

### 2026-12-23 · 06 代码分层与设计模式

- 依据[用户输入](../../requirements/01-input.md)及[编码规范](../../conventions.md) §5，在 [06 §12](../specs/2026-12-22-ibcs-06-detailed-design.md#code-guide) 补充 M1–M7 的代码归属、头文件依赖和模式取舍，说明请求超时、容量不足和结果积压的处理边界。同步设计入口。
- 核对 §2.2、§5.1 与 §6.3 的依赖方向，保留原评审引用行号。WSL2 Ubuntu-22.04 下 `./scripts/verify.sh` 退出码 0，三份文档相对链接目标与 §12 锚点有效，`git diff --check` 通过。未执行产品测试或双板验证。
- 仍处于 D01，未调整 B05、ADR、评审结论或验证状态。复核 02–06 修订及 §12 指导，DR-30 日志范围仍待用户决定。

### 2026-12-23 · Superpowers 代理参考编码规范

- 背景：用户指出 Superpowers 各阶段与子代理未参考编码规范。按 harness-engineering-zh 的 Context 路由与子代理委派约束补齐：[conventions.md](../../conventions.md) §5 明确适用于全部 Agent（含 Superpowers 各阶段与子代理），要求实施计划 Global Constraints、任务 brief、实现与评审子代理提示词携带该节引用，评审核对符合性。
- 同步更新 [AGENTS.md](../../../AGENTS.md) 验证与变更、[docs/superpowers/README.md](../README.md) 文件维护、[plans/README.md](../plans/README.md)、[handoffs/NEXT.md](NEXT.md) 各阶段提示词与 [handoffs/README.md](README.md)。未修改设计正文、需求基线、ADR 或验证状态；未创建产品源码、构建配置或测试。
- **验证**：WSL2 Ubuntu-22.04 仓库根目录 `./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 75 行、CLAUDE.md 与 Cursor 规则检查通过、尚无实现计划与自写 C/C++ 源码检查跳过、设计文档元数据与职责边界检查通过 6 个、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）；改动文件相对链接目标存在；未运行 `--self-test`（未改验证逻辑）；未运行产品测试或双板验证。
- **下一步**：不变（复核 02–06 修订，裁决 DR-30；R-30 与板端参数待确认；设计与详细设计获批后才编写实施计划）。

### 2026-12-23 · 06 详细评审修订

- **现场与范围**　main 分支 `63ed477`。按用户指示直接修改设计稿并报告。保留原未提交编辑、初评意见与编号。未改变五函数 ABI、需求、ADR、设计审批和产品验证状态。
- **处理**　[DR-12 至 DR-32](../reviews/2026-12-23-06-detailed-design-review.md) 中 20 项按设计修订关闭，包括全部 5 项高优先级意见。02–06 已同步导出与类型、异常和关闭、配置与握手、时序注入、WSL 构建及双板证据边界。
- **验证**　WSL2 Ubuntu-22.04 执行 `./scripts/verify.sh` 退出码 0。必需文档 16 个、AGENTS.md 74 行、入口引用、6 份设计元数据及职责、B05 追溯与矩阵检查通过（11 轮 / 46 输入 / 30 规格 / 23 验证，既有 2 项文档通过）。无实施计划与自写 C/C++，相关检查跳过。另核对 21 项处理记录、相对链接、五函数声明及 `git diff --check`。用 GCC/G++ 从标准输入对配置头与公开头样稿作语法检查，C11、C++17 各 31 组结果符合预期。补齐标准头后，M2/M3/M4/M5/M7 声明片段及类型断言通过 C++17 语法检查，未含依赖 cppzmq 的 M6。未改验证逻辑，未运行 `--self-test`。未执行产品构建、链接、通信、性能或双板验证。
- **下一步**　DR-30 的应用留证方案已写入 06 §5.9，待用户决定。相关设计仍为 draft，需单独批准。

### 2026-12-23 · 06 详细设计独立评审

- **现场与范围**　main 分支 `63ed477`，B05 / D01 设计评审，01–06 均为 draft。保留原有 AGENTS.md、docs/build.md、docs/testing.md 与本页的未提交修改。仅记录评审意见与索引，未修改设计正文、旧评审单、确认等级或验证状态，未提交、未推送。
- **结果**　[06 详细设计评审问题单](../reviews/2026-12-23-06-detailed-design-review.md) 新增 DR-12 至 DR-32 共 21 项（高 5 / 中 14 / 低 2）。对照 01–05、B05 规格和验证清单、ADR-0001 至 ADR-0005、固定版本源码与 WSL2 测试约定。DR-01 至 DR-11 保持关闭。
- **验证**　WSL2 Ubuntu-22.04 仓库根目录 `./scripts/verify.sh` 退出码 0。16 个必需文档、协作入口、6 份设计元数据与职责边界、B05 追溯与矩阵检查通过（11 轮 / 46 输入 / 30 规格 / 23 验证，既有 2 项文档通过）。无实施计划及自写 C/C++，相应检查跳过。另核对问题编号与字段、三份文件相对链接目标及 `git diff --check`。未运行产品、性能或双板测试。未改验证逻辑，未运行 `--self-test`。
- **下一步**　优先处理 DR-12 至 DR-16 的导出、类型、构建、异常和握手问题。DR-30 的首版日志范围待用户决定，其余 20 项待处理。建议修订复审后再申请设计批准。

### 2026-12-23 · 测试环境信息（WSL）

- 按用户 2026-12-23 指示，记录测试环境：所有测试用例的开发、构建与模拟测试运行在当前 Windows 主机的 WSL2 Ubuntu-22.04 内完成，仓库在 WSL 中为 `/mnt/c/tangyapeng/wsl_workspace/ibcs`；单台主机内各角色进程通过本地网络 IP（回环 `127.0.0.1` 或 WSL 本地网卡 IP）经 TCP 通信。
- 更新 [testing.md](../../testing.md) 新增“测试环境”小节（含 2026-12-23 环境与工具链快照、V-19 边界）、[build.md](../../build.md) 测试环境说明、[AGENTS.md](../../../AGENTS.md) 摘要；未修改需求基线、D01 设计正文、ADR 或验证状态；未创建产品源码、构建配置或测试。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 73 行、CLAUDE.md 与 Cursor 规则检查通过、尚无实现计划与自写 C/C++ 源码检查跳过、设计文档元数据与职责边界检查通过 6 个、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）；改动文件相对链接目标存在；未运行 `--self-test`（未改验证逻辑）；未运行产品测试或双板验证。
- **下一步**：R-30 与板端参数待确认；设计与详细设计获批后才编写实施计划。

### 2026-12-22 · 删除详细设计后续任务（DD 清单）

- 按用户 2026-12-22 指示，函数流程图、结构体、存储结构等实现级细节不在详细设计阶段单列，留待后续开发中直接实现；删除本页“详细设计后续任务（DD 清单）”整节（DD-01 至 DD-17），并清理 [AGENTS.md](../../../AGENTS.md)、[docs/superpowers/README.md](../README.md) 与 [NEXT.md](NEXT.md) 中的相关引用及“详细设计补充（DD 任务）”提示词。
- 未修改需求基线、四份 D01 设计正文、06 详细设计说明书正文、ADR 或验证状态；未创建产品源码、构建配置或测试。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 72 行、CLAUDE.md 与 Cursor 规则检查通过、尚无实现计划与自写 C/C++ 源码检查跳过、设计文档元数据与职责边界检查通过 6 个、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）；未运行 `--self-test`（未改验证逻辑）；未运行产品测试或双板验证。
- **下一步**：R-30 与板端参数待确认；设计与详细设计获批后才编写实施计划。

### 2026-12-22 · 详细设计职责边界清理与 Harness 规则

- 按用户 2026-12-22 指示，修改 [06 详细设计说明书](../specs/2026-12-22-ibcs-06-detailed-design.md)：删除职责外内容（后续计划、DD 任务清单、实施前置条件、评审要点及计划/审批衔接表述），改为只保留设计本体；DD-01 至 DD-17 任务清单移入本页“详细设计后续任务（DD 清单）”，同步下一步、风险与 [NEXT.md](NEXT.md) 提示词。
- 新增 Harness 规则：`docs/conventions.md` “编写或修改设计文档（Superpowers 规范）”（Superpowers 元数据约束、设计职责边界、生成后校验）；`AGENTS.md` 增加摘要；`scripts/verify.sh` 新增设计文档元数据与职责外计划/交接类内容检查；`scripts/selftest_verify.py` 同步新增 9 个用例；`docs/build.md`、`docs/testing.md`、`docs/superpowers/README.md` 同步检查范围与规则指引。
- 未修改需求基线、D01 四份设计正文、ADR 或验证状态；未创建产品源码、构建配置或测试。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 72 行、CLAUDE.md 与 Cursor 规则检查通过、尚无实现计划与自写 C/C++ 源码检查跳过、设计文档元数据与职责边界检查通过 6 个、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）；`./scripts/verify.sh --self-test` 退出码 0（35 / 35 通过）；相关文档相对链接检查无断链；未运行产品测试或双板验证。
- **下一步**：后续 Agent 按本页 DD 清单继续详细设计；R-30 与板端参数待确认；设计与详细设计获批后才编写实施计划。

### 2026-12-22 · 详细设计说明书（draft）

- main 分支，保留现有未提交编辑，未提交、未推送。用户 2026-12-22 指示“按照推荐进行”，并要求本轮先创建详细设计文档、完成推荐项与单元设计、函数签名设计，更新状态，把后续详细设计项留给后续 Agent。
- 新增 [06 详细设计说明书](../specs/2026-12-22-ibcs-06-detailed-design.md)（`status: draft`）：确定工具链（GCC ≥ 9、C++17、CMake ≥ 3.16、Ninja/clang-format）、依赖组织（cppzmq v4.10.0、libzmq v4.3.5 共享库、GoogleTest v1.14.0 测试专用）、目录与构建目标、M1–M7 单元设计、公开 C ABI 与内部单元函数签名、资源生命周期基线、`ibcs_config.h` 配置传播、测试工程框架；§11 列出 DD-01 至 DD-17 后续详细设计任务（函数流程图、状态机、结构体、存储数据结构、线程模型及其他必要项）。记录内部提案常量：端点缓冲 32 字节、正常关闭 LINGER 1000 ms、context I/O 线程 1；未新增公开 API、线程或运行时配置。
- 同步导航与交接：[设计入口](../README.md)、[AGENTS.md](../../../AGENTS.md)、[NEXT.md](NEXT.md)（新增“详细设计补充（DD 任务）”提示词）、本页阶段表/断点/下一步/风险与交接历史。未修改四份 D01 设计正文、需求基线、ADR 或验证清单状态；未创建产品源码、构建配置或测试。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 71 行、CLAUDE.md 与 Cursor 规则检查通过、尚无实现计划与自写 C/C++ 源码检查跳过、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）；未运行 `--self-test`（未改验证逻辑）；未运行产品测试或双板验证。
- **下一步**：后续 Agent 按 06 详细设计 §11 完成 DD-01 至 DD-17；用户/评审者评审详细设计草案；R-30 与板端参数仍待确认；设计与详细设计获批后才编写实施计划。

### 2026-12-22 · 处理 D01 评审问题单 DR-01 至 DR-11

- 按用户确认的最小化设计建议与处理顺序关闭全部 11 项（高 2 / 中 5 / 低 4），保留原评审意见，逐项更新[评审问题单](../reviews/2026-12-22-d01-design-review.md)处理状态，顶部状态改为“已关闭（2026-12-22）”。
- 设计修订：需求说明 §2 范围外仅保留 B05 可追溯项；架构 §3/§4/§5 固定共享 context 进程存续、超时销毁并新建 REQ socket、连接端 `ZMQ_IMMEDIATE=1`、内部有限 LINGER、`ZMQ_MAXMSGSIZE = M` 与等待预算算法；接口 §1/§2/§3/§4/§6 明确公开头 `ibcs.h` 包含 `ibcs_config.h`、端点仅 `tcp://<IPv4>:<port>`、错误映射与关闭语义；场景 S01/S05/S06 同步；ZeroMQ 参考 §4.4/§6 同步。验证判据同步 V-09、V-10、V-12、V-17、V-21 并重建追溯矩阵。更新[设计入口](../README.md)与 [AGENTS.md](../../../AGENTS.md)。
- 四份设计仍为 `status: draft`，未改变任何 R/S/V 确认等级，未写入产品验证通过结论，未运行编译、产品或双板测试。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 71 行、CLAUDE.md 与 Cursor 规则检查通过、尚无实现计划与审批标记检查跳过、未发现自写 C/C++ 源码静态规则跳过、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）；未运行 `--self-test`（未改验证逻辑）。未运行产品测试或双板验证。

### 2026-12-22 · D01 独立设计评审

- main 分支，保留现有未提交编辑（含 ZeroMQ 参考源码与中间层协议文档）。按用户要求对四份设计初稿做独立静态评审，对照 B05、ADR-0001 至 ADR-0005 与固定版本 cppzmq v4.10.0、libzmq v4.3.5；新增 [D01 设计评审问题单](../reviews/2026-12-22-d01-design-review.md)（DR-01 至 DR-11，高 2 / 中 5 / 低 4，均待处理），逐项含位置、问题、建议、依据与处理流程。
- 已登记入口：[设计入口](../README.md)、[AGENTS.md](../../../AGENTS.md) 文档地图、[NEXT.md](NEXT.md) D01 提示词、[conventions.md](../../conventions.md) 的评审记录目录约定。未修改四份设计正文，未改变确认等级或任何 V 状态；未运行产品、编译或双板测试。下一步按问题单“处理流程”逐项核实处理。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 71 行、入口引用检查通过、审批标记与 C/C++ 静态规则跳过、`check.py` 通过）；未运行 `--self-test`（未改验证逻辑）。未运行产品测试或双板验证。

### 2026-12-22 · ZeroMQ 参考源码与中间层协议文档

- 按 R-24 / ADR-0003 的依赖链，将 cppzmq v4.10.0（`c94c20743ed7d4aa37835a5c46567ab0790d4acc`）与 libzmq v4.3.5（`622fc6dde99ee172ebaa9c8628d85a7a1995a21d`）浅克隆到 `refs/`；来源清单见 `refs/README.md`，源码目录由 `.gitignore` 排除，不进入主仓库提交、构建与测试。NNG v1.8.0（REF-14）仅作对照且明确不引入，未拉取。
- 新增 `docs/superpowers/specs/2026-12-22-ibcs-05-zmq-framing-protocol-reference.md`（`status: draft` 参考文档），对照固定版本源码说明 TCP、ZMTP 3.1 握手与帧、REQ/REP 空分隔帧信封、PUSH/PULL 与 IBCS 五函数、配置项映射及字节归属；同步 `docs/superpowers/README.md` 导航。不改变 R/S/V 确认等级，未执行产品验证。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 70 行、审批标记与 C/C++ 静态规则跳过、`check.py` 通过：11 轮 / 46 输入 / 30 规格 / 23 验证，2 项登记通过）。未运行产品测试或双板验证。

### 2026-12-22 · B05 第二轮决定

- main 分支，保留现有未提交编辑。U11 确认 Q2、Q4 至 Q11。Q3 为取帧建议，Q12 给出私有头的必要性准则与首版透明传输结论。
- 规格、架构、接口、S01 至 S08 及验收清单同步。V-19 仍汇总四项，新增模拟流程与量级要求。配置头为接口 §6 评审稿，不代表产品实现或整套设计获批。
- 文档复核见 [review-B05](../../requirements/review-B05.md)，验证入口 ./scripts/verify.sh。未运行产品或双板测试。下一步核对采集条件与量级预算。

### 2026-12-22 · B04 方案 A 与通信职责

- 主分支 main。沿用当前 Harness 与 D01 元数据，保留用户已有改动，未提交、未推送。
- U07 至 U10 纳入技术路线、四场景强制测试门禁和方案 A。用户确认接口与通道方案，未整体批准 D01。架构 §3.1 记录七项裁剪、依据和重新评估条件。
- 文档复核见 [review-B04](../../requirements/review-B04.md)。项目验证入口为 ./scripts/verify.sh，产品和双板测试未执行。
- 下一步继续评审剩余保护设计、R-18、R-19 和 DQ-1 至 DQ-3。禁止从方案 A 直接推导允许丢帧或静默等于算法停止。

### 2026-12-22 · 导入 Harness 协作约定
- **现场**：main 分支；工作区含未提交修改（AGENTS.md 修改，新增 docs/handoffs 等文件），未提交、未推送。
- **批准范围**：用户明确要求导入 Harness 协作约定，并选择：迁移并移除旧 progress/harness、仅给 D01 初稿加元数据、verify.sh 调用 check.py、编码规范改写为语言无关。不改变 B01/D01 确认等级，不改设计结论。
- **进度**：新增 STATUS/handoffs、docs/architecture.md、docs/conventions.md、docs/build.md、docs/testing.md、scripts/verify.sh 与 selftest_verify.py、CLAUDE.md、.cursor/rules/project.mdc；更新 AGENTS.md；四份 D01 初稿加 `status: draft` 元数据；移除 docs/progress.md、docs/harness.md。
- **验证**：`./scripts/verify.sh` 退出码 0（必需文档 16 个、AGENTS.md 69 行、入口引用检查通过、审批标记与 C/C++ 静态规则跳过、`check.py` 通过）；`./scripts/verify.sh --self-test` 退出码 0（26 / 26 用例通过）。未运行产品测试或双板验证。
- **下一步**：D01 设计评审；业务确认 R-18、R-19。

### 2026-12-22 · B01 需求基线与 D01 设计评审快照
- **现场**：B01 需求基线已建立；D01 四份设计初稿与实施视角复核形成评审快照。
- **批准范围**：B01 记录的需求基线；D01 仅为待评审稿，未批准实现。
- **进度**：完成 B01 追溯矩阵、审核单与两项 ADR；D01 初稿待评审（DQ-1 至 DQ-3 已按 U11 记录）。
- **验证**：`python docs/requirements/check.py` 通过（6 轮 / 28 输入 / 22 规格 / 16 验证，2 项登记通过）；V-15、V-16 文档核对通过；V-01 至 V-14 未执行/待评审/待确认。
- **下一步**：D01 设计评审；业务确认 R-18、R-19。
