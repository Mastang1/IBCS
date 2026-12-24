---
date: 2026-12-22
status: approved
approved: 2026-12-24
review: 已评审
revision: 2026-12-24 B09 API V3（U15 方案二）
---
# IBCS · 统一通信接口设计

D01　·　2026-12-22　·　**已评审、已批准**（2026-12-23；2026-12-24 并入 B07 队列策略及 B09 API V3）　·　依据 [B09 规格](../../requirements/02-spec.md) 和 [验收清单](../../requirements/03-verification.md)

[设计入口](../README.md)　/　[需求](2026-12-22-ibcs-01-requirements-design.md)　/　[架构](2026-12-22-ibcs-02-architecture-design.md)　/　**接口**　/　[场景](2026-12-22-ibcs-04-scenarios-design.md)

**B09**　[ADR-0008](../../adr/0008-rpc-server.md) 规定卡端 RPC 回调、自动应答与关闭同步，取代旧的服务端手动收发；客户端与 Stream 线协议不变。

## 1　B09 公开接口（API V3）

U15 选择方案二。R-23、R-26、R-33 至 R-38 规定七个符号。使用 ibcs.h、ibcs_config.h 与 libibcs_v3.so，旧程序迁移重编。

```c
/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        ibcs.h
 * Author:      IBCS Team
 * Description: Public C ABI for IBCS cross-board communication.
 * History:     2026-12-23  T002  initial public interface.
 *              2026-12-23  V0.3  align names, types and style.
 *              2026-12-24  B07   add stream queue policy configuration.
 *              2026-12-24  B08   unify open and borrow data descriptors.
 *              2026-12-24  B09   add asynchronous RPC request handlers.
 **********************************************************************/
#ifndef IBCS_H
#define IBCS_H
#include <stddef.h>
#include <stdint.h>

#include "ibcs_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque channel handle owned by one application thread. */
typedef struct IBCS_CHANNEL_T IBCS_CHANNEL_T;

/* Channel roles used by ibcsOpen. */
typedef enum
{
    IBCS_RPC_CLIENT = 1,
    IBCS_RPC_SERVER = 2,
    IBCS_STREAM_TX = 3,
    IBCS_STREAM_RX = 4
} IBCS_ROLE_E;

/* Status codes returned by all public IBCS functions. */
typedef enum
{
    IBCS_OK = 0,
    IBCS_INVALID = -1,
    IBCS_STATE = -2,
    IBCS_TIMEOUT = -3,
    IBCS_TOO_SMALL = -4,
    IBCS_LIMIT = -5,
    IBCS_IO = -6,
    IBCS_PROTOCOL = -7,
    IBCS_NOMEM = -8
} IBCS_STATUS_E;

/* Stream queue policies selected when opening a channel. */
typedef enum
{
    IBCS_QUEUE_POLICY_DEFAULT = 0,    /* Wait with timeout; no dropping. */
    IBCS_QUEUE_POLICY_DROP_OLDEST = 1 /* Fixed depth; drop oldest on full. */
} IBCS_QUEUE_POLICY_E;

/* Zero-initialize before assigning the required role and endpoint. */
typedef struct
{
    IBCS_ROLE_E role;                /* RPC client/server or Stream TX/RX. */
    const char *endpoint;            /* tcp://<IPv4>:<port>, copied on open. */
    IBCS_QUEUE_POLICY_E queuePolicy; /* Zero selects default behavior. */
    uint32_t queueDepth;             /* Only for Stream DROP_OLDEST: 1..1024. */
} IBCS_CONFIG_T;

/* Borrowed input, reusable after the operation returns. */
typedef struct
{
    const void *data; /* May be NULL only when len is zero. */
    uint32_t len;     /* Number of bytes to send. */
} IBCS_INPUT_T;

/* Caller-owned output, or library-owned reply in a server callback. */
typedef struct
{
    void *data;        /* May be NULL only when capacity is zero. */
    uint32_t capacity; /* Available bytes, unchanged across calls. */
    uint32_t len; /* Actual or required length; set by handler for replies. */
} IBCS_OUTPUT_T;

/* Borrow one complete frame and a writable reply until return. */
typedef IBCS_STATUS_E (*IBCS_REQUEST_HANDLER_T)(const IBCS_INPUT_T *request,
                                                IBCS_OUTPUT_T *reply,
                                                void *userData);

/*
 * Function Name:    ibcsSetRequestHandler
 * Input:            channel - idle RPC server; handler - required callback;
 *                   userData - optional context kept alive through close.
 * Output:           Stored registration, replaceable before start.
 * Returns:          OK, INVALID, STATE or NOMEM.
 * Description:      Set the handler without starting a worker.
 */
IBCS_STATUS_E ibcsSetRequestHandler(IBCS_CHANNEL_T *channel,
                                    IBCS_REQUEST_HANDLER_T handler,
                                    void *userData);

/*
 * Function Name:    ibcsStartServer
 * Input:            channel - registered RPC server.
 * Output:           One asynchronous worker on success.
 * Returns:          OK, INVALID, STATE, IO or NOMEM.
 * Description:      Dispatch serially. Fill only reply bytes and len,
 *                   return OK to send. Do not call back into this channel.
 *                   Failure stops dispatch and is reported at close.
 */
IBCS_STATUS_E ibcsStartServer(IBCS_CHANNEL_T *channel);

/*
 * Function Name:    ibcsOpen
 * Input:            config - required role, endpoint and queue options.
 * Output:           channelOut - empty slot populated only on success.
 * Returns:          OK, INVALID, IO or NOMEM.
 * Description:      Copy the endpoint and open a single-owner channel.
 */
IBCS_STATUS_E ibcsOpen(IBCS_CHANNEL_T **channelOut,
                       const IBCS_CONFIG_T *config);

/*
 * Function Name:    ibcsClose
 * Input:            channel - address of the owner slot.
 * Output:           channel - cleared after worker join and cleanup.
 * Returns:          OK, INVALID, IO or the first server error.
 * Description:      Wait for callbacks. Self-close returns STATE without
 * release.
 */
IBCS_STATUS_E ibcsClose(IBCS_CHANNEL_T **channel);

/*
 * All descriptors are required, even for empty messages. Supply disjoint
 * input and output storage. Zero timeout means an immediate attempt.
 * On TOO_SMALL, the message was consumed, data is untouched and len is
 * the required size. Never retry a command just to retrieve its reply.
 */

/*
 * Function Name:    ibcsCall
 * Input:            channel - client; request - bytes; timeoutMs - budget.
 * Output:           reply - caller storage and received or required length.
 * Returns:          OK or a communication status. No automatic replay.
 * Description:      Share one deadline across request and response.
 */
IBCS_STATUS_E ibcsCall(IBCS_CHANNEL_T *channel, const IBCS_INPUT_T *request,
                       IBCS_OUTPUT_T *reply, uint32_t timeoutMs);

/*
 * Function Name:    ibcsSend
 * Input:            channel - Stream TX; message - bytes; timeoutMs.
 * Output:           None. The input is reusable upon return.
 * Returns:          OK indicates local acceptance, not delivery.
 * Description:      Send a Stream observation. DROP_OLDEST never waits.
 */
IBCS_STATUS_E ibcsSend(IBCS_CHANNEL_T *channel, const IBCS_INPUT_T *message,
                       uint32_t timeoutMs);

/*
 * Function Name:    ibcsRecv
 * Input:            channel - Stream RX; timeoutMs - wait budget.
 * Output:           message - caller storage and actual or required length.
 * Returns:          OK or TOO_SMALL consumes a frame. TIMEOUT consumes none.
 * Description:      Receive a Stream observation.
 */
IBCS_STATUS_E ibcsRecv(IBCS_CHANNEL_T *channel, IBCS_OUTPUT_T *message,
                       uint32_t timeoutMs);

#ifdef __cplusplus
}
#endif
#endif
```
### 为什么保留 call

