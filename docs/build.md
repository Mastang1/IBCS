# IBCS · 验证与构建

2026-12-24 · B09 [RPC Server 回调](adr/0008-rpc-server.md) 使用 `libibcs_v3.so`，直接链接 `-libcs_v3`，CMake 目标仍是 `IBCS::ibcs`。请使用空安装前缀重编调用方。卡端 RPC 注册处理函数后异步启动，公开 send/recv 只供 Stream 使用。[接入指南](../sdk/docs/quick-start.md) · [接口与错误处理](../sdk/docs/api-reference.md)。主机结果不替代双板门禁。

## 使用 build.sh

在 Linux 或 WSL2 下使用 Bash、GNU coreutils、CMake 3.16+、Ninja、readelf 和支持 C11/C++17 的编译器。脚本从自身位置确定源码目录，用户指定的相对路径以调用者的当前目录为准。Yocto 镜像请直接走[独立 recipe](yocto.md)，由 BSP 提供编译环境。

~~~sh
# 本机精简安装
./scripts/build.sh

# 两种传参方式任选其一，BSP_TOOLCHAIN 指向已有的 CMake 文件
./scripts/build.sh --toolchain "${BSP_TOOLCHAIN:?}" --build-dir build/host-a53 \
    --install-dir build/sdk-host-a53 --jobs 8 --sdk

TOOLCHAIN_FILE="${BSP_TOOLCHAIN:?}" BUILD_DIR=build/host-a53 \
    INSTALL_DIR=build/sdk-host-a53 JOBS=8 ./scripts/build.sh --sdk
~~~

优先级为命令行、环境变量、[脚本顶部默认值](../scripts/build.sh)。不需要编辑根 CMake 工程。使用 `--help` 查询参数。

| 选项 | 环境变量 | 省略时的行为 |
|---|---|---|
| `--toolchain FILE` | `TOOLCHAIN_FILE` | 沿用 `CMAKE_TOOLCHAIN_FILE`，都为空时使用本机工具链 |
| `--build-dir DIR` | `BUILD_DIR` | 仓库下的 `build/native` 或 `build/target` |
| `--install-dir DIR` | `INSTALL_DIR` | 构建目录下的 `install` |
| `--build-type TYPE` | `BUILD_TYPE` | `Release` |
| `--deps-prefix DIR` | `IBCS_DEPS_PREFIX` | 从仓内归档构建 ZeroMQ 4.3.5 和 cppzmq 4.10.0 |
| `--jobs N`、`-j N` | `JOBS` | 沿用 `CMAKE_BUILD_PARALLEL_LEVEL`，默认 4，含依赖构建 |
| `--sdk` | 无 | 默认只安装库、头和 CMake 配置。加此项后补齐依赖运行库、许可、清单、手册和示例源码 |

脚本不清空旧文件。主控、TPU、不同 ABI 和不同安装类型请各用独立目录。构建树已缓存其他工具链路径时脚本退出 2。即使路径相同，工具链内容、sysroot 或编译器变化后也请新建目录。无效参数、缺失工具链、指定的依赖目录不存在都会失败，不会回退联网。精简安装由目标系统提供兼容的 `libzmq.so.5`。

若 BSP 仅提供交叉编译器和 sysroot，可在仓外准备文件。下例用于 AArch64 Linux，替换为 BSP 实际路径。若 SDK 随附环境初始化脚本，先按 BSP 说明加载。

