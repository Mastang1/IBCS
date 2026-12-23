# T017 并发通道隔离 · V-12 证据索引

- 任务：T017（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-08 共享原件 summary](../../../../V-08/2026-12-23-dev/T017/01/summary.md)：main 分支基准提交 `d2e3d30276030cbc86de171c80531cd17c7882a8`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC）

## 共享原件（位于 V-08 目录）

- [summary.md](../../../../V-08/2026-12-23-dev/T017/01/summary.md)、[environment.txt](../../../../V-08/2026-12-23-dev/T017/01/environment.txt)、[red.log](../../../../V-08/2026-12-23-dev/T017/01/red.log)、[green.log](../../../../V-08/2026-12-23-dev/T017/01/green.log)、[inspect.log](../../../../V-08/2026-12-23-dev/T017/01/inspect.log)、[verify.log](../../../../V-08/2026-12-23-dev/T017/01/verify.log)、[self-test.log](../../../../V-08/2026-12-23-dev/T017/01/self-test.log)、[git-state.txt](../../../../V-08/2026-12-23-dev/T017/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 单线程独占句柄与每条 RPC 一笔在途（R-16） | 每个句柄由同一线程从打开到关闭独占；库不检测或接受跨线程销毁；每个 RPC 通道一次调用一笔在途 | 通过：`Concurrency.Reopen` 记录六个句柄的 open/use/reopen/close 线程并断言同一所有者、六个所有者互异、主线程不持有句柄；`Concurrency.RebindBusy` 单线程有界重试；临时副本 `cross_thread_close` 被 `ownerViolation`/线程标识断言检出；见 [green.log](../../../../V-08/2026-12-23-dev/T017/01/green.log) 与 [red.log](../../../../V-08/2026-12-23-dev/T017/01/red.log) |
| 独立通道并行执行、关闭一个不影响另一条（R-16/V-12） | 不同业务线程各自开关句柄，并行任务使用独立通道；关闭 RESULT 不影响 CTRL/JOB；共享 context 不因单个通道关闭而终止 | 通过：CTRL 在 JOB 等待及 RESULT 关闭窗口内完成 13 次查询（5 次严格关闭窗口）且全部成功；三通道 token 不同且各自回复正确；RESULT 接收端两轮关闭重开与发送端两轮重绑均成功；临时副本 `context_shutdown_on_close` 使 CTRL/JOB 返回 `-6` 被检出；见 [summary.md](../../../../V-08/2026-12-23-dev/T017/01/summary.md) |
| 无新增运行时 QoS 接口与五符号导出（R-17/R-26） | 公开头与共享库仍仅五函数，无运行时 QoS/额外公开接口；测试夹具不进入产品 | 通过：`libibcs.so` 仍恰导出五个 C 符号且 `GLOBAL DEFAULT FUNC`；产品/安装前缀无 concurrency/ports/shim/GTest；受保护路径相对 HEAD 无差异；见 [inspect.log](../../../../V-08/2026-12-23-dev/T017/01/inspect.log) |
| 双板方案 A 完整契约与四角色实测（V-12 主体） | 实际双板核对四角色合法/非法顺序、REQ/REP 与 PUSH/PULL 绑定方向、独立通道并行关闭隔离与无运行时 QoS 接口 | 本项未执行；当前仅为主机 WSL2 预验证片段，真实双板、PCIe 路由与四场景门禁未执行，不作 V-12 通过依据 |

## 说明与边界

- V-12 覆盖方案 A 契约与双板独立通道复核；本索引仅复用 T017 主机预验证中线程独占、独立通道并行与关闭隔离片段，V-12 保持“未执行”。
- 共享原件与结论见 [V-08 summary](../../../../V-08/2026-12-23-dev/T017/01/summary.md)；本索引不改变验证状态。
