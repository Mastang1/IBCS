# IBCS WSL 回环性能测试与回归 Implementation Plan

> **For agentic workers:** 使用 superpowers:executing-plans 逐项实施。本次用户已选方案 B 并要求直接开发和实测。

**Goal:** 给出相对原生 TCP 回环的 IBCS 延迟开销、有效吞吐率与开发回归依据。
**Architecture:** 两个 Linux 进程经 127.0.0.1 通信。独立 C++17 基准负责计时，Python 负责 Release 构建、运行、比较和留证。复用 verify.sh，默认功能回归不增加耗时。
**Tech Stack:** Ubuntu-22.04 WSL2、GCC、CMake、libibcs_v3、libzmq、可选 Fast DDS、Python 3。
**Global Constraints:** [协作约定](../../conventions.md) §5 及[唯一编码规范](../../coding-standard.md)。R-07～R-12、R-33、S01～S04、S07、S09、V-04～V-07、V-24～V-28 提供场景依据。仅测主机，禁止改公开 API、替代 V-19 双板结论或自动更新正式基线。

## T501 可审计的测量

- [x] 先运行 ./scripts/verify.sh --perf quick，确认原入口缺少能力。用 tests/performance/test_perf.py 定义负例，覆盖缺项、跨环境、退化及数据异常。
- [x] 在 tests/performance 建立双进程驱动和独立传输适配。固定总消息字节数，RPC 单在途，Stream 按接收端计数。单调时钟、预热、序号和负载校验、超时回收。禁止逐帧落盘。
- [x] P01 测 32/32、64/1024、1024/1024、65536/1024、1Mi/4Ki、4Mi/4Ki 字节请求/响应的 RTT 分位及 QPS。P02 测 32 B 到 4 MiB 八档持续传输与帧龄。对照原生 TCP、ZeroMQ、Fast DDS，披露传输差异。
- [x] P03 测 TX/RX/双端丢旧与默认策略、深度 1/4/16/64、慢消费和暂停。P04 测混合负载控制 RTT。P05 记录两端 CPU、RSS、线程、FD 和通道开关。P06 支持按时长持续运行，短试跑仅验流程。

## T502 回归与指导

- [x] scripts/perf 负责独立构建、串行轮转、JSON、Markdown、回归判定。测试脚本接入 verify.sh --self-test。模拟不完整基线和持续退化应拒绝通过。
- [x] 更新 AGENTS.md、build、testing、conventions、performance、NEXT 和 STATUS。运行 ./scripts/verify.sh --self-test 和 ./scripts/verify.sh，核对退出码与实际执行数。

## T503 采集与解读

- [x] 运行 --perf baseline 五轮，保存环境、原始数据、分位数中位数和波动。新一轮独立 --perf regression 对候选样本试比较，分离性能与正确性结论。
- [x] 逐档报告 IBCS/TCP 及开源库实测，明确阻塞、丢帧、采样误差与未测边界。原始数据放 build/performance/reports，正式基线仅经用户确认后入库。
