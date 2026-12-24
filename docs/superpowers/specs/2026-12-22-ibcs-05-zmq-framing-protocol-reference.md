---
date: 2026-12-22
status: approved
approved: 2026-12-23
review: 已评审
revision: 2026-12-24 B09 API V3（U15 方案二）
---
# IBCS · ZeroMQ 帧与协议参考

D01 参考文档　·　2026-12-22　·　**已评审、已批准**（2026-12-23）　·　依据 [B09 规格](../../requirements/02-spec.md)、[架构设计](2026-12-22-ibcs-02-architecture-design.md)、[接口设计](2026-12-22-ibcs-03-interface-design.md)、[固定版本对照](../../requirements/references-B05.md)

[设计入口](../README.md)　/　[需求](2026-12-22-ibcs-01-requirements-design.md)　/　[架构](2026-12-22-ibcs-02-architecture-design.md)　/　[接口](2026-12-22-ibcs-03-interface-design.md)　/　[场景](2026-12-22-ibcs-04-scenarios-design.md)

> **性质与边界**　本页串联 `IBCS → cppzmq（zmq.hpp）→ libzmq → TCP`（R-24）中从 TCP 字节流到 IBCS 公开函数之间各层实际传递的内容与归属，便于评审和后续实现对照阅读。事实来源是 `refs/` 中固定版本源码 cppzmq v4.10.0 与 libzmq v4.3.5（来源清单与恢复方法见 [refs/README.md](../../../refs/README.md)）及上游手册。本页为参考文档，随首版设计基线于 2026-12-23 获用户批准（`status: approved`）；不新增需求，也不代表 V-18 或 V-22 已执行。

**B09**　[ADR-0008](../../adr/0008-rpc-server.md) 规定卡端 RPC 回调、自动应答与关闭同步，取代旧的服务端手动收发；客户端与 Stream 线协议不变。

## 1　分层全景

```mermaid
flowchart BT
  TCP["TCP（PCIe 虚拟网卡）<br/>字节流、连接、重传"]
  ZMTP["ZMTP 3.1 帧层（libzmq）<br/>Greeting / READY / 命令帧 / 消息帧"]
  PAT["ZeroMQ socket 模式层（libzmq）<br/>REQ/REP 空分隔帧信封；PUSH/PULL 无信封"]
  CPP["cppzmq（zmq.hpp）<br/>socket_t / message_t / send / recv"]
  IBCS["IBCS 七函数<br/>请求及应答各一帧"]
  APP["业务应用载荷<br/>算法元数据与格式由应用定义（R-29）"]
  APP --> IBCS --> CPP --> PAT --> ZMTP --> TCP
```

| 层 | 数据单位 | 实现位置 | 对应用及 IBCS 可见性 | 主要职责 |
|---|---|---|---|---|
| TCP 与 PCIe 虚拟网卡 | 字节流 | libzmq tcp transport 与操作系统 | 不可见 | 连接、有序可靠字节、重传；没有消息边界 |
| ZMTP 3.1 | 帧（flags + size + body）与命令 | libzmq `zmtp_engine`、`v3_1_encoder`、`v2_decoder` | 不可见 | 恢复消息边界、版本与机制握手、连接心跳命令 |
| socket 模式层 | 消息（1 至 n 帧）与信封 | libzmq `req_t`、`rep_t`、`push_t`、`pull_t` | 信封不可见 | REQ/REP 一收一发与回程路由；PUSH/PULL 单向分发 |
| cppzmq | `zmq::socket_t`、`zmq::message_t` | `zmq.hpp`（头文件方式接入） | 库内部 | C++ 封装，管理消息与 socket |
| IBCS | 单帧应用消息 | 接口 §1 七函数 | 可见：长度与原始字节 | 七函数、完整消息、等待预算、错误与通道恢复 |

一句话链条：**业务字节进入 IBCS 后不加任何 IBCS 私有头（R-29）；libzmq 在 RPC 模式为每条请求或应答外加一个空分隔帧，并为每一帧加 ZMTP 的 flags 与长度；TCP 只传输这些字节。**

## 2　TCP 层

