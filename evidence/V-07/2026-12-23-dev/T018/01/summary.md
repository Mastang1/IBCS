# T018 场景协议与两进程驱动 · V-07 证据索引

- 任务：T018（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-03 共享原件 summary](../../../../V-03/2026-12-23-dev/T018/01/summary.md)：main 分支基准提交 `cbb93c8eccbde60dcc1ebfe05ee2da13abc85767`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC）

## 共享原件（位于 V-03 目录）

- [summary.md](../../../../V-03/2026-12-23-dev/T018/01/summary.md)、[environment.txt](../../../../V-03/2026-12-23-dev/T018/01/environment.txt)、[red.log](../../../../V-03/2026-12-23-dev/T018/01/red.log)、[green.log](../../../../V-03/2026-12-23-dev/T018/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T018/01/inspect.log)、[verify.log](../../../../V-03/2026-12-23-dev/T018/01/verify.log)、[self-test.log](../../../../V-03/2026-12-23-dev/T018/01/self-test.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T018/01/git-state.txt)、[loop/profile.txt](../../../../V-03/2026-12-23-dev/T018/01/loop/profile.txt)、[loop/profile.txt.host.events](../../../../V-03/2026-12-23-dev/T018/01/loop/profile.txt.host.events)、[loop/profile.txt.card.events](../../../../V-03/2026-12-23-dev/T018/01/loop/profile.txt.card.events)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 二进制长度与逐字节内容（R-05/R-10/R-29 预验证片段） | 主控提供的二进制输入按字节向量与显式长度传递，不依赖字符串结束符；含 `00` 字节载荷往返后逐字节一致；请求与回复整帧含测试夹具 46 字节头、总长 50 字节、载荷 `41 00 FF 42` 与 `data_len=4` | 通过：`Fixture.Decode` 精确往返与截断/伪造长度/溢出维度拒绝；`loop` 两独立进程经 `ibcsCallChannel` 收发整帧 50 字节，请求帧 `0100000000004c4f4f5000000000494e5354000000000000000100000000000000010000000000000000000000044100ff42`，回复帧 `kind=2` 且载荷同为 `4100ff42`；双端事件 `frame_hex`/`data_hex` 逐字节一致；见 [summary.md](../../../../V-03/2026-12-23-dev/T018/01/summary.md) 输入/预期/实际表 |
| 请求与回复关联（操作/实例/运行批次/来源/序号） | 回复保留 `op`/`instance`/`run`/`source`/`seq` 并与请求关联，不串用旧响应 | 通过：请求与回复字段均为 `op=1280266064`（`0x4C4F4F50`）、`instance=1229869908`（`0x494E5354`）、`run=1`、`source=1`、`seq=0`，`kind` 分别为 1/2、状态 0；见 [loop/profile.txt.host.events](../../../../V-03/2026-12-23-dev/T018/01/loop/profile.txt.host.events) 与 [loop/profile.txt.card.events](../../../../V-03/2026-12-23-dev/T018/01/loop/profile.txt.card.events) |
| 典型/最大业务输入输出、频次、处理延时与双板算法（V-07 主体） | 真实主控+TPU 卡按业务负载实测，记录目标区间与分布、模拟算法与四场景门禁 | 本项未执行；当前仅为功能向量与单条事件的主机预验证，不含板端业务量级、频率、延时或真实双板证据，不作 V-07 通过依据 |

## 说明与边界

- V-07 要求真实双板主控供数业务实测；本索引仅复用 T018 主机预验证中二进制载荷与事件字段关联的片段，V-07 保持“未执行”。
- 共享原件与结论见 [V-03 summary](../../../../V-03/2026-12-23-dev/T018/01/summary.md)；本索引不改变验证状态。
