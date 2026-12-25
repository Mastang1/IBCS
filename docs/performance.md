# IBCS 性能操作指南

## Agent 命令表

从 Windows 执行时先定位 C:\tangyapeng\wsl_workspace\ibcs，再用 `wsl.exe -d Ubuntu-22.04 --exec bash ./scripts/verify.sh --perf quick`。已在 WSL 仓库根时，以下参数接在 `./scripts/verify.sh --perf` 后面。一次只启动一个任务，不同时编译或跑其他压力测试。

|用户意图|参数|输出范围|
|---|---|---|
|性能快测|quick|少量同载荷对照、队列和混合负载，单轮|
|性能全测|full|三轮全矩阵，长稳单独运行|
|RPC 性能测试|rpc|单在途请求响应|
|Stream 性能测试|stream|持续单向交付|
|队列性能测试|queue|不同深度、位置、消费节奏|
|并发性能测试|mixed|小控制 RPC、大输入 RPC 和 Stream 同时运行|
|建立性能基线|baseline|五轮，保存新候选，禁止自动替换正式基线|
|性能回归|regression|与正式基线比较，有异常的用例再执行两次|
|性能长稳测试 1 小时|soak --duration 1h|持续 4 KiB Stream，支持秒、分钟、小时，默认 10m，最长 24h|

**首次试比较**　优先使用正式基线 `evidence/performance/baselines/wsl.json`。尚未批准时，在本仓库显式执行下列命令，结论标为“候选试比较”。样本缺失即报告不可比较，禁止自动选择最近一次结果。

~~~sh
./scripts/verify.sh --perf regression --reference evidence/performance/b09-wsl-v2-candidate.json
~~~

用户确认后才能将指定完整候选 JSON 原样复制到正式路径。保留候选原文件、旧版正式文件和审批依据。JSON 内 CANDIDATE 表示五轮原始采集类型，是否正式由审批及文件位置决定。

## 可复测条件与边界

- WSL2 Ubuntu-22.04、g++、CMake、Ninja、Python 3.10、项目 HOST_DEPS（默认 ~/ibcs-deps/host），Release 默认宏。检测 /opt/ros/humble 的 Fast DDS 2.6 头文件后构建对照，缺少时只跑 TCP、ZeroMQ、IBCS，结果不可与含 DDS 的基线混比。不要在测试中安装工具或改变 WSL 网络。
- [适配器](../tests/performance/link.cpp) 经公开 ABI 链接 libibcs_v3，另测 TCP_NODELAY 固定长读写和 libzmq REQ/REP、PUSH/PULL，HWM 与库默认 4 对齐。TCP 不做应用层成帧、无每帧确认。它是相同消息粒度的 socket 参照，不能代表硬件或 lo 极限带宽。
- [Fast DDS](../tests/performance/dds.cpp) 使用 127.0.0.1 UDPv4 白名单、禁内建传输、禁 DataSharing、RELIABLE、KEEP_ALL、最多 64 样本。RPC 用两条主题做 ping-pong。只对照 ≤4 KiB 的七个小载荷用例，不外推到大包或其他 DDS 配置。见 [eProsima 接口白名单](https://fast-dds.docs.eprosima.com/en/v2.6.11/fastdds/transport/whitelist.html)。
- 测试驱动先 fork 后建上下文，控制 socketpair 仅用于同步。先取约 30 ms 空闲窗口，再预热约 30 ms，确认热身帧排空。单调时钟，按[用例表](../scripts/perf/profiles.py)运行，计时内没有逐帧日志。RPC 500/850 ms，Stream 500 ms，队列 200 ms，混合 850 ms。五轮交替正反序。WSL 调度、Windows 电源模式及其他应用都可能改变结果。
- 稳态载荷含 32 字节测试头（序号、两项时间、末帧标记）。校验长度、顺序、应答头和负载哨兵，非全字节检错。RPC 计客户端单次 RTT，Stream 帧龄从调用发送前到接收返回，含阻塞和排队。接收条数乘字节数除以首发起点至末帧收到时长，含排空。RPC 的 MiB/s 是双向有效字节合计。时延看 IBCS/TCP 倍数和差值，吞吐率看 IBCS/TCP 百分比。
- 队列用 32 B、4 KiB、1 MiB，默认和 TX/RX/双端丢旧各测正常、每帧等待 500 μs 后排空、约 50 ms 处暂停 50 ms 后恢复。深度 4，另在 4 KiB 暂停场景扫 1/16/64。缺口按本地接受与远端收到之差计算，不能归因给某一端。recovery_us 为恢复至收到首条恢复后发起消息，0 表示未观测。默认策略缺帧、任意重复乱序、通信错误或超时均终止该次测试。
- 混合场景从发送侧同时发起三条独立通道，控制 32/32 B、大 RPC 1 MiB/4 KiB、流 4 KiB。每个句柄单线程所有。两条 RPC 各预热 16 次，用递增序号检查回包，仅对发送阶段内完成的调用计时。主表时延取控制 RTT，吞吐和主表样本数取流。控制调用样本数见 metrics.latency_n。此为同方向竞争模型。两端 CPU 以一核为 100%，峰值 RSS 为两进程各自峰值相加，含测试缓冲，不能解释为库独占内存。空闲与开关耗时仅作诊断。长稳每 10 秒记录接收窗口统计，超过 200 万次用有界抽样计算分位。
- 主机结果独立于 T107 与双板 V-19。未做算法、PCIe 或 A53 性能验收。

## 判定和交接

1. 读取控制台 REPORT 指向的 `build/performance/reports/<时间>-<模式>/`，核对退出码、result.json、report.md 和 trials.jsonl。失败时先看 failure.txt 和末条用例。仅分析时不要重跑、切换基线或自动修代码。
2. 退出 0 表示测量成功、候选采集成功或回归 PASS，按 verdict 区分。3 表示 WARN，1 表示 FAIL 或执行错误，2 表示缺依赖、参数错误或无法比较。不可将非零状态改报通过。工具在进程超过用例预算 18 秒后终止进程组。检查环境后重新执行，保留旧目录。
3. 先匹配环境、基准代码指纹和用例，逐条复算五轮 TX/RX 指标与中位数，再比较中位数。仅自动评分 IBCS RPC P50/P99、Stream 有效吞吐、混合控制 P50/P99 与吞吐，以及这三类 CPU 和峰值 RSS。队列和外部对照保留诊断数据。超过阈值时 WARN/FAIL，复测后取三轮中位数。P50 增长、吞吐下降和内存增长为 10%/20%，P99 和 CPU 相对增长为 15%/30%。试行阈值不等同产品预算。回归结果异常应对照 TCP 与 ZeroMQ 的同期漂移。
4. 汇报环境、基线身份、执行数、主要数据、实际异常、证据、未覆盖范围。工具改动需跑常规验证与 --self-test。只读运行不写 STATUS、不创建提交。
