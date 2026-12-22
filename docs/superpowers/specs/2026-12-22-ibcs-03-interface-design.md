# IBCS · 统一通信接口设计

D01 评审初稿　·　2026-12-22　·　依据 [B01 规格](../../requirements/02-spec.md) 和 [验收清单](../../requirements/03-verification.md)

[设计入口](../README.md)　/　[需求](2026-12-22-ibcs-01-requirements-design.md)　/　[架构](2026-12-22-ibcs-02-architecture-design.md)　/　**接口**　/　[场景](2026-12-22-ibcs-04-scenarios-design.md)

## 1　候选契约

下列 C ABI 是 R-16、R-17 的评审样稿。C 与 C++ 调用方共享同一头文件；内部可选 cppzmq 或 libzmq。五个操作是满足当前场景的一种提案。所有输入、输出都是字节序列。通信成功与算法是否接受命令分开判断。

```c
#ifndef IBCS_D01_H
#define IBCS_D01_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ibcs_channel ibcs_channel_t;
typedef int32_t ibcs_role_t;
typedef int32_t ibcs_status_t;
enum {
    IBCS_RPC_CLIENT = 1, IBCS_RPC_SERVER = 2,
    IBCS_STREAM_TX = 3, IBCS_STREAM_RX = 4
};
enum {
    IBCS_OK = 0, IBCS_INVALID = -1, IBCS_STATE = -2,
    IBCS_TIMEOUT = -3, IBCS_TOO_SMALL = -4, IBCS_LIMIT = -5,
    IBCS_IO = -6, IBCS_PROTOCOL = -7, IBCS_NOMEM = -8
};

ibcs_status_t ibcs_open(ibcs_channel_t **out, ibcs_role_t role,
                        const char *endpoint);
ibcs_status_t ibcs_close(ibcs_channel_t **channel);
ibcs_status_t ibcs_call(ibcs_channel_t *channel,
                        const void *request, size_t request_len,
                        void *reply, size_t reply_cap,
                        size_t *reply_len, uint32_t timeout_ms);
ibcs_status_t ibcs_send(ibcs_channel_t *channel,
                        const void *data, size_t len,
                        uint32_t timeout_ms);
ibcs_status_t ibcs_recv(ibcs_channel_t *channel,
                        void *data, size_t cap,
                        size_t *actual_len, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
#endif
```

### 为什么保留 call

请求端若只提供分开的 send 和 recv，每个业务模块都要正确处理发送后超时、旧应答以及总等待预算。call 统一处理这段逻辑。服务端在收、发之间需要运行自己的算法，继续复用 recv 和 send。无需为启动、停止、查询或每个模型再增加库函数。

## 2　角色、阶段与合法操作

| 角色 | 候选端点动作 | open 成功后 | 正常使用方式 | 错误恢复 |
|---|---|---|---|---|
| RPC_CLIENT | 主控 connect | 就绪 | call → 就绪 | 已发送后超时则隔离旧 socket，下次调用前重建。无法重建则仅可 close |
| RPC_SERVER | 卡端 bind | 待收 | recv 成功 → 待答，send 成功 → 待收 | 待收超时仍待收。回复发送超时进入失效态，关闭后重开 |
| STREAM_TX | 卡端 bind | 可发 | 可反复 send | 未入队超时仍可发，业务处理未提交的数据 |
| STREAM_RX | 主控 connect | 可收 | 可反复 recv | 超时或已消费的过大观测不锁住后续接收 |

四类均可在本线程操作返回后 close。角色错误、重复接收未答请求或未收先答返回 STATE，不执行网络操作。调用者不得跨线程共享、并发关闭、对已释放的别名再次调用或复制句柄对象。线程约束由调用方遵守，首版不承诺检测所有误用。

## 3　参数和生命周期

| 操作 | 前置条件 | 成功后 | 失败与边界 |
|---|---|---|---|
| open | out 非空且 *out 初值为空。endpoint 是带终止符的 TCP 地址，如 tcp://192.0.2.2:5101，仅示例 | 复制端点，分配独立通道。请求端异步建立连接 | 端点格式、角色无效返回 INVALID。已占用输出槽原值不变；合法空槽在创建失败后保持空，回滚部分资源 |
| close | 传句柄地址，当前没有进行中的操作 | 释放本地资源，将 *channel 置空。对已为空的槽重复关闭返回 OK | 外层指针为空返回 INVALID。清理期间发生底层错误返回 IO，槽仍置空。不等价于远端 STOP |
| call | 请求端独占句柄、输入和接收区，reply_len 必填 | 取得整条回复，写入准确长度。业务状态由调用方解码 | 预算包括建立可用连接的等待、发送与接收。超时不自动重试。收到完整但放不下的答复也已结束本次调用 |
| send | 发送端或待答的应答端，输入长度在上限内 | 成功交给本地传输队列，返回后输入可立即复用 | 超限或参数不合法不提交，应答端仍待答，可换合法回复。待答时底层发送超时按第 2 节处理 |
| recv | 接收端或待收的应答端，actual_len 必填 | 消费一条完整消息并返回长度 | 不提供窥视或重复提取。容量不足的消息已消耗，详见第 4 节 |

