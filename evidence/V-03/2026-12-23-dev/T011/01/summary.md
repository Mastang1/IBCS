# T011 安装与独立链接 · V-03 证据

- 任务：T011（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `4ed797df70992c7d7a45cd2f35e3c6a5d2cc7e6d`；工作区含本项新增与修改未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 10:22–10:25）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `4ed797d`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀与依赖/源码/文档 SHA-256
- [red.log](red.log)：实现前红灯（`/tmp/ibcs-t011-redctl` 复现同一测试树、移除安装规则与包配置；全新前缀安装为空、`check_case_exit=8`）与实现后 `/tmp/ibcs-t011-negctl` 负对照（基线通过；A 缺符号、B 额外导出、C 泄漏 `src/config.hpp`、D 包配置指向构建树库；四组均 `build_exit=0`、`mutation_*_install_exit=1` 并命中对应检测）
- [green.log](green.log)：`configure_host build/host`、`check_case T011`（exit 0，`CASE Install.Exports` 与布局/库/消费/直接链接/覆盖构建全部通过，13.8 s）、`regress_host`（11/11 通过，exit 0）
- [inspect.log](inspect.log)：全新前缀六个安装文件、`nm -D --defined-only` 恰五符号、`readelf --dyn-syms` 五个 `GLOBAL DEFAULT FUNC`、`readelf -Ws` 内部 C++ 符号 `LOCAL`（`internal_global_count=0`）、`readelf -d` NEEDED `libzmq.so.5` 且无 RPATH/RUNPATH、头与源码 SHA-256 一致、库大小一致；`IBCS::ibcs` 消费方编译/链接命令、`ldd`/`readelf -d` 与运行退出码；覆盖构建六编译单元/`IBCSTargets.cmake`/消费方五个宏定义、默认与覆盖摘要、直接 `cc`/`c++` 链接安装库显式匹配宏运行及不匹配 probe 编译失败
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（AGENTS.md 77 行、28 个 C/C++ 源文件静态规则/格式/编码规范机检、9 个设计文档代码块、追溯 12 轮 / 47 输入 / 30 规格 / 23 验证、CTest `T001`–`T011` 11 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA 与工作区状态

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| `Install.Exports` 与导出属性 | 向全新前缀 `cmake --install build/host --prefix <fresh>`；对 `<prefix>/lib/libibcs.so` 运行 `nm -D --defined-only`、`readelf --dyn-syms -W`、`readelf -Ws`、`readelf -d` | `exported == {"ibcsOpenChannel","ibcsCloseChannel","ibcsCallChannel","ibcsSendMessage","ibcsRecvMessage"}`；五个 `GLOBAL DEFAULT FUNC`；内部 C++ 符号不出现在动态导出且为 `LOCAL`；NEEDED 含 `libzmq.so.5`，无 GTest/core/shim；无源码/构建树 RPATH | 通过：`nm_export_count=5`，`readelf --dyn-syms` 五个 `GLOBAL DEFAULT FUNC`，`internal_global_count=0`，NEEDED `libzmq.so.5`/`libstdc++.so.6`/`libgcc_s.so.1`/`libc.so.6`，`SONAME libibcs.so`，动态节无 RPATH/RUNPATH；见 [green.log](green.log)、[inspect.log](inspect.log) |
| 安装前缀布局与隔离 | `cmake --install` 到全新前缀后递归列举文件、比对公开头 SHA-256、扫描禁止产物 | 仅安装 `include/ibcs.h`、`include/ibcs_config.h`、`lib/libibcs.so`、`lib/cmake/IBCS/IBCSConfig.cmake`、`IBCSTargets.cmake`、`IBCSTargets-debug.cmake`；公开头与源码逐字节一致；无内部头、`ibcs_core`、shim、GTest | 通过：6 个文件；头与源码 SHA-256 分别为 `56139648…`、`b0b97d4e…`；`forbidden_artifact_count=0`；`headers_diff_exit=0`；见 [green.log](green.log)、[inspect.log](inspect.log) |
| C11/C++17 经 `IBCS::ibcs` 独立消费 | 清空 `CMAKE_PREFIX_PATH`/`CPATH`/`LIBRARY_PATH`/`LD_LIBRARY_PATH`/`CFLAGS`/`LDFLAGS` 等环境，`cmake -S tests/contract/consumer -B <tmp> -DIBCS_DIR=<prefix>/lib/cmake/IBCS`；构建并运行 `ibcs_consumer_c`/`ibcs_consumer_cpp` | 编译头搜索仅 `<prefix>/include`；链接仅引用 `<prefix>/lib/libibcs.so`（无源码/构建/依赖路径、无 core/GTest/shim/libzmq）；C11 `_Generic`/C++17 `std::is_same` 与精确函数指针类型绑定五函数；运行比较四角色值、九状态码与确定性入口结果并退出 0；`ldd` 解析安装前缀 `libibcs.so` 与依赖前缀 `libzmq.so.5` | 通过：编译命令 `-isystem <prefix>/include -std=c11`/`-std=c++17`，链接命令仅 stage 库与 stage `-Wl,-rpath`；两消费方退出码 0；`ldd` 解析 `libibcs.so => <prefix>/lib/libibcs.so`、`libzmq.so.5 => /home/tangyp/ibcs-deps/host/lib/libzmq.so.5`；见 [green.log](green.log)、[inspect.log](inspect.log) |
| 直接链接调用方显式宏匹配 | 默认：`cc`/`c++ -I<prefix>/include … -L<prefix>/lib -libcs` 无 `-D`，以及带默认静态断言的 probe；覆盖：先以五缓存变量配置构建 `ibcs`，再以 `-DIBCS_MAX_MESSAGE_BYTES=8388608 -DIBCS_SNDHWM=2 -DIBCS_RCVHWM=3 -DIBCS_DEFAULT_TIMEOUT_MS=0 -DIBCS_RESULT_PREFER_LATEST=0` 直接链接；另以缺少匹配宏的 probe 作反例 | 默认消费方与 probe 使用头文件默认值运行通过；覆盖构建六个产品编译单元、`IBCSTargets.cmake`（`INTERFACE_COMPILE_DEFINITIONS`）与消费方编译命令均含相同五定义；直接链接显式匹配宏运行通过；不匹配 probe 编译失败；覆盖库与默认库摘要不同 | 通过：默认 direct-link C/C++ 与 probe 运行 exit 0；覆盖 `endpoint/deadline/context/transport/channel/api.cpp` 均含五定义，`IBCSTargets.cmake` 第 57 行列出五定义，消费方 C/C++ 编译命令五定义匹配，直接链接 C/C++ 运行 exit 0；`mismatch_probe_compile_exit=1`（`static assertion failed: "M"`）；默认 installed `a2b804…` 与覆盖 installed `b28fef…` 不同，默认 build `cdbb1a…` 与覆盖 build `158a1e…` 不同（安装库与构建库大小一致，安装移除构建 RPATH 故摘要不同）；见 [green.log](green.log)、[inspect.log](inspect.log) |
| 红灯与负对照 | 实现前：在 `/tmp/ibcs-t011-redctl` 复制测试树并移除安装规则与 `IBCSConfig.cmake.in`，运行 `check_case T011`；实现后：在 `/tmp/ibcs-t011-negctl` 临时副本分别制造 A 缺符号（重命名 `ibcsRecvMessage`）、B 额外导出（`ibcsExtraExport` + 版本脚本）、C 泄漏私有头（安装 `src/config.hpp`）、D 动态库找错（`IBCS::ibcs` `IMPORTED_LOCATION` 指向构建树库） | 红灯为缺失安装产物导致行为失败，非依赖/路径/测试框架错误；基线副本通过；四组负对照构建成功且 `install.py` 以对应检测失败 | 通过：红灯 `configure_exit=0`、`build_exit=0`、`check_case_exit=8`，`Install.Layout` 报告五个安装文件缺失；基线 `baseline_install_exit=0`；A/B 在导出集合断言失败（缺 `ibcsRecvMessage` / 多 `ibcsExtraExport`），C 报意外文件 `include/config.hpp`，D 报链接命令未引用安装库并显示构建树路径；均 `mutation_*_build_exit=0`、`mutation_*_install_exit=1`；见 [red.log](red.log) |
| 回归与验证入口 | `check_case T011`、`regress_host`、`./scripts/verify.sh`、`./scripts/verify.sh --self-test` | 全部退出码 0；`T001`–`T011` 11 个 CTest 全部执行；自测 50 项通过 | 通过：`check_case_exit=0`；`regress_host_exit=0`（11/11）；`verify_exit=0`（28 个源文件、9 个代码块、11 个 CTest）；`self_test_exit=0`（50/50）；见 [green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log) |

