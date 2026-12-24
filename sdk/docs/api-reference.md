# IBCS V3 接口与错误处理

从[快速接入](quick-start.md)运行示例。跨板架构、线程归属及各模式的执行序列见[集成技术手册](integration-manual.md)。编译请使用同一套 `ibcs.h`、`ibcs_config.h` 和 `libibcs_v3.so`。SDK 根目录的 `include` 由安装生成。在源码仓库中，两个头文件位于仓库根目录的 `include`。

## 选择角色与调用顺序

一条通道只连接一对端点，专用于一个角色。定位或主控供数后等待结果用 RPC，卡端持续回传观测用 Stream。需要开关控制的持续回传另开一条 RPC 通道。

| 角色 | 建连方 | 正常循环 | 等待超时后 |
|---|---|---|---|
| `IBCS_RPC_CLIENT` (1) | 主控连接 | `ibcsCall` 一问一答 | 先确认命令实际执行状态，再决定下一次请求 |
| `IBCS_RPC_SERVER` (2) | 卡端绑定 | 注册回调并启动一次，库串行收答 | 空闲时阻塞等待，自动应答超时则服务停止，关闭后重开 |
| `IBCS_STREAM_TX` (3) | 卡端绑定 | `ibcsSend` 逐帧发送 | 默认模式可按数据时效重试或放弃 |
| `IBCS_STREAM_RX` (4) | 主控连接 | `ibcsRecv` 逐帧接收 | 未消费，可继续收 |

## 七个函数与回调类型

~~~c
IBCS_STATUS_E ibcsOpen(IBCS_CHANNEL_T **channelOut,
                       const IBCS_CONFIG_T *config);

IBCS_STATUS_E ibcsClose(IBCS_CHANNEL_T **channel);

IBCS_STATUS_E ibcsCall(IBCS_CHANNEL_T *channel, const IBCS_INPUT_T *request,
                       IBCS_OUTPUT_T *reply, uint32_t timeoutMs);

typedef IBCS_STATUS_E (*IBCS_REQUEST_HANDLER_T)(const IBCS_INPUT_T *request,
                                                IBCS_OUTPUT_T *reply,
                                                void *userData);

IBCS_STATUS_E ibcsSetRequestHandler(IBCS_CHANNEL_T *channel,
                                    IBCS_REQUEST_HANDLER_T handler,
                                    void *userData);

IBCS_STATUS_E ibcsStartServer(IBCS_CHANNEL_T *channel);

IBCS_STATUS_E ibcsSend(IBCS_CHANNEL_T *channel, const IBCS_INPUT_T *message,
                       uint32_t timeoutMs);

IBCS_STATUS_E ibcsRecv(IBCS_CHANNEL_T *channel, IBCS_OUTPUT_T *message,
                       uint32_t timeoutMs);
~~~

**打开。** 先令 `IBCS_CHANNEL_T *channel = NULL;`。C11 用 `IBCS_CONFIG_T config = {0};`，C++17 用 `IBCS_CONFIG_T config{};`。填写 `config.role`、`config.endpoint` 后调用 `ibcsOpen(&channel, &config)`。两个指针都必填。占用中的槽不会被覆盖，创建失败时空槽仍为空。库复制端点，连接异步建立，打开成功只代表本地准备完成。

端点须为以零结尾的 `tcp://<IPv4>:<port>`，例如 `tcp://192.168.1.2:5501`，正文最多 27 字符。IPv4 四段为十进制，首段 1～223，其余 0～255，端口 1～65535。除单个 0 外不允许前导零，不支持主机名、IPv6 或通配符。按网卡掩码排除定向广播地址。

**收发。** 一次操作交换一个单帧字节串。`ibcsCall` 将发送和接收计入同一个单调时钟预算。`ibcsRecv` 和默认 `ibcsSend` 各用一次预算。`timeoutMs` 显式传毫秒数，0 表示立即尝试。默认构建的 `IBCS_DEFAULT_TIMEOUT_MS` 是 1000，客户端和 Stream 需显式传入才能采用该值，服务端自动提交应答时直接使用该宏。收到应答后仍需检查业务状态。传输层不添加私有消息头。

