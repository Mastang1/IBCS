# T023 双配置慢消费与背压 · V-21 证据索引

- 任务：T023（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-10 共享原件 summary](../../../../V-10/2026-12-23-dev/T023/01/summary.md)：main 分支基准提交 `7a2f31e11236d79787e6b2811592bc2d646eb0e1`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC；环境快照时间约 15:25Z）
- **状态声明：V-21 仍为“未执行”；本索引仅复用 V-10 共享原件的主机预验证片段，不改变 V-21 或 V-10 状态。**

## 共享原件（位于 V-10 目录）

- [summary.md](../../../../V-10/2026-12-23-dev/T023/01/summary.md)、[environment.txt](../../../../V-10/2026-12-23-dev/T023/01/environment.txt)、[red.log](../../../../V-10/2026-12-23-dev/T023/01/red.log)、[green.log](../../../../V-10/2026-12-23-dev/T023/01/green.log)、[inspect.log](../../../../V-10/2026-12-23-dev/T023/01/inspect.log)、[verify.log](../../../../V-10/2026-12-23-dev/T023/01/verify.log)、[self-test.log](../../../../V-10/2026-12-23-dev/T023/01/self-test.log)、[git-state.txt](../../../../V-10/2026-12-23-dev/T023/01/git-state.txt)
- 默认树与顺序树工件：[s07-default/pair.log](../../../../V-10/2026-12-23-dev/T023/01/s07-default/pair.log)、[s07-ordered/pair.log](../../../../V-10/2026-12-23-dev/T023/01/s07-ordered/pair.log)

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 默认与顺序构建的 `IBCS_RESULT_PREFER_LATEST` 生效值 | 默认树 `build/host`（未覆盖）与独立顺序树 `configure_host build/ordered -DIBCS_RESULT_PREFER_LATEST=0` 分别配置、显式构建场景目标 | 默认版策略 1、覆盖版策略 0，构建定义与场景实际策略一致且两构建不共用缓存或二进制 | 通过：`build/host/CMakeCache.txt` 为 `IBCS_RESULT_PREFER_LATEST:STRING=`（头文件默认 1），`build/ordered/CMakeCache.txt` 为 `STRING=0`；`build/ordered/build.ninja` 含 `IBCS_RESULT_PREFER_LATEST=0` 定义 20 处而默认树 0 处；两树场景事件 `policy` 记录分别为 1 与 0，与驱动从缓存读取的期望策略一致；场景程序与共享库 SHA-256 均不同，缓存目录分别为 `build/host` 与 `build/ordered`；见共享原件 [inspect.log](../../../../V-10/2026-12-23-dev/T023/01/inspect.log)、[green.log](../../../../V-10/2026-12-23-dev/T023/01/green.log) |
| 超时宏显式 0 不被当作空值（T002） | `tests/contract/config.py` 新增仅 `-DIBCS_DEFAULT_TIMEOUT_MS=0` 的独立 CMake 构建检查，并保留既有 C11/C++17 默认/覆盖矩阵与双零覆盖编译单元 | 缓存保留显式 `0`，6 个产品编译单元均收到 `-DIBCS_DEFAULT_TIMEOUT_MS=0`，策略保持默认且不误建策略/超时同时为 0 的覆盖目标；显式 0 在 C11/C++17 与两种覆盖方式下仍立即尝试且默认值判定一致；非法值拒绝 | 通过：`check_case T002` 退出 0，输出 `CASE Config.TimeoutZero: 仅显式 IBCS_DEFAULT_TIMEOUT_MS=0 保留并传播到 6 个产品编译单元，策略仍为默认值`；既有 `Config.ZeroOverride`（显式双零静态断言与运行值）、`Config.CMakeOverride`（缓存变量含显式 0 传播、覆盖目标编译通过）、`Config.Matrix`（超时 0/4294967295/4294967296 等 36 组）保持通过；负对照 `timeout_zero_dropped` 令 CMake 丢弃显式超时 0，`check_case T002` 退出 8 并由失败断言检出；见共享原件 [green.log](../../../../V-10/2026-12-23-dev/T023/01/green.log)、[red.log](../../../../V-10/2026-12-23-dev/T023/01/red.log) |
| 五函数声明与导出不变、宏不进线协议 | 顺序树与默认树构建共享库 `ibcs` 与场景程序 | 公开头仍仅声明五函数，`libibcs.so` 恰导出五个 C 符号；场景程序只含公开头、链接共享库，宏不改变线协议 | 通过：`nm -D --defined-only` 两树库均导出 `ibcsCallChannel`/`ibcsCloseChannel`/`ibcsOpenChannel`/`ibcsRecvMessage`/`ibcsSendMessage` 五符号；默认树场景程序 NEEDED 无 GTest 且场景源禁用引用 0；`inspect.log` 记录两树库和场景二进制摘要；见共享原件 [inspect.log](../../../../V-10/2026-12-23-dev/T023/01/inspect.log) |

## 说明与边界

- V-21 要求记录默认版及宏覆盖版（构建参数或首次包含前预定义）实际生效的消息上限、高水位、等待默认值与 RESULT 策略，验证无效值构建失败、显式 0 仍立即尝试与五函数声明不变；本索引复用 T023 的 `IBCS_RESULT_PREFER_LATEST=0` 覆盖构建/场景策略记录与 T002 的显式 `IBCS_DEFAULT_TIMEOUT_MS=0` 独立 CMake 检查片段，其余宏矩阵见 T002 证据。
- 本证据未执行板端加载与配置测量；共享原件与完整输入/预期/实际见 [V-10 summary](../../../../V-10/2026-12-23-dev/T023/01/summary.md)；本索引只复用原件，不改变验证状态，V-21 保持“未执行”。
