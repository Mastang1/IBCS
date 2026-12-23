# T012 独立对端核对透明传输 · V-22 证据索引

- 任务：T012（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-03 共享原件 summary](../../../../V-03/2026-12-23-dev/T012/01/summary.md)：main 分支基准提交 `911c8bb95f55842957f0d3c9e7df2baefbe6a935`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 10:30–10:43）

## 共享原件（位于 V-03 目录）

- [summary.md](../../../../V-03/2026-12-23-dev/T012/01/summary.md)、[environment.txt](../../../../V-03/2026-12-23-dev/T012/01/environment.txt)、[red.log](../../../../V-03/2026-12-23-dev/T012/01/red.log)、[green.log](../../../../V-03/2026-12-23-dev/T012/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T012/01/inspect.log)、[verify.log](../../../../V-03/2026-12-23-dev/T012/01/verify.log)、[self-test.log](../../../../V-03/2026-12-23-dev/T012/01/self-test.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T012/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 独立 cppzmq 对端核对 RPC 双向与流单向可见字节 | 独立对端不链接 IBCS，直接以 cppzmq 观察 IBCS 传输的帧；RPC 客户端/服务端分别与 peer 对接，流的两端分别换 peer；两端长度、逐字节内容与 MORE 一致 | 通过：`Wire.NoEnvelope`（IBCS RPC_CLIENT 对 peer `rep echo`）、`Wire.RpcInjectedReply`（peer `rep inject` 返回独立字节）、`Wire.RpcServerWithPeerClient`（peer `req inject` 对 IBCS RPC_SERVER）、`Wire.StreamTxWithPeerPull`（IBCS STREAM_TX 对 peer `pull capture`）与 `Wire.StreamRxWithPeerPush`（peer `push inject` 对 IBCS STREAM_RX）共 5 个 GTest 全部通过；peer stdout 观察记录含长度、MORE 与逐字节载荷，`Wire.NoEnvelope` 断言 `observed == input`、`more == false`、`observed.size() == input.size()`；见 [green.log](../../../../V-03/2026-12-23-dev/T012/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T012/01/inspect.log) |
| 零长、内嵌零与不同长度 | 0、1、255、256、300 字节及含 `00` 的 `41 00 FF 42` 向量无额外应用帧、前后缀或截断；长消息跨过 255 字节短长度边界仍为单帧 | 通过：四角色用例均遍历 6 个向量；空向量在 RPC/流均为零字节单帧且长度 0；`41 00 FF 42` 内嵌零逐字节保留；255/256/300 字节模式（含 0x00 与 0xFF 字节）长度与内容一致，尾部哨兵 `0xA5` 未被改动；见 [green.log](../../../../V-03/2026-12-23-dev/T012/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T012/01/inspect.log) |
| 排除底层协议封装（REQ/REP 空分隔帧与 ZMTP） | REQ/REP 空分隔帧由 libzmq 生成/剥离，ZMTP Greeting/READY 与帧 flags/size 不计入应用载荷；应用单条消息无额外帧、前后缀、长度副本或截断 | 通过：peer 使用 cppzmq `zmq::message_t` 观察/发送应用帧，`rep echo` 观察请求 body 后原样回发，REQ/REP 分隔帧由 libzmq 处理不进入记录；流 PUSH/PULL 无信封，peer 观察 `more == false` 且 256/300 字节（ZMTP LONG 帧头由 libzmq 处理）载荷长度仍准确等于应用长度；见 [green.log](../../../../V-03/2026-12-23-dev/T012/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T012/01/inspect.log) |
| 独立对端一字节负对照（防止正向/反向均只经 IBCS 而漏检） | 对 peer 返回值追加一个字节时断言必须拒绝，不能因成对添加/剥离而漏检 | 通过：`/tmp/ibcs-t012-negctl` 临时副本在 `sendFrame` 给每个发送帧追加 `0x5A` 字节后构建成功但 `Wire.NoEnvelope`、`Wire.RpcInjectedReply`、`Wire.RpcServerWithPeerClient`、`Wire.StreamRxWithPeerPush` 4/5 断言失败（长度或末字节不符、300 字节回复因 301 字节返回 `TOO_SMALL`），基线副本通过；见 [red.log](../../../../V-03/2026-12-23-dev/T012/01/red.log) |
| 板端字节记录与部署核对 | 双板部署独立 peer/消费方时记录实际字节与版本；本项主机范围不含板端实测 | 未在本项执行，留待 T027/T034 与 V-19 门禁；V-22 保持“未执行” |

## 结论

- 本证据证明 V-22 在主机范围内：独立 cppzmq 对端（不链接 `ibcs`）核对 RPC 双向与流单向两端长度、内容和 MORE，覆盖 0、1、255、256、300 字节及含 `00` 向量，排除 REQ/REP 空分隔帧与 ZMTP 协议封装，且独立对端返回值多一字节时被断言拒绝。
- 未执行板端部署与真实双板字节记录，`docs/requirements/03-verification.md` 中 V-22 保持“未执行”，未修改追溯矩阵，未执行双板验证。