请求端若只提供分开的 send 和 recv，每个业务模块都要正确处理发送后超时、旧应答以及总等待预算。call 统一处理这段逻辑。卡端收到请求后由独占工作线程调用业务处理函数。无需为启动、停止、查询或每个模型再增加库函数。

### 如何迁移到 V3

初始化 `IBCS_CONFIG_T` 时先清零，再填写角色和端点。使用丢旧入新模式时另外指定策略与深度。只有这两个队列字段可省略。删除服务端手动收发循环，改为先注册再启动。主动操作借用应用数据，回调借用库数据。将请求与发送数据封装成 `IBCS_INPUT_T`，应答与接收区封装成 `IBCS_OUTPUT_T`。调用后读取 `len`，下次复用时不必重置 `capacity`。CMake 继续链接 `IBCS::ibcs`，直接链接用 `-libcs_v3`。

## 2　角色、阶段与合法操作

| 角色 | 端点动作 | open 成功后 | 正常使用方式 | 错误恢复 |
|---|---|---|---|---|
| RPC_CLIENT | 主控 connect | 就绪 | call → 就绪 | 已提交后超时则销毁旧 REQ socket（零等待 LINGER，丢弃本地未发队列），下次 `call` 前用同一端点与相同选项新建。无法重建则仅可 close |
| RPC_SERVER | 卡端 bind | 未注册 | SetRequestHandler 可替换，StartServer 后库线程串行收答 | 空闲阻塞至请求或关闭，致命错误由 Close 返回 |
| STREAM_TX | 卡端 bind | 可发 | 默认模式可反复 send；丢旧入新模式入队固定深度队列，满时丢最旧入最新 | 默认模式未入队超时仍可发；丢旧入新模式入队成功即返回 OK，旧消息可能被覆盖，工作线程致命错误在下一次操作返回 |
| STREAM_RX | 主控 connect | 可收 | 默认模式直接 recv；丢旧入新模式从本地固定深度队列按 FIFO 交付保留的最近 N 条 | 超时或已消费的过大观测不锁住后续接收；丢旧入新模式工作线程致命错误在下一次操作返回并使句柄仅可关闭 |

