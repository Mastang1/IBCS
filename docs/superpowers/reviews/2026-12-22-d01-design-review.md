# IBCS D01 设计评审问题单

**已关闭（2026-12-22）**　独立评审。对象为四份 `status: draft` 的 2026-12-22 设计初稿：[需求说明](../specs/2026-12-22-ibcs-01-requirements-design.md)、[架构设计](../specs/2026-12-22-ibcs-02-architecture-design.md)、[接口设计](../specs/2026-12-22-ibcs-03-interface-design.md)、[关键场景详细设计](../specs/2026-12-22-ibcs-04-scenarios-design.md)。参照 [B05 规格](../../requirements/02-spec.md)、[B05 验证清单](../../requirements/03-verification.md)、[固定版本对照](../../requirements/references-B05.md)、ADR-0001 至 ADR-0005（`docs/adr/`）与 [ZeroMQ 帧与协议参考](../specs/2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)。

本单只记录评审结论，不修改四份设计正文，不改变任何规格或 ADR 的确认等级，也不给任何产品验证项写入通过结论。产品源码、构建配置、编译链接、性能与双板实测均未执行；源码依据为 `refs/` 固定版本静态核对：cppzmq v4.10.0（`c94c20743ed7d4aa37835a5c46567ab0790d4acc`）与 libzmq v4.3.5（`622fc6dde99ee172ebaa9c8628d85a7a1995a21d`），来源与恢复见 [refs/README.md](../../../refs/README.md)。

共 11 项：**高 2、中 5、低 4**。建议先处理 DR-01、DR-02（涉及共享 context 生命周期与超时复位正确性）。每项保留“编号、位置、问题、建议、依据、处理状态”，处理时不得删除原意见。

## 处理流程（供接手 Agent）

1. 接手先读 [AGENTS.md](../../../AGENTS.md)、[STATUS.md](../handoffs/STATUS.md)、[conventions.md](../../conventions.md) 与 [设计入口](../README.md)，核对本单顶部状态、各行“处理状态”以及工作区修改。
2. 逐项核实：以已确认的 R、IN、V、ADR 与固定版本源码为准；本单建议不自动成为已批准需求或设计。引用上游资料按 [conventions §4](../../conventions.md) 标注来源、固定版本与边界。
3. 可按[修改设计初稿](../../conventions.md)流程修订四份草稿及其关联导航、验证判据和场景；**涉及改变 ADR、需求、用户已选边界或新增公开 API/线程/配置的，先将状态写为 `待用户决定` 并说明删改影响（R-01 至 R-03），不得自行改写已确认内容。**
4. 更新状态时保留原意见：写 `待用户决定：<问题>`、`已关闭：<日期>，<结论、修改文件/行号或验证证据>`，或 `已关闭（不采纳）：<依据>`。编号 `DR-xx` 稳定，不重排、不复用。
5. 修改设计正文后同步 [设计入口](../README.md)、受影响的验证判据与 STATUS，不写入产品验证通过结论；运行 `./scripts/verify.sh`，报告检查范围与退出码。
6. 全部关闭后把本页顶部状态改为 `已关闭（<日期>）`，保留本页作为历史评审记录。

## 问题清单摘要

| 编号 | 级别 | 主题 | 主要位置 | 处理状态 |
|---|---|---|---|---|
| DR-01 | 高 | 共享 context 的生命周期与并发规则未定 | 架构 §3（第 66 行）、场景 S05（第 142 行） | 已关闭（2026-12-22） |
| DR-02 | 高 | 超时后的“重建”未明确为销毁并新建 REQ socket | 接口 §2（第 67 行）、架构 §5（第 118 行）、S06 | 已关闭（2026-12-22） |
| DR-03 | 中 | `ZMQ_IMMEDIATE` 仍为候选，连接端行为未定 | 架构 §5（第 117 行）、接口 §3（第 80 行） | 已关闭（2026-12-22） |
| DR-04 | 中 | 底层 errno 到 IBCS 状态码映射不完整 | 接口 §4（第 100-102 行） | 已关闭（2026-12-22） |
| DR-05 | 中 | `ibcs_close` 的 LINGER 界限与阻塞语义未定义 | 架构 §5（第 121 行）、接口 §3（第 79 行） | 已关闭（2026-12-22） |
| DR-06 | 中 | M 与 `ZMQ_MAXMSGSIZE` 的映射及超 M 入站结果未定义 | 架构 §4（第 110 行）、接口 §3/§4/§6 | 已关闭（2026-12-22） |
| DR-07 | 中 | endpoint 参数契约未定义 | 接口 §3（第 78 行）、架构 §2（第 54 行） | 已关闭（2026-12-22） |
| DR-08 | 低 | `timeout_ms` 上界与等待预算换算未定义 | 接口 §1/§3/§6、架构 §4 | 已关闭（2026-12-22） |
| DR-09 | 低 | 公开头文件打包契约未定 | 接口 §1（第 14-57 行）、§6（第 183 行） | 已关闭（2026-12-22） |
| DR-10 | 低 | “首版范围外”条目缺少 B05 追溯 | 需求说明 §2（第 27 行） | 已关闭（2026-12-22） |
| DR-11 | 低 | S01 关联编号与失败分支不完整 | 场景 S01（第 37、47-50 行） | 已关闭（2026-12-22） |