**关闭。** 上述操作返回后在所属线程调用 `ibcsClose(&channel)`。空槽可重复关闭，传 `ibcsClose(NULL)` 返回 `IBCS_INVALID`。清理返回 `IBCS_IO` 也会清空槽，不能再使用别名。关闭只处理本地资源，后台回收有时间窗口，不能保证立刻重绑或最后一条已送达。业务 STOP 需独立发送并确认。

<a id="server"></a>
## 服务端从注册到关闭

1. 用 `IBCS_RPC_SERVER` 打开并绑定端点。调用 `ibcsSetRequestHandler(channel, handler, userData)` 注册函数和应用上下文。`userData` 可为空。启动前再次注册会替换两者，库不会复制或释放上下文。
2. 调用 `ibcsStartServer(channel)`。启动成功后立即返回，每个已启动通道有一个库线程，空闲时阻塞等请求或关闭通知。启动失败可重试。不同通道可并行，同一通道必须答完当前请求才收下一条。
3. 由句柄所属线程调用 `ibcsClose(&channel)`。关闭唤醒空闲线程，等待在途回调返回并完成应答尝试，再回收线程和通道。`userData` 指向的对象要一直有效到关闭返回。多个线程共享的业务数据由应用同步，关闭时不要持有回调所需的锁。

注册和启动都要求非空句柄，注册还要求非空函数，否则返回 `IBCS_INVALID`。角色不符、未注册就启动、重复启动、启动后更换回调均返回 `IBCS_STATE`。服务端在任何阶段都不能调用 `ibcsSend` 或 `ibcsRecv`，传入合法描述符也返回 `IBCS_STATE`。回调内禁止操作本通道，自行关闭返回 `IBCS_STATE`，由所属线程负责最终关闭。

**编写回调。** 参考[二进制回显](../examples/rpc_server.c)。库借出只读请求整帧及可写应答区，两份描述符和缓冲区仅在本次回调期间有效，不得保存或释放。`reply->capacity` 为 `IBCS_MAX_MESSAGE_BYTES`，初始 `reply->len` 为 0。先校验业务长度，再填写应答字节和实际长度，保留原地址与容量。返回 `IBCS_OK` 后库自动提交一帧，零长度也会发送。业务拒绝或算法失败要按双方协议写进应答，仍返回 `IBCS_OK`。

关闭时若距最近一次应答提交不足 10 ms，工作线程会等待剩余时间，以减少立即关闭导致的丢帧。该等待不能保证送达，应用仍须核对业务结果。

**服务停止与排错。** 回调应能自行结束，关闭不会强制中断业务代码。应答提交从回调返回后单独计时，预算为 `IBCS_DEFAULT_TIMEOUT_MS`，不限制业务处理时长。回调返回非 OK、抛出异常（`IBCS_IO`）、更换应答地址或容量（`IBCS_INVALID`）、应答长度超限（`IBCS_LIMIT`）或底层收发失败（含应答超时）都会停止服务。库不会伪造应答，客户端可能超时。所属线程关闭时会收到首个服务错误，槽仍被清空。恢复服务需重新打开、注册和启动。

## 应用调用时的缓冲区与长度

以下约定用于 `ibcsCall`、`ibcsSend` 和 `ibcsRecv`。

- `IBCS_INPUT_T` 借用 `const void *data` 和 `uint32_t len`。调用返回即可复用输入内存。
- `IBCS_OUTPUT_T` 使用调用方持有的 `void *data`、`uint32_t capacity` 和 `uint32_t len`。每次调用仅改写描述符的 `len`，复用时不必恢复容量。只读取成功返回的前 `len` 字节，不按字符串解析。
- 单位均为字节。所有描述符必须提供。输入长度或输出容量为零时对应的 `data` 可为空。输入、输出使用互不重叠的存储。有效的空帧返回 OK 和零长度。
- 输出在 `IBCS_TOO_SMALL` 时报告所需长度，原缓冲区不变。该消息已消费，扩大容量只能用于后续消息。其他错误时有效输出描述符的 `len` 为零，不交付部分数据。

<a id="errors"></a>
## 状态与恢复