四类均可在本线程操作返回后 close。角色错误、未注册启动或启动后更改处理函数返回 STATE，不执行网络操作。调用者不得跨线程共享、并发关闭、对已释放的别名再次调用或复制句柄对象。线程约束由调用方遵守，首版不承诺检测所有误用。丢旧入新 Stream 通道由库内工作线程独占 socket，应用线程仍按上述独占规则调用公开函数；内部线程不接收应用回调。

| 打开配置 | 角色 | 行为 |
|---|---|---|
| `IBCS_QUEUE_POLICY_DEFAULT` | 四角色均可 | 与既有 IBCS 完全一致；`queueDepth` 被忽略 |
| `IBCS_QUEUE_POLICY_DROP_OLDEST` | 仅 `STREAM_TX`、`STREAM_RX` | 启用 R-31 本地固定深度队列，`queueDepth` 为运行时 N |
| 其他策略值，或丢旧入新但角色为 RPC、N=0、N 超过实现上限 | 任意 | 返回 `IBCS_INVALID`，不修改输出槽、不创建资源 |

## 3　参数和生命周期

| 操作 | 前置条件 | 成功后 | 失败与边界 |
|---|---|---|---|
| open | config 和 out 非空且 *out 初值为空。endpoint 为带终止符的字符串，仅接受 `tcp://<IPv4>:<port>`：IPv4 为四段 ASCII 十进制单播地址，每段 1–3 位且为 0–255，首段限 1–223。端口为 1–5 位十进制数字且为 1–65535。各段除单个 0 外禁止前导零，端口也禁止前导零。拒绝通配、主机名及 IPv6，应用按网卡前缀排除定向广播；拒绝其他 scheme、`source_endpoint` 扩展、多余字符及超过 27 字符的长串。打开时校验 `queuePolicy` 与 `queueDepth`（见 §8） | 复制端点，分配独立通道。请求端在 connect 前设置 `ZMQ_IMMEDIATE=1`，异步建立连接。丢旧入新 Stream 通道初始化 N 槽位队列并启动内部工作线程 | 端点格式（含超长）、角色无效、配置非法返回 INVALID。已占用输出槽原值不变；合法空槽在创建失败后保持空（含分配或线程创建失败），回滚部分资源 |
| close | 传句柄地址，当前没有进行中的操作 | 释放本地句柄并将 *channel 置空，不等待对端确认。健康关闭前设置有限 LINGER，后台异步回收。空槽重复关闭返回 OK | 外层指针为空返回 INVALID。可观察的清理失败（如设置正常 LINGER 失败）返回 IO，仍关闭置空。cppzmq 的 void close 无法报告后台回收结果。无立即重绑或末条送达保证，不等价于远端 STOP |
| call | 请求端独占句柄、输入和接收区，request 和 reply 描述符必填 | 取得整条回复，写入准确长度。业务状态由调用方解码 | 预算包括建立可用连接的等待（未连接时不排队）、发送与接收。超时不自动重试。收到完整但放不下的答复也已结束本次调用 |
| send | 仅 Stream TX，输入长度在上限内 | 默认 PUSH 本地提交，丢旧入新模式本地入队 | 默认超时可重试，丢旧入新忽略预算，均不保证送达 |
| recv | 仅 Stream RX，输出必填 | 默认消费完整帧，丢旧入新按 FIFO 取保留数据 | 容量不足仍消费，超时未消费 |