**缓冲区。** 应用分配并释放输入和输出。操作期间保持其有效，输入、输出和长度指针指向的存储区互不重叠。长度大于零时对应指针必须非空。长度为零的输入允许空指针，形成合法的零字节消息。零容量接收允许空指针，仍然消费消息。空消息仅有传输含义，不能替代上层定义的“无目标”。

**长度。** 以字节为单位，size_t 仅用于本机。非空输出长度槽在进入操作时置零。成功写实际值，TOO_SMALL 写所需容量，其他失败保持零。失败不向应用交付部分数据。M 为双端约定的单帧上限，定值由最大合法业务载荷和板端内存预算确定；选取不超过底层可表示范围的值。对端强行发送超过底层保护上限的帧可能表现为连接断开或超时。

**时间。** timeout_ms 为毫秒，0 表示立即尝试，不为等待预留时间；正值均有限。call 的非阻塞尝试可能已提交请求却来不及收到答复。等待失败返回 TIMEOUT，不承诺远端未执行。进程内时间预算由单调时钟计算，不能直接用于两端帧龄相减。

## 4　错误与句柄后置条件

| 返回值 | 调用方可作出的判断 | 后续动作 |
|---|---|---|
| OK | 该操作的通信步骤成功 | 收到业务回复后继续解析业务成功、空结果、忙碌或失败 |
| INVALID / STATE | 参数或当前角色、阶段不合法 | 修正调用。无效操作保持阶段，已失效的句柄只能关闭 |
| TIMEOUT | 等待期限内未完成 | call 不推断执行结论。STREAM_TX 本次未成功入队。接收方不制造空结果 |
| TOO_SMALL | 已消费的整帧在 M 内，但超过调用方容量，原输出区不改写 | 客户端不能据此自动重发；流接收端记一次缺口。服务端已进入待答阶段，须返回约定的通用业务拒绝，或关闭重开 |
| LIMIT | 提交的输入超过本地上限 | 未提交，减小输入或回送合法业务拒绝 |
| PROTOCOL | 收到多帧等不符合单帧约定的消息 | 不向上层交付首段，使该通道失效并关闭重开 |
| IO / NOMEM | 底层异常、重建失败或资源不足 | 保守地将已打开的出错句柄置为仅可关闭。若请求可能送达，先查实际状态 |

不能让 C++ 异常穿过 ABI。内部把可识别的等待到期映射为 TIMEOUT，内存分配失败映射为 NOMEM，其余不可恢复的底层故障映射为 IO。底层系统错误与命令执行失败分别报告。禁止把返回长度和错误码复用为一个有歧义的整数。

## 5　调用走查

**主控单次请求。** 伪代码以业务构造的字节串为参数。若 reply 太小，不会自动再次执行请求。

```text
ch ← NULL
rc ← ibcs_open(&ch, IBCS_RPC_CLIENT, job_endpoint)
若 rc != IBCS_OK，报告创建失败并退出
rc ← ibcs_call(ch, request, n, reply, cap, &used, budget_ms)
若 rc == IBCS_OK，校验业务版本、任务关联和业务状态，再解析结果
若 rc == IBCS_TIMEOUT 或 IBCS_TOO_SMALL，记录结果不可用，按业务核验
其余错误按错误表处理
记录 ibcs_close(&ch) 返回值
```

**卡端请求循环。** 任何已消费请求最终必须回到待收或退出通道。

```text
当运行标志有效
    rc ← ibcs_recv(server, buf, cap, &n, tick_ms)
    若 rc == IBCS_TIMEOUT，检查退出标志并继续
    若 rc == IBCS_TOO_SMALL，构造固定的超长请求拒绝消息
    否则若 rc == IBCS_OK，校验并处理请求，业务失败也构造答复
    否则退出循环并报告错误
    若 ibcs_send(server, reply, size, budget_ms) != IBCS_OK，退出循环并报告错误
结束循环后由本线程关闭句柄
```

**接口验收。** V-03 检查业务层无需直接操作 ZeroMQ；V-04、V-06、V-07 检查请求和输出；V-08 检查开关隔离。评审 V-09、V-10 时覆盖容量相等、差 1 字节、零长、超时后下一次请求、非法顺序及关闭空槽。底层 [zmq_recv 的截断规则](https://libzmq.readthedocs.io/en/latest/zmq_recv.html) 要求保护调用方输出区，候选实现应先接入库内消息对象再校验和复制。
