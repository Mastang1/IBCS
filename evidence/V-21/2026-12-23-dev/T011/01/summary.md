# T011 安装与独立链接 · V-21 证据索引

- 任务：T011（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-03 共享原件 summary](../../../../V-03/2026-12-23-dev/T011/01/summary.md)：main 分支基准提交 `4ed797df70992c7d7a45cd2f35e3c6a5d2cc7e6d`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 10:22–10:25）

## 共享原件（位于 V-03 目录）

- [summary.md](../../../../V-03/2026-12-23-dev/T011/01/summary.md)、[environment.txt](../../../../V-03/2026-12-23-dev/T011/01/environment.txt)、[red.log](../../../../V-03/2026-12-23-dev/T011/01/red.log)、[green.log](../../../../V-03/2026-12-23-dev/T011/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T011/01/inspect.log)、[verify.log](../../../../V-03/2026-12-23-dev/T011/01/verify.log)、[self-test.log](../../../../V-03/2026-12-23-dev/T011/01/self-test.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T011/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 默认值在安装头与消费方一致 | 默认构建（无覆盖）安装头与 C11/C++17 消费方使用头文件默认 `IBCS_MAX_MESSAGE_BYTES=4194304`、`IBCS_SNDHWM=4`、`IBCS_RCVHWM=4`、`IBCS_DEFAULT_TIMEOUT_MS=1000`、`IBCS_RESULT_PREFER_LATEST=1`；`IBCSTargets.cmake` 不导出额外宏定义 | 通过：默认 `IBCSTargets.cmake` 无 `IBCS_*=` 定义，消费方编译命令无 `-DIBCS_`，直接链接配置 probe 以默认值静态断言并运行 exit 0；见 [green.log](../../../../V-03/2026-12-23-dev/T011/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T011/01/inspect.log) |
| 显式覆盖构建与 PRIVATE/PUBLIC 传播 | 五个缓存变量（含显式 0）经 `ibcs_core` PRIVATE 与 `ibcs` PUBLIC 传播到六个产品编译单元、导出目标 `IBCS::ibcs` 及消费方；覆盖值与默认值不同且库摘要不同 | 通过：覆盖构建 `-DIBCS_MAX_MESSAGE_BYTES=8388608 -DIBCS_SNDHWM=2 -DIBCS_RCVHWM=3 -DIBCS_DEFAULT_TIMEOUT_MS=0 -DIBCS_RESULT_PREFER_LATEST=0`；`endpoint/deadline/context/transport/channel/api.cpp` 六个编译单元均含五个 `-D` 定义；`IBCSTargets.cmake` `INTERFACE_COMPILE_DEFINITIONS` 含五定义；C11/C++17 消费方编译命令含五定义且运行 exit 0；默认 installed `a2b804…` 与覆盖 installed `b28fef…` 不同；见 [green.log](../../../../V-03/2026-12-23-dev/T011/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T011/01/inspect.log) |
| 直接链接调用方显式匹配 | 不使用 CMake 包直接 `cc`/`c++` 链接安装库时须显式传入与库一致的五个宏；缺少匹配宏应被静态断言拒绝 | 通过：覆盖构建直接链接 `cc -std=c11 -DIBCS_MAX_MESSAGE_BYTES=8388608 …` 与 `c++ -std=c++17 …` 均编译运行 exit 0；不传宏的 `mismatch-probe.c` 编译失败（`static assertion failed: "M"`，exit 1）；默认直接链接使用头文件默认值运行 exit 0；见 [green.log](../../../../V-03/2026-12-23-dev/T011/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T011/01/inspect.log) |
| 五函数声明与无运行时 QoS | 覆盖构建不改变五函数声明、公开头与版本脚本；无运行时配置接口 | 通过：公开头与源码逐字节一致（`include/ibcs.h`/`ibcs_config.h` 未修改），`nm -D --defined-only` 仍恰五符号，工作区产品 C++ 源码、公开头、`src/ibcs.map` 与基准无差异；见 [inspect.log](../../../../V-03/2026-12-23-dev/T011/01/inspect.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T011/01/git-state.txt) |
| 非法值与首次包含前预定义/双板记录 | 非法宏值构建失败；首次包含 `ibcs.h` 前预定义；两板记录实际生效值 | 非法值拒绝与首次包含前预定义已由 T002 覆盖（沿用 `evidence/V-21/2026-12-23-dev/T002/01/`）；本项验证 CMake 统一入口与导出传播（含显式 0）；双板实际生效值记录留待 T027/T033 等双板任务；V-21 保持“未执行” |

## 结论

- 本证据只证明 V-21 中默认宏值在安装头与 C11/C++17 消费方一致、CMake 统一入口五个缓存变量（含显式 0/0 值）经 core PRIVATE 与 ibcs PUBLIC 传播至产品编译单元/导出包/消费方、直接链接显式匹配宏的主机预验证部分。
- V-21 要求的首次包含前预定义与非法值由 T002 证据覆盖但本项未重跑；双板实际生效值、目标交叉构建与四场景记录未在本项完成；`docs/requirements/03-verification.md` 中 V-21 保持“未执行”，未修改追溯矩阵，未执行双板验证。