**缓冲区。** 应用分配并释放输入和输出。操作期间保持其有效，输入、输出和描述符的存储区互不重叠。描述符本身不能为空。长度大于零时对应指针必须非空。长度为零的输入允许空指针，形成合法的零字节消息。零容量接收允许空指针，仍然消费消息。空消息仅有传输含义，不能替代上层定义的“无目标”。

**长度。** 以字节为单位，接口与内部长度均使用定长 `uint32_t`；与 libzmq 等本机接口交互时仅在本机转换。非空输出描述符的 `len` 在进入操作时置零，`capacity` 与 `data` 始终不变。成功写实际值，TOO_SMALL 写所需容量，其他失败保持零。失败不向应用交付部分数据。M 为双端约定的单帧上限，由最大合法业务载荷和板端内存预算确定；所有 socket 在 bind/connect 前以 `ZMQ_MAXMSGSIZE = M` 设置入站保护（当前直接映射要求 38 ≤ M ≤ INT32_MAX，见 §6）。发送侧超 M 返回 LIMIT；入站帧超过 M 时 libzmq 丢弃并断开连接，不向调用方交付，在无后续消息的独立用例中应用观察到 IO 或 TIMEOUT。TOO_SMALL 仅指整帧 ≤M 但超过调用方容量。

**时间。** timeoutMs 为毫秒，0 表示立即尝试，不为等待预留时间；正值均有限，覆盖完整 `uint32_t` 范围：入口按单调时钟计算一次饱和截止点，每次等待取剩余并截到 `INT_MAX` 毫秒，`EAGAIN`、`EINTR` 或单次等待分片结束后按同一截止点重算，仅剩余 ≤0 时返回 TIMEOUT。0 预算对每个可达阶段最多非阻塞尝试一次。call 的非阻塞尝试可能已提交请求却来不及收到答复。等待失败返回 TIMEOUT，不承诺远端未执行。进程内时间预算由单调时钟计算，不能直接用于两端帧龄相减。

## 4　错误与句柄后置条件