## 说明与边界

- T011 是安装与独立链接任务。新增 `cmake/IBCSConfig.cmake.in`、根 `CMakeLists.txt` 安装规则、`tests/contract/consumer/` 与 `tests/contract/install.py` 并注册 CTest `T011`；未修改产品 C++ 源文件、公开头、版本脚本、配置传播实现（core PRIVATE / ibcs PUBLIC 自 T007 起已存在，本项验证其随导出传播）与设计/需求/追溯矩阵。
- 安装布局按 06 §3.2：`include/ibcs.h` 与 `include/ibcs_config.h` 平铺，共享库位于 `lib/`，`IBCS::ibcs` 包配置位于 `lib/cmake/IBCS/`；`ibcs_core`、测试目标与 `ibcs_peer` 不安装。安装库摘要与构建库不同源于 CMake 安装时移除构建树 RUNPATH（`readelf -d` 无 RPATH/RUNPATH），两者文件大小一致且摘要均记录在 [inspect.log](inspect.log)；运行时由 `LD_LIBRARY_PATH=<prefix>/lib:$HOST_DEPS/lib` 提供 `libibcs.so` 与 `libzmq.so.5` 搜索路径，部署方式按 06 §4.3 决定。
- `tests/contract/consumer/main.c`/`main.cpp` 只做最小 C11/C++17 安装消费验证（五函数精确类型绑定、角色/状态码与确定性入口结果），四条业务场景、目标交叉构建与双板加载/路由留待 T025–T027、T034 及双板任务。`install.py` 的覆盖构建使用五个缓存变量（含显式 0）并检查 6 个产品编译单元、导出目标与消费方；不修改编译期配置语义。
- 所有结果仅为主机预验证，不替代 V-19 双板门禁；`docs/requirements/03-verification.md` 中 V-03、V-17、V-18、V-21 保持“未执行”，未修改追溯矩阵。

## 结论

- T011 主机预验证通过：全新前缀仅安装两个公开头、`libibcs.so` 与 `IBCS::ibcs` CMake 包配置；导出集合恰为五个公开符号，内部 C++ 符号隐藏；C11 与 C++17 经导出包及直接链接均独立编译运行通过，覆盖构建宏定义一致传播；`check_case T011`、`regress_host` 11/11、`./scripts/verify.sh` 与 `--self-test` 均退出 0。
- 本证据仅覆盖 V-03/V-17/V-18/V-21 中安装布局、导出与独立链接、C11/C++17 调用方和宏传播的主机预验证部分；目标交叉构建、双板加载路径/路由与四场景实测未在本项执行，V 项保持“未执行”。
