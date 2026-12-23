# T008 单帧流与非阻塞等待 · V-22 证据索引

- 任务：T008（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-05 共享原件 summary](../../../../V-05/2026-12-23-dev/T008/01/summary.md)：main 分支基准提交 `58f7d8f25d6e4b4bcc002e0b5e72d7f2db93a3eb`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 09:14–09:21）

## 共享原件（位于 V-05 目录）

- [summary.md](../../../../V-05/2026-12-23-dev/T008/01/summary.md)、[environment.txt](../../../../V-05/2026-12-23-dev/T008/01/environment.txt)、[red.log](../../../../V-05/2026-12-23-dev/T008/01/red.log)、[green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log)、[inspect.log](../../../../V-05/2026-12-23-dev/T008/01/inspect.log)、[verify.log](../../../../V-05/2026-12-23-dev/T008/01/verify.log)、[self-test.log](../../../../V-05/2026-12-23-dev/T008/01/self-test.log)、[git-state.txt](../../../../V-05/2026-12-23-dev/T008/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 零长流帧 | 零长（空指针与 `cap=0`）收发成功且长度 0；非空指针零长帧同样成功，接收缓冲区不变 | 通过（`Stream.Empty`、`Stream.PayloadLengths`、`Stream.ThreadedExchange`）；见 [green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log) |
| 内嵌零与不同长度 | `{00}`、`{41 00 FF 42}`、6 字节多零与 256 字节 `00..FF` 模式逐字节一致，长度准确，长度后哨兵不变 | 通过（`Stream.PayloadLengths`、`Stream.ImmediateRecvThenPayload`）；见 [green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log) |
| 单帧透明、无私有头 | 发送与接收由库内 `send(const_buffer, dontwait)` 与 `recv(message_t&, dontwait)` 单帧直达，无私有消息头/前后缀/截断（IBCS↔IBCS 路径） | 通过（载荷与长度完全一致及 [inspect.log](../../../../V-05/2026-12-23-dev/T008/01/inspect.log) 的 `src/transport.cpp` 调用点核对） |
| 独立 cppzmq 测试对端抓取原始字节 | 用独立 cppzmq 对端分别验证 RPC 双向与流单向收发两侧可见原始字节，排除底层协议封装 | 未在本项执行（`ibcs_peer` 独立对端模式与 T008 公开契约测试边界不引入 cppzmq；留待后续独立对端/透明传输任务） |
| 流容量错误不截断交付 | 接收容量不足时 `TOO_SMALL` 报告完整所需长度且不交付部分数据 | 通过（`Stream.TooSmallConsumes`）；见 [green.log](../../../../V-05/2026-12-23-dev/T008/01/green.log) |

## 结论

- 本证据只证明 IBCS 流路径零长、内嵌零、不同长度载荷的单帧端到端逐字节透明与容量不足不交付部分数据，属 V-22 的主机预验证部分。
- V-22 要求的独立 cppzmq 测试对端在收发两侧抓取原始字节（含 RPC 双向及流单向、零长/内嵌零/不同长度）未在本项执行；`docs/requirements/03-verification.md` 中 V-22 保持“未执行”。未修改追溯矩阵，未执行双板验证。
