# T007 句柄开关与 ABI 保护 · V-08 证据

- 任务：T007（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `1ea755a4da1f93d66f2a34debaf45c705746b1bd`；工作区含本项改动未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 08:50–08:54）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `1ea755a`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀、依赖与源码文件 SHA-256
- [red.log](red.log)：实现前占位实现（`src/api.cpp` 两 C 入口与 `src/channel.cpp` 两个 M2 函数恒返回 `IBCS_IO`）运行 `check_case T007` 失败（`check_case_exit=8`，`Lifetime.*` 6 个 GTest 全部因行为断言失败，编译与链接正常）
- [green.log](green.log)：`configure_host build/host`、`check_case T007`（exit 0，`Lifetime.*` 6 个 GTest 通过）、`regress_host`（7/7 通过，exit 0）
- [exports-inspect.log](exports-inspect.log)：`libibcs.so` 仅导出 `ibcsOpenChannel`/`ibcsCloseChannel` 两个 C 符号（`nm -D --defined-only` 计数 2，`readelf --dyn-syms` 为两个 `GLOBAL DEFAULT FUNC`）；内部 C++ 符号仅存在于 `.symtab` 且为 `LOCAL`；`ibcs_core` 的 `openChannel`/`closeChannel` 为 `GLOBAL HIDDEN`；未实现三入口无定义；`NEEDED libzmq.so.5`；`ibcs_contract_tests` 仅含 `include/` 搜索路径，不含 `src/`；`src/channel.cpp` 与 `src/api.cpp` 均不包含 `<zmq.hpp>`
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（23 个 C/C++ 源文件静态规则/格式/编码规范机检、9 个设计文档代码块、CTest `T001`–`T007` 7 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA 与工作区状态

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 四角色合法开关 `Lifetime.OpenCloseAllRoles` | 每个角色在独立回环空闲端点上调用 `ibcsOpenChannel` 后立即 `ibcsCloseChannel`（绑定角色遇端口竞争时有限重试） | 打开返回 `IBCS_OK` 且句柄非空；关闭返回 `IBCS_OK` 且槽置空 | 通过；见 [green.log](green.log) |
| 已占用槽 `Lifetime.Occupied` | 先打开 `IBCS_RPC_CLIENT` 保存 `original`，再以 `&channel` 调用 `ibcsOpenChannel(&channel, IBCS_RPC_CLIENT, uri)`，随后关闭 | 第二次打开返回 `IBCS_INVALID` 且 `channel == original`；关闭返回 `IBCS_OK` 且 `channel == nullptr` | 通过；见 [green.log](green.log) |
| 外层空指针 `Lifetime.NullOuter` | `ibcsOpenChannel(nullptr, IBCS_RPC_CLIENT, uri)` 与 `ibcsCloseChannel(nullptr)` | 均返回 `IBCS_INVALID` | 通过；见 [green.log](green.log) |
| 空槽重复关闭 `Lifetime.EmptySlot` | `channel = nullptr` 时连续两次 `ibcsCloseChannel(&channel)` | 两次均返回 `IBCS_OK`，槽保持空 | 通过；见 [green.log](green.log) |
| 非法参数不改槽 `Lifetime.InvalidArguments` | 角色 `0`/`5`/`-1`；端点 `nullptr`、空串、`udp://127.0.0.1:1`、`TCP://127.0.0.1:1`、`tcp://127.0.0.1:1/extra` | 全部返回 `IBCS_INVALID`，空槽保持 `nullptr` | 通过；见 [green.log](green.log) |
| 绑定冲突隔离 `Lifetime.BindConflict` | 打开 `IBCS_RPC_SERVER` 占用回环端点 E；同端点再次以空槽打开（连续两次）；再以已占用槽打开；关闭原通道后重绑 E | 冲突打开返回 `IBCS_IO`、空槽保持空；第二次冲突仍为 `IBCS_IO`（证明原 socket 仍持有端点）；已占用槽返回 `IBCS_INVALID` 且原句柄不变；原通道关闭返回 `IBCS_OK` 并置空；释放后 E 可在有限等待内重绑成功 | 通过；见 [green.log](green.log) |
| 句柄内容与生命周期 | 源码检查 `src/channel.hpp`/`src/channel.cpp` | 全局 `struct IBCS_CHANNEL_T` 仅在库内定义，含端点副本、角色、阶段与唯一 `std::unique_ptr<IBCS_SOCKET_T>`；临时句柄成功后才写入 `*out`；`std::bad_alloc`→`NOMEM`、其余异常→`IO`；`closeChannel` 先保存 `closeNormal()` 结果再释放句柄并清槽；空槽 `OK` | 源码与 [exports-inspect.log](exports-inspect.log) 的隐藏符号一致；`NOMEM` 与关闭清理失败注入留待 T014 |
| M1 ABI 保护与导出 | `src/api.cpp`、`src/ibcs.map` 与 `libibcs.so` 检查 | 仅定义并默认可见 `ibcsOpenChannel`/`ibcsCloseChannel`；版本脚本白名单为五名、其余 `local: *;`；未实现三入口无桩；无 C++ 异常穿过 ABI；内部符号不泄漏 | 通过；`nm -D --defined-only` 仅 2 个 C 符号，`readelf --dyn-syms` 仅两个 `GLOBAL DEFAULT`，内部 C++ 符号为 `LOCAL`，未实现入口无定义；见 [exports-inspect.log](exports-inspect.log) |
| 公开消费与私有 core | `ibcs_contract_tests` 编译并运行 `lifetime.cpp`，链接 `ibcs` 与 GTest | 只经 `ibcs` PUBLIC include 获得 `include/`；不含 `src/` 路径；共享库解析到构建树 `libibcs.so` 与依赖前缀 `libzmq.so.5` | 编译命令仅 `-I.../include`（另 GTest 的 `-isystem .../include`），无 `-I.../src`；`ldd` 解析符合；见 [green.log](green.log)、[exports-inspect.log](exports-inspect.log) |
| 红灯（占位实现） | `api.cpp`/`channel.cpp` 占位函数恒返回 `IBCS_IO` | `Lifetime.*` 全部因预期行为缺失失败（非依赖/路径/框架错误） | `check_case_exit=8`，6 个 GTest 全部行为断言失败；见 [red.log](red.log) |
| 回归与验证入口 | `regress_host`、`./scripts/verify.sh`、`./scripts/verify.sh --self-test` | 退出码 0 | `regress_host` 7/7；`verify.sh` 退出码 0（23 个源码文件、7 个 CTest 全部执行）；自测 50 / 50；见 [green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log) |

## 结论

- T007 主机预验证通过：M2 提供全局句柄定义、端点副本、角色、阶段与唯一 socket，`openChannel` 成功才交付句柄且失败不改槽，`closeChannel` 保存 `closeNormal()` 结果后释放并清槽；M1 只定义 `ibcsOpenChannel`/`ibcsCloseChannel` 并显式默认可见，外层空指针与已占用槽返回 `INVALID`，空槽重复关闭返回 `OK`；共享库 `ibcs` 以默认隐藏与 `src/ibcs.map` 白名单仅导出这两个已实现 C 符号，公开头只经 `ibcs` PUBLIC include 传播而 `ibcs_core` 私有。
- 本证据仅覆盖 V-08/V-12/V-17 中 M2 句柄开关与 M1 open/close ABI 保护的主机预验证部分；`callChannel`/`sendMessage`/`recvMessage` 与对应三个 C 入口（T008/T009/T010）、实际收发、并发隔离（T017）、关闭与分配故障注入（T014）、安装与独立消费（T011/T025）及双板运行均未在本项执行。`docs/requirements/03-verification.md` 中 V-08、V-12、V-17 保持“未执行”，未修改追溯矩阵。
