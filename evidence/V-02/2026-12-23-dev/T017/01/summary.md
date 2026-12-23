# T017 并发通道隔离 · V-02 证据索引

- 任务：T017（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-08 共享原件 summary](../../../../V-08/2026-12-23-dev/T017/01/summary.md)：main 分支基准提交 `d2e3d30276030cbc86de171c80531cd17c7882a8`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC）

## 共享原件（位于 V-08 目录）

- [summary.md](../../../../V-08/2026-12-23-dev/T017/01/summary.md)、[environment.txt](../../../../V-08/2026-12-23-dev/T017/01/environment.txt)、[red.log](../../../../V-08/2026-12-23-dev/T017/01/red.log)、[green.log](../../../../V-08/2026-12-23-dev/T017/01/green.log)、[inspect.log](../../../../V-08/2026-12-23-dev/T017/01/inspect.log)、[verify.log](../../../../V-08/2026-12-23-dev/T017/01/verify.log)、[self-test.log](../../../../V-08/2026-12-23-dev/T017/01/self-test.log)、[git-state.txt](../../../../V-08/2026-12-23-dev/T017/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 单进程多业务线程与独立通道（R-06/R-16） | 主控端一个应用进程内多个业务线程分别持有 CTRL/JOB/RESULT 独立句柄，各自独立开关；共享 context 随进程存续，关闭一路不影响其他路 | 通过：`Concurrency.Reopen` 六个独占线程（CTRL/JOB/RESULT 的客户端/接收端与模拟算法服务端/发送端）以不同标记并发；JOB 扣住时 CTRL 于 RESULT 关闭窗口持续查询且全部成功；RESULT 接收线程由所有者关闭重开后 CTRL/JOB 仍成功且 `implicit_stops==0`；见 [green.log](../../../../V-08/2026-12-23-dev/T017/01/green.log) |
| 多线程关闭重开与实例不隐式停止（V-08 对应片段） | 关闭 RESULT 仅释放本句柄，远端算法实例不被隐式 STOP；控制通道在结果关闭窗口内仍得到自身答复 | 通过：CTRL 关闭窗口查询 `status=0`、回复 token 与请求一致、实例 `494E5354`、`running=true`、`stops=0`；JOB 扣住后返回自身 token；`implicit_stops=0`；见 [summary.md](../../../../V-08/2026-12-23-dev/T017/01/summary.md) 输入/预期/实际表 |
| 双板进程、网络与路由边界（V-02 主体） | 真实主控与 TPU 卡各一个应用进程，经 PCIe 虚拟网卡完成请求与推送，核对 CPU、系统、进程与通信路由 | 本项未执行；当前仅为本机 WSL2 回环 TCP 的同进程模拟算法线程预验证，不提供双板 CPU/系统/进程/路由证据，不作 V-02 通过依据 |

## 说明与边界

- V-02 要求双板实查；本索引仅复用 T017 主机预验证中与单进程多线程、独立通道隔离相关的片段，V-02 保持“未执行”。
- 共享原件与结论见 [V-08 summary](../../../../V-08/2026-12-23-dev/T017/01/summary.md)；本索引不改变验证状态。