| 返回值 | 调用方可作出的判断 | 后续动作 |
|---|---|---|
| OK | 默认模式表示该操作的通信步骤成功；丢旧入新 Stream 发送表示已进入本地固定队列（旧消息可能被覆盖），接收表示交付一条保留消息 | 收到业务回复后继续解析业务成功、空结果、忙碌或失败；丢旧入新模式不将本地入队当作远端送达 |
| INVALID / STATE | 参数或当前角色、阶段不合法 | 修正调用。无效操作保持阶段，已失效的句柄只能关闭 |
| TIMEOUT | 等待期限内未完成 | call 不推断执行结论。默认 STREAM_TX 本次未成功入队。丢旧入新 Stream 发送不返回 TIMEOUT（入队不等待）；丢旧入新 Stream 接收表示队列在预算内为空。接收方不制造空结果 |
| TOO_SMALL | 已消费的整帧在 M 内，但超过调用方容量，原输出区不改写 | 客户端不能据此自动重发；流接收端记一次缺口。回调借用完整请求，不走外部 recv 容量分支 |
| LIMIT | 提交的输入超过本地上限 | 未提交，减小输入或回送合法业务拒绝 |
| PROTOCOL | 收到完整可读的多帧等不符合单帧约定的消息，未完成的分段可能先超时 | 不向上层交付首段，使该通道失效并关闭重开 |
| IO / NOMEM | 底层异常、重建失败或资源不足 | 保守地将已打开的出错句柄置为仅可关闭。若请求可能送达，先查实际状态。丢旧入新 Stream 工作线程的致命错误在下次操作返回，队列中未交付消息丢弃 |

M3 在无抛出边界内处理 cppzmq 异常，M2 就地处理分配等异常，ABI 入口兜底，禁止 C++ 异常跨 ABI。非阻塞收发的 `EAGAIN`（空 optional）、等待中断 `EINTR` 和分片到期，按 §3 继续使用原截止点，预算耗尽才返回 `TIMEOUT`。创建、收发与重建时 `ENOMEM` 或 `std::bad_alloc` 返回 `NOMEM`，其余不可恢复底层错误（含 `EFSM`）返回 `IO`。已打开的出错句柄仅可关闭。关闭错误按 §3。阶段检查产生 `STATE`，底层 `EFSM` 不映射为 `STATE`。长度、通信状态及业务状态分别报告。

## 5　调用走查

**主控单次请求。** 伪代码以业务构造的字节串为参数。若 reply 太小，不会自动再次执行请求。

```text
ch ← NULL
cfg ← {IBCS_RPC_CLIENT, job_endpoint, DEFAULT, 0}
rc ← ibcsOpen(&ch, &cfg)
若 rc != IBCS_OK，报告创建失败并退出
input ← {request, n}
output ← {reply, cap, 0}
rc ← ibcsCall(ch, &input, &output, budget_ms)
used ← output.len
若 rc == IBCS_OK，校验业务版本、任务关联和业务状态，再解析结果
若 rc == IBCS_TIMEOUT 或 IBCS_TOO_SMALL，记录结果不可用，按业务核验
其余错误按错误表处理
记录 ibcsClose(&ch) 返回值
```

### RPC Server 回调契约

1. `ibcsOpen` 在所属线程绑定 REP。调用 `ibcsSetRequestHandler(server, handler, userData)` 保存一个非空函数，允许启动前替换，userData 可空。空句柄或空函数返回 INVALID，错误角色返回 STATE。首次注册分配失败返回 NOMEM。
2. `ibcsStartServer(server)` 要求已注册，只能启动一次。启动成功不等首个请求。资源创建失败返回 IO 或 NOMEM，保留注册可重试。运行后重新注册或启动返回 STATE。Server 主动 send/recv 一律拒绝，基础参数错误先判 INVALID。
3. 库线程依次调用 handler(request, reply, userData)。请求只读，回复初始容量 M、长度 0。仅填写回复字节和 len，返回 OK 触发自动答复，零长度合法。回调结束后两个描述符和数据地址均失效。正常业务错误编码在应答中。
4. 返回非 OK 时停止并保留状态。抛出异常映射 IO，替换地址或容量为 INVALID，超容量为 LIMIT。应答发送独用 IBCS_DEFAULT_TIMEOUT_MS，失败停止。库不伪造应答，客户端可超时。回调不得重入本通道。
5. 上下文保持有效至 Close 返回。自关闭返回 STATE 且不释放。所属线程关闭时唤醒空闲线程，已开始的回调和应答处理完成后才回收，首个后台错误在 Close 返回并仍置空。业务回调须可终止，客户端超时不能取消回调。

