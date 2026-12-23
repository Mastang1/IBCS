# T011 安装与独立链接 · V-17 证据索引

- 任务：T011（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-03 共享原件 summary](../../../../V-03/2026-12-23-dev/T011/01/summary.md)：main 分支基准提交 `4ed797df70992c7d7a45cd2f35e3c6a5d2cc7e6d`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 10:22–10:25）

## 共享原件（位于 V-03 目录）

- [summary.md](../../../../V-03/2026-12-23-dev/T011/01/summary.md)、[environment.txt](../../../../V-03/2026-12-23-dev/T011/01/environment.txt)、[red.log](../../../../V-03/2026-12-23-dev/T011/01/red.log)、[green.log](../../../../V-03/2026-12-23-dev/T011/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T011/01/inspect.log)、[verify.log](../../../../V-03/2026-12-23-dev/T011/01/verify.log)、[self-test.log](../../../../V-03/2026-12-23-dev/T011/01/self-test.log)、[git-state.txt](../../../../V-03/2026-12-23-dev/T011/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 公开头与头来源 | 安装的 `ibcs.h`（自动包含同目录 `ibcs_config.h`）与源码公开头逐字节一致；独立调用方头搜索仅安装前缀，不含源码树 `include/`/`src/` | 通过：两安装头与源码 SHA-256 相同（`headers_diff_exit=0`）；消费者编译命令仅 `-isystem <prefix>/include`；见 [inspect.log](../../../../V-03/2026-12-23-dev/T011/01/inspect.log) |
| 五函数准确类型与角色/状态码 | C11 以 `_Generic` 与函数指针 typedef、C++17 以 `std::is_same` 与函数指针 typedef 绑定 03 §1 的五函数签名；运行逐项比较四角色与九状态码 | 通过：`ibcs_consumer_c`、`ibcs_consumer_cpp` 编译（`-Wall -Wextra -Wpedantic -Werror`）并运行退出 0；含非法角色 `INVALID`、未连接 `call` `TIMEOUT`、流角色 `send`/`recv` `STATE` 与长度槽清零、关闭及空槽关闭断言；见 [green.log](../../../../V-03/2026-12-23-dev/T011/01/green.log) |
| 符号集合与可链接性 | 公开通信符号恰为 `ibcsOpenChannel`、`ibcsCloseChannel`、`ibcsCallChannel`、`ibcsSendMessage`、`ibcsRecvMessage`；缺符号、额外导出均失败；仅五个 C 定义为 `GLOBAL DEFAULT`，其余隐藏 | 通过：`nm -D --defined-only` 导出集合恰五符号（默认与覆盖安装库均 5），`readelf --dyn-syms` 五个 `GLOBAL DEFAULT FUNC`，`readelf -Ws` 内部 C++ 符号 `LOCAL`；负对照 A（缺 `ibcsRecvMessage`）与 B（多 `ibcsExtraExport`）均在导出断言失败；见 [red.log](../../../../V-03/2026-12-23-dev/T011/01/red.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T011/01/inspect.log) |
| 独立 C11/C++17 链接与安装包 | `IBCS::ibcs` 导出安装头与库路径；C11/C++17 最小调用方脱离源码树和依赖搜索路径链接安装库；缺库或库找错失败 | 通过：`-DIBCS_DIR=<prefix>/lib/cmake/IBCS` 配置构建成功，链接命令仅安装前缀 `lib/libibcs.so`；直接 `cc`/`c++` 链接安装库运行通过；`ldd` 解析 `<prefix>/lib/libibcs.so`；负对照 D（包指向构建树库）被链接命令检测检出；见 [green.log](../../../../V-03/2026-12-23-dev/T011/01/green.log)、[inspect.log](../../../../V-03/2026-12-23-dev/T011/01/inspect.log) |
| 四条主业务与双板 | 独立 C11/C++17 最小调用方走通单次视觉、持续结果、算法控制、主控供数四条业务并在双板核对 | 未在本项执行；本项仅覆盖安装头、五函数类型/角色/状态码与独立链接主机预验证；四条主业务留待 T025/T034 与双板任务；V-17 保持“未执行” |

## 结论

- 本证据只证明 V-17 中“仅安装公开头与动态库、五函数 C ABI 与导出白名单、C11/C++17 独立调用方准确类型绑定并链接安装库、角色/状态码核对”的主机预验证部分。
- V-17 要求的四条主业务走通、目标交叉链接与双板验证未在本项完成；`docs/requirements/03-verification.md` 中 V-17 保持“未执行”，未修改追溯矩阵，未执行双板验证。