- 端点是带终止符的 `tcp://IP:端口` 地址（示例见接口 §3）。每条通道一个本地 socket、一个对端端点；卡端 `bind`，主控 `connect`，端点方向不决定消息方向（接口 §2、[ADR-0004](../../adr/0004-channel-contract-and-boundaries.md)）。
- libzmq 的 TCP transport 建立连接（[zmq_tcp(7)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_tcp.txt)）。TCP 提供连接内有序、可靠字节流和重传，但不保留消息边界；消息边界由 ZMTP 恢复。双板经 PCIe 虚拟网卡通信（R-24）。
- libzmq v4.3.5 的默认连接参数（均可由 socket 选项调整）：
  - `ZMQ_IO_THREADS` 默认 1（[zmq.h:193](https://github.com/zeromq/libzmq/blob/v4.3.5/include/zmq.h#L193)、[ctx.cpp:56](https://github.com/zeromq/libzmq/blob/v4.3.5/src/ctx.cpp#L56)）。架构 §3.1 保留 libzmq 自有 I/O 线程。 首次创建 socket 时另启动 reaper，见 `refs/libzmq/src/ctx.cpp:410–435,469–478` 和 `reaper.cpp:42–47`。
  - 自动重连 `ZMQ_RECONNECT_IVL` 默认 100 ms，`ZMQ_RECONNECT_IVL_MAX` 默认 0（不进行指数退避）（[options.cpp:188-189](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L188-L189)）；握手期限 `ZMQ_HANDSHAKE_IVL` 默认 30000 ms（[options.cpp:212](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L212)）。
- 重连与握手归 libzmq 管理；TCP 确认或本地入队都不证明对端应用已读取或执行（架构 §3.2、§5）。

## 3　ZMTP 3.1：握手与帧

libzmq v4.3.5 面对 ZMTP 3.x 且次版本非 0 的对端时使用 3.1 编码器与命令（[zmtp_engine.cpp:201-223](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L201-L223)、[395-405](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L395-L405)）。版本与机制由 libzmq 的 I/O 线程处理，IBCS 与应用都不可见。规范见 [ZMTP 3.1（RFC 37）](https://rfc.zeromq.org/spec/37/)；[RFC 23](https://rfc.zeromq.org/spec/23/) 是 3.0 基础。

### 3.1 Greeting（64 字节）

| 偏移 | 长度 | 字段 | libzmq v4.3.5 行为 |
|---|---|---|---|
| 0 | 1 | signature 起始 | `0xFF`（[zmtp_engine.cpp:81](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L81)） |
| 1 | 8 | padding | 大端整数 `routing_id_size + 1`；默认 `routing_id_size = 0`，值为 1（[zmtp_engine.cpp:82](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L82)、[options.cpp:174](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L174)） |
| 9 | 1 | signature 结束 | `0x7F`（[zmtp_engine.cpp:84](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L84)） |
| 10 | 1 | version-major | 3（[zmtp_engine.cpp:163](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L163)） |
| 11 | 1 | version-minor | 1（[zmtp_engine.cpp:176](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L176)） |
| 12 | 20 | mechanism | NUL 填充的 ASCII 名称；默认 `NULL`（[zmtp_engine.cpp:177-192](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L177-L192)、[options.cpp:205](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L205)） |
| 32 | 1 | as-server | 本版本把其余 32 字节整体写零；NULL 机制下规范要求为 0（[zmtp_engine.cpp:193-194](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L193-L194)） |
| 33 | 31 | filler | 全 0，对齐到 64 字节 |

- 接收端按首字节 `0xFF` 与第 9 字节最低位判断是否为带版本协议（[zmtp_engine.cpp:117-155](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L117-L155)）；3.x 中次版本为 0 时走 3.0 降级路径，其余按 3.1 处理（[zmtp_engine.cpp:201-223](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L201-L223)）。
- 默认 NULL 机制下两端 Greeting 的典型字节：`FF 00 00 00 00 00 00 00 01 7F 03 01 4E 55 4C 4C 00 … 00`。
- v4.3.5 默认 `mechanism = ZMQ_NULL`（无认证、无加密）（[zmtp_engine.cpp:318-325](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L318-L325)、[options.cpp:205](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L205)）。是否需要其他安全机制属于后续需求，不在当前方案 A 中。

### 3.2 NULL 机制握手：READY 与 ERROR

- ZMTP 3.1 的命令帧 body 以「1 字节命令名长度 + 命令名 + 数据」开始（[rfc 37](https://rfc.zeromq.org/spec/37/)；libzmq 解析见 [zmtp_engine.cpp:533-545](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L533-L545)）。NULL 机制下两端各自发送一条 `READY`；前缀是 `0x05` 加 `READY`（[null_mechanism.cpp:18](https://github.com/zeromq/libzmq/blob/v4.3.5/src/null_mechanism.cpp#L18)、[95-96](https://github.com/zeromq/libzmq/blob/v4.3.5/src/null_mechanism.cpp#L95-L96)）。`ERROR` 的 body 为 `0x05` 加 `ERROR` 再加 1 字节原因长度与原因文本（[null_mechanism.cpp:14-15](https://github.com/zeromq/libzmq/blob/v4.3.5/src/null_mechanism.cpp#L14-L15)、[78-90](https://github.com/zeromq/libzmq/blob/v4.3.5/src/null_mechanism.cpp#L78-L90)）。
- `READY` 的数据部分是属性列表，每项格式为：`[1 字节名称长度][名称][4 字节大端值长度][值]`（[mechanism.cpp:111-131](https://github.com/zeromq/libzmq/blob/v4.3.5/src/mechanism.cpp#L111-L131)、[210-252](https://github.com/zeromq/libzmq/blob/v4.3.5/src/mechanism.cpp#L210-L252)）。
- libzmq 为所有 socket 添加 `Socket-Type` 属性；对 `ZMQ_REQ`、`ZMQ_DEALER`、`ZMQ_ROUTER` 额外添加 `Identity`（默认长度为 0）（[mechanism.cpp:141-166](https://github.com/zeromq/libzmq/blob/v4.3.5/src/mechanism.cpp#L141-L166)）。本方案用到的值：`REQ`、`REP`、`PUSH`、`PULL`（[mechanism.cpp:52-57](https://github.com/zeromq/libzmq/blob/v4.3.5/src/mechanism.cpp#L52-L57)）。
- 对端 `Socket-Type` 必须兼容：REQ 配 REP 或 ROUTER，REP 配 REQ 或 DEALER，PUSH 配 PULL，PULL 配 PUSH（[mechanism.cpp:283-304](https://github.com/zeromq/libzmq/blob/v4.3.5/src/mechanism.cpp#L283-L304)）；不匹配时握手失败并断开连接。
- REP 一侧 `READY` 命令帧示例（单帧，25 字节 body）：`04 19 05 52 45 41 44 59 0B 53 6F 63 6B 65 74 2D 54 79 70 65 00 00 00 03 52 45 50`，即 flags=`0x04`、size=`0x19`、`0x05`+`READY`、名称 `Socket-Type`（11 字节）与值 `REP`（3 字节）。REQ 一侧默认还会多一条值长度为 0 的 `Identity` 属性。

**配置下限的推导**　固定版本使用 NULL、默认空 Identity、无附加元数据。READY 命令前缀为 6 字节，Socket-Type 属性占 1 + 11 + 4 + 类型名长度。REP 正文共 25，PUSH/PULL 各 26，REQ 另含 1 + 8 + 4 字节的空 Identity，共 38。握手时已启用同一限长解码器（`refs/libzmq/src/zmtp_engine.cpp:377–404`、`v2_decoder.cpp:35–75`）。四角色共用 `ZMQ_MAXMSGSIZE = M` 时，M 至少 38 才能容纳默认握手。这不限制应用消息最小长度。机制、元数据或版本变化需重新推导。

### 3.3 帧格式

```text
+--------+------------------+---------------------------+
| flags  | size 字段        | body                      |
| 1 字节 | 1 字节或 8 字节  | size 字节                 |
+--------+------------------+---------------------------+
```

- flags 位（[v2_protocol.hpp:12-21](https://github.com/zeromq/libzmq/blob/v4.3.5/src/v2_protocol.hpp#L12-L21)、[rfc 37](https://rfc.zeromq.org/spec/37/)）：
  - `0x01` MORE：其后还有同一消息的帧；
  - `0x02` LONG（libzmq 源码中名为 `large_flag`）：size 使用 8 字节大端无符号整数；
  - `0x04` COMMAND：命令帧而非消息帧；
  - 其余位保留，必须为 0。
- size 只计 body，不含 flags 与 size 字段本身。LONG=0 时 size 为 1 字节（0 至 255）；LONG=1 时为 8 字节网络字节序（[wire.hpp:51-76](https://github.com/zeromq/libzmq/blob/v4.3.5/src/wire.hpp#L51-L76)）。libzmq 编码器在 body 大于 255 字节时置 LONG（[v3_1_encoder.cpp:42-53](https://github.com/zeromq/libzmq/blob/v4.3.5/src/v3_1_encoder.cpp#L42-L53)；v3.0 用同一规则，见 [v2_encoder.cpp:23-62](https://github.com/zeromq/libzmq/blob/v4.3.5/src/v2_encoder.cpp#L23-L62)）。
- **消息**：由一条或多条帧组成，除最后一帧外均置 MORE=1，最后一帧 MORE=0；整条消息原子交付。每条消息的帧在字节流中连续出现（[rfc 37](https://rfc.zeromq.org/spec/37/)、[zmq_msg_recv(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_msg_recv.txt)）。
- **命令**：置 COMMAND=1，规范要求 MORE=0；body 为 `[1 字节名称长度][名称][命令数据]`。本方案涉及 `READY`、`ERROR`，以及启用底层心跳时的 `PING`、`PONG`；`SUBSCRIBE`、`CANCEL` 属于 PUB/SUB，本方案不使用（架构 §3.1）。
- **PING/PONG**（仅当 `ZMQ_HEARTBEAT_IVL` 大于 0；默认关闭）：PING body 为 `0x04`+`PING`+2 字节大端 TTL（单位为 0.1 秒）+ 可选不超过 16 字节的 context；PONG 回显 context（[zmtp_engine.cpp:447-470](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L447-L470)、[484-530](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L484-L530)、[rfc 37](https://rfc.zeromq.org/spec/37/)；默认值见 [options.cpp:214-216](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L214-L216)）。
- 接收端的 v3.1 解码器为 `v2_decoder`（[zmtp_engine.cpp:395-405](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp#L395-L405)）；它先读 flags，再按 LONG 读 1 或 8 字节 size（[v2_decoder.cpp:36-81](https://github.com/zeromq/libzmq/blob/v4.3.5/src/v2_decoder.cpp#L36-L81)）。

### 3.4 字节示例

| 内容 | 线上字节（十六进制） |
|---|---|
| 0 字节的单帧应用消息（流模式） | `00 00` |
| 2 字节单帧应用消息 `Hi` | `00 02 48 69` |
| 300 字节单帧应用消息 | `02 00 00 00 00 00 00 01 2C` + 300 字节 body |
| RPC 请求 `Hi`（REQ 发出） | 帧 1：`01 00`（空分隔帧，MORE=1）；帧 2：`00 02 48 69` |
| RPC 应答 `Hi`（REP 发出） | 帧 1：`01 00`；帧 2：`00 02 48 69` |
| RPC 请求 body 为 0 字节 | 帧 1：`01 00`；帧 2：`00 00` |

RPC 的帧 1 由 libzmq 的 REQ/REP 层添加并剥离（见 §4.2），应用只看到帧 2 的 body。

## 4　libzmq socket 模式层：信封与分发

### 4.1 IBCS 角色到 socket 类型

方案 A 固定两种通信模型（[ADR-0004](../../adr/0004-channel-contract-and-boundaries.md)、接口 §2）：

| IBCS 角色 | 所在端 | ZeroMQ socket | 端点动作 | 消息方式 | 实现位置 |
|---|---|---|---|---|---|
| `IBCS_RPC_CLIENT` | 主控 | `ZMQ_REQ` | connect | 一次请求后接一次应答 | [req.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp)（基于 DEALER） |
| `IBCS_RPC_SERVER` | 卡端 | `ZMQ_REP` | bind | 收一次请求后发一次应答 | [rep.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/rep.cpp)（基于 ROUTER，[rep.hpp:15](https://github.com/zeromq/libzmq/blob/v4.3.5/src/rep.hpp#L15)） |
| `IBCS_STREAM_TX` | 卡端 | `ZMQ_PUSH` | bind | 只发送 | [push.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/push.cpp) |
| `IBCS_STREAM_RX` | 主控 | `ZMQ_PULL` | connect | 只接收 | [pull.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/pull.cpp) |

兼容的 socket 对、方向与收发模式见 [zmq_socket(7)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_socket.txt)：REQ/REP、PUSH/PULL。

### 4.2 REQ/REP：每条消息前后的空分隔帧

默认状态：`_request_id_frames_enabled = false`、`_strict = true`（[req.cpp:13-24](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp#L13-L24)）。

- **REQ 发送**（[req.cpp:28-94](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp#L28-L94)）：发请求前先发一个**空分隔帧**并置 MORE 位（[req.cpp:61-69](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp#L61-L69)），再发应用 body 帧；最后一个 body 帧发出后进入等待应答状态。默认严格模式下，等待应答期间再次发送会返回 `EFSM`（[req.cpp:28-39](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp#L28-L39)）。发送新请求前会先丢弃当前已到达的旧应答（[req.cpp:73-86](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp#L73-L86)）。
- **REQ 接收**（[req.cpp:104-170](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp#L104-L170)）：只在等待应答状态下允许接收；跳过不匹配的消息，直到遇到「空分隔帧（MORE=1）」之后才把 body 帧交给应用（[req.cpp:135-150](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp#L135-L150)），收到最后一帧后回到可发送状态。
- **REP 接收**（[rep.cpp:42-92](https://github.com/zeromq/libzmq/blob/v4.3.5/src/rep.cpp#L42-L92)）：请求开始处把首批帧（含回程路由信息与空分隔帧）复制到应答管道，之后才把 body 帧交给应用；收到最后一帧后进入待发应答状态。
- **REP 发送**（[rep.cpp:20-40](https://github.com/zeromq/libzmq/blob/v4.3.5/src/rep.cpp#L20-L40)）：只在待发应答状态下允许发送；发出的应答沿用已保存的回程信息（同样带空分隔帧），最后一帧发出后回到待收状态。 回程管道终止时，底层可清空 `_current_out` 并在回复时丢弃消息而返回成功。可写事件也不保证该路径存在（`refs/libzmq/src/router.cpp:136–144,221–260,392–401`）。
- 因此在 REQ 与 REP 之间的线缆上，每条请求和每条应答都是：**空分隔帧（MORE=1）+ 一个 body 帧（MORE=0）**。空分隔帧由 libzmq 生成和消费，socket API 与应用/IBCS 都看不到它。
- `ZMQ_REQ_CORRELATE`、`ZMQ_REQ_RELAXED` 默认均为 0（[zmq_setsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt) 对应条目；实现见 [req.cpp:182-208](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp#L182-L208)）。启用关联会在分隔帧前再加一个请求 ID 帧；启用宽松模式会允许未答先发并丢弃旧应答。现行设计均未启用；若考虑启用，须按设计变更流程评审，且不能把传输关联 ID 当作业务任务号（架构 §3.3、R-29）。

### 4.3 PUSH/PULL：无信封单向流

- **PUSH** 把消息轮询分发给各下游节点（load-balancer，[push.cpp:15-53](https://github.com/zeromq/libzmq/blob/v4.3.5/src/push.cpp#L15-L53)）；**PULL** 从各上游节点公平排队接收（fair-queued，[pull.cpp:15-53](https://github.com/zeromq/libzmq/blob/v4.3.5/src/pull.cpp#L15-L53)）。IBCS 每条通道只有一个对端，单管道下等价于先进先出。
- PUSH/PULL 不添加任何信封或分隔帧：一次 IBCS `ibcsSend` 的单帧对应一个 ZMTP 消息帧；`ibcsRecv` 收到一个帧即一条应用消息。
- 达到高水位时 PUSH 阻塞（或在设置了发送期限/非阻塞时返回 `EAGAIN`），不会丢弃消息；PULL 在静音状态下也阻塞（[zmq_socket(7)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_socket.txt) 的 PUSH/PULL 小节）。高水位按每个对端队列中的消息数计，不是字节数，且实际可排队的数量可能高于或低于设置值（[zmq_setsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt) 的 `ZMQ_SNDHWM`、`ZMQ_RCVHWM` 小节）。

### 4.4 多帧、截断与 IBCS 单帧契约

- libzmq 本身支持多帧消息：发送时用 `ZMQ_SNDMORE` 标记除最后一帧外的各帧，接收时每帧是一个单独的 `message_t`，用 `ZMQ_RCVMORE`（cppzmq 中为 `message_t::more()`）判断是否还有后续帧（[zmq_msg_recv(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_msg_recv.txt#L41-L48)、[zmq_getsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_getsockopt.txt#L574-L590)、[zmq.cpp:652-660](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmq.cpp#L652-L660)）。兼容对端 `DEALER` 连 `REP` 时，分隔帧也必须是多帧消息的一部分（[zmq_socket(7)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_socket.txt) 的 DEALER 小节）。
- **IBCS 契约是单帧**：一次操作只提交或接收一条单帧消息（架构 §3）。收到多帧消息属于不符合约定的协议错误：`IBCS_PROTOCOL`，不向应用交付首段，并使该通道失效、关闭后重开（接口 §4）。实现上应在 `message_t` 上检查 `more()`，发现多帧后不再复制首段。 普通管道只发布完整消息，末段到达前可能等待超时。只有完整消息计入 HWM，单帧上限不能约束未结束的多帧累计字节（`refs/libzmq/src/pipe.cpp:222–231,533–537`、`ypipe.hpp:50–55,73–89`）。
- **截断陷阱**：C 缓冲接口 `zmq_recv` 会把超长消息静默截断，但返回的是完整消息长度（[zmq.cpp:487-520](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmq.cpp#L487-L520)、[zmq_recv(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_recv.txt)）；cppzmq 的 `recv(mutable_buffer)` 返回 `recv_buffer_size{size, untruncated_size}` 并提供 `truncated()`（[zmq.hpp:919-928](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp#L919-L928)、[2020-2033](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp#L2020-L2033)）。接口 §3、§4 要求先接收完整单帧再与调用方容量比较，`TOO_SMALL` 时整帧已消费、输出区保持原样；因此候选实现应先用 `recv(message_t&)`（[zmq.hpp:2036-2047](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp#L2036-L2047) → [zmq_msg_recv](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmq.cpp#L617-L624)）取得完整消息对象，再检查长度和协议约定。
- **零长度消息**：`zmq::message_t(nullptr, 0)` 合法（[zmq.hpp:437-449](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp#L437-L449)）。流模式零字节消息是单帧 `00 00`；RPC 零字节请求在 wire 上仍是「空分隔帧 `01 00` + 空 body 帧 `00 00`」，分隔帧被 REQ/REP 层去掉后，REP 应用收到的就是零字节 body。零长度消息不能被解释成“无目标”（R-19、接口 §3）。
- 接收保护：解码器在 `size_ready` 中检查 `ZMQ_MAXMSGSIZE`，超限返回 `EMSGSIZE` 导致连接错误（[v2_decoder.cpp:67-81](https://github.com/zeromq/libzmq/blob/v4.3.5/src/v2_decoder.cpp#L67-L81)）；默认 `-1` 为不限制（[options.cpp:191](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L191)、[zmq_setsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L514-L526)）。架构 §4 规定以 `ZMQ_MAXMSGSIZE = M`（M 为 `IBCS_MAX_MESSAGE_BYTES`）设置；对端发送超过 M 的消息会断开连接，不能指望业务收到错误回复（架构 §4）。

## 5　cppzmq 与 IBCS 调用路径

cppzmq 以头文件 `zmq.hpp` 接入，未单独链接库（架构 §1、ADR-0003）。它提供 `zmq::context_t`、`zmq::socket_t`（`bind`/`connect` 调用 `zmq_bind`/`zmq_connect`，[zmq.hpp:1878-1904](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp#L1878-L1904)）和 `zmq::message_t`（构造时持有 `zmq_msg_t`，[zmq.hpp:408-470](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp#L408-L470)）。

| IBCS 操作（接口 §1） | cppzmq 包装（v4.10.0） | 底层 libzmq 调用 | 在线协议上的体现 |
|---|---|---|---|
| `ibcsOpen` | 创建 context / `socket_t(ctx, type)`，设置选项，`connect` 或 `bind` | `zmq_ctx_new`、`zmq_socket`、`zmq_setsockopt`、`zmq_connect`/`zmq_bind` | 连接建立；I/O 线程完成 Greeting 与 READY 握手 |
| `ibcsCall`（RPC_CLIENT） | `send(const_buffer)` 后 `recv(message_t&)` | `zmq_send`，`zmq_msg_recv` | 发：空分隔帧 + 请求 body 帧；收：空分隔帧 + 应答 body 帧 |
| 库线程接收（RPC_SERVER） | `recv(message_t&)` | `zmq_msg_recv` | REP 已剥离分隔帧；得到请求 body 帧 |
| 库线程自动应答（RPC_SERVER） | `send(const_buffer)` | `zmq_send` | 空分隔帧 + 应答 body 帧 |
| `ibcsSend`（STREAM_TX） | `send(const_buffer)` | `zmq_send` | 单帧 body（无信封） |
| `ibcsRecv`（STREAM_RX） | `recv(message_t&)` | `zmq_msg_recv` | 单帧 body（无信封） |
| `ibcsClose` | 关闭并释放 socket 与本地资源 | `zmq_close` | 连接关闭；受 `ZMQ_LINGER` 影响 |

- cppzmq 的 C++11 接口：`send(const_buffer)` 调用 `zmq_send`，`send(message_t&)` 调用 `zmq_msg_send`，`recv(message_t&)` 调用 `zmq_msg_recv`，`recv(mutable_buffer)` 调用 `zmq_recv`（[zmq.hpp:1967-1986](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp#L1967-L1986)、[2020-2047](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp#L2020-L2047)）。这些接口在 `EAGAIN` 时返回空 optional，其他错误抛出 `zmq::error_t`；`send_flags` 含 `dontwait`、`sndmore`，`recv_flags` 含 `dontwait`（[zmq.hpp:932-934](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp#L932-L934)、[1030-1059](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp#L1030-L1059)）。
- M3 捕获 cppzmq 异常并按接口 §4 分类，M1 作 ABI 最后保护。`socket_t::close()` 返回 void，原生返回值仅用于断言（`refs/cppzmq/zmq.hpp:2219–2234`）。
- 等待预算：libzmq 的 `ZMQ_RCVTIMEO`、`ZMQ_SNDTIMEO` 默认均为 `-1`（无限等待）（[options.cpp:192-193](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L192-L193)；[zmq_setsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L721-L735)）。接口 §3 规定 `timeoutMs` 由应用显式传入、按单调时钟计算整个操作预算。06 §5.6 选用 chrono 毫秒版 `poll` 与非阻塞收发。
- 上表是沿用现行接口和 socket 模式推导的对应关系，用于说明中间层；具体实现计划在设计获批后另行编写（[设计入口](../README.md)）。

## 6　配置项与 libzmq 选项对照

接口 §6 的 `ibcs_config.h` 是预处理配置，不进入线协议；下表中的数值是与参考版本对应的默认值或机制，不是产品指标。R-28 编译期配置到 libzmq 选项的映射以架构 §4 与接口 §6 为准。

| 现行设计项 | 含义（接口 §6、架构 §3.3/§4/§5） | libzmq v4.3.5 对应机制与默认 | 依据 |
|---|---|---|---|
| `IBCS_MAX_MESSAGE_BYTES`（示例 4 MiB） | 双端约定的单帧上限 M；发送前检查长度，超 M 返回 `LIMIT`；实现以 `ZMQ_MAXMSGSIZE = M` 设置入站保护，入站超 M 断连且不交付（架构 §4） | 接收保护可用 `ZMQ_MAXMSGSIZE`，默认 `-1`（不限制）；超限会断连 | [options.cpp:191](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L191)、[zmq_setsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L514-L526)、[v2_decoder.cpp:67-81](https://github.com/zeromq/libzmq/blob/v4.3.5/src/v2_decoder.cpp#L67-L81) |
| `IBCS_SNDHWM` / `IBCS_RCVHWM`（示例各 4） | 每方向每个对端的消息数高水位；当前设计取 1–2147483646 | `ZMQ_SNDHWM` / `ZMQ_RCVHWM` 默认 1000；0 表示无限制；实际队列数可能偏差 | [options.cpp:168-172](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L168-L172)、[zmq_setsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L696-L718) 与 [L948-L971](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L948-L971) |
| `IBCS_DEFAULT_TIMEOUT_MS`（示例 1000） | Server 自动应答使用此预算，主动操作由应用显式指定；传 0 仍立即尝试；整个操作共享预算 | 不是 libzmq 选项；`ZMQ_RCVTIMEO` / `ZMQ_SNDTIMEO` 默认均为 `-1`（无限） | [options.cpp:192-193](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L192-L193)、[zmq_setsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L721-L735) |
| `IBCS_RESULT_PREFER_LATEST` | 应用层对可替代 RESULT 的消费策略，只影响应用消费循环 | 无对应选项；`ZMQ_CONFLATE` 默认 false，只保留最后一条且与 IBCS 单帧契约/丢弃语义不同，不应混用 | [options.cpp:211](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L211)、[zmq_setsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L138-L153) |
| 关闭等待（架构 §5） | 正常 close 使用内部固定有限 LINGER；超时丢弃、失效与重建等故障路径为 0；context 不终止 | `ZMQ_LINGER` 默认 `-1`（无限等待） | [options.cpp:184](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L184)、[zmq_setsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L484-L500) |
| 连接端未上线（架构 §5） | `IBCS_RPC_CLIENT` 在 connect 前固定设置 `ZMQ_IMMEDIATE=1`；`STREAM_RX` 不需要，`STREAM_TX` 的 bind 侧无未连接管道 | `ZMQ_IMMEDIATE` 默认 0 | [options.cpp:195](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L195)、[zmq_setsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L432-L444) |
| 请求/应答约束 | 每条 RPC 通道一次一笔在途；默认严格交替 | `ZMQ_REQ_CORRELATE` 默认 0；`ZMQ_REQ_RELAXED` 默认 0 | [req.cpp:13-24](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp#L13-L24)、[zmq_setsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L821-L852) |
| 心跳（架构 §3.1） | 首版不自建心跳、不设空闲失联期限；需要时先评估底层心跳 | `ZMQ_HEARTBEAT_IVL` 默认 0（关闭）、`ZMQ_HEARTBEAT_TTL` 默认 0、`ZMQ_HEARTBEAT_TIMEOUT` 默认 -1 | [options.cpp:214-216](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L214-L216)、[zmq_setsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L380-L425) |
| 握手期限 | 底层连接建立与握手管理归 libzmq | `ZMQ_HANDSHAKE_IVL` 默认 30000 ms；0 表示不限 | [options.cpp:212](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L212)、[zmq_setsockopt(3)](https://github.com/zeromq/libzmq/blob/v4.3.5/doc/zmq_setsockopt.txt#L352-L365) |
| 重连 | 底层管理可恢复连接的重连；不补交旧任务 | `ZMQ_RECONNECT_IVL` 默认 100 ms；`ZMQ_RECONNECT_IVL_MAX` 默认 0 | [options.cpp:188-189](https://github.com/zeromq/libzmq/blob/v4.3.5/src/options.cpp#L188-L189) |
| I/O 线程 | 保留 libzmq 自有 I/O 线程和独立 reaper | `ZMQ_IO_THREADS` 默认 1 | [zmq.h:193](https://github.com/zeromq/libzmq/blob/v4.3.5/include/zmq.h#L193)、[ctx.cpp:56](https://github.com/zeromq/libzmq/blob/v4.3.5/src/ctx.cpp#L56) |

在 32 位 int 平台，`refs/libzmq/src/pipe.cpp:39–44,78–87,452–472` 用 `(hwm_ + 1) / 2` 计算低水位，故收发 HWM 均排除 `INT_MAX`。`socket_base.cpp:1396–1405` 将关闭交给 reaper，`session_base.cpp:483–509` 在处理终止时才启动有限 LINGER 计时器。

## 7　完整走查与字节归属

一条 RPC 请求（主控 `ibcsCall` → 卡端请求回调 → 库自动应答 → 主控返回）：

```mermaid
sequenceDiagram
  participant A as 主控应用
  participant I as IBCS RPC_CLIENT（ZMQ_REQ）
  participant R as 卡端 IBCS RPC_SERVER（ZMQ_REP）
  participant B as 卡端应用
  Note over I,R: 连接建立后 libzmq 完成 Greeting + READY（应用不可见）
  A->>I: ibcsCall(ch, &req, &reply, timeoutMs)
  I->>R: 帧：空（MORE=1）+ 帧：req body
  R->>B: 回调借用完整单帧 req
  B->>B: 处理并填入 reply
  B->>R: 返回 OK，库自动应答
  R->>I: 帧：空（MORE=1）+ 帧：reply body
  I->>A: 返回 OK、reply 长度与字节
```

一次 RPC 请求在线缆上的字节归属：

| 线上内容 | 添加者 | socket API 可见 | 属于 IBCS 应用载荷 |
|---|---|---|---|
| Greeting（64 字节）、READY 命令帧 | libzmq / ZMTP | 否 | 否（连接握手） |
| 空分隔帧（`01 00`） | libzmq REQ（请求）或 REP（应答） | 否（被 REQ/REP 层剥离） | 否 |
| `req` body 帧（`00 <len> <bytes>`，超长时 `02 <8 字节 len> <bytes>`） | IBCS 透传应用字节 | 是 | 是，长度与字节原样 |
| 空分隔帧（`01 00`） | libzmq REP | 否 | 否 |
| `reply` body 帧 | IBCS 透传应用字节 | 是 | 是，长度与字节原样 |

流模式（`IBCS_STREAM_TX` → `IBCS_STREAM_RX`）更直接：每次 `ibcsSend` 产生一个 ZMTP 消息帧（无空分隔帧），`ibcsRecv` 消费该帧；收到 0 字节消息时线缆上是一个 `00 00` 帧。控制、任务、结果三类通道使用同一套帧格式，区别只在通道端点与负载的业务语义（架构 §2、 §3.3）。

**边界重申**：IBCS 不添加 magic、版本、任务号、序号、时间戳、长度副本或 CRC，也不把空消息解释成“无目标”（R-29、接口 §7）。上层看到的“单条消息”只含应用字节；ZMTP 的帧头、REQ/REP 的空分隔帧和握手/心跳命令都是底层协议封装，不属于 IBCS 应用载荷（V-22 的透明传输核对排除这些底层封装）。若将来启用 `ZMQ_REQ_CORRELATE` 或底层心跳，线缆上会出现额外协议帧，但仍由 libzmq 处理，不改变 IBCS 载荷边界；这类变更需按设计变更流程评审。

## 8　源码索引与恢复

本地快照（固定版本）：[refs/cppzmq](../../../refs/cppzmq) 为 v4.10.0（提交 `c94c20743ed7d4aa37835a5c46567ab0790d4acc`），[refs/libzmq](../../../refs/libzmq) 为 v4.3.5（提交 `622fc6dde99ee172ebaa9c8628d85a7a1995a21d`）。来源清单与核对命令见 [refs/README.md](../../../refs/README.md)。

| 主题 | 本地文件（关键行） | 上游固定版本链接（v4.3.5 / v4.10.0） |
|---|---|---|
| Greeting、版本协商、命令分发 | `refs/libzmq/src/zmtp_engine.cpp`（73-90、117-223、447-566）、`zmtp_engine.hpp`（80-87） | [zmtp_engine.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.cpp)、[zmtp_engine.hpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/zmtp_engine.hpp) |
| 帧 flags、编码、解码 | `refs/libzmq/src/v2_protocol.hpp`（12-21）、`v3_1_encoder.cpp`（23-70）、`v2_encoder.cpp`（23-62）、`v2_decoder.cpp`（36-81）、`wire.hpp`（51-76） | [v2_protocol.hpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/v2_protocol.hpp)、[v3_1_encoder.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/v3_1_encoder.cpp)、[v2_encoder.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/v2_encoder.cpp)、[v2_decoder.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/v2_decoder.cpp) |
| NULL 机制 READY/ERROR、属性格式 | `refs/libzmq/src/null_mechanism.cpp`（14-145）、`mechanism.cpp`（52-57、111-167、193-252、283-304） | [null_mechanism.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/null_mechanism.cpp)、[mechanism.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/mechanism.cpp) |
| REQ/REP 信封与状态 | `refs/libzmq/src/req.cpp`（13-24、28-170、182-208）、`rep.cpp`（20-92）、`rep.hpp`（15） | [req.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp)、[rep.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/rep.cpp) |
| PUSH/PULL | `refs/libzmq/src/push.cpp`（15-53）、`pull.cpp`（15-53） | [push.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/push.cpp)、[pull.cpp](https://github.com/zeromq/libzmq/blob/v4.3.5/src/pull.cpp) |
| 默认选项与手册 | `refs/libzmq/src/options.cpp`（164-216）、`include/zmq.h`、`doc/zmq_socket.txt`、`doc/zmq_setsockopt.txt`、`doc/zmq_msg_recv.txt`、`doc/zmq_recv.txt`、`doc/zmq_tcp.txt` | [doc 目录](https://github.com/zeromq/libzmq/tree/v4.3.5/doc)、[zmq.h](https://github.com/zeromq/libzmq/blob/v4.3.5/include/zmq.h) |
| cppzmq 封装 | `refs/cppzmq/zmq.hpp`（408-470、587-605、919-928、1030-1059、1878-1904、1967-1986、2020-2047）、`tests/socket.cpp`（482-503） | [zmq.hpp](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp)、[socket.cpp](https://github.com/zeromq/cppzmq/blob/v4.10.0/tests/socket.cpp) |
| 上游规范 | — | [ZMTP 3.1（RFC 37）](https://rfc.zeromq.org/spec/37/)、[ZMTP 3.0（RFC 23）](https://rfc.zeromq.org/spec/23/)、[REQ/REP（RFC 28）](https://rfc.zeromq.org/spec/28/)、[PIPELINE（RFC 30）](https://rfc.zeromq.org/spec/30/) |

核对与重新获取命令见 [refs/README.md](../../../refs/README.md)。本页只描述 v4.10.0 与 v4.3.5 的参考行为；产品依赖版本、链接方式与 BSP 兼容性按架构 §1 在构建评审中确定（V-17、V-18）。本页不执行任何产品验证，也不改变 [验证清单](../../requirements/03-verification.md) 中的状态。
