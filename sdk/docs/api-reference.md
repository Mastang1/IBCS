# IBCS V2 接口与错误处理

从[快速接入](quick-start.md)运行示例。编译请使用同一套 `ibcs.h`、`ibcs_config.h` 和 `libibcs_v2.so`。SDK 根目录的 `include` 由安装生成。在源码仓库中，两个头文件位于仓库根目录的 `include`。

## 选择角色与调用顺序

一条通道只连接一对端点，专用于一个角色。定位或主控供数后等待结果用 RPC，卡端持续回传观测用 Stream。需要开关控制的持续回传另开一条 RPC 通道。

| 角色 | 建连方 | 正常循环 | 等待超时后 |
|---|---|---|---|
| `IBCS_RPC_CLIENT` (1) | 主控连接 | `ibcsCall` 一问一答 | 先确认命令实际执行状态，再决定下一次请求 |
| `IBCS_RPC_SERVER` (2) | 卡端绑定 | `ibcsRecv` 后必须 `ibcsSend` 一次 | 收超时继续收，答超时关闭重开 |
| `IBCS_STREAM_TX` (3) | 卡端绑定 | `ibcsSend` 逐帧发送 | 默认模式可按数据时效重试或放弃 |
| `IBCS_STREAM_RX` (4) | 主控连接 | `ibcsRecv` 逐帧接收 | 未消费，可继续收 |

## 五个函数

~~~c
IBCS_STATUS_E ibcsOpen(IBCS_CHANNEL_T **channelOut,
                       const IBCS_CONFIG_T *config);

IBCS_STATUS_E ibcsClose(IBCS_CHANNEL_T **channel);

IBCS_STATUS_E ibcsCall(IBCS_CHANNEL_T *channel, const IBCS_INPUT_T *request,
                       IBCS_OUTPUT_T *reply, uint32_t timeoutMs);

IBCS_STATUS_E ibcsSend(IBCS_CHANNEL_T *channel, const IBCS_INPUT_T *message,
                       uint32_t timeoutMs);

IBCS_STATUS_E ibcsRecv(IBCS_CHANNEL_T *channel, IBCS_OUTPUT_T *message,
                       uint32_t timeoutMs);
~~~

**打开。** 先令 `IBCS_CHANNEL_T *channel = NULL;`。C11 用 `IBCS_CONFIG_T config = {0};`，C++17 用 `IBCS_CONFIG_T config{};`。填写 `config.role`、`config.endpoint` 后调用 `ibcsOpen(&channel, &config)`。两个指针都必填。占用中的槽不会被覆盖，创建失败时空槽仍为空。库复制端点，连接异步建立，打开成功只代表本地准备完成。

端点须为以零结尾的 `tcp://<IPv4>:<port>`，例如 `tcp://192.168.1.2:5501`，正文最多 27 字符。IPv4 四段为十进制，首段 1～223，其余 0～255，端口 1～65535。除单个 0 外不允许前导零，不支持主机名、IPv6 或通配符。按网卡掩码排除定向广播地址。

**收发。** 一次操作交换一个单帧字节串。`ibcsCall` 将发送和接收计入同一个单调时钟预算。`ibcsRecv` 和默认 `ibcsSend` 各用一次预算。`timeoutMs` 显式传毫秒数，0 表示立即尝试。默认构建的 `IBCS_DEFAULT_TIMEOUT_MS` 是 1000，只有显式传入时才采用。收到应答后仍需检查业务状态。传输层不添加私有消息头。

**关闭。** 上述操作返回后在所属线程调用 `ibcsClose(&channel)`。空槽可重复关闭，传 `ibcsClose(NULL)` 返回 `IBCS_INVALID`。清理返回 `IBCS_IO` 也会清空槽，不能再使用别名。关闭只处理本地资源，后台回收有时间窗口，不能保证立刻重绑或最后一条已送达。业务 STOP 需独立发送并确认。

## 缓冲区与长度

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
| `IBCS_TOO_SMALL` (-4) | 整帧超过输出容量 | 记录所需长度。服务端已处于待答阶段，发送约定的通用拒绝或关闭，不能再次接收同一帧 |
| `IBCS_LIMIT` (-5) | 本地发送超过单帧上限 | 阶段不变，按双方协议缩小载荷，禁止静默截断 |
| `IBCS_IO` (-6) | 底层操作、重建或清理失败 | 关闭尚存的句柄，排查网络、绑定冲突及依赖后重开 |
| `IBCS_PROTOCOL` (-7) | 例如收到完整多段消息 | 关闭重开，核对单帧约定，不能使用首段 |
| `IBCS_NOMEM` (-8) | 分配失败 | 关闭尚存的句柄，降低内存压力并退避，再尝试创建 |

**有副作用的请求。** RPC 请求提交后等待超时，库销毁旧请求连接，下次调用前按相同设置重建，隔离迟到应答。重建失败只能关闭。库不会自动重放。超时、应答超容量、网络异常时先查询业务状态，或由应用按业务标识去重，避免重复执行。卡端重启后重新确认就绪状态和当前任务，再恢复控制与数据流。

<a id="queue"></a>
## 并发、积压与最新结果

从打开到关闭由同一个应用线程独占句柄，禁止跨线程共享和并发关闭。控制、任务、结果分别开通道。若需多个观察者，由接收线程在应用层分发独立副本。重开前停止接纳旧批次结果，按业务来源、批次和序号过滤迟到的数据。

`IBCS_QUEUE_POLICY_DEFAULT` (0) 忽略 `queueDepth`，不主动丢弃消息。只有允许替换的 Stream 观测可以选择 `IBCS_QUEUE_POLICY_DROP_OLDEST` (1)，两端独立配置，`queueDepth` 必须在 1～1024 内。RPC 使用默认策略。以下 C11 写法在打开前启用接收端队列。

~~~c
IBCS_CONFIG_T config = {0};
config.role = IBCS_STREAM_RX;
config.endpoint = "tcp://127.0.0.1:5502";
config.queuePolicy = IBCS_QUEUE_POLICY_DROP_OLDEST;
config.queueDepth = 4;
~~~

队列满时覆盖最旧帧，保留帧按先进先出顺序取出。发送端复制入队后返回，忽略 `timeoutMs`。接收端仍按预算等待。工作线程发生致命错误后，下次操作报告错误，只能关闭。关闭会丢弃本地未交付队列。已交给 libzmq 或 TCP 的消息无法撤回，队列深度不能限定端到端延迟。

默认 `IBCS_MAX_MESSAGE_BYTES` 为 4 MiB，双方应使用一致的上限。入站超限可能导致断连，应用可能观察到超时或 IO。`IBCS_SNDHWM` 与 `IBCS_RCVHWM` 默认各为 4 条，独立于本地队列。`IBCS_RESULT_PREFER_LATEST` 默认 1，只表达应用层结果取舍，不自动开启队列。按最大帧长、深度及并行通道数核算内存，另留传输和工作线程开销。

## 从旧版迁移

1. 替换旧头文件、动态库和运行路径。使用 `find_package(IBCS CONFIG REQUIRED)` 与 `IBCS::ibcs`，或直接链接 `-libcs_v2`。旧二进制与 V2 不兼容，须重编所有调用方。
2. 将旧打开入口合并为 `ibcsOpen`，把角色和端点放入零初始化配置。将分散的输入指针与长度、输出指针与容量改为借用描述符，从 `len` 读取结果。
3. 核对每个超时和错误分支，按所属线程关闭句柄。四种角色、线协议和业务确认责任不变。用[四个示例](quick-start.md)验证本地部署，再替换业务载荷。