## 详细意见

### DR-01 · 共享 context 的生命周期与并发规则未定 · 高

- **位置**：[架构 §3「实例隔离」](../specs/2026-12-22-ibcs-02-architecture-design.md)（第 66 行）、[场景 S05](../specs/2026-12-22-ibcs-04-scenarios-design.md)（第 142 行）、[接口 §3 close](../specs/2026-12-22-ibcs-03-interface-design.md)（第 79 行）。
- **问题**：架构同时写“首次成功打开时取得共享 context”“初始化与最终回收须串行化”“可让 context 常驻至应用退出”“先由所有者关闭各自通道，再统一释放”，但五函数 API 没有 init/fini，未规定谁在何时创建或销毁 context、并发首次 `ibcs_open` 如何避免创建两个 context、最后一个 `ibcs_close` 与另一线程正在 `ibcs_open` 如何处理。若实现为“最后 close 时终止 context”，可能在仍有新句柄打开或其它线程活动中触发终止；若实现为“常驻至退出”，又需明确不依赖可能阻塞的 context 终止流程。libzmq 的 context 本身线程安全，但 `zmq_ctx_term` 会阻塞至所有 socket 关闭且 linger 完成，未关闭 socket 会让它永久阻塞；cppzmq 的 `context_t` 析构也会调用该终止流程。此问题直接关系 R-06/R-12/R-16 的多线程独立开关通道与 S05 验收。
- **建议**：在架构 §3 把生命周期收敛为唯一规则，二选一：
  - **A（推荐，符合 P0 精简）**：进程内共用一个 context，首次 `ibcs_open` 在互斥量或 `std::call_once` 下惰性创建；`ibcs_close` 只关闭并销毁该句柄自己的 socket，永不终止 context；context 与 libzmq I/O 线程随进程存续（默认 1 个 I/O 线程），由进程退出回收。S05 第 4 步相应改为“各所有者关闭各自句柄；共享 context 不因单个通道关闭而释放”。不新增公开 init/fini 或线程。
  - **B（仅在必须回收时）**：用锁/原子计数维护活跃句柄数和进行中的 open；仅当计数为 0 且无并发 open 时终止 context，并写明终止期间阻塞操作返回 `ETERM` 的处理与并发 open 竞争。复杂度更高，首版不推荐。
  - 另写明 context 创建失败按接口 §4 归入 `NOMEM`/`IO` 并回滚，不留资源泄漏。
