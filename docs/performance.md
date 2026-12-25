# IBCS 性能操作指南

## Agent 命令表

从 Windows 执行时先定位 C:\tangyapeng\wsl_workspace\ibcs，再用 `wsl.exe -d Ubuntu-22.04 --exec bash ./scripts/verify.sh --perf quick`。已在 WSL 仓库根时，以下参数接在 `./scripts/verify.sh --perf` 后面。一次只启动一个任务，不同时编译或跑其他压力测试。

|用户意图|参数|输出范围|
|---|---|---|
|性能快测|quick|少量同载荷对照、队列和混合负载，单轮|
|性能全测|full|五轮全矩阵，长稳单独运行|
|RPC 性能测试|rpc|单在途请求响应|
|Stream 性能测试|stream|持续单向交付|
|队列性能测试|queue|不同深度、位置、消费节奏|
|并发性能测试|mixed|小控制 RPC、大输入 RPC 和 Stream 同时运行|
|建立性能基线|baseline|七轮，保存新候选，禁止自动替换正式基线|
|性能回归|regression|所有用例各跑三轮，和指定候选或正式基线比较|
|性能长稳测试 1 小时|soak --duration 1h|默认 4 KiB 满载 Stream，支持秒、分钟、小时，默认 10m，最长 24h|
|复核大包内存|soak --size 4MiB --rate 30 --duration 3m|固定目标频率，逐秒记录两端资源|
|检查长稳曲线|audit --run 路径|只读已有 soak 目录，复核计数和快照并输出 JSON|
|主控加速卡性能测试|business --duration 10s|九个业务模型各三轮，另跑一次本机 split 冒烟|

**同版试比较**　优先使用正式基线 `evidence/performance/baselines/wsl-v3.json`。尚未批准时，在本仓库显式执行下列命令，结论标为“候选试比较”。样本缺失即报告不可比较，禁止自动选择最近一次结果。

~~~sh
./scripts/verify.sh --perf regression --comparison same --reference evidence/performance/b09-wsl-protocol3-candidate.json
~~~

用户确认后才能将指定完整候选 JSON 原样复制到正式路径。保留候选原文件、旧版正式文件和审批依据。JSON 内 CANDIDATE 表示七轮原始采集类型，是否正式由审批及文件位置决定。

## 可复测条件与边界