| 返回值 | 说明 | 调用方动作 |
|---|---|---|
| `IBCS_OK` (0) | 本次操作成功 | 发送成功只代表本地接受。需要交付证明时检查业务应答 |
| `IBCS_INVALID` (-1) | 端点、配置、指针或长度组合非法 | 校验空槽、枚举、地址及缓冲区，修正后再操作 |
| `IBCS_STATE` (-2) | 角色或收发顺序错误，或者句柄已失效 | 对照角色表纠正顺序。失效句柄只允许关闭 |
| `IBCS_TIMEOUT` (-3) | 本次预算耗尽 | 按角色表处理。不能据此推断对方没有执行 |
| `IBCS_TOO_SMALL` (-4) | 整帧超过输出容量 | 记录所需长度。客户端应答或 Stream 消息已消费，不能再次接收同一帧 |
| `IBCS_LIMIT` (-5) | 本地发送超过单帧上限 | 按双方协议缩小载荷，禁止静默截断。服务端应答超限还会停止服务 |
| `IBCS_IO` (-6) | 底层操作、重建或清理失败 | 关闭尚存的句柄，排查网络、绑定冲突及依赖后重开 |
| `IBCS_PROTOCOL` (-7) | 例如收到完整多段消息 | 关闭重开，核对单帧约定，不能使用首段 |
| `IBCS_NOMEM` (-8) | 分配失败 | 关闭尚存的句柄，降低内存压力并退避，再尝试创建 |

**有副作用的请求。** RPC 请求提交后等待超时，库销毁旧请求连接，下次调用前按相同设置重建，隔离迟到应答。重建失败只能关闭。库不会自动重放。超时、应答超容量、网络异常时先查询业务状态，或由应用按业务标识去重，避免重复执行。卡端重启后重新确认就绪状态和当前任务，再恢复控制与数据流。

<a id="queue"></a>
## 并发、积压与最新结果

从打开到关闭由同一个应用线程独占公开句柄，禁止跨线程共享和并发关闭。控制、任务、结果分别开通道。若需多个观察者，由接收线程在应用层分发独立副本。重开前停止接纳旧批次结果，按业务来源、批次和序号过滤迟到的数据。

`IBCS_QUEUE_POLICY_DEFAULT` (0) 忽略 `queueDepth`，不主动丢弃消息。只有允许替换的 Stream 观测可以选择 `IBCS_QUEUE_POLICY_DROP_OLDEST` (1)，两端独立配置，`queueDepth` 必须在 1～1024 内。RPC 使用默认策略。以下 C11 写法在打开前启用接收端队列。

~~~c
IBCS_CONFIG_T config = {0};
config.role = IBCS_STREAM_RX;
config.endpoint = "tcp://127.0.0.1:5502";
config.queuePolicy = IBCS_QUEUE_POLICY_DROP_OLDEST;
config.queueDepth = 4;
~~~

队列满时覆盖最旧帧，保留帧按先进先出顺序取出。发送端复制入队后返回，忽略 `timeoutMs`。接收端仍按预算等待。工作线程发生致命错误后，下次操作报告错误，只能关闭。关闭会丢弃本地未交付队列。已交给 libzmq 或 TCP 的消息无法撤回，队列深度不能限定端到端延迟。

默认 `IBCS_MAX_MESSAGE_BYTES` 为 4 MiB，双方应使用一致的上限。入站超限可能导致断连，应用可能观察到超时或 IO。`IBCS_SNDHWM` 与 `IBCS_RCVHWM` 默认各为 4 条，独立于本地队列。`IBCS_RESULT_PREFER_LATEST` 默认 1，只表达应用层结果取舍，不自动开启队列。按最大帧长、深度及并行通道数核算内存，另留传输和工作线程开销。每个运行中的 RPC 服务端还应预算一个最大应答缓冲区和在途请求。

## 从旧版迁移

1. 更换头文件、库及运行路径，使用全新前缀重新编译所有调用方。V3 的 SONAME 是 `libibcs_v3.so`。CMake 继续使用 `find_package(IBCS CONFIG REQUIRED)` 和 `IBCS::ibcs`，手工链接改用 `-libcs_v3`。不要将新库改名为旧库。
2. 从 V2 迁移时，删除服务端手动收发循环。把业务处理移入[请求回调](#server)，在打开后注册并启动。把原接收超时分支中的定时工作放到应用线程，关闭后再释放回调上下文。客户端、Stream 和单帧线协议保持不变。
3. 更早版本还需将旧打开入口合并为 `ibcsOpen`，把角色和端点放入零初始化配置。将分散的指针与长度或容量改为借用描述符，从 `len` 读取结果。用[四个示例](quick-start.md)验证本地部署，再替换业务载荷。
