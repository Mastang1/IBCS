# T005 共享 context · V-08 证据

- 任务：T005（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `72e6e335865ccf5ba3091bbe3cd180c622ab211e`；工作区含本项改动未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 08:09–08:13）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `72e6e33`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀、文件 SHA-256
- [red.log](red.log)：实现前占位实现（线程本地 context）运行 `check_case T005` 失败（`check_case_exit=8`，`Context.FirstUse` 与 `Context.IndependentSockets` 均因两线程取得不同地址断言失败）
- [green.log](green.log)：`configure_host build/host`、`check_case T005`（exit 0，`Context.*` 2 个 GTest 通过）、`regress_host`（5/5 通过，exit 0）
- [core-inspect.log](core-inspect.log)：`getContext` 符号为 `GLOBAL HIDDEN`，核心静态库无 mutex/socket 符号，M6 源码无 mutex/socket 引用
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（14 个 C/C++ 源文件静态规则/格式/编码规范机检、9 个设计文档代码块、CTest `T001`–`T005` 5 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA 与工作区状态

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 并发首次调用 `Context.FirstUse` | 独立进程（CTest `T005` 过滤 `Context.*`，`FirstUse` 为首个用例）内两线程经屏障同时等待后调用 `getContext` | 两线程得到同一地址，且与主线程 `&getContext()` 相同；单线程成功不足以通过 | 通过；见 [green.log](green.log) |
| 独立 socket 与引用稳定 `Context.IndependentSockets` | 主线程取得初始引用；两线程经屏障各自创建 `pair` socket，线程 A 关闭其 socket 后记录引用，线程 B 在线程 A 关闭后、自身 socket 仍打开时记录引用并关闭 | 两 socket 句柄非空且不同；A 关闭后与 B 仍打开时 `&getContext()` 均等于初始引用 | 通过；见 [green.log](green.log) |
| 惰性创建与不终止 | `src/context.cpp` 函数局部静态指针 `new zmq::context_t()`，无参构造沿用默认 1 个 I/O 线程；成功后不删除、不调用 `zmq_ctx_term` | 线程安全初始化一次，热路径只读引用，无全局收发锁或共享 socket | 通过；源码检查与 [core-inspect.log](core-inspect.log) 一致 |
| 红灯（占位实现） | 占位实现以 `static thread_local zmq::context_t` 返回线程本地 context | 两线程地址不同导致失败，确认测试能检出非共享实现 | `check_case_exit=8`，2 个用例均行为断言失败；见 [red.log](red.log) |
| 回归与验证入口 | `regress_host`、`./scripts/verify.sh`、`./scripts/verify.sh --self-test` | 退出码 0 | `regress_host` 5/5；`verify.sh` 退出码 0；自测 50 / 50；见 [green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log) |

## 结论

- T005 主机预验证通过：`getContext` 按 06 §5.7/§6.3 以函数局部静态指针线程安全惰性创建进程级默认 context，成功后不删除、不调用 `zmq_ctx_term`；独立进程内并发首次调用返回同一稳定引用，不同线程各自的测试 socket 关闭其一后引用稳定且句柄不同。
- 本证据仅覆盖 V-08 的共享 context 生命周期与并发首次使用部分；V-08 要求的控制与持续结果通道并发收发不同内容、关闭重开结果通道不影响控制请求、算法不因本地关闭被隐式停止等运行时行为未在本项执行（M2/M3 与场景测试）。`docs/requirements/03-verification.md` 中 V-08 保持“未执行”，未修改追溯矩阵。
- 未执行双板、真实网络路由或性能验证。
