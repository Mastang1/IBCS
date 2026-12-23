# T007 句柄开关与 ABI 保护 · V-17 证据索引

- 任务：T007（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-08 共享原件 summary](../../../../V-08/2026-12-23-dev/T007/01/summary.md)：main 分支基准提交 `1ea755a4da1f93d66f2a34debaf45c705746b1bd`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 08:50–08:54）

## 共享原件（位于 V-08 目录）

- [summary.md](../../../../V-08/2026-12-23-dev/T007/01/summary.md)、[environment.txt](../../../../V-08/2026-12-23-dev/T007/01/environment.txt)、[red.log](../../../../V-08/2026-12-23-dev/T007/01/red.log)、[green.log](../../../../V-08/2026-12-23-dev/T007/01/green.log)、[exports-inspect.log](../../../../V-08/2026-12-23-dev/T007/01/exports-inspect.log)、[verify.log](../../../../V-08/2026-12-23-dev/T007/01/verify.log)、[self-test.log](../../../../V-08/2026-12-23-dev/T007/01/self-test.log)、[git-state.txt](../../../../V-08/2026-12-23-dev/T007/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 公开头集合与类型 | 公开头仍为原样 `include/ibcs.h` 与 `include/ibcs_config.h`，未改名、未新增函数 | 公开头文件哈希与工作区无差异（`git status` 不含 `include/`）；见 [git-state.txt](../../../../V-08/2026-12-23-dev/T007/01/git-state.txt) |
| 共享库导出集合（当前已实现部分） | `libibcs.so` 仅导出已实现的 `ibcsOpenChannel`、`ibcsCloseChannel` 两个 C 符号；未实现三入口不定义、不提供桩；内部 C++ 符号不泄漏 | `nm -D --defined-only` 仅 2 个符号；`readelf --dyn-syms` 定义符号仅两个 `GLOBAL DEFAULT FUNC`；内部 C++ 符号仅 `LOCAL` 于 `.symtab`；无 `ibcsCallChannel`/`ibcsSendMessage`/`ibcsRecvMessage` 定义；见 [exports-inspect.log](../../../../V-08/2026-12-23-dev/T007/01/exports-inspect.log) |
| 版本脚本白名单 | `src/ibcs.map` 仅列五个公开名称，其余 `local: *;` | 通过；见 [exports-inspect.log](../../../../V-08/2026-12-23-dev/T007/01/exports-inspect.log) |
| 符号可见性与依赖 | `ibcs` 与 `ibcs_core` 默认隐藏（`-fvisibility=hidden -fvisibility-inlines-hidden`），仅 `api.cpp` 的已实现 C 定义默认可见；`ibcs_core` 私有；`NEEDED libzmq.so.5` | 源码与链接命令核对通过；`ibcs_core` 中 `openChannel`/`closeChannel` 为 `GLOBAL HIDDEN`；`libibcs.so` NEEDED 含 `libzmq.so.5`；见 [exports-inspect.log](../../../../V-08/2026-12-23-dev/T007/01/exports-inspect.log) |
| 公开头传播路径 | 契约测试仅经 `ibcs` PUBLIC include 获得 `include/`，不暴露 `src/` 或 core | `lifetime.cpp` 编译命令仅含 `-I.../include`（另 GTest `-isystem` 前缀），无 `src/`；见 [exports-inspect.log](../../../../V-08/2026-12-23-dev/T007/01/exports-inspect.log) |
| 五函数 C ABI 全量链接与 C11/C++17 最小调用方 | 五符号齐全、C 与 C++ 独立编译链接并走通四场景，逐项比对角色/状态码 | 未在本项执行（仅实现 open/close 两入口）；留待 T009、T010、T011、T025、T034 |

## 结论

- 本证据只证明 `ibcs` 共享库已实现的两个 C ABI 入口的符号集合、默认可见性、隐藏内部符号、版本脚本白名单与公开头单一路径传播，属 V-17 的主机预验证部分。
- V-17 要求的五函数全集、C11/C++17 最小调用方与四条主业务走通未在本项执行；`docs/requirements/03-verification.md` 中 V-17 保持“未执行”。未修改追溯矩阵，未执行双板验证。
