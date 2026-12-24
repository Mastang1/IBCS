# IBCS Stream 队列增强 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [x]`) syntax for tracking.

**版本**　v1.0 · 2026-12-24 · **已批准**（2026-12-24，用户直接指示“更细基于需求开发架构和详细设计，并执行开发的计划”，范围 T101–T108；旧实施计划已按用户指示删除）。执行进度只写入 [STATUS.md](../handoffs/STATUS.md)。

**Goal:** 在保持既有五函数与默认/RPC 行为完全兼容的前提下，为 Stream 角色提供打开时可选的固定深度丢旧入新本地队列（方案 B），以消息所有权移动实现 O(1) 淘汰与低拷贝，并通过主机语义、生命周期与性能对照验证。

**Architecture:** M1 新增 `ibcsOpenChannelWithConfig` 入口并转发配置；M2 校验策略/角色/深度并保持阶段规则；M3 复用 socket 创建与选项顺序，为丢旧入新 Stream 通道创建配置后的 socket 并交给 M8；M8 以 N 个 `zmq::message_t` 槽位实现固定环，每通道一个工作线程独占 socket，TX 持续提交队头、RX 持续拉取覆盖。默认模式与 RPC 不创建环和线程。

**Spec:** 2026-12-24 B07 基线与设计：[B07 需求](../../requirements/02-spec.md)、[03 接口 §8](../specs/2026-12-22-ibcs-03-interface-design.md)、[02 架构](../specs/2026-12-22-ibcs-02-architecture-design.md)、[04 场景 S09](../specs/2026-12-22-ibcs-04-scenarios-design.md)、[06 详细设计](../specs/2026-12-22-ibcs-06-detailed-design.md)、[ADR-0006](../../adr/0006-stream-queue-policy.md)。执行范围仅主机实现与验证；真实双板与四场景门禁保持未执行，另行计划。

## Global Constraints

- 每一项执行和评审均遵守 [`docs/conventions.md` §5](../../conventions.md) 与唯一编码规范《[辰至半导体嵌入式软件编程规范 V0.3](../../coding-standard.md)》。任务说明、实现与评审子代理提示词原样携带“遵循 docs/conventions.md §5 与唯一编码规范 docs/coding-standard.md，逐项核对规范符合性”。
- 按 06 §3–§4 构建。全部主机开发、构建与模拟运行在 WSL2 Ubuntu-22.04 内完成，经本地回环 IP 与真实 TCP；不得将 `refs/` 用于构建或复制进产品。
- 方案 B：TX 与 RX 各自维护本地固定深度队列，满时丢最旧入最新；只保证已到达本地 IBCS 队列的最近 N 条，不承诺撤回 libzmq 传输队列或 TCP 在途数据。仅 `IBCS_STREAM_TX`/`IBCS_STREAM_RX` 支持丢旧入新，RPC 与默认模式行为不变。
- 公开接口保持五个通信函数签名与语义，新增配置打开入口 `ibcsOpenChannelWithConfig`、`IBCS_QUEUE_POLICY_E`、`IBCS_CHANNEL_CONFIG_T`；`ibcsOpenChannel` 等价空配置。导出白名单、安装包、C11/C++17 消费方与 ABI 测试同步核对六个公开符号。不新增全局配置宏或通用运行时 QoS API。
- 丢旧入新通道每通道一个内部工作线程独占 socket，应用线程仍独占句柄；默认模式与 RPC 不创建线程。深度合法域 1 至内部上限 1024；非法策略/角色/深度返回 `IBCS_INVALID` 且不改输出槽、不创建资源。
- 队列操作使用 `zmq::message_t` 所有权移动：入队/覆盖/出队 O(1) 不复制 payload；TX 入队仅一次调用方缓冲复制，RX 交付仅一次目标缓冲复制；关闭丢弃环中消息；工作线程致命错误在下一次操作返回并失效。TDD 逐例确认红灯来自预期行为缺失，不以构建/依赖错误充当红灯。
- 所有测试接入 `./scripts/verify.sh`；改动验证脚本时运行 `--self-test`。按实际执行结果记录证据到 `evidence/V-24`、`evidence/V-25`、`evidence/V-26`，未执行项不得写成通过。

## Review Focus

1. `ibcsOpenChannelWithConfig` 对非法策略、RPC 角色丢旧入新、N=0/1025、占用槽的后置条件与输出不变。
2. 丢旧入新 TX 在无对端时 `send(timeoutMs=0)` 返回 `OK` 且只保留最新 N 条，恢复接收后按 FIFO 交付。
3. 丢旧入新 RX 应用暂停消费期间仍持续覆盖，恢复后只取最近 N 条，`TOO_SMALL` 消费整条并保持下一帧。
4. 消息环覆盖只移动 `zmq::message_t`，无 payload 拷贝；工作线程关闭有界且不漏线程/socket。
5. 默认模式与 RPC 回归全部保持通过，导出恰六个公开符号。

