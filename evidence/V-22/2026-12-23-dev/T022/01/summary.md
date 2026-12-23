# T022 主控供数往返 · V-22 证据索引

- 任务：T022（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-03 共享原件 summary](../../../../V-03/2026-12-23-dev/T022/01/summary.md)：main 分支基准提交 `bda0aa2cf51c11beecaa6781351effbacb41d277`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC；原件时间戳约 14:41–14:53Z）
- **状态声明：V-22 仍为“未执行”；本索引仅复用 V-03 共享原件的主机预验证片段，不改变 V-22 或 V-03 状态。**

## 共享原件（位于 V-03 目录）

- [summary.md](../../../../V-03/2026-12-23-dev/T022/01/summary.md)、[environment.txt](../../../../V-03/2026-12-23-dev/T022/01/environment.txt)、[red.log](../../../../V-03/2026-12-23-dev/T022/01/red.log)、[green.log](../../../../V-03/2026-12-23-dev/T022/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T022/01/inspect.log)、[verify.log](../../../../V-03/2026-12-23-dev/T022/01/verify.log)、[self-test.log](../../../../V-03/2026-12-23-dev/T022/01/self-test.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T022/01/git-state.txt)
- S04 双端工件：[s04/profile.txt](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt)、[s04/profile.txt.host.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.host.events)、[s04/profile.txt.card.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.card.events)、[s04/pair.log](../../../../V-03/2026-12-23-dev/T022/01/s04/pair.log)

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 透明传输与无额外信封 | 主控 `ibcsCallChannel` 发送 Event 形状完整请求：固定 46 字节网络序头 + 数据段；主控请求帧与卡端接收帧逐字节比对；卡端回复帧与主控接收帧逐字节比对 | IBCS 不解析业务载荷、不添加私有头或长度副本；两端长度、逐字节内容、MORE/单帧边界一致；含 `00` 与任意二进制字节保持原样 | 通过：`s04/profile.txt.host.events` 与 `s04/profile.txt.card.events` 中 seq 1 请求帧均为 50 字节、帧十六进制相同（`01 000000000000 42524556...` + `41 00 FF 42`），回复帧均为 50 字节且逐字节相同；seq 13 循环帧（46+16+4=66 字节）与回复（56 字节）同样逐字节一致；所有 19 次线上交换请求/回复帧长与内容均匹配；见共享原件 [s04/profile.txt.host.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.host.events)、[s04/profile.txt.card.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.card.events) |
| 长度不被字符串结束符截断 | 输入含 `41 00 FF 42`、`AA 00`、`7E 00 7F` 等内嵌零字节向量；`data_len` 与载荷实际字节数一致，长度包含 Event 元数据与循环应用元数据 | 按声明长度传输与计算，`00` 之后字节保留；按字符串读取或按零截断会失败 | 通过：`Binary.Reverse` 输出 `42ff0041`（4 字节完整保持含零字节）；`string_read` 负对照构建成功且 `check_case T022` 退出 8，被 host recv/决策与 `Binary.Reverse` 断言检出；见共享原件 [red.log](../../../../V-03/2026-12-23-dev/T022/01/red.log) |
| 声明长度不符、截断与溢出回绕拒绝 | seq 6 短头 45 字节；seq 7 声明长度比剩余大 1；seq 8 `0xFFFFFFFF`；seq 9 `0xFFFFFFD6`（32 位回绕） | 卡端先校验最小头长，再校验声明长度等于剩余并做溢出安全上限校验；失败不计算、回业务拒绝或通用拒绝 | 通过：seq 6 通用拒绝；seq 7–9 业务拒绝 `LENGTH_INVALID` 且无 execute；`accept_length_mismatch` 负对照构建成功且 `check_case T022` 退出 8，被操作序列与非法帧 execute 检出；见共享原件 [s04/profile.txt.card.events](../../../../V-03/2026-12-23-dev/T022/01/s04/profile.txt.card.events)、[red.log](../../../../V-03/2026-12-23-dev/T022/01/red.log) |
| 链路技术链与导出边界 | `libibcs.so` 导出符号、场景程序 `NEEDED` 与 `ldd`、场景源禁用引用 | 恰五 C 符号；场景程序只经 `libibcs.so` 使用 IBCS，不直接链接 ZeroMQ/GTest/内部头；测试夹具不进入产品库 | 通过：`inspect.log` 显示 `libibcs.so` 恰导出五符号；scenario host/card 直接 `NEEDED` 仅 `libibcs.so` 与系统库，无 GTest；`ldd` 经 `libibcs.so` 加载依赖前缀 `libzmq.so.5`；场景源禁用引用 0；受保护路径无差异 |

## 说明与边界

- V-22 要求核对真实技术链（`IBCS → cppzmq → libzmq → TCP`）、单帧透明传输与无私有信封；本索引仅复用 S04 主机回环 TCP 预验证片段（另见 T012/T018 透明传输证据），未取得双板链路、真实路由或业务量级证据。
- 共享原件与完整输入/预期/实际见 [V-03 summary](../../../../V-03/2026-12-23-dev/T022/01/summary.md)；本索引只复用原件，不改变验证状态，V-22 保持“未执行”。