- **依据**：R-06、R-12、R-16、S05；[libzmq `zmq_ctx_new(3)`](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_ctx_new.txt#L21-L24)（context 线程安全可跨线程共享）、[`zmq_ctx_term(3)`](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_ctx_term.txt#L19-L34)（终止要求所有 socket 关闭且 linger 完成）、[`zmq_close(3)`](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_close.txt#L24-L30)（未 close 的 socket 会使 `zmq_ctx_term` 永久阻塞）；本地固定版本 `refs/libzmq/src/ctx.cpp`、`refs/cppzmq/zmq.hpp:832,866-878`（`~context_t()` 调用 `zmq_ctx_term` 并循环处理 `EINTR`）。
- **处理状态**：已关闭：2026-12-22，采用方案 A。架构 §3（第 66 行）固定进程内唯一 context 在首次 `ibcs_open` 时线程安全地惰性创建，`ibcs_close` 只关闭本句柄 socket，任何路径不调用 `zmq_ctx_term`，context 与 I/O 线程随进程存续；创建失败映射 `NOMEM`/`IO` 并保持输出槽为空；场景 S05 第 4 步（场景稿第 142 行）同步。不新增公开 API 或线程。

### DR-02 · 超时后的“重建”必须明确为销毁并新建 REQ socket · 高

- **位置**：[接口 §2 RPC_CLIENT 行](../specs/2026-12-22-ibcs-03-interface-design.md)（第 67 行）、[架构 §5](../specs/2026-12-22-ibcs-02-architecture-design.md)（第 118 行）、[场景 S06](../specs/2026-12-22-ibcs-04-scenarios-design.md)（第 159、169 行）。
- **问题**：文字分别为“隔离旧 socket，下次调用前重建”“令该请求 socket 失效……下次调用前用同一端点重新连接”“隔离旧应答并重建”。“用同一端点重新连接”可被实现为对同一 REQ socket 执行 disconnect/connect 或仅丢弃旧管道；但 libzmq 默认严格 REQ 在请求已发送且未收到答复前保持 `_receiving_reply=true`，再次 `send` 返回 `EFSM`；`xpipe_terminated` 只清空 `_reply_pipe`，不会复位该状态。这样超时后的下一次 `ibcs_call` 可能因复用旧 socket 失败，或保留旧应答关联，违背 R-13“允许原句柄发起下一笔”和 S06“B 正常返回、A 不污染 B”的验收意图。
- **建议**：接口 §2、架构 §5、S06 统一改为：“请求已提交后超时，旧 socket 永久不复用；销毁旧 socket，并以同一端点与选项创建新的 REQ socket。不得只重连同一 socket。”保留“不自动重发 A”的约束。若将来希望在同一 socket 重发，需单独评审 libzmq `ZMQ_REQ_RELAXED` + `ZMQ_REQ_CORRELATE` 组合（两者应一起启用，会改变线协议信封），首版不采用。V-09 增补断言：同一句柄超时后下一次 `call` 成功、A 的迟到答复不交付给 B、旧 socket 已关闭。
- **依据**：R-13、R-16、R-17、S06、V-09；[libzmq `req.cpp`](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp#L12-L40)（默认 `_strict=true`，`_receiving_reply` 时 `send` 返回 `EFSM`）、[`req.cpp:213-218`](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp#L213-L218)（管道终止只清 `_reply_pipe`）、[`zmq_setsockopt(3)` ZMQ_REQ_RELAXED](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L837-L852)（宽松模式需同时启用 correlate，否则旧答复可能匹配新请求）、[`tests/test_req_relaxed.cpp`](https://github.com/zeromq/libzmq/blob/v4.3.5/tests/test_req_relaxed.cpp#L20-L25)（参考测试在 REQ 上同时启用两选项）。本地固定版本：`refs/libzmq/src/req.cpp:12-40,213-218`。
- **处理状态**：已关闭：2026-12-22，明确为销毁并新建。接口 §2 RPC_CLIENT（第 68 行）、架构 §5（第 118 行）、场景 S06（第 159、162、169 行）统一改为：超时后以零等待 LINGER 销毁旧 REQ socket 并丢弃本地未发队列，下次调用前用同一端点与相同选项新建 REQ socket；不得只重连同一 socket，不启用 `ZMQ_REQ_RELAXED`/`ZMQ_REQ_CORRELATE`，不自动重发。V-09 既有判据已覆盖。

### DR-03 · `ZMQ_IMMEDIATE` 应定案为 RPC_CLIENT 的固定选项 · 中

- **位置**：[架构 §5](../specs/2026-12-22-ibcs-02-architecture-design.md)（第 117 行）、[接口 §3 call](../specs/2026-12-22-ibcs-03-interface-design.md)（第 80 行）、[场景 S06](../specs/2026-12-22-ibcs-04-scenarios-design.md)（第 167 行）。
- **问题**：架构把连接端启用 `IMMEDIATE` 写成“候选”。libzmq 默认 `ZMQ_IMMEDIATE=0`，连接端（REQ/PUSH/DEALER）在 TCP/ZMTP 尚未完成时也会在 connect 阶段建立本地管道并排队消息，`send` 立即返回成功；随后 `call` 等待答复超时返回 TIMEOUT，但排队请求可能在连接稍后完成时才真正发出。这与 R-13“预算包括建立可用连接的等待”、接口 §3“不自动重试”、S06“发送前预算用尽且可证未提交时没有远端动作”的语义不一致，也使“对端未上线”的行为依赖底层默认值。
- **建议**：把“连接端启用 `IMMEDIATE`”从候选改为确定实现选项：对 `IBCS_RPC_CLIENT`（REQ）在 `connect` 前设置 `ZMQ_IMMEDIATE=1`；`IBCS_STREAM_RX`（PULL）只接收不发送，无需该选项；卡端 bind 侧无未连接出站管道。这样未完成连接前发送阻塞并按剩余预算超时，`call` 单预算语义可验证，也不会在 TIMEOUT 后迟到提交。若评审认为不启用，必须在架构 §5/接口 §3 明确接受“TIMEOUT 后请求仍可能被送出”，并调整 V-09 判据。V-09 增加检查：对端未监听时在预算内返回 TIMEOUT，随后对端上线时旧请求不得被送达，新 `call` 可以成功。
- **依据**：R-13、R-17、S06、V-09；[libzmq `zmq_setsockopt(3)` ZMQ_IMMEDIATE](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L432-L445)（默认 0 会在未完成连接上排队；设为 1 仅向已完成连接排队，无连接时阻塞；适用于面向连接传输）、[`socket_base.cpp:1067-1085`](https://github.com/zeromq/libzmq/blob/v4.3.5/src/socket_base.cpp#L1067-L1085)（`immediate != 1` 时 connect 阶段预建管道）、[`tests/test_immediate.cpp`](https://github.com/zeromq/libzmq/blob/v4.3.5/tests/test_immediate.cpp#L12-L70)（默认 0 时 5 条消息卡在未连接管道）、[`同文件:73-125`](https://github.com/zeromq/libzmq/blob/v4.3.5/tests/test_immediate.cpp#L73-L125)（`IMMEDIATE=1` 时只走已连接管道）、[`同文件:131-188`](https://github.com/zeromq/libzmq/blob/v4.3.5/tests/test_immediate.cpp#L131-L188)（断线重连后可恢复发送）。本地固定版本：`refs/libzmq/src/options.cpp:195`、`refs/libzmq/src/socket_base.cpp:1067`。
- **处理状态**：已关闭：2026-12-22，定案为固定选项。架构 §5（第 117 行）、接口 §3（第 79、81 行）、场景 S06（第 167、171 行）与 ZeroMQ 参考 §6 去掉“候选”：`IBCS_RPC_CLIENT` 在 connect 前固定设置 `ZMQ_IMMEDIATE=1`；`STREAM_RX` 不需要，`STREAM_TX` 的 bind 侧无未连接管道。V-09 补充对端未上线及上线后不得送达旧请求的检查。

### DR-04 · 底层 errno 到 IBCS 状态码的映射不完整 · 中

- **位置**：[接口 §4 错误表及说明](../specs/2026-12-22-ibcs-03-interface-design.md)（第 100-102 行）、[架构 §4 调用预算](../specs/2026-12-22-ibcs-02-architecture-design.md)（第 109 行）、[场景 S06](../specs/2026-12-22-ibcs-04-scenarios-design.md)（第 167 行）。
- **问题**：第 102 行只规定“可识别的等待到期→TIMEOUT、内存分配失败→NOMEM、其余不可恢复底层故障→IO”。libzmq `zmq_send`/`zmq_msg_recv` 的正式错误还包括 `EINTR`（信号中断，可重试）、`EFSM`（socket 状态不符）、`ETERM`/`ENOTSOCK`/`EFAULT`/`EINVAL`/`ENOTSUP`/`EHOSTUNREACH`；cppzmq 包装器只把 `EAGAIN` 转为空 optional，其他错误一律抛 `zmq::error_t`。若实现把其余异常都归 IO，会把可重试的 `EINTR` 变成致命 IO，违背架构“被中断后的剩余时间使用同一截止点”和 S06“等待中断按剩余时间重算”；`EFSM` 若由内部状态机缺陷导致却报为 IO 也不利于定位。另外需明确 `timeout_ms=0`/DONTWAIT 的 `EAGAIN` 映射为 TIMEOUT。
- **建议**：在接口 §4 增加实现级映射表（不新增公开错误码）：`EAGAIN`（非阻塞或预算耗尽）→ `IBCS_TIMEOUT`；`EINTR`→按同一单调截止点重算并重试等待，不返回 IO；`EFSM` 应被前置状态校验避免，若出现按 `IBCS_STATE` 或 `IBCS_IO` 二选一并使句柄失效；`ENOMEM`/`std::bad_alloc`→`IBCS_NOMEM`；`EMSGSIZE`/解码错误→`IBCS_IO`（必要时 `IBCS_PROTOCOL`，与 DR-06 对齐）；`ETERM`/`ENOTSOCK`/`EFAULT`/`EINVAL`/`ENOTSUP`/`EHOSTUNREACH`→`IBCS_IO`。在 ABI 边界捕获 `zmq::error_t` 与 `std::exception`，禁止异常穿越。V-09/V-12 增加 `timeout_ms=0`、信号中断重试与非法状态后句柄行为的核对。
- **依据**：R-13、R-26、S06、V-09、V-12；[libzmq `zmq_send(3)` 错误表](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_send.txt#L56-L77)、[`zmq_msg_recv(3)` 错误表](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_msg_recv.txt#L54-L76)、[cppzmq `zmq.hpp:1967-1986,2020-2047`](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp#L1967-L1986)（仅 EAGAIN 返回空 optional，其余抛 `error_t`）。本地固定版本同路径。
- **处理状态**：已关闭：2026-12-22，接口 §4（第 103 行）补实现级映射：`EAGAIN`→TIMEOUT；`EINTR` 按同一单调截止点重算剩余并重试；`ENOMEM`/`std::bad_alloc`→NOMEM；其余底层错误→IO 并使出错句柄仅可关闭（`EFSM` 归 IO，不归 STATE）；ABI 边界捕获 `zmq::error_t` 与 `std::exception`。不新增公开错误码；V-09 补充 0 超时与信号中断重试核对。

### DR-05 · `ibcs_close` 的 LINGER 界限与阻塞语义未定义 · 中

- **位置**：[架构 §5 应用关闭行](../specs/2026-12-22-ibcs-02-architecture-design.md)（第 121 行）、[接口 §3 close](../specs/2026-12-22-ibcs-03-interface-design.md)（第 79 行）。
- **问题**：§5 写“固定有限 LINGER，故障重置可使用零等待”，但未给出数值上限、哪些路径算“故障重置”、`ibcs_close` 是否可能阻塞或延迟释放资源，以及它与共享 context 终止的关系。libzmq 默认 `ZMQ_LINGER=-1`（无限）；`zmq_close` 异步返回，但未发送消息会保留到发出或 linger 超时，`zmq_ctx_term` 按 linger 阻塞等待。采用 DR-01 方案 A 时不会在关闭通道时终止 context，但“释放本地资源”与 close 后未发消息可能继续占用内存直到 linger 的表述不一致；采用引用计数回收时，长/无限 linger 会使最后关闭阻塞。
- **建议**：在架构 §4/§5 写明：（1）正常 `ibcs_close` 使用一个命名的内部固定 linger 上限（毫秒常量，具体值在修订时填入并纳入板端验证；不新增公开配置宏，除非 R-28 另行评审），close 不等待对端确认，返回后最多保留未发送消息至该上限；（2）“零等待”只用于内部失效/重建路径：超时后丢弃旧 socket、`PROTOCOL`/`IO` 失效、底层故障重置，不由应用选择；（3）若采用 DR-01 方案 B 的 context 回收，说明最后释放可能阻塞的最坏时间与调用线程要求。接口 §3 close 的“释放本地资源”补充“本地句柄释放、未发消息最多保留至 LINGER”的有界语义。V-09/V-12 增加对端不可达时 close 不无限阻塞的检查。
- **依据**：R-12、R-14、S05、S06、V-09、V-12；[libzmq `ZMQ_LINGER`](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L484-L511)（-1 无限、0 立即丢弃、正数为上限，默认 -1）、[`zmq_close(3)`](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_close.txt#L17-L32)、[`zmq_ctx_term(3)`](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_ctx_term.txt#L26-L34)；本地固定版本 `refs/libzmq/src/options.cpp:184`、`refs/cppzmq/zmq.hpp:866-878`。
- **处理状态**：已关闭：2026-12-22，架构 §5 应用关闭行（第 121 行）与接口 §3 close（第 80 行）明确：正常 close 使用内部固定有限 LINGER（不公开配置），不等待对端确认且不阻塞；超时丢弃、`PROTOCOL`/`IO` 失效与重建等故障路径使用零等待 LINGER；不保证对端收到最后一条消息。配合 DR-01 方案 A，close 不因 context 终止阻塞，不新增配置或验证门槛。

### DR-06 · M 与 `ZMQ_MAXMSGSIZE` 的映射及超 M 入站帧结果未定义 · 中

- **位置**：[架构 §4 缓存边界](../specs/2026-12-22-ibcs-02-architecture-design.md)（第 110 行）、[接口 §3 长度](../specs/2026-12-22-ibcs-03-interface-design.md)（第 86 行）、[接口 §4 TOO_SMALL](../specs/2026-12-22-ibcs-03-interface-design.md)（第 97 行）、[接口 §6](../specs/2026-12-22-ibcs-03-interface-design.md)（第 178 行）。
- **问题**：架构说“设置接收端最大消息保护”，接口说“对端强行发送超过底层保护上限的帧可能表现为连接断开或超时”，但未写明与 `IBCS_MAX_MESSAGE_BYTES`（M）的映射；`TOO_SMALL` 只定义“已消费的整帧在 M 内，但超过调用方容量”。若实现保留 `ZMQ_MAXMSGSIZE` 默认 -1（不限制）或设为大于 M 的值，入站 >M 帧会被完整读入且无对应状态约定；若设为 M，libzmq 在 `msg_size > maxmsgsize` 时返回 `EMSGSIZE` 并断开连接，本端可能表现为 IO 或等待超时而非干净错误回复。R-14 与 V-10 需要可判定的边界行为。
- **建议**：明确写为：所有 socket 在 bind/connect 前设置 `ZMQ_MAXMSGSIZE = IBCS_MAX_MESSAGE_BYTES`（选项类型 int64_t；M 已限制在 INT32_MAX 内）；解码器使用 `>` 判定，恰好 M 可接收，M+1 由 libzmq 断开连接；任何 >M 入站帧不得交付给调用方，库按连接/通道失效处理（返回 `IBCS_IO` 或等待结束 `IBCS_TIMEOUT`，在 V-10 写明可接受观测与后续重建步骤）；`TOO_SMALL` 严格限定为“整帧 ≤M 但超过调用方 cap”。同步更新架构 §4、接口 §3/§4 与 V-10/V-21（增加入站 M+1 与双端配置不匹配场景）。
- **依据**：R-14、R-28、V-10、V-21；[libzmq `ZMQ_MAXMSGSIZE`](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L514-L523)（默认 -1，超限断开连接）、[`v2_decoder.cpp:67-81`](https://github.com/zeromq/libzmq/blob/v4.3.5/src/v2_decoder.cpp#L67-L81)（`msg_size_ > _max_msg_size` 时 `EMSGSIZE`，恰好等于允许）、[ZeroMQ 参考 §4.4/§6](../specs/2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)（已记录机制但未写入主设计约束）。本地固定版本：`refs/libzmq/src/options.cpp:191`、`refs/libzmq/src/v2_decoder.cpp:67-81`。
- **处理状态**：已关闭：2026-12-22，架构 §4 缓存边界（第 110 行）与接口 §3 长度（第 87 行）固定：所有 socket 在 bind/connect 前设置 `ZMQ_MAXMSGSIZE = M`（M ≤ INT32_MAX），恰好 M 可接收；本地超 M 返回 LIMIT；入站 >M 由 libzmq 丢弃并断开连接，不交付调用方，应用只能观察到 IO 或 TIMEOUT；`TOO_SMALL` 仅指整帧 ≤M 但超过调用方容量。同步 ZeroMQ 参考 §4.4/§6 与 V-10 入站 M+1 检查，不新增错误码。

### DR-07 · endpoint 参数契约未定义（传输类型、通配地址、端口与长度） · 中

- **位置**：[接口 §3 open](../specs/2026-12-22-ibcs-03-interface-design.md)（第 78 行）、[架构 §2 部署](../specs/2026-12-22-ibcs-02-architecture-design.md)（第 54 行）。
- **问题**：接口只给出示例 `tcp://192.0.2.2:5101`，未定义哪些字符串合法。libzmq 接受 `tcp://` 之外的 `ipc://`/`inproc://` 等传输，且 TCP 支持 bind 通配 `tcp://*:port`、临时端口 `tcp://ip:*` 与 connect 侧 `source_endpoint` 扩展；但本库没有暴露 `ZMQ_LAST_ENDPOINT`，临时端口无法回传，`*` 监听所有接口也违背架构“卡端监听指定虚拟网卡地址”和 R-24 的 PCIe 虚拟网卡路径约束。不同实现可能接受不同字符串，使 V-17/V-18/V-02 不可判定；超长字符串也未约定长度上限。
- **建议**：在接口 §3 给出确定契约：仅接受 `tcp://<IPv4>:<port>`（`<port>` 为 1–65535 的十进制数字；若确需主机名或 IPv6 再单独评审）；拒绝空串、其他 scheme（`ipc`/`inproc`/`pgm` 等）、缺失端口、端口 `0` 或 `*`、`source_endpoint` 扩展及超长输入，统一返回 `INVALID`；bind 角色要求使用卡端虚拟网卡 IPv4 地址（拒绝 `*`，或明确仅调试用并在 V-02 核查）；写明 endpoint 带终止符、复制时按固定上限有界处理（数值可在实现计划落实，不新增 API）。同步 V-17/V-18/V-02 的无效输入与路由核对。
- **依据**：R-04、R-24、R-26、V-02、V-17、V-18；[libzmq `zmq_tcp(7)`](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_tcp.txt#L27-L67)（bind 的 `*`/接口名、端口 `*` 临时端口与 `ZMQ_LAST_ENDPOINT`、connect 的 `source_endpoint`）；[cppzmq `zmq.hpp:1878-1901`](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp#L1878-L1901)（bind/connect 原样传给 libzmq，需 IBCS 自行校验）。本地固定版本同路径。
- **处理状态**：已关闭：2026-12-22，接口 §3 open（第 79 行）明确端点契约：仅接受 `tcp://<IPv4>:<port>`，IPv4 为点分十进制单播地址（拒绝 `*`、`0.0.0.0`、主机名、IPv6），port 为 1–65535 的十进制数字（拒绝 0、`*`、缺失）；拒绝其他 scheme、`source_endpoint` 扩展、多余字符及超长字符串，统一返回 INVALID。不新增 API 或配置；V-12 补充该核对。

### DR-08 · `timeout_ms` 上界与 libzmq 等待原语的范围/预算换算未定义 · 低

- **位置**：[接口 §1 签名](../specs/2026-12-22-ibcs-03-interface-design.md)（第 45、48、51 行）、[接口 §3 时间](../specs/2026-12-22-ibcs-03-interface-design.md)（第 88 行）、[接口 §6](../specs/2026-12-22-ibcs-03-interface-design.md)（第 167 行）、[架构 §4 调用预算](../specs/2026-12-22-ibcs-02-architecture-design.md)（第 109 行）。
- **问题**：ABI 的 `timeout_ms` 是 `uint32_t`（最大 4,294,967,295 ms），配置头也允许 `IBCS_DEFAULT_TIMEOUT_MS` 到 `4294967295ULL`；但 libzmq 的 `ZMQ_SNDTIMEO`/`ZMQ_RCVTIMEO` 底层是 `int` 毫秒（最大 INT32_MAX），`zmq_poll` 的 timeout 是 `long` 毫秒（32 位 A53 上也是 32 位）。实现若将参数直接赋给 socket 选项，会在 >INT_MAX 时截断/溢出；另外 `call` 需跨 send/recv 共享同一截止点，若每次重设完整 timeout 会违反 R-13“发送和接收不能各花完整预算”。
- **建议**：在架构 §4/接口 §3 固定等待算法：入口计算一次单调时钟 deadline（uint64_t 毫秒或纳秒，加法做饱和处理）；每次底层等待取剩余量并截到 `INT_MAX` 毫秒（socket 选项或 `zmq_poll` 分片循环），EAGAIN 后按同一 deadline 重算剩余；只有剩余 ≤0 才映射 `TIMEOUT`；`timeout_ms=0` 走非阻塞尝试。这样 ABI 完整 `uint32_t` 范围都有定义，且与 libzmq 内部 `now + timeout` 重算模式一致。V-09/V-10 覆盖 0、极小值与分阶段预算（不要求实际等待 >INT_MAX）。
- **依据**：R-13、S06、V-09；[libzmq `options.hpp:113-115`](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.hpp#L113-L115)（rcvtimeo/sndtimeo 为 int）、[`zmq.h:497`](https://github.com/zeromq/libzmq/blob/v4.3.5/include/zmq.h#L497)（`zmq_poll` 的 long 超时）、[`socket_base.cpp:1262-1285`](https://github.com/zeromq/libzmq/blob/v4.3.5/src/socket_base.cpp#L1262-L1285) 与 [`1354-1381`](https://github.com/zeromq/libzmq/blob/v4.3.5/src/socket_base.cpp#L1354-L1381)（以 `end = now + timeout` 重算剩余的实现样例）、[`zmq_setsockopt(3)` RCVTIMEO/SNDTIMEO](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L721-L733)。本地固定版本同路径。
- **处理状态**：已关闭：2026-12-22，架构 §4 调用预算（第 109 行）与接口 §3 时间（第 89 行）固定等待算法：入口计算一次饱和的单调时钟截止点（`uint64`），每次等待取剩余并截到 `INT_MAX` 毫秒，`EAGAIN`/`EINTR` 后按同一截止点重算，仅剩余 ≤0 返回 TIMEOUT，`timeout_ms=0` 走非阻塞尝试。不新增 API；V-09 补充 0、极小值与分阶段预算核对。

### DR-09 · 公开头文件打包契约（文件名、guard、`ibcs_config.h` 包含关系）未定 · 低

- **位置**：[接口 §1 头文件](../specs/2026-12-22-ibcs-03-interface-design.md)（第 14-57 行，尤其第 17-18 行）、[接口 §6 覆盖说明](../specs/2026-12-22-ibcs-03-interface-design.md)（第 183 行）。
- **问题**：接口 §1 用 `IBCS_D01_H`（评审稿编号）作 include guard，但未给出交付给应用的头文件名与安装关系，也未说明 `ibcs_config.h` 是否由主公开头文件自动包含。第 183 行“在首次包含前预定义”因此有歧义（先包含哪个头？）；V-17 要求对照两端公开头文件验收，V-21 要验证宏覆盖，若实现自行定名或包含顺序不同，验收口径不一致。
- **建议**：在接口 §1 明确最终公开头文件（例如 `ibcs.h`，guard `IBCS_H`）与 `ibcs_config.h` 的安装/包含关系（推荐 `ibcs.h` 包含 `ibcs_config.h`，同时保留首次包含前用 `-D` 覆盖默认值）；重申头文件只含 C 类型、角色/错误常量与五函数声明，不引入 C++ 类型或额外公开函数（符合 R-23/R-26）；注明目标 Linux 工具链下符号可链接的构建要求（隐藏可见性构建时如何处理写入构建评审）。同步 V-17/V-21 核对项；`ibcs_config.h` 的 guard 与宏名前缀保持现状即可。
- **依据**：R-23、R-26、R-28、V-17、V-21；ADR-0004 指定接口 §1 为唯一签名定义；[libzmq `include/zmq.h`](https://github.com/zeromq/libzmq/blob/v4.3.5/include/zmq.h#L198-L199)（公共头以独立文件名与导出标记组织，可作头文件命名参考，不引入新函数）。本地固定版本：`refs/libzmq/include/zmq.h:448-460`。
- **处理状态**：已关闭：2026-12-22，接口 §1（第 14 行）与代码块（第 16-20 行）确定公开头文件为 `ibcs.h`（guard `IBCS_H`），自动包含 `ibcs_config.h`，交付物即这两个头文件，仅含 C 类型、角色/错误常量与五函数声明；接口 §6（第 184 行）明确首次包含 `ibcs.h` 前可预定义覆盖；V-17、V-21 同步文件名。符号可见性与链接等构建细节仍归构建评审，不写入接口稿。

### DR-10 · 需求说明的“首版范围外”条目缺少 B05 追溯 · 低

- **位置**：[需求说明 §2](../specs/2026-12-22-ibcs-01-requirements-design.md)（第 27 行），对照 [B05 规格](../../requirements/02-spec.md) 与[输入](../../requirements/01-input.md)。
- **问题**：第 27 行把“模型分发、离线回放、关节伺服周期、安全联锁时限”等写入范围外，但 B05 的输入、R、V 中没有这些条目或编号。部分条目可追溯（原始相机画面过板 ← IN-05/R-04；同机 IPC/线程总线 ← R-06/IN-14/IN-15；多订阅者 ← R-08/IN-17/U05.Q5），其余没有来源。需求说明稿以 B05 为依据，自行增加排除范围会超出评审职责，也可能被误当作已确认边界。
- **建议**：在 §2 为每条范围外项标注对应的 IN/R（或注明来自 ADR/设计要求）；无 B05 来源的条目改为“设计边界建议（待用户确认）”或删除；“不承诺硬实时”可引用架构 §4“超时约束等待时间，不承诺……硬实时上限”作为设计边界说明。不要修改 01-input/02-spec 基线。
- **依据**：R-20 至 R-22（交付与可追溯）、[B01 审核 C-2](../../requirements/audit-B01.md)（推导、候选、待确认不得升级为约束的原则）、[02-spec 阅读边界](../../requirements/02-spec.md)（讨论历史不得引入硬实时等）；B05 输入与规格中检索不到“模型分发/离线回放/伺服/联锁”条目。
- **处理状态**：已关闭：2026-12-22，需求说明 §2 范围外条目（第 27 行）只保留 B05 可追溯项并标注依据：原始相机画面过板（IN-05、R-04）、同机 IPC 或通用线程消息总线（R-06）、多订阅者管理（R-08）、文件传输/模型管理/连续上传（R-10 范围说明）；删除无 B05 来源的模型分发、离线回放、关节伺服周期、安全联锁时限等表述，硬实时改为设计边界（架构 §4）。未改 01-input/02-spec 基线。

### DR-11 · S01 的关联编号与失败分支不完整 · 低

- **位置**：[场景 S01](../specs/2026-12-22-ibcs-04-scenarios-design.md)（第 37、47-50 行；对照第 56、70 行）、[设计文档地图](../README.md) 的 R-30 → S01 → V-23 映射。
- **问题**：S01 的“关联”只列 R-04、R-07、R-11 · V-04，但 S01 的采集边界讨论对应候选 R-30/V-23，场景内未把 V-23 列入；时序图 else 标签只写“无合格帧或模型不可用”，正文第 70 行却要求将“空目标集合、模型未就绪、推理失败”编码为不同业务结果，图中缺“推理失败”分支，可能被误读为只需一种失败原因。
- **建议**：在 S01“关联”补 `R-30（候选）、V-23（待评审）`，与正文“R-30 待评审”一致；时序图 else 标签补“推理失败”，或拆为“无合格帧/模型未就绪/推理失败”并与第 70 行的三种业务编码对应。属于场景稿同步，不改变需求确认等级。
- **依据**：R-07、R-30、V-04、V-23、[设计文档地图](../README.md) 的 R-30/V-23 映射；[场景稿第 70 行](../specs/2026-12-22-ibcs-04-scenarios-design.md)。
- **处理状态**：已关闭：2026-12-22，场景 S01“关联”（第 37 行）补 `R-30（候选）、V-23（待评审）`；时序图 else 分支（第 49 行）改为“无合格帧、模型未就绪或推理失败”，与正文三种业务编码一致。不改确认等级。

## 已核对项（无需处理）

| 核对项 | 结果 |
|---|---|
| 五函数集合、角色、状态码与 R-23/R-26、ADR-0004 一致 | 接口 §1 纯 C 声明、`extern "C"` 与内部 C++ 边界明确；未发现额外公开通信入口 |
| 两种通信模式与部署方向 | REQ/REP、PUSH/PULL、卡端 bind/主控 connect、每 RPC 单在途、句柄线程独占与 R-16/R-17/ADR-0004 一致 |
| 职责分层与透传 | 应用/IBCS/libzmq/TCP 职责、七项裁剪、无私有头、不解析算法载荷与 R-27/R-29/ADR-0001/ADR-0002 一致 |
| 资源与恢复主线 | 有限消息上限/HWM、整条消费与 `TOO_SMALL` 后不再取、超时不重放、重启后应用核验与 R-13 至 R-15/R-18/R-19 及 ADR-0005 一致 |
| 场景覆盖 | S01 至 S08 覆盖 R-07 至 R-15、R-18、R-19 的主要业务与失败路径，未发现与 R-24/R-25 直接冲突的条款 |

以上为独立静态评审结果；不代替 V-01 至 V-14、V-17 至 V-22 的执行，也不改变 V-23 待评审、V-15/V-16 仅文档核对通过的既有状态。设计文件仍为 `status: draft`；产品代码、构建与双板验证均未执行。