## 总表

| 编号 | 交付行为 | 前置 | 主要文件 | R / S / V | 验收条件 | 环境 |
|---|---|---|---|---|---|---|
| [T101](#t101) | 需求基线与 ADR 增量 | 无 | `docs/requirements/`、`docs/adr/0006-stream-queue-policy.md` | R-31、R-32、R-33 / S09 / V-24、V-25、V-26 | B07 追溯检查通过，更改方案可指导实现 | H |
| [T102](#t102) | 公开配置入口、导出与消费方兼容 | T101 | `include/ibcs.h`、`src/ibcs.map`、`tests/contract/install.py`、`tests/contract/consumer/` | R-23、R-26、R-33 / S09 / V-17、V-26 | 六个公开符号，旧五函数签名与默认行为不变 | H |
| [T103](#t103) | M8 固定槽位消息环与单元测试 | T102 | `src/stream_queue.{hpp,cpp}`、`tests/unit/stream_queue.cpp` | R-31、R-32 / S09 / V-24、V-25 | N=1/N>1 覆盖、FIFO、移动语义、O(1) 边界通过 | H |
| [T104](#t104) | 排队打开、工作线程与 API 集成 | T103 | `src/transport.{hpp,cpp}`、`src/channel.{hpp,cpp}`、`src/api.cpp`、`src/config.hpp` | R-16、R-17、R-23、R-26、R-27、R-31、R-33 / S09 / V-24、V-26 | 配置校验、内部线程、关闭与错误失效正确 | H |
| [T105](#t105) | 公开契约丢旧入新语义测试 | T104 | `tests/contract/stream_queue.cpp`、`CMakeLists.txt` | R-14、R-18、R-31、R-33 / S09 / V-24、V-26 | 公开 API 下 TX/RX N=1/N>1、默认/RPC 兼容通过 | H |
| [T106](#t106) | 真实 TCP 集成与生命周期验证 | T105 | `tests/integration/stream_queue.cpp`、`CMakeLists.txt` | R-16、R-31、R-33 / S09 / V-24 | 真实对端、暂停消费、零长/内嵌零、关闭回收通过 | H |
| [T107](#t107) | 低拷贝与性能对照基准 | T106 | `tests/integration/stream_queue.cpp`、`tests/unit/stream_queue.cpp` | R-32 / S09 / V-25 | 小/中消息开销低于应用层 `std::deque` 拷贝再 send 基线并记录数值 | H |
| [T108](#t108) | 文档同步、证据与全量回归 | T107 | `docs/build.md`、`docs/testing.md`、`docs/superpowers/README.md`、`AGENTS.md`、`docs/superpowers/handoffs/STATUS.md`、`evidence/` | R-31、R-32、R-33 / S01–S09 / V-24、V-25、V-26 | verify 与 self-test 退出 0，既有测试全部通过，证据可读 | H |

## 逐项任务

### T101　需求基线与 ADR 增量

**文件**　`docs/requirements/01-input.md`、`02-spec.md`、`03-verification.md`、`04-trace.md`、`README.md`、`docs/adr/0006-stream-queue-policy.md`、`docs/requirements/check.py`

- [x] **执行**　追加 U13 原话与 IN-48 至 IN-50，新增 R-31 至 R-33 与更改方案；更新受影响 R-14/R-16/R-17/R-18/R-23/R-26/R-27 和 V-12/V-17/V-20；新增 V-24 至 V-26 与 ADR-0006；使检查器忽略原话代码块内 Markdown 表格。
- [x] **验收**　只读 `python3 docs/requirements/check.py` 在测试文件存在后通过；语义与用户选择 B 一致，矩阵由 `--write` 生成。

### T102　公开配置入口、导出与消费方兼容

**文件**　`include/ibcs.h`、`src/ibcs.map`、`tests/contract/install.py`、`tests/contract/config.py`、`tests/contract/small_limit.py`、`tests/contract/consumer/main.c`、`tests/contract/consumer/main.cpp`

- [x] **执行**　在 `ibcs.h` 增加 `IBCS_QUEUE_POLICY_E`、`IBCS_CHANNEL_CONFIG_T` 与 `ibcsOpenChannelWithConfig` 声明；导出白名单加入该入口；更新安装/配置/限额脚本的导出集合与产品编译单元清单（含 `stream_queue.cpp`）；C11/C++17 消费方绑定六函数类型并实际引用配置入口（空配置）。
- [x] **验收**　`nm -D` 导出恰为六个公开 C 符号；旧五函数精确类型断言保持；C11/C++17 消费方无参数检查与安装树检查通过；`Include/ibcs.h` 与设计文档代码块同步。
- [x] **留证**　T011/T025/T002 既有用例与 V-26 记录。

### T103　M8 固定槽位消息环与单元测试

**文件**　`src/stream_queue.hpp`、`src/stream_queue.cpp`、`tests/unit/stream_queue.cpp`、`CMakeLists.txt`

- [x] **红灯**　先添加 `StreamQueueRing.*` 单元断言（N=1/N=3 覆盖顺序、FIFO、零长/内嵌零、空环/满环、head/pop），编译因缺失实现失败或断言失败。
- [x] **实现**　`IBCS_MESSAGE_RING_T` 以 `std::vector<zmq::message_t>` 固定槽位，`push` 未满移动写入尾部、满时移动覆盖头槽并推进头，`pop`/`head`/`popHead` O(1) 移动；`CMakeLists` 加入 `ibcs_core` 与 `ibcs_unit_tests`，注册 CTest `T103`。
- [x] **验收**　`check_case T103` 通过；源码检查无 payload 拷贝循环。

### T104　排队打开、工作线程与 API 集成

**文件**　`src/stream_queue.hpp/.cpp`、`src/transport.hpp/.cpp`、`src/channel.hpp/.cpp`、`src/api.cpp`、`src/config.hpp`

- [x] **红灯**　先加契约/集成调用预期，确认未实现入口或行为缺失导致失败。
- [x] **实现**　M2 校验空配置/默认策略/丢旧入新策略、仅 Stream 与 `1 <= N <= 1024`；M3 增加 `openQueued` 复用角色/选项/bind-connect 后将 socket 交给 M8；M8 启动 TX/RX 工作线程，TX 入队移动提交、RX 迁入覆盖并条件变量按预算交付；`send`/`recv`/`closeNormal`/`closeFailure` 委托与线程回收；M1 增加配置入口并保持异常边界；`config.hpp` 增加内部深度上限常量。
- [x] **验收**　非法配置返回 `INVALID` 无副作用；默认模式与 RPC 无新增线程；丢旧入新线程关闭有界，错误在下一次操作返回并失效。

### T105　公开契约丢旧入新语义测试

**文件**　`tests/contract/stream_queue.cpp`、`CMakeLists.txt`

- [x] **红灯**　新增 `StreamQueue.*` 用例覆盖配置校验、默认兼容、TX 无对端丢弃保留最新 N、RX 暂停消费保留最新 N、`TOO_SMALL`/`LIMIT`/方向与零长载荷；确认在实现完成前失败。
- [x] **实现/复测**　通过公开头与共享库运行；注册 CTest `T105`。
- [x] **验收**　`check_case T105` 通过；N=1 与 N>1 各自核对 FIFO 最近 N；默认与 RPC 行为不变；非法配置错误码与输出槽后置条件正确。

### T106　真实 TCP 集成与生命周期验证

**文件**　`tests/integration/stream_queue.cpp`、`CMakeLists.txt`

- [x] **执行**　新增 `StreamQueueIo.*` 用例：TX/RX 双丢旧入新往返、真实回环 TCP 下背压与恢复、暂停消费覆盖、零长/内嵌零/4 KiB 载荷、关闭时有界回收、工作线程错误路径（可注入多帧/断连）、独立通道默认/RPC 不受影响；注册 CTest `T106`。
- [x] **验收**　用例全部通过，关闭后无遗留线程/端口占用；失败用例由对应断言检出。

### T107　低拷贝与性能对照基准

**文件**　`tests/integration/stream_queue.cpp`、`tests/unit/stream_queue.cpp`、`CMakeLists.txt`

- [x] **执行**　新增 `StreamQueuePerf.CompareNaive`：在同一主机对 32 字节小消息与 4096 字节中等消息测量丢旧入新 TX 入队路径开销，与应用层 `std::deque` 拷贝后调用 `ibcsSendMessage` 的朴素路径对照；多次运行记录中位数/分布并断言开销低于基线；单元层核对覆盖为移动操作。
- [x] **验收**　`check_case T107` 通过；记录测量值与比值到 V-25 证据；不以固定门槛虚构板端指标。

### T108　文档同步、证据与全量回归

**文件**　`docs/build.md`、`docs/testing.md`、`docs/superpowers/README.md`、`docs/architecture.md`、`AGENTS.md`、`docs/superpowers/handoffs/STATUS.md`、`evidence/`

- [x] **执行**　同步构建/测试入口、用例计数（默认树 29 项）、新文件与计划导航；保存主机验证证据摘要到 `evidence/V-24`、`V-25`、`V-26`；更新 STATUS 当前断点与完成记录；运行 `./scripts/verify.sh` 与 `--self-test`、`regress_host`。
- [x] **验收**　所有主机构建/测试与文档检查通过；明确列出未执行的真实双板/四场景项；旧计划删除后无导航断链。

## 移交

本计划全部任务完成后，主机实现与预验证有证据；真实双板、V-04 至 V-23 与 V-19 门禁保持未执行，需另行计划。每次「下一步」只执行一个编号，完成后按 [conventions.md](../../conventions.md) “每步提交与推送”记录并提交。