**接口验收。** V-28 校验回调注册、运行和关闭，V-17 与 V-26 核对七个通信函数的 C ABI、参数、角色值、策略值、错误码及可链接性。V-18 核对实际技术链。 V-03 检查业务层无需直接操作 ZeroMQ；V-04、V-06、V-07 检查请求和输出；V-05 检查持续结果，V-08 检查开关隔离。四场景门禁见 V-19。执行 V-09、V-10 时覆盖容量相等、差 1 字节、零长、超时后下一次请求、非法顺序及关闭空槽。底层 [zmq_recv 的截断规则](https://libzmq.readthedocs.io/en/latest/zmq_recv.html) 要求保护调用方输出区，候选实现应先接入库内消息对象再校验和复制。

## 6　全局配置头 ibcs_config.h 评审样稿

R-28、V-21。该头文件服务于预处理阶段，不进入线协议。以下初值仅供开发验证。4 MiB、每方向 4 条和 1000 ms 尚非产品指标。只有可替代观测默认择新这一策略已明确。量产配置要能容纳最大合法业务载荷并通过双板资源验证。

~~~c
/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        ibcs_config.h
 * Author:      IBCS Team
 * Description: Compile-time configuration macros for IBCS.
 * History:     2026-12-23  T002  initial configuration macros.
 *              2026-12-23  V0.3  add parentheses and U suffixes.
 **********************************************************************/
#ifndef IBCS_CONFIG_H
#define IBCS_CONFIG_H

/* Maximum single-frame message size M in bytes, range 38..2147483647. */
#ifndef IBCS_MAX_MESSAGE_BYTES
#define IBCS_MAX_MESSAGE_BYTES (4U * 1024U * 1024U)
#endif
/* Send high-water mark in messages, range 1..2147483646. */
#ifndef IBCS_SNDHWM
#define IBCS_SNDHWM (4U)
#endif
/* Receive high-water mark in messages, range 1..2147483646. */
#ifndef IBCS_RCVHWM
#define IBCS_RCVHWM (4U)
#endif
/* Default call timeout in milliseconds, range 0..4294967295. */
#ifndef IBCS_DEFAULT_TIMEOUT_MS
#define IBCS_DEFAULT_TIMEOUT_MS (1000U)
#endif

/* Application policy for replaceable RESULT observations only. */
#ifndef IBCS_RESULT_PREFER_LATEST
#define IBCS_RESULT_PREFER_LATEST (1U)
#endif

#if (IBCS_MAX_MESSAGE_BYTES) < 38 || (IBCS_MAX_MESSAGE_BYTES) > 2147483647
#error "IBCS_MAX_MESSAGE_BYTES outside 38..2147483647"
#endif
#if (IBCS_SNDHWM) < 1 || (IBCS_SNDHWM) > 2147483646 || (IBCS_RCVHWM) < 1 || \
    (IBCS_RCVHWM) > 2147483646
#error "IBCS HWM outside 1..2147483646"
#endif
#if (IBCS_DEFAULT_TIMEOUT_MS) < 0 || (IBCS_DEFAULT_TIMEOUT_MS) > 4294967295ULL
#error "Invalid IBCS_DEFAULT_TIMEOUT_MS"
#endif
#if (IBCS_RESULT_PREFER_LATEST) != 0 && (IBCS_RESULT_PREFER_LATEST) != 1
#error "IBCS_RESULT_PREFER_LATEST must be 0 or 1"
#endif

/* Check the expressions in the consumer's language as well. */
#ifdef __cplusplus
static_assert((IBCS_MAX_MESSAGE_BYTES) >= 38 &&
                  (IBCS_MAX_MESSAGE_BYTES) <= 2147483647,
              "M");
static_assert((IBCS_SNDHWM) >= 1 && (IBCS_SNDHWM) <= 2147483646, "SNDHWM");
static_assert((IBCS_RCVHWM) >= 1 && (IBCS_RCVHWM) <= 2147483646, "RCVHWM");
static_assert((unsigned long long)(IBCS_DEFAULT_TIMEOUT_MS) <= 4294967295ULL,
              "timeout");
static_assert((IBCS_RESULT_PREFER_LATEST) == 0 ||
                  (IBCS_RESULT_PREFER_LATEST) == 1,
              "policy");
#else
_Static_assert((IBCS_MAX_MESSAGE_BYTES) >= 38 &&
                   (IBCS_MAX_MESSAGE_BYTES) <= 2147483647,
               "M");
_Static_assert((IBCS_SNDHWM) >= 1 && (IBCS_SNDHWM) <= 2147483646, "SNDHWM");
_Static_assert((IBCS_RCVHWM) >= 1 && (IBCS_RCVHWM) <= 2147483646, "RCVHWM");
_Static_assert((unsigned long long)(IBCS_DEFAULT_TIMEOUT_MS) <= 4294967295ULL,
               "timeout");
_Static_assert((IBCS_RESULT_PREFER_LATEST) == 0 ||
                   (IBCS_RESULT_PREFER_LATEST) == 1,
               "policy");
#endif
#endif
~~~

| 参数 | 生效点与限制 |
|---|---|
| IBCS_MAX_MESSAGE_BYTES | 单条应用载荷总字节数 M，含业务自定义字段。超限本地拒绝，范围 38–2147483647，最小值由当前四角色共用的握手解码上限推导，零字节应用消息仍合法 |
| IBCS_SNDHWM / IBCS_RCVHWM | 各方向每个对端队列的消息数高水位。限 1–2147483646，排除无限值 0 和低水位公式加一溢出的 INT_MAX。水位无法代表整个进程内存上限 |
| IBCS_DEFAULT_TIMEOUT_MS | Server 自动应答的发送预算，从回调返回后起算。call、send、recv 仍按显式参数等待，0 立即尝试 |
| IBCS_RESULT_PREFER_LATEST | 应用对可替代 RESULT 的消费策略，1 择新，0 顺序。对 RPC 和底层 recv 的单消息契约无影响 |

宏使用无溢出的整数常量表达式，所有比较都包住完整展开值，语言级断言同时检查只供应用使用的两个宏。当前下限与水位公式的固定版本推导见 [05 §3.2 与 §6](2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)。这些边界与初值均属实现草案。

可在统一构建参数中传入 -DIBCS_MAX_MESSAGE_BYTES=8388608 -DIBCS_RESULT_PREFER_LATEST=0 覆盖默认值。也可在首次包含 `ibcs.h` 前预定义。对所有相关编译单元使用相同配置，重编受影响的库和应用。单改应用宏不会改变预编译库内部限制。两板核对兼容的载荷上限、有效宏清单和版本，禁止假定在线协商。ibcs_config.h 不定义 Stream 队列策略或深度；它们由打开通道时的 `IBCS_CONFIG_T` 运行时传入（§8），无需新增全局 QoS 对象。

## 7　消息头与容量错误

R-14、R-29、V-10、V-22。输入为一条应用消息，接收端得到同样的长度和字节。协议端点与算法元数据由应用约定，IBCS 不插入私有头、不把空消息解释成无目标。合法的 1024 字节消息遇 512 字节输出区时，recv 或 call 返回 IBCS_TOO_SMALL，长度为 1024，输出区原样保留。消息已消费。RPC 客户端本次调用结束，不能为取回消息自动重发。服务端业务容量不足时在回调中填写约定的拒绝应答。


## 8　Stream 队列策略（B07）

R-31 至 R-33、[ADR-0006](../../adr/0006-stream-queue-policy.md)。仅对 `IBCS_STREAM_TX` 与 `IBCS_STREAM_RX` 生效；`RPC_CLIENT`、`RPC_SERVER` 只能使用默认策略。

### 8.1　策略与深度

| 项目 | 默认模式（`IBCS_QUEUE_POLICY_DEFAULT`） | 丢旧入新模式（`IBCS_QUEUE_POLICY_DROP_OLDEST`） |
|---|---|---|
| 选择方式 | `queuePolicy = DEFAULT` | `ibcsOpen()` 且 `queuePolicy = DROP_OLDEST` |
| `queueDepth` | 忽略，可为任意值 | 必填 N，范围 1 至实现上限（当前内部常量 1024）；0、超限返回 `IBCS_INVALID` |
| 角色 | 四角色 | 仅 `STREAM_TX`、`STREAM_RX`；RPC 返回 `IBCS_INVALID` |
| 发送队列满 | 阻塞/等待超时，由 `timeoutMs` 约束，不丢消息 | 丢弃最旧待发消息并写入最新，不阻塞、不丢新 |
| 接收队列 | 直接消费 libzmq 下一条完整消息 | 本地固定队列保留最近到达的 N 条，按 FIFO 交付；更旧消息被覆盖 |
| 线程 | 应用线程直接操作 socket | 每通道一个库内工作线程独占 socket；应用线程仍独占句柄调用公开函数 |
| 传输链路数据 | libzmq/TCP 负责 | 不承诺撤回 libzmq 传输队列或 TCP 在途数据（方案 B） |

### 8.2　行为细节

- **N=1**　队列仅一槽位，新消息覆盖旧消息，接收端读到最新一条已进入本地队列的消息。
- **N>1**　严格“满则丢队头、新入队尾”，保留消息按到达/入队顺序 FIFO 交付。队列长度始终不超过 N。
- **发送端**　`ibcsSend` 先执行既有参数、方向/阶段与本地长度上限检查，再把数据复制一次到消息对象并入队；入队不等待，`timeoutMs` 被忽略。`OK` 仅表示进入本地队列；队列已满时最旧消息被覆盖。`LIMIT`、`INVALID`、`STATE` 语义不变且不改变队列。工作线程把队头消息所有权交给 libzmq；libzmq 暂时不可写时消息留在队列中，期间新消息仍按丢旧入新覆盖。
- **接收端**　`ibcsRecv` 从本地队列按 FIFO 取出最旧保留消息；队列为空时按单一单调预算等待新消息进入队列，`timeoutMs=0` 立即返回 `TIMEOUT`。容量不足时整条已消费，返回 `TOO_SMALL` 与实际所需长度，输出缓冲不变。输出描述符必须非空。
- **透明性**　线协议、单帧字节、长度与容量语义不变；库不添加序号、时间戳或私有头。应用无需自己维护队列，也不需要改变发送/接收调用方式。
- **关闭与错误**　关闭停止并回收工作线程，丢弃仍在本地队列中的消息；已进入 libzmq 的消息按有限 LINGER 处理。工作线程遇到 `PROTOCOL`（多帧）、`IO` 或 `NOMEM` 等致命错误时记录首个错误，在下一次 `send`/`recv` 返回并使句柄仅可关闭，队列中未交付消息丢弃。默认模式与 RPC 行为完全不变。
- **拷贝与内存**　队列槽位保存消息所有权，满队列覆盖、出队与工作线程提交均为移动/交换；发送端只在入队时复制调用方缓冲区一次，接收端只在成功交付时复制到调用方缓冲区一次。小消息使用 libzmq 内联存储，大消息每条一次消息缓冲分配；队列元数据在打开时按 N 个槽位预分配。