- WSL2 Ubuntu-22.04、g++、CMake、Ninja、Python 3.10、默认从 third_party 构建，显式 HOST_DEPS 可指定隔离前缀，测量需 Git 工作区，Release 默认宏。检测 /opt/ros/humble 的 Fast DDS 2.6 头文件后构建对照，缺少时只跑 TCP、ZeroMQ、IBCS，结果不可与含 DDS 的基线混比。不要在测试中安装工具或改变 WSL 网络。
- [适配器](../tests/performance/link.cpp) 经公开 ABI 链接 libibcs_v3，另测 TCP_NODELAY 固定长读写和 libzmq REQ/REP、PUSH/PULL，HWM 与库默认 4 对齐。TCP 不做应用层成帧、无每帧确认。它是相同消息粒度的 socket 参照，不能代表硬件或 lo 极限带宽。
- [Fast DDS](../tests/performance/dds.cpp) 使用 127.0.0.1 UDPv4 白名单、禁内建传输、禁 DataSharing、RELIABLE、KEEP_ALL、最多 64 样本。RPC 用两条主题做 ping-pong。只对照 ≤4 KiB 的七个小载荷用例，不外推到大包或其他 DDS 配置。见 [eProsima 接口白名单](https://fast-dds.docs.eprosima.com/en/v2.6.11/fastdds/transport/whitelist.html)。
- 测试驱动先 fork 后建上下文，控制 socketpair 仅用于同步。先取约 30 ms 空闲窗口，再预热约 30 ms，确认热身帧排空。单调时钟，按[用例表](../scripts/perf/profiles.py)运行，计时内没有逐帧日志。RPC 500/850 ms，Stream 500 ms，队列 200 ms，混合 850 ms。多轮从正序开始，奇数轮正序、偶数轮反序。WSL 调度、Windows 电源模式及其他应用都可能改变结果。
- 稳态载荷含 32 字节测试头（序号、两项时间、末帧标记）。校验长度、顺序、应答头和负载哨兵，RPC 响应及流帧在预热、末帧和每 4096 条额外核验整个载荷区，其余采样不足以排除中段损坏。RPC 计客户端单次 RTT，Stream 帧龄从调用发送前到接收返回，含阻塞和排队。接收条数乘字节数除以首发起点至末帧收到时长，含排空。RPC 的 MiB/s 是双向有效字节合计。时延看 IBCS/TCP 倍数和差值，吞吐率看 IBCS/TCP 百分比。
- 队列用 32 B、4 KiB、1 MiB，默认和 TX/RX/双端丢旧各测正常、每帧等待 500 μs 后排空、约 50 ms 处暂停 50 ms 后恢复。深度 4，另在 4 KiB 暂停场景扫 1/16/64。缺口按本地接受与远端收到之差计算，不能归因给某一端。recovery_us 为恢复至收到首条恢复后发起消息，0 表示未观测。默认策略缺帧、任意重复乱序、通信错误或超时均终止该次测试。
- 混合场景从发送侧同时发起三条独立通道，控制 32/32 B、大 RPC 1 MiB/4 KiB、流 4 KiB。每个句柄单线程所有。两条 RPC 各预热 16 次，用递增序号检查回包，仅对发送阶段内完成的调用计时。主表时延取控制 RTT，吞吐取流。控制观测数和分位样本数见 metrics.latency_observed_n 和 latency_sampled_n。大 RPC 另记 large_n、large_sampled_n 和独立分位。此为同方向竞争模型。两端 CPU 以一核为 100%，峰值 RSS 为两进程各自峰值相加，含测试缓冲，不能解释为库独占内存。空闲与开关耗时仅作诊断。长稳每 10 秒记录接收窗口统计，超过 200 万次用确定性种子的蓄水池抽样计算分位。
- 主机结果独立于 T107 与双板 V-19。未做算法、PCIe 或 A53 性能验收。

## 判定和交接

1. 读取控制台 REPORT 指向的 `build/performance/reports/<时间>-<模式>/`，核对退出码、result.json、report.md 和 trials.jsonl。失败时先看 failure.txt 和末条用例。仅分析时不要重跑、切换基线或自动修代码。
2. 退出 0 表示测量成功、候选采集成功或回归 PASS，按 verdict 区分。3 表示 WARN，1 表示 FAIL 或执行错误，2 表示缺依赖、参数错误或无法比较。不可将非零状态改报通过。工具在进程超过用例预算 18 秒后终止进程组。检查环境后重新执行，保留旧目录。
3. 当前协议 ibcs-loop-v3.0。固定比对平台、内核、CPU、依赖、配置、协议、用例，复算七轮 TX/RX 和汇总。产品目录及构建输入按 HEAD 和工作区逐个文件比对，仅归一化 CRLF。保留原始 changes_in_tree、单独的 line_endings、真实 differences 和库摘要。有真实修改时拒绝建立候选。默认 same 还要求当前产品无改动、HEAD、产品摘要、库 SHA-256 均相同。比较其他提交或工作区改动时仅按明确的跨版指令用 --comparison cross，并披露版本、脏树和库变化。不能为了得到 PASS 自动切换模式。
4. 基准源码摘要保留备查。改动注释、格式无需重建，改变采样、用例、指标或计时语义须提升协议版本，重新七轮建候选并评审，旧报告留档。比较前后检查 observed_start/end 中的负载、内存、CPU 频率、电源方案等，null 表示不可用，无法排除 Windows 其他程序干扰。
5. 回归取三轮中位数，ranges 和 reference_ranges 记录极值。IBCS RPC 及混合控制、混合大 RPC 的 P50 增长超过 10%/20%、P99 增长超过 15%/30%、Stream 和混合吞吐下降超过 10%/20% 分别告警/失败。P99 任一轮保留不足 1000 条只诊断，见 diagnostic_only。1000 至 9999 为趋势，至少 10000 标 strong，均为经验分档，未作置信区间或多重比较校正。
6. 双端 CPU、峰值 RSS、TCP/ZeroMQ/DDS 同期漂移、队列发送 P99、帧龄 P99、接收率、恢复时间与缺口只诊断。绝对变化超过 15% 或缺口变化超过 5 个百分点标 attention，零起点单独看。延迟对照给出倍数及 μs 差值，吞吐给出比例及 MiB/s 差值。不得将同步漂移直接归因为产品缺陷，也不得豁免失败。
7. 汇报环境、版本身份、各轮数、主要数据、异常、证据和未覆盖项。工具改动跑常规验证与 --self-test。只读运行不写 STATUS、不创建提交。对需保留的结论将 result.json、report.md、trials.jsonl 及长稳 resources.jsonl、审计输出按编号保存到 evidence/performance，避免依赖 build。

## 长稳复核

--size 使用 32 B 至 4 MiB 的整数（如 4096、4KiB、4MiB），--rate 使用正整数 Hz 或 max。固定频率按绝对时刻调度，超时可能追赶，必须同时看实际交付率和尾延迟。--duration 最短 3s。每秒从 /proc 记录两端 PID、RSS、CPU、线程、FD，另对账 RX 的 10 秒窗口及尾段。audit 排除前 20 秒，至少 60 组才判断，将余下样本按时间顺序等分三段，三段 RSS 中位数连续上升且首尾增长超过 4 MiB 或线程/FD 范围有变化时提示复核。attention=null 为数据不足，退出 0 仅说明分析成功。三分钟复核不替代 1h/8h 稳定性验收。

## 业务模型和双板迁移

[业务程序](../tests/performance/business/scenario.cpp) 使用公开 ABI。主控每秒发 20 次 32 B 控制，按场景叠加 64 B × 5 Hz 定位查询或 1/4 MiB × 30 Hz 任务，均回复 4 KiB（控制原长）。卡端反向推送独立模拟结果。RESULT 与 JOB 没有因果配对。双进程独立握手、约 1 秒预热、每轮 3～600 秒，分开记录唤醒偏差、控制和任务 RTT、回传帧龄。每两秒暂停接收 50 ms 的场景对比默认与 RX 丢旧深度 1。late 指实测时长超过本通道周期，gap_n 为序号缺口，二者分列，均不代表业务验收阈值。业务 P99 只用于观察。

双板准备时，分别使用对应 Linux 小端目标工具链、头和库编译，确认 libibcs_v3、libzmq 加载路径、卡端地址与 PCIe 路由。以下示例使用同一配置，卡端先启动，主控在 60 秒内启动。预留从基准端口开始的四个 TCP 端口。参数依次为角色、卡端 IPv4、基准端口、秒数、回传 Hz、回传字节、任务字节、暂停毫秒、接收深度、时钟模式。

~~~sh
"$CXX" -std=c++17 -O3 -DNDEBUG -pthread -I"$SDK/include" tests/performance/business/scenario.cpp -L"$SDK/lib" -libcs_v3 -o business
./business card "$CARD_IP" 39000 10 60 4096 1048576 0 0 split
./business host "$CARD_IP" 39000 10 60 4096 1048576 0 0 split
~~~

split 仅用主控本机时钟报告 RTT、INTERVAL 到达间隔。跨板单向时延需要另外校准时钟。local 仅允许 127.0.0.1。示例未经 A53 实板验证。