~~~cmake
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_SYSROOT "/opt/bsp/sysroot")
set(CMAKE_C_COMPILER "/opt/bsp/bin/aarch64-linux-gnu-gcc")
set(CMAKE_CXX_COMPILER "/opt/bsp/bin/aarch64-linux-gnu-g++")
set(CMAKE_FIND_ROOT_PATH "${CMAKE_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
~~~

在主机上检查目标产物并单独编译 SDK 中的示例。交叉链接时用 `-rpath-link` 定位传递依赖，目标进程启动时仍须能找到运行库。

~~~sh
stage="$PWD/build/sdk-host-a53"
cat "$stage/manifest.txt"
readelf -h "$stage/lib/libibcs_v3.so" | grep Machine
cmake -S "$stage" -B build/board-examples -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="${BSP_TOOLCHAIN:?}" -DCMAKE_SKIP_RPATH=ON \
    -DCMAKE_EXE_LINKER_FLAGS="-Wl,-rpath-link,$stage/lib"
cmake --build build/board-examples
~~~

可执行文件在 `build/board-examples/`。目标板只部署与该 ABI 匹配的文件。若需要 tar.gz，沿用下文打包命令，将构建目录改为 `build/host-a53`。

## 从源码离线构建

[ADR-0009](adr/0009-private-sdk.md) 规定根工程只构建产品，独立 [tests](../tests/CMakeLists.txt) 工程负责测试。旧版构建树的 CMake 源目录不同，请选择新目录。编译产品只需根 CMakeLists.txt、include、src、cmake 和 [third_party](../third_party/README.md)。完整包额外需要 sdk 目录。WSL2 Ubuntu-22.04 示例使用预置的本地工具链。

~~~sh
unset HOST_DEPS CMAKE_PREFIX_PATH LD_LIBRARY_PATH
export CMAKE_BUILD_PARALLEL_LEVEL=4
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/release
cmake --install build/release --prefix "$PWD/build/minimal"
~~~

默认在每个构建目录的 `_deps/prefix` 准备本地依赖。精简安装只提供两份头文件、通信库和 CMake 配置，运行时另备匹配的 libzmq.so.5。内部源码嵌入用 `add_subdirectory` 与 `IBCS::ibcs`，只认专用的 `IBCS_DEPS_PREFIX` 或本地归档，不继承父工程通用包前缀，不注册安装或测试目标。

按[强制离线规则](conventions.md#offline)，每次变更提交前必须执行 `./scripts/verify.sh --offline`。额外需要 util-linux 的 unshare、iproute2 的 ip 以及创建用户和网络命名空间的权限。脚本只在新命名空间内启用 lo，检查没有默认路由，从空 HOME 和新临时目录运行完整验证、自测及 Release SDK 重定位。不会改变主机网络。无法隔离时返回失败。日常离线构建无需 unshare。详细范围见[测试说明](testing.md)。

## 生成 Linux 主机 SDK

在上面 Release 构建的基础上生成私有离线包。两种打包命令任选其一，第二条额外执行主机验证并保存经验证的同一份归档。

~~~sh
python3 scripts/package_sdk.py build/release build/ibcs-sdk.tar.gz
python3 -B tests/contract/sdk.py --build-dir build/release --save build/ibcs-sdk-linux-x86_64.tar.gz
~~~

脚本对全新前缀依次执行默认安装与 `--component SDK`。SDK 组件单独安装只补充文件。完整交付方式见[仓库入口](../README.md)。包内包含匹配的 libzmq.so.5、真实库文件、许可与来源说明、manifest.txt、四个示例和三份手册。用 Linux tar 解压以保留链接。IBCS 共享库通过相对自身的 `$ORIGIN` 路径加载同目录依赖。清除旧 LD_LIBRARY_PATH 并用 ldd 核对实际路径。应用接入见[快速接入](../sdk/docs/quick-start.md)。

## 目标板

构建机需要 readelf 或 llvm-readelf。默认使用仓内固定归档，构建依赖时记录 lib/ibcs-libzmq.sha256，后续配置对照实物复核。SDK 打包时再次核对配置时的摘要和安装后的文件。外部依赖前缀标为 external-prefix，提供方应附上该摘要文件（一行十六进制 SHA-256）、来源与许可记录。没有摘要时仅能核对 ELF、SONAME 和配置到安装期间的一致性。此时必须由集成方事先核实来源，不能按仓内固定提交交付。

主控与 TPU 各自使用匹配的 BSP 编译器、sysroot 和独立目录。目标程序不能在 x86_64 主机直接运行。若 BSP 已提供固定版本的目标依赖，可在配置产品时附加 `-DCMAKE_PREFIX_PATH="$TARGET_DEPS"`。使用绝对路径。下面的场景工程通过已安装的 SDK 构建，无需主机测试框架。

~~~sh
cmake -S . -B build/target -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="${BSP_TOOLCHAIN:?}"
cmake --build build/target
python3 scripts/package_sdk.py build/target build/target-sdk.tar.gz
mkdir -p build/board-stage
tar -C build/board-stage -xzf build/target-sdk.tar.gz
cmake -S tests/scenarios -B build/board-pair -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$BSP_TOOLCHAIN" -DIBCS_DIR="$PWD/build/board-stage/ibcs-sdk/lib/cmake/IBCS"
cmake --build build/board-pair
~~~

## 按需性能构建

在 WSL2 仓库根目录执行 `./scripts/verify.sh --perf quick`。独立 Release 树在 `build/performance/release`，默认从仓内源码构建，可用 HOST_DEPS 指定现成前缀。性能测量需 Git 元数据，自测可在源码包运行。Fast DDS 对照自动检测 /opt/ros/humble。更多命令、预检和退出码见[性能操作指南](performance.md)。

## 验证入口

在仓库根目录使用 Bash 运行提交门禁，内部依次运行普通验证、自测和 SDK 验收。

~~~sh
./scripts/verify.sh --offline
~~~

- 在仓库根目录用 Bash 执行；脚本按自身位置定位仓库根目录。
- 当前阶段执行：必需文档检查、AGENTS.md 行数检查、CLAUDE.md 与 Cursor 规则引用检查、实现计划对应的规格批准标记检查、设计文档元数据与职责边界检查、自写 C/C++ 源码基础静态规则与强制 clang-format 格式检查（发现源码时）、《辰至半导体嵌入式软件编程规范 V0.3》可机检规则检查（`scripts/check_coding_standard.py`）、设计文档 C/C++ 代码块格式与机检规则检查（`scripts/check_doc_code_format.py`）、需求追溯检查 `docs/requirements/check.py`，以及发现 `CMakeLists.txt` 时的主机构建与 CTest（见“主机构建与测试”）。
- 主机构建与测试：`verify.sh` 默认构建本地三方库，两个专项树共用默认树准备好的依赖。显式设置 `HOST_DEPS` 时只使用给定前缀。显式前缀中缺少 ZeroMQ/cppzmq/GTest 固定版本包配置，或缺少 `cmake`、`ctest`、`ninja` 时输出 `TOOL-MISSING` 并以退出码 2 结束。构建在 `build/verify-tests` 进行，依次核对 CTest 注册总数、实际执行数、通过数与跳过、禁用或未运行项；零用例、计数不符、任一失败或跳过均判失败（退出码 1）。T018 起若构建树声明场景目标（`build.ninja` 含 `ibcs_scenario_host`），则在运行 CTest 前显式构建 `ibcs_scenario_host` 与 `ibcs_scenario_card`。`verify.sh` 在默认树验证后由外层依次调度 `build/verify-tests-m38`（仅 `T013`）与 `build/verify-tests-ordered`（仅 `T023`，并显式构建场景目标），每棵树只允许注册并执行对应单例用例且拒绝跳过/禁用；脚本导出 `IBCS_VERIFY_ACTIVE=1`，若测试或子进程递归调用 `verify.sh` 则立即失败，CTest 内部不调用验证脚本。
- 离线门禁已包含以下自测，可在离线环境单独复查。

~~~sh
./scripts/verify.sh --self-test
~~~

## 依赖

- Bash、grep、awk、find：结构检查（运行验证所用工具不限定产品技术选型）。
- Python 3.9+ 标准库：运行 `docs/requirements/check.py` 与自测脚本 `scripts/selftest_verify.py`（自测要求 Python 3.8+）。Windows 也可用 `py -3` 单独调用 `check.py`；`verify.sh` 查找 `python3` 或 `python`。
- 产品采用 C ABI 与 C++17 实现，固定依赖见 [06 详细设计 §4](superpowers/specs/2026-12-22-ibcs-06-detailed-design.md)（2026-12-23 获批）：
  - cppzmq v4.10.0，提交 `c94c20743ed7d4aa37835a5c46567ab0790d4acc`（头文件 `zmq.hpp`）；
  - libzmq v4.3.5，提交 `622fc6dde99ee172ebaa9c8628d85a7a1995a21d`（共享库 `libzmq.so.5`）；
  - GoogleTest v1.14.0，提交 `f8d7d77c06936315286eb55f8de22cd23c188571`（仅主机测试）。
- Ubuntu 22.04 原生环境需要 CMake 3.16+、Ninja、GCC/G++（C11/C++17）、glibc 与标准 C++ 开发文件、binutils（nm、readelf）、ldd、tar、常规 Linux 工具和回环 TCP。性能自测使用 Python 3.10 与 g++。本工程验证使用 clang-format 14.0.6。离线主机可预置上述工具。
- 依赖来源、许可、升级及校验见 [third_party](../third_party/README.md)。T001 原外部前缀的记录仅用于历史对照。
- [产品依赖](../cmake/Dependencies.cmake)和[测试依赖](../tests/GTest.cmake)只从 `CMAKE_PREFIX_PATH` 给出的前缀查找 `ZeroMQ 4.3.5 EXACT CONFIG`、`cppzmq 4.10.0 EXACT CONFIG` 与主机测试用 `GTest 1.14.0 EXACT CONFIG`（`PATHS ... NO_DEFAULT_PATH`）；并核对包目录、头文件、共享库均在前缀内，libzmq SONAME 为 `libzmq.so.5`、ELF 架构与 `CMAKE_SYSTEM_PROCESSOR` 一致、cppzmq 传递链接 `libzmq`。系统 GTest 1.11.0-3 与其他系统包不会被选用。
- 编译期配置覆盖（[06 §3.4](superpowers/specs/2026-12-22-ibcs-06-detailed-design.md)）：CMake 缓存变量 `IBCS_MAX_MESSAGE_BYTES`、`IBCS_SNDHWM`、`IBCS_RCVHWM`、`IBCS_DEFAULT_TIMEOUT_MS`、`IBCS_RESULT_PREFER_LATEST` 默认空串（使用 `ibcs_config.h` 默认值）；非空字符串按原值收集为 `IBCS_CONFIG_DEFINITIONS`，显式 `0` 不算空值。T002 的覆盖编译单元目标使用该定义；T003 起 `ibcs_core` 以 PRIVATE 接收该定义；T007 起共享库 `ibcs` 以 PUBLIC 接收该定义并向消费方传播，直接链接 core 的内部单测使用一致定义。非法值由 `ibcs_config.h` 的预处理与静态断言拒绝构建。
- clang-format（强制格式检查工具，本环境版本 14.0.6 安装于 `~/.local/bin/clang-format`）：`verify.sh` 依次取 `CLANG_FORMAT` 环境变量指定的可执行文件、PATH 中的 `clang-format`、`$HOME/.local/bin/clang-format`，均不可用时输出 `TOOL-MISSING` 并以退出码 2 结束。仓库根 `.clang-format` 按《辰至半导体嵌入式软件编程规范 V0.3》配置（4 空格缩进、80 列、Allman 大括号、禁止 TAB），是自写 C/C++ 源文件与设计文档 C/C++ 代码块的唯一风格来源；源码不合规输出 `FAIL: 源码格式不符合 .clang-format`，用 `clang-format -i <file>` 修正。`scripts/check_coding_standard.py` 对自写源码检查行宽不超过 80、禁止直接调用 `printf`/`assert`、禁止 `union`、C 文件禁止 `//` 注释；`scripts/check_doc_code_format.py` 对设计文档代码块执行同样的格式与机检规则。公开头 `ibcs.h`、`ibcs_config.h` 须与设计文档对应代码块逐字一致，调整格式时同步更新。

## 复用现成依赖

显式传递 `-DCMAKE_PREFIX_PATH=/绝对路径` 可复用已安装的固定版本依赖。验证脚本接受 `HOST_DEPS`，仅在需要覆盖时设置。显式指定空目录、错误版本或架构时拒绝配置。恢复仓内构建请取消 `HOST_DEPS`，直接调用 CMake 时改用新目录或传 `-DCMAKE_PREFIX_PATH=` 清空缓存值。交叉编译仍需 BSP 工具链及相应 sysroot，使用独立构建树和匹配的目标依赖，见 [06 §3.5](superpowers/specs/2026-12-22-ibcs-06-detailed-design.md)。

## 主机构建与测试

在 WSL 仓库根目录执行。`configure_host`、`check_case`、`regress_host` 与实施计划执行约定一致：

~~~sh
unset HOST_DEPS
configure_host() {
  cmake -S tests -B "$1" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_PREFIX_PATH="${HOST_DEPS:-}" "${@:2}"
}
configure_host build/tests
check_case() (
  set -eu
  tree=${2:-build/tests}
  cmake --build "$tree"
  cd "$tree"
  ctest -N -R "^$1$" | grep -Eq 'Total Tests: 1$'
  ctest -V -R "^$1$" --output-on-failure
)
check_case T001
regress_host() (
  set -eu
  cmake --build build/tests
  cd build/tests
  ctest -N
  ctest --output-on-failure
)
regress_host
~~~

独立测试工程自动构建场景程序。可用下列命令显式构建并单独调试场景。M=38 专项树不含场景目标。

~~~sh
build_pair() {
  cmake --build "$1" --target ibcs_scenario_host ibcs_scenario_card
}
pair() {
  build_pair "${2:-build/tests}" &&
    python3 tests/support/run_pair.py --bin-dir "${2:-build/tests}" --case "$1"
}
build_pair build/tests
pair loop
pair S01
pair S02
pair S03
pair S04
pair S05
pair S06
pair S07
pair S08
~~~

`run_pair.py --artifacts-dir DIR` 可保留本次运行的负载文件、双端事件与子进程日志用于留证；缺省在临时目录运行并在结束后清理，超时会回收其启动的子进程。`--case` 可重复给出多个场景（CTest `T020` 以 `--case S03 --case S06` 一次运行两项，CTest `T021` 以 `--case S02 --case S05` 一次运行两项）。`S08` 由驱动分为 `execute` 与 `silent` 两相位，每相位创建独立 PROFILE 与子目录，驱动等待卡端 X 退出后以实例 Y 重启并重写 PROFILE 的 `instance`，保留双端事件、日志与 `pair.log`（含重启、发现、恢复三时刻）。

T023 的默认树与顺序策略树分别配置、显式构建各自场景目标并运行同名 CTest `T023`，不能共用缓存或二进制；顺序树只注册并执行策略用例：

~~~sh
build_pair build/tests
check_case T023
pair S07
configure_host build/tests-ordered -DIBCS_RESULT_PREFER_LATEST=0
build_pair build/tests-ordered
check_case T023 build/tests-ordered
pair S07 build/tests-ordered
~~~

T013 的最小限额树由外层单独配置、构建和运行，只包含边界例（`ibcs`、`ibcs_core`、`ibcs_peer`、`ibcs_integration_tests` 与 CTest `T013`），CTest 内部不递归调用构建或验证脚本：

~~~sh
configure_host build/tests-m38 -DIBCS_MAX_MESSAGE_BYTES=38
check_case T013 build/tests-m38
~~~

独立测试工程共注册 32 项，包括 `T304`、`T401`、`T401Stop`、 `T001`、`T002`、`T003`、`T004`、`T005`、`T006`、`T007`、`T008`、`T009`、`T010`、`T103`、`T105`、`T011`、`T012`、`T013`、`T014`、`T015`、`T016`、`T017`、`T018`、`T019`、`T020`、`T021`、`T022`、`T023`、`T024`、`T025`、`T106`、`T107`：

- `T001`：`tests/contract/deps.py` 正反配置检查加 `ibcs_peer` 探针（`tests/tools/peer.cpp` 无参数入口经 cppzmq PUSH/PULL 在本地 TCP 传送 `41 00 42`）。
- `T002`：`tests/contract/config.py` 驱动 C11/C++17 默认值、边界覆盖矩阵（首次包含前定义与命令行 `-D`）、合法表达式、非法域与特殊输入拒绝、缺失头文件负例，并以覆盖缓存变量配置独立构建运行专用编译单元 `tests/unit/config.cpp` 的 `Config.ZeroOverride` GTest；另以仅显式 `IBCS_DEFAULT_TIMEOUT_MS=0` 的独立 CMake 构建核对缓存保留、6 个产品编译单元定义传播、策略未被误改且不误建双零覆盖目标（`Config.TimeoutZero`）（`ibcs_config_override_tests` 仅在 `-DIBCS_RESULT_PREFER_LATEST=0 -DIBCS_DEFAULT_TIMEOUT_MS=0` 的覆盖构建中定义）。
- `T003`：`ibcs_unit_tests`（`tests/unit/endpoint.cpp`）运行 `IBCS_ENDPOINT_T.*` GTest：规范 IPv4 端点复制到独立固定缓冲，篡改输入后副本不变，失败逐字节比对输出不变；表驱动拒绝空串、通配、主机名、IPv6、首段 0/224、段值 256、端口 0/080/65536、超长/未终止及前后缀异常；接受回环与边界正例。
- `T004`：`ibcs_unit_tests`（`tests/unit/deadline.cpp`）运行 `IBCS_DEADLINE_T.*` GTest：固定起点下 1 ns 余量向上取整为 1 ms、恰好到期为 0，多次分片与中断共享同一截止点，显式 0 预算与正预算已耗尽的区分，`UINT64_MAX−5` 起点的饱和加法、`INT32_MAX` 截断与 `steady_clock` 纳秒换算。
- `T005`：`ibcs_unit_tests`（`tests/unit/context.cpp`）运行 `Context.*` GTest：独立进程内两线程经屏障并发首次调用 `getContext` 返回同一稳定引用（`Context.FirstUse`）；不同线程各自打开测试 socket、关闭其一后引用仍稳定且两个 socket 句柄不同（`Context.IndependentSockets`）。
- `T006`：`ibcs_unit_tests`（`tests/unit/socket_open.cpp`、`tests/support/ports.hpp`/`ports.cpp`）运行 `SocketOpen.*` GTest：RPC_SERVER/STREAM_TX 绑定且同地址有意重复绑定返回 `IO`、输出为空、首个 socket 可关闭并在释放后重绑（`SocketOpen.Rollback`、`SocketOpen.BindRoles`）；RPC_CLIENT/STREAM_RX 无对端离线打开且不占用端口（`SocketOpen.ConnectRoles`）；互补角色同端点配对（`SocketOpen.RolePairs`）；原始 socket 占用端口导致绑定失败后无残留（`SocketOpen.FailureRollback`）；析构、`closeFailure`、`closeNormal` 释放端点（`SocketOpen.CloseCleanup`）；无效角色拒绝（`SocketOpen.InvalidRole`）；端口辅助由 OS 分配回环空闲端口，竞争 `IO` 时有限重选并在 `NOMEM` 停止（`SocketOpen.PortReselect`）。
- `T007`：`ibcs_contract_tests`（`tests/contract/lifetime.cpp`，仅经 `ibcs` 的 PUBLIC include 使用公开头 `ibcs.h` 并链接共享库 `libibcs_v3.so`，不暴露 `src/` 与 `ibcs_core`）运行 `Lifetime.*` GTest：四角色合法打开与关闭；已占用槽返回 `INVALID`、原句柄不变且随后可关闭置空（`Lifetime.Occupied`）；外层空指针 `INVALID`；空槽重复关闭 `OK`；非法角色、空端点与错误前缀返回 `INVALID` 且不改槽；绑定冲突返回 `IO`、空槽不变、原通道在关闭前保持绑定并可在关闭后重绑（`Lifetime.BindConflict`）。
- `T008`：`ibcs_contract_tests`（`tests/contract/stream.cpp`，与 `lifetime.cpp` 同一消费边界，仅公开头与共享库 `ibcs`）运行 `Stream.*` GTest：配对 `STREAM_TX`/`STREAM_RX` 空消息（`Stream.Empty`）；未连接立即发送与短正预算超时且随后同一句柄可用（`Stream.UnconnectedSend`）；无消息立即接收超时为长度零且缓冲区不变，再传 `41 00 FF 42`（`Stream.ImmediateRecvThenPayload`）；零长、单字节、内嵌零与 256 字节载荷往返及哨兵不变（`Stream.PayloadLengths`）；容量小 1 与零容量 `TOO_SMALL` 报告所需长度、数据不变、整条已消费且后续接收正常（`Stream.TooSmallConsumes`）；流方向、空参数、`M+1` 本地 `LIMIT`、RPC 客户端与服务端的直接收发均为 `STATE`（`Stream.DirectionAndLimits`）；两个独占线程经条件变量就绪同步完成空接收检查后顺序收发零长与内嵌零载荷，无固定睡眠（`Stream.ThreadedExchange`）。
- T009 通过公开库回调服务检查 RPC 二进制、空帧、应答容量、迟到隔离和未连接超时。
- T010 以 Arguments.* 检查参数优先级、角色、消息上限、描述符复用和客户端恢复。Server 直接调用 send/recv 返回 STATE。
- `T011`：`tests/contract/install.py` 向全新临时前缀执行 `cmake --install`，检查前缀仅含 `include/ibcs.h`、`include/ibcs_config.h`、`lib/libibcs_v3.so` 与 `lib/cmake/IBCS/` 包配置（无内部头、`ibcs_core`、shim 或 GTest），核对公开头与源码一致；`Install.Exports` 以 `nm -D --defined-only` 断言导出集合恰为七个公开符号，`readelf --dyn-syms`/`-Ws`/`-d` 核对七个 `GLOBAL DEFAULT FUNC`、内部 C++ 符号为 `LOCAL`、`NEEDED` 含 `libzmq.so.5` 且无源码/构建树 RPATH；清空源码树与依赖搜索环境后以 `-DIBCS_DIR=<prefix>/lib/cmake/IBCS` 配置 `tests/contract/consumer`（C11 `main.c`、C++17 `main.cpp`），检查编译头搜索仅安装前缀、编译/链接命令不含源码/构建目录且链接安装库，运行消费方校验七函数精确类型绑定、角色与状态码以及 `ldd`/`readelf` 仅加载安装前缀库和依赖前缀 `libzmq.so.5`；另建显式覆盖构建（M=8388608、SNDHWM=2、RCVHWM=3、默认超时=0、择新=0）验证 `ibcs_core` PRIVATE 与 `ibcs` PUBLIC 定义传播到八个产品编译单元、`IBCSTargets.cmake` 与消费方编译命令，并直接以 `cc`/`c++` 链接安装库显式传入匹配宏运行通过。
- `T012`：`ibcs_peer` 改为 `tests/tools/peer.cpp`（不链接 `ibcs`，无参数保留 T001 探针；带参数 `ROLE ENDPOINT MODE` 为独立 cppzmq 对端，`ROLE` 为 `req`/`rep`/`push`/`pull`，`MODE` 为 `echo`/`capture`/`inject`，`rep`/`push` 绑定、`req`/`pull` 连接，stdin 传长度前缀测试向量、stdout 传长度、MORE 与载荷观察记录）；`ibcs_integration_tests`（`tests/integration/wire.cpp`、`tests/support/peer_process.hpp`/`peer_process.cpp`，仅经公开头链接 `ibcs` 与 `GTest::gtest_main`，不链接 `ibcs_core`/`cppzmq`）运行 `Wire.*` GTest：`Wire.NoEnvelope`（IBCS RPC_CLIENT 对 peer `rep echo`）、`Wire.RpcInjectedReply`（peer `rep inject` 返回独立字节）、`Wire.RpcServerWithPeerClient`（peer `req inject` 对 IBCS RPC_SERVER）、`Wire.StreamTxWithPeerPull`（IBCS STREAM_TX 对 peer `pull capture`）与 `Wire.StreamRxWithPeerPush`（peer `push inject` 对 IBCS STREAM_RX），逐向量核对 0、1、255、256、300 字节及含 `00` 向量的长度、内容与 MORE，且断言独立对端返回值多一字节时被拒绝。
- `T013` 通过独立 cppzmq 对端检查多段、未完整帧、零长、M、M+1 和短输出区。RPC Server 不向处理函数交付非法多段，失败从 Close 报告。最小配置另跑 M=38。
- T014 默认树通过 LD_PRELOAD 注入打开、收发、重建及关闭故障。卡端先预热回调并在工作线程注入下次接收 ENOMEM 或 EFAULT，自动发送注入耗尽预算的 EAGAIN 或立即 EFAULT。首个失败由 Close 报告。
- `T015`：默认树 CTest 同样以 `cmake -E env LD_PRELOAD=<build>/libibcs_fault_shim.so ibcs_integration_tests --gtest_filter=Budget.*` 运行 `Budget.*` GTest（最小限额树不构建 shim、budget 用例且不注册），`ibcs_fault_shim` 扩展拦截 `zmq_poll`/`zmq_connect`、按规则模式注入 EINTR/提前返回 0/虚假就绪并可配置延迟，同时记录调用事件（单调时间戳、符号、序号、socket、poll 超时/事件掩码、返回值与是否注入）。8 个用例：`Budget.Offline` 先向离线端点发 A 耗尽 100 ms 预算返回 `TIMEOUT`（无接收尝试与重建），启动 REP 后同一句柄发 B 成功、仅 B 被对端收到且回复等于 `id_b`，并核对 REQ 的 `ZMQ_IMMEDIATE=1` 设置在 `zmq_connect` 之前；`Budget.Eintr` 注入 poll EINTR 于 70 ms 后返回并确认命中，第二次等待仅约 30 ms 且显式时钟截止检查不越界；`Budget.EarlyZero` 注入 poll 于 70 ms 后提前返回 0，第二次等待只用剩余约 30 ms 而非提前超时或重置预算；`Budget.Spurious` 注入 poll 虚假就绪，接收重试后仍在原预算耗尽才 `TIMEOUT`；`Budget.Split` 注入一次延迟 70 ms 的发送 EAGAIN，发送阶段用去约 70 ms 后接收只使用剩余约 30 ms，总耗时约 100 ms 且对端收到请求；`Budget.SendThenNoReply` 发送成功后无回复只用剩余预算等待；`Budget.ZeroAndOne` 覆盖离线 0 ms（无 poll、无接收尝试）、离线 1 ms（向上取整为 1 ms poll）与已连接 0 ms 已提交超时后旧 REQ 隔离并由下次调用重建；`Budget.LongSlice` 在 300 ms 预算中以 250 ms 长分片核对显式时钟算术并记录真实耗时调度偏差。CTest `T015` 以 `FAIL_REGULAR_EXPRESSION` 拒绝零匹配、跳过或禁用输出。
- `T016`：默认树 CTest 以 `cmake -E env LD_PRELOAD=<shim>` 运行 `tests/integration/rebuild.cpp` 的 4 个 `Rebuild.*` GTest（`tests/support/delay_peer.hpp`/`delay_peer.cpp` 为测试内置双连接 ZMTP 时序夹具，仅用于 S03/S06 故障实验，不作直连证据；最小限额树不编译且不注册）：`Rebuild.LateA` 在握手后缓冲 A 完整请求，A 提交后超时并由原句柄重建新 REQ 发起查询 B，断言 `reply_b==id_b`、无 A 请求交付、A 未执行且 `a_pending_after_idle` 保留未决标志，B 空闲回复后才放行 A，`executions_a==1` 且 A 旧连接回复尝试丢弃、A 未被重发（同一夹具事件顺序记录 handshake/buffered/B request+reply/A request+execute+reply）；`Rebuild.LateReply` 让对端执行 A 后等待旧连接断开再释放延迟回复并回到待收，随后 B 只收到自身回复、事件顺序为 A execute→old closed→reply A→await receive→B request→B reply；`Rebuild.Fault` 对重建时的 `zmq_socket` 单独注入 `ENOMEM`/`EFAULT`，断言分别返回 `NOMEM`/`IO`、命中 1 次且命中记录匹配、无 B 发送/提交、A 未重发且无额外对端观察、未决标志保留、随后仅可关闭（再次调用 `STATE`、关闭 `OK`）；`Rebuild.Budget` 对重建 `zmq_socket` 注入一次 200 ms 延迟直通，在 500 ms 单预算下核对 B 已提交但接收等待只余约 300 ms（显式截止点算术与真实耗时均在预算内），证明重建计入 B 预算。CTest `T016` 以 `FAIL_REGULAR_EXPRESSION` 拒绝零匹配、跳过或禁用输出。
- T017 核对六个应用线程和两个独立 RPC 工作线程，关闭重开时其他通道继续工作。
- `T018`：默认树 CTest 直接调用 `tests/support/run_pair.py --bin-dir <build> --case loop --protocol-binary <ibcs_unit_tests>`（最小限额树不声明场景目标且不注册）；驱动先运行 `tests/unit/wire.cpp` 的 `Fixture.Decode` GTest 并核对执行 1 个、通过 1 个、退出 0，再分配三个互异回环端口（同时绑定分配，竞争重选上限 32 次）、创建含 `case`/`source`/`count`/`input_bytes`/`output_bytes`/`interval_ms`/`processing_ms`/`pause_at`/`payload_hex` 与共享 `vector_hex` 的 PROFILE，启动 `ibcs_scenario_card`（绑定 JOB、写就绪标记并打印 ready）后启动 `ibcs_scenario_host`（仅按需打开 JOB RPC 客户端），核对两个独立 PID、退出码、卡端就绪先于主控、双端独立 JSON Lines 事件文件（操作、实例、批次、序号、长度、状态、本地单调时间及帧/载荷十六进制，时间单调）与清理；`wire.{hpp,cpp}` 固定 46 字节网络序头（kind/status 两个 u8、op/instance/run/source/seq 五个 u64、data_len 一个 u32 后接数据，`data_len` 等于剩余量且 API 实参含头），`Fixture.Decode` 覆盖含 `00` 向量往返、伪造 `data_len` 大 1、截短头、截短体/尾随字节及 `0xFFFFFFFF`/回绕维度拒绝，场景配置按 `IBCS_MAX_MESSAGE_BYTES` 校验可容纳完整帧；`loop` 由两端对同一组六条向量（合法含 `00`、长度大 1、截短头、`0xFFFFFFFF`、回绕维度、截短体）各自 `decode` 并写一致判定，再经公开 C ABI 传输一条合法 Event（整帧 50 字节、载荷 `41 00 FF 42`），核对双端帧十六进制逐字节相同、固定字段与载荷回显、进程独立退出；临时副本负对照覆盖缺失解码行为、移除长度校验、错误字节序、卡端判定不一致与卡端挂起超时回收，均被对应断言检出，产品源码未修改。
- `T019`：默认树 CTest 直接调用 `tests/support/run_pair.py --bin-dir <build> --case S01`（最小限额树不声明场景目标且不注册）；`tests/scenarios/locate.{hpp,cpp}` 定义 S01 测试业务载荷（12 字节请求、48+8×目标数应答、48 字节观测、28 字节触发、80+8×目标数决策）、共享卡端采集时钟与可靠触发标记，`host.cpp`/`card.cpp` 扩展 `S01` 分支；`pair S01` 共 13 步：A 注入触发后合格流帧（缓存帧 81 捕获 tick 10，推理延迟到触发 tick 之后完成）选 82 得目标 `[201,202]` 而非 81，B 触发新采 83（标记等于 B 操作号）得成功空集合且不沿用 A 位姿，`stale_only`（仅触发前缓存）为 `UNAVAILABLE`，`no_qualified` 为 `UNAVAILABLE`；另核对工件切换（请求工件 2、决策前切到 3、回复工件 2 被拒）、模型未就绪与推理失败均 `call` 状态 `OK` 且清空旧位姿；允许历史观测的 `ALLOW_HISTORY` 分支仅在 `validForHistory` 有效域内接受缓存 81，单列为 V-23 候选对照（不推定 R-30 已批准）；临时副本基线通过，负对照 `arrival_only`（仅按到达次序/忽略触发边界误收 81）、`reuse_old_pose`（失败/空集合沿用旧位姿）与 `ignore_artifact_switch`（跳过工件切换校验）构建成功且 `check_case T019` 退出 8，均被对应断言检出，产品源码未修改。
- `T020`：默认树 CTest 直接调用 `tests/support/run_pair.py --bin-dir <build> --case S03 --case S06`（最小限额树不声明场景目标且不注册）；`tests/scenarios/control.{hpp,cpp}` 定义 S03/S06 控制业务载荷（12 字节请求、48 字节应答、104 字节主机决策、56 字节卡端服务快照）、S03 29 步脚本（26 次线上请求、3 次本地受阻冲突）与 S06 两阶段子例，`host.cpp`/`card.cpp` 扩展 `S03`/`S06` 分支，`delay_peer.{hpp,cpp}` 增加固定回环端口监听与业务应答钩子以复用 T016 双连接延迟逻辑。`Control.Pending` 断言 `accepted != running` 且 `pending_a and conflicting_starts == 0`：S03 先受理 START A（`ACCEPTED/STARTING`、`accepted=1`、`running=0`）后在待生效时令 QUERY 返回空闲采样，主控保留未决操作并本地阻止冲突 START（`conflicting_starts=0`、`auto_retries=0`），如实记录卡端真状态（待激活 Starting）与旧批次观测；另覆盖立即成功、未就绪拒绝（`call` 仍 `OK`、业务 `REJECTED`）、不可抢占停止中（STOP `ACCEPTED/STOPPING`、停止中 QUERY、STOP 完成后 IDLE、旧批次 7 观测拒绝进入批次 8）及执行后回包超时（卡端执行 run 9、门控后迟到回复，主控超时记未知且不声明失败，随后 QUERY 确认 run 9）。`S06` 延迟请求到达子例中 peer 缓冲 A、B QUERY 返回空闲，主控保留未决并阻止冲突，放行后 A 执行且 B 不串收；旧连接断开后延迟回复子例按 execute→oldClosed→replyA→awaitReceive→B request→B reply 顺序验证旧回复不进入重建连接上的 B，旧连接写失败，A 仅执行一次。临时副本基线通过，六类负对照（空闲清除 pending/放行冲突、超时直接声明失败、旧回复串入 B、自动重发 A、受理当运行、旧批次观测进入下一批）构建成功且 `check_case T020` 退出 8，均被对应断言检出，产品源码未修改。
- `T021`：默认树 CTest 直接调用 `tests/support/run_pair.py --bin-dir <build> --case S02 --case S05`（最小限额树不声明场景目标且不注册）；`tests/scenarios/result.{hpp,cpp}` 定义 S02/S05 观测业务载荷（版本/标志/保留/目标数 8 字节头后接网络序目标列表）、控制请求 12 字节、应答 40 字节、S05 查询决策 64 字节与主机汇总 168 字节，以及双本地观察者与事件记录；`host.cpp`/`card.cpp` 扩展 `S02`/`S05` 分支。S02 主控先打开 RESULT 再打开 CTRL 并发 START，卡端先发送启动前旧批次观测（主控以无生效批次拒绝），START 生效后依次发送 2、0、0、3 个正常目标（两次成功空集合序号 101、102 不同且严格递增）、一次业务失败（`Event.status=1`，不得当作成功空帧）、一次错误来源观测、一次接收超时（120 ms 单预算返回 `TIMEOUT`，卡端无心跳帧）、STOP 前本地撤销批次资格后卡端发送的停止后旧批次观测，以及新批次 START 后切换期间的旧批次观测与新批次 2、0 目标；主控按实例、批次、来源、来源序号与业务状态校验，合格结果分发给两个本地观察者，无逐帧请求；`Result.Empty` 断言 `counts == [2,0,0,3]`、`seq[1] != seq[2]` 且 `stale_deliveries == 0`。S05 由控制线程与结果接收线程分别独占 CTRL 与 RESULT 句柄并在事件中记录所有者线程标识，结果线程在采信 2 条批次一观测后置退出标志并由所有者关闭 RESULT，控制线程在关闭窗口内持续 QUERY 至少 3 次并记录回复，随后结果线程重新打开 RESULT 继续接收、核对批次后恢复，批次切换前撤销原批次资格并拒绝旧批次观测，两个通道所有者互异且只关闭自身句柄。临时副本基线通过，八类负对照（失败伪造成功空帧、复用序号、超时伪造空帧、过期批次仍分发、START 生效前采信、忽略来源校验、先打开 CTRL 后打开 RESULT、S05 跳过关闭窗口查询等待）构建成功且 `check_case T021` 退出 8，均被对应断言检出，产品源码未修改。
- T022 使用 S04 传递二进制，卡端回调检查业务缓冲边界，主控核对应答容量与哨兵。
- `T023`：默认树 CTest 直接调用 `tests/support/run_pair.py --bin-dir <build> --case S07`（最小限额树不声明场景目标且不注册；`build/tests-ordered` 顺序树只注册并执行 `T023`）；`tests/scenarios/result.{hpp,cpp}` 的 S07 夹具在公开 C ABI 上实现慢消费策略：同一批次先产生 1 至 5 条小观测，再按序号把载荷从 256 KiB 升级到 512 KiB、1 MiB、2 MiB、3 MiB 形成有限持续压力，直到卡端 `ibcsSend` 返回 `TIMEOUT` 取得背压证据（未触发则写失败标记且不宣称通过）；卡端 RESULT 与 CTRL 分属两个所有者线程，主控 RESULT 与 CTRL 分属两个所有者线程。主控先暂停消费并写 `pause`，控制线程每 2 ms 并行 QUERY 并记录回复延迟；卡端取得背压后写 `.s07.pressure`，默认配置（`IBCS_RESULT_PREFER_LATEST=1`）只覆盖尚未提交的待发旧值（`overwrite` 旧序号无发送成功记录）并由主控按至多 4 条/轮清理积压，轮内只采信最新有效观测（`supersede` 旧观测并记录缺口 `gap_delta`），旧结果不回写当前状态；顺序配置（`=0`）不覆盖、暂停上游、超时后重试同一序号同一帧，并在 CTRL 回复中显式反馈背压/过载/暂停/重试计数，主控逐条核对连续 1..25 且缺口上报。两种配置恢复前均等待压力标记与 CTRL 反馈可见，恢复后 `accepted_seq == sorted(set(accepted_seq))`、`rpc_missing == 0`，记录等待、到达间隔（不虚构跨板帧龄）、CTRL 延迟与双端 VmHWM 内存峰值；`tests/support/run_pair.py` 从构建 `CMakeCache.txt` 核对编译策略，并验证策略记录、标记、RPC 关联、默认每轮最新选择/最终最新状态、顺序连续无跳过、过载/重试/覆盖归属、背压证据、资源记录与 `SlowConsumer.Order` 断言；默认树与 `build/tests-ordered` 分别显式构建场景目标且不共用缓存或二进制；临时副本负对照覆盖 `latest_pick_oldest`、`old_result_rewrites_state`、`ordered_reuse_duplicate`、`ordered_silent_drop_no_overload`、`no_pressure_claim`、`rpc_missing_reply`、`cross_batch_mix` 与 `timeout_zero_dropped`，均构建成功且对应 `check_case` 退出 8、由断言检出，产品源码未修改。
- `T024`：默认树 CTest 直接调用 `tests/support/run_pair.py --bin-dir <build> --case S08`（最小限额树不声明场景目标且不注册；`build/tests-ordered` 顺序树只注册并执行 `T023`）；`tests/scenarios/control.{hpp,cpp}` 定义 S08 12 字节控制请求、48 字节应答与主机状态机，`tests/scenarios/result.{hpp,cpp}` 定义 S08 72 字节记录、18 字段主机汇总、观测窗口资格与双端脚本，`tests/scenarios/wire.{hpp,cpp}` 支持可选 `instance=` PROFILE 键，`host.cpp`/`card.cpp` 扩展 `S08` 分支。`pair S08` 分 `execute` 与 `silent` 两相位：X=`0x58303031`、Y=`0x59303032` 为两个不同整型实例代号（符号标签 X/Y），复用 run 7 与 seq 7。`execute` 相位卡端 X 接收 START 后执行 `RUNNING/7/70`、发送旧 X/7 seq 7 观测并在回复前关闭退出；主控 START 超时结束等待并记录发现、撤销旧资格、保留旧操作结果未知；驱动以 Y 重启卡端后主控 QUERY 依次得到 Y 未就绪（先拒绝采信）、空闲（保留未决与未知、不自动发出冲突 START 并记录 guard）、run 8 批次不符、owner 99 归属不符与 Y/7/70 核验恢复，恢复后先采信 `Y/7` seq 7 与 seq 8 并拒绝注入旧 X/7 seq 7。`silent` 相位主控先确认 X/7 并采信 seq 5、6，卡端 X 在无控制操作时等待标记后静默退出，驱动以 Y 重启；卡端 Y 先注入旧 X/7 seq 7（在发现前窗口单列采信，时间位于重启后、发现前），再发送未知实例 Y/7 seq 7 触发发现并撤销旧资格；QUERY 未就绪先拒绝，Y/7/70 核验恢复后采信 Y/7 seq 7、seq 8 并拒绝旧 X/7。驱动核对双端事件、`Restart.Timeline`（`x_exit<=restart<=y_ready` 且 `restart<discover<recover<first_accept`，同主机单调时钟不虚构跨板帧龄）、`Restart.Instance` 断言 `all(e.instance == "Y" for e in accepted_after_recovery)` 与 `replay_count == 0`、恢复前零采信、发现前窗口单列与主机汇总（execute 保留 `old_operation_unknown=1`）；初始红灯（占位夹具仅写 decode/ready，`check_case T024` 退出 8 且由 `Restart.Instance: no valid Y sample accepted after recovery` 等断言检出）与临时副本九类负对照（`accept_old_x_after_discovery`、`accept_before_recovery`、`recovery_at_discovery`、`auto_replay_start`、`accept_not_ready`、`silent_skip_discovery_wait`、`pre_discovery_as_post_recovery`、`clear_old_unknown_on_recovery`、`skip_batch_owner_verify`）均构建成功且 `check_case T024` 退出 8、由对应断言检出，产品源码未修改。
- `T025`：默认树 CTest 直接调用 `tests/contract/install.py --t025`（最小限额树与顺序策略树不注册）；消费方 `main.c`/`main.cpp` 无参数模式保留 T011 七函数类型绑定与入口状态检查，带 `CASE CTRL JOB RESULT PROFILE` 时分别以 C11/C++17 独立主控最小客户端经 T018 46 字节测试协议驱动 `ibcs_scenario_card`：主控按合法角色调用 open、call、recv、close（S01 13 次 call、S02 先开 RESULT 后 CTRL 并 4 次 call/12 次 recv/2 次 close、S03 26 次 call 含 120 ms 执行后回包超时与 `.gate.timeout` 门控、S04 20 步含本地 `IBCS_MAX_MESSAGE_BYTES+1` `LIMIT`、反转 `42 FF 00 41` 与逆序循环长度校验），另以 `local` 本地配对 STREAM_TX（bind 服务端）/STREAM_RX 执行一次合法 send/recv（主控请求句柄不发送）；每种语言各链接全部七函数（`nm -D --undefined-only` 恰含五公开符号）。`install.py --t025` 在默认与覆盖（M=8388608、SNDHWM=2、RCVHWM=3、默认超时=0、择新=0）干净安装树构建消费方，复用布局/导出/库/RPATH/头来源/宏传播检查，核对运行时 `CONSUMER_CONFIG` 宏值与 `CONSUMER_OPS` 合法角色调用计数，收集 `CONSUMER_PATH`/`CONSUMER_LOCAL` 输出并断言 `paths_c == paths_cpp == {"S01","S02","S03","S04"}`、`failed == 0`、`skipped == 0`；卡端夹具经 `--card-ld-library-path` 加载构建树默认库，安装消费方加载对应干净前缀库。初始红灯（占位消费方缺场景行为，`check_case T025` 退出 8）与临时副本基线通过、七类负对照（`missing_binding` 缺 `ibcsSend` 引用、`missing_scenario` 漏 S04、`skipped_case` 跳过 S03、`failed_case` S02 目标不符、`header_origin` 额外源码头路径、`macro_override` 额外 `IBCS_SNDHWM=7`、`library_load` 链接构建树库）均构建成功且 `check_case T025` 退出 8、由对应断言检出，产品源码未修改；`verify.sh` 外层另调度 m38/ordered 独立树并拒绝嵌套递归，自测 57 项。
- `T103`：`ibcs_unit_tests`（`tests/unit/stream_queue.cpp`）运行 `StreamQueueRing.*` GTest：容量/FIFO、N=1/N=3/回绕满队列丢旧入新、零长与内嵌零/4 KiB 载荷所有权移动、`head`/`popHead` 消费槽位；源在 `ibcs_core`。
- `T105`：`ibcs_contract_tests`（`tests/contract/stream_queue.cpp`，仅公开头与共享库 `ibcs`）运行 `StreamQueue.*` GTest：配置校验与后置条件、默认策略/深度忽略兼容、`ibcsOpen` 丢旧入新 TX 无对端连续入队保留最近 N 并 FIFO、RX 暂停消费保留最近 N、零长/内嵌零、方向/`LIMIT`/`TOO_SMALL`。
- `T106`：`ibcs_integration_tests`（`tests/integration/stream_queue.cpp`）运行 `StreamQueueIo.*` GTest：真实回环 TCP 双向丢旧入新载荷、暂停 RX 最近 3 条、关闭有界回收、`ibcs_peer` multipart 触发 RX 工作线程 `PROTOCOL` 并使通道失效。
- `T107`：`ibcs_integration_tests`（`tests/integration/stream_queue.cpp`）运行 `StreamQueuePerf.*` GTest：以 32 B 与 4096 B 载荷对照应用层 `std::deque` 拷贝后调用默认 `ibcsSend` 的朴素实现，输出 `STREAM_QUEUE_PERF` 的 `queue_ns`/`naive_ns`/`ratio` 并断言开启模式开销低于基线。
测试程序、故障注入目标与场景定义见 [Targets.cmake](../tests/Targets.cmake)，用例及超时见 [Cases.cmake](../tests/Cases.cmake)。产品目标仅在 [src/CMakeLists.txt](../src/CMakeLists.txt) 维护。

## 安装与独立消费方

`ibcs` 目标可安装到独立前缀，导出两个公开头、共享库与 CMake 包配置 `IBCS::ibcs`：

~~~sh
HOST_DEPS="${HOST_DEPS:-$PWD/build/tests/_deps/prefix}"
export HOST_STAGE="$PWD/build/stage"
cmake --install build/tests --prefix "$HOST_STAGE"
cmake -S tests/contract/consumer -B build/consumer -G Ninja \
  -DIBCS_DIR="$HOST_STAGE/lib/cmake/IBCS"
cmake --build build/consumer
LD_LIBRARY_PATH="$HOST_STAGE/lib:$HOST_DEPS/lib" \
  build/consumer/ibcs_consumer_c
LD_LIBRARY_PATH="$HOST_STAGE/lib:$HOST_DEPS/lib" \
  build/consumer/ibcs_consumer_cpp
~~~

消费工程 `tests/contract/consumer/CMakeLists.txt` 仅使用 `find_package(IBCS CONFIG REQUIRED)` 与 `IBCS::ibcs`，C11 与 C++17 源文件分别绑定七函数精确类型并核对角色、队列策略与状态码；`tests/contract/install.py` 还会配置显式覆盖构建检查宏定义传播。T025 起同一消费方支持无参数入口检查与 `CASE CTRL JOB RESULT PROFILE` 场景模式（`S01`/`S02`/`S03`/`S04`/`local`），可经 `run_pair.py --consumer-bin CONSUMER --consumer-lang c11|cpp --card-ld-library-path PATH --case local --case S01 ...` 驱动；`install.py --t025 [--t025-artifacts DIR]` 在默认与覆盖干净安装树构建并运行两种语言消费方，收集四场景路径与本地服务端发送正例（工件含干净安装树清单、导出符号、消费方未定义符号、`ldd`、编译命令、宏值与双端事件）。后续双板计划可复用同一消费工程做目标交叉链接。运行时 `libibcs_v3.so` 安装产物不内嵌构建树 RPATH，部署按 06 §4.3 由安装前缀、`LD_LIBRARY_PATH` 或 `ldconfig` 提供 `libibcs_v3.so` 与 `libzmq.so.5` 的搜索路径。

## 测试环境

所有测试用例的开发、构建与模拟测试运行在当前 Windows 主机的 WSL2 `Ubuntu-22.04` 内完成，仓库路径 `/mnt/c/tangyapeng/wsl_workspace/ibcs`；模拟测试通过本地网络 IP 经 TCP 通信。在 WSL 内于仓库根目录运行 `./scripts/verify.sh`。环境快照、工具链与边界见 [testing.md](testing.md) “测试环境”。

## 退出码

| 退出码 | 含义 |
|---|---|
| 0 | 当前模式检查通过 |
| 1 | 参数、文件、流程检查、主机构建/测试或自测失败 |
| 2 | 缺少必要工具（含构建工具、clang-format）或主机依赖前缀 |

验证通过只表示本次执行的 Harness 检查通过，不代表产品测试通过、双板运行验证通过或设计已批准。

## 需求追溯矩阵维护（核对语义后）

先只读检查：

~~~sh
python docs/requirements/check.py
~~~

仅在有意修改追溯来源并核对语义后重新生成矩阵。不要手改矩阵或用重建掩盖错误。只改非追溯来源文件无需重建。

~~~sh
python docs/requirements/check.py --write
python docs/requirements/check.py
~~~

`./scripts/verify.sh` 内部已包含只读的 `check.py`；`--write` 仅用于维护追溯来源，细则见[需求基线入口](requirements/README.md)。
