# IBCS · 验证与构建

2026-12-23 · 当前阶段：实现与验证（六份设计与 [IBCS 实施计划 v1.0](superpowers/plans/2026-12-23-ibcs-implementation.md) 已获批，范围 T001–T036）。T001 已建立主机依赖前缀、CMake 构建与 CTest 入口；T002 已创建公开头 `include/ibcs.h`、`include/ibcs_config.h`、内部 M7 配置常量 `src/config.hpp` 与配置矩阵主机测试；T003 已实现 M4 端点解析与复制 `src/endpoint.hpp`/`src/endpoint.cpp`、隐藏 PIC 静态库 `ibcs_core` 与单元测试 `tests/unit/endpoint.cpp`；T004 已实现 M5 单调等待预算 `src/deadline.hpp`/`src/deadline.cpp` 与单元测试 `tests/unit/deadline.cpp`；T005 已实现 M6 共享 context `src/context.hpp`/`src/context.cpp` 与单元测试 `tests/unit/context.cpp`；T006 已实现 M3 四角色 socket 创建与回滚 `src/transport.hpp`/`src/transport.cpp`、端口辅助 `tests/support/ports.hpp`/`tests/support/ports.cpp` 与单元测试 `tests/unit/socket_open.cpp`；T007 已实现 M2 句柄开关 `src/channel.hpp`/`src/channel.cpp`、M1 C ABI 保护 `src/api.cpp`、共享库 `ibcs` 与导出白名单 `src/ibcs.map` 及契约测试 `tests/contract/lifetime.cpp`；T008 已实现 M3 单帧流收发与等待 `IBCS_SOCKET_T::send`/`recv`、M2 流方向/上限/阶段 `sendMessage`/`recvMessage`、M1 `ibcsSendMessage`/`ibcsRecvMessage` 与契约测试 `tests/contract/stream.cpp`；T009 已实现 M2 `callChannel`（RPC 客户端单预算往返、提交后超时丢弃旧 REQ 与重建、回复 `TOO_SMALL` 已消费）、REP `sendMessage`/`recvMessage` 待收/待答阶段、M1 `ibcsCallChannel` 入口保护与契约测试 `tests/contract/rpc.cpp`；T010 建立参数与后置条件矩阵 `tests/contract/arguments.cpp`，经矩阵与源码核对 `src/api.cpp`/`src/channel.cpp` 守卫完整（未修改产品源码）并注册 CTest `T010`；T011 实现安装与独立链接（`cmake/IBCSConfig.cmake.in` 导出 `IBCS::ibcs`，`tests/contract/install.py` 与 `tests/contract/consumer/CMakeLists.txt`/`main.c`/`main.cpp` 验证全新前缀仅含公开头、`libibcs.so` 与包配置，导出恰五符号，C11/C++17 经导出包与直接链接运行通过，覆盖构建宏定义传播）并注册 CTest `T011`；T012 实现独立对端核对透明传输（`tests/tools/peer.cpp` 在保留 T001 无参探针入口的同时提供不链接 `ibcs` 的 `ibcs_peer ROLE ENDPOINT MODE` 独立 cppzmq 对端，`tests/integration/wire.cpp` 与 `tests/support/peer_process.hpp`/`peer_process.cpp` 经公开头与共享库将四角色分别与独立对端对接，核对 0/1/255/256/300 字节及含 `00` 向量的长度、内容与 MORE，并注册 CTest `T012`）；T013 实现容量边界与多帧污染（`tests/tools/peer.cpp` 扩展 `multipart` 两帧记录对与 `oversize` 单帧模式并设置大于 38 的对端限额，`tests/integration/frame.cpp` 与 `tests/contract/small_limit.py` 在默认树按当前 M 运行 0/M/M+1、多帧优先与部分首段等待，独立 `build/m38` 树在 M=38 下运行 0/38/39、最小握手、容量 37 的 `TOO_SMALL`、整条消费、本地 39 `LIMIT`、入站 39 不交付与多帧失效仅可关闭，脚本直接驱动测试二进制并核对编译定义、测试名、用例数与退出码）并注册 CTest `T013`；T014 实现关闭及分配故障（新增仅测试构建的 `ibcs_fault_shim` 共享库并单独链接 `dl`，仅由 WSL CTest 子进程经 `LD_PRELOAD` 加载；`tests/integration/fault.cpp` 覆盖线程/阶段/序号/socket/符号选择一次故障、正常关闭 LINGER 失败清槽、初次 `zmq_socket`/`zmq_msg_recv` 的 `ENOMEM`→`NOMEM` 与其他错误→`IO`、独立 CTRL 继续工作、重复关闭空槽及待答 REP 的 `zmq_send` EAGAIN 零预算 `TIMEOUT` 后仅可关闭，并注册 CTest `T014`）；T015 扩展仅测试 `ibcs_fault_shim` 拦截 `zmq_poll`/`zmq_connect` 并支持 EINTR、提前返回 0、虚假就绪、延迟注入与调用事件日志，新增 `tests/integration/budget.cpp` 与 CTest `T015` 验证离线不排队、单预算分配与中断不重置预算；T016 新增 `tests/support/delay_peer.hpp`/`delay_peer.cpp` 双连接 ZMTP 时序夹具与 `tests/integration/rebuild.cpp` 的 `Rebuild.*` 4 个用例（延迟 A 请求到达、延迟 A 回复、重建失败注入与单预算重建），`ibcs_fault_shim` 增加延迟直通注入模式并注册 CTest `T016`；T017 新增 `tests/integration/concurrency.cpp` 与 CTest `T017` 验证并发通道隔离（CTRL/JOB/RESULT 不同标记并发、JOB 被扣住时 CTRL 持续查询、RESULT 接收线程所有者收到本地退出标志后自行关闭并按有界重试重开、发送端监听地址两轮同址重绑、新旧三批结果逐帧核对、无隐式 STOP 与无跨线程销毁），`tests/support/ports.hpp`/`ports.cpp` 解除内部端点依赖供集成测试复用端点辅助；T018 已实现场景协议与两进程驱动（测试夹具 `tests/scenarios/wire.{hpp,cpp}` 定义 46 字节固定网络序头、`Event`/`Bytes` 的 `encode`/`decode` 与共享负载/事件记录辅助，`tests/unit/wire.cpp` 的 `Fixture.Decode` 验证含 `00` 向量往返及伪造长度大 1、截短头与溢出维度被拒；`tests/scenarios/host.cpp`/`card.cpp` 仅含公开头并链接 `ibcs`，提供 `CASE CTRL JOB RESULT PROFILE` CLI；`tests/support/run_pair.py` 按运行创建负载文件、分配三个互异回环端口并有界重选、等待卡端就绪后启动主控、核对双端事件与二进制、超时回收子进程并清理；两个场景目标为 `EXCLUDE_FROM_ALL` 且不进入 `build/m38`，`verify.sh` 在运行 CTest 前显式构建它们；主机预验证通过；V-03、V-07、V-18、V-20、V-22 尚未通过）；T019 已实现 S01 单次定位及取帧反例（测试夹具 `tests/scenarios/locate.{hpp,cpp}` 定义业务载荷、共享采集时基与可靠触发标记，`tests/scenarios/host.cpp`/`card.cpp` 扩展 `S01` 分支，`tests/support/run_pair.py` 增加 S01 驱动并注册 CTest `T019`；覆盖触发前缓存 81 延迟推理、触发后合格流帧、触发新采、无合格帧、工件切换、模型未就绪、推理失败及 V-23 候选历史观测有效域分支；主机预验证通过，V-04 保持未执行、V-23 保持待评审）；T020 已实现启停、查询和未决操作（`tests/scenarios/control.{hpp,cpp}` 定义 S03/S06 控制业务载荷、服务观测快照与决策记录，`host.cpp`/`card.cpp` 扩展 `S03`/`S06` 分支，`delay_peer.{hpp,cpp}` 增加固定端口与业务应答钩子以复用 T016 延迟逻辑，`run_pair.py` 增加 `S03`/`S06` 驱动与 `Control.Pending` 断言并注册 CTest `T020`；覆盖立即成功、先受理再生效、未就绪拒绝、停止中、先受理待生效空闲采样与执行后回包超时，S06 覆盖延迟请求到达、旧连接断开后延迟回复及旧回复不串入 B；临时副本六类负对照均被对应断言检出；主机预验证通过，V-06、V-09、V-20 尚未通过）；T021 已实现连续观测与有效空结果（测试夹具 `tests/scenarios/result.{hpp,cpp}` 定义 S02/S05 观测与决策载荷及双本地观察者，`host.cpp`/`card.cpp` 扩展 `S02`/`S05` 分支，`run_pair.py` 增加 S02/S05 驱动与 `Result.Empty` 断言；S02 先打开 RESULT 再 START，正常负载产生 2、0、0、3 个目标且两次成功空集合各有新序号，注入失败、错误来源、接收超时、停止后旧批次与切换时旧批次，无逐帧请求且旧批次不分发；S05 由控制与结果所有者线程独立关闭重开 RESULT 而 CTRL 持续查询，切换批次无跨批次覆盖；临时副本八类负对照均被对应断言检出；主机预验证通过，V-05、V-08、V-14、V-20 尚未通过）；T022 已实现主控供数往返（测试夹具 `tests/scenarios/binary.{hpp,cpp}` 定义 S04 反转与逆序循环非等长算法、16 字节维度元数据与业务/通用拒绝记录，`tests/scenarios/wire.{hpp,cpp}` 增加 `decodeHeader`/`validateEventFrame`，`host.cpp`/`card.cpp` 扩展 `S04` 分支，`run_pair.py` 增加 S04 驱动与 `Binary.Reverse` 断言并注册 CTest `T022`；输入 `41 00 FF 42` 整帧 50 字节反转输出 `42 FF 00 41` 且 `reply.op == request.op`，覆盖空段按约定拒绝、等长与少 1 容量、本地 M+1 `LIMIT`、短头/长度不符/溢出/回绕、未知操作、接收区不足通用拒绝、维度为零/溢出/超限拒绝与主控独立按索引重算，容量不足哨兵保持不变；临时副本八类负对照均被对应断言检出；主机预验证通过，V-03、V-07、V-10、V-22 尚未通过）；已按 U12（IN-47）采用[辰至半导体嵌入式软件编程规范 V0.3](coding-standard.md)作为唯一编码规范并完成接口与格式迁移；T023 已实现双配置慢消费与背压：`tests/scenarios/result.{hpp,cpp}` 定义 S07 观测/控制载荷与慢消费策略，`host.cpp`/`card.cpp` 扩展 `S07` 分支，`run_pair.py` 增加 S07 驱动与 `SlowConsumer.Order` 断言；默认树（择新）在暂停后按有限批次清理积压、采纳最新有效观测并记录缺口/覆盖/拒绝与旧值不覆盖，`build/ordered` 顺序树不跳过、暂停上游并重试同一任务，经 CTRL 回复显式反馈过载；并行 CTRL 查询记录延迟与内存且 `rpc_missing == 0`；`tests/contract/config.py` 增加仅显式 `IBCS_DEFAULT_TIMEOUT_MS=0` 的独立 CMake 传播检查；临时副本八类负对照均被对应断言检出；主机预验证通过，V-10、V-13、V-21 尚未通过；T024 已实现重启隔离（`tests/scenarios/control.{hpp,cpp}` 增加 S08 控制载荷编解码与主机控制状态，`tests/scenarios/result.{hpp,cpp}` 增加 S08 72 字节记录/18 字段汇总、观测窗口资格与双端脚本，`tests/scenarios/wire.{hpp,cpp}` 支持可选 PROFILE `instance` 键，`host.cpp`/`card.cpp` 扩展 `S08` 分支，`run_pair.py` 增加 S08 双相位重启驱动、`Restart.Timeline`/`Restart.Instance` 与九类断言并注册 CTest `T024`；实例代号 X=`0x58303031`、Y=`0x59303032`，复用 run 7/seq 7；覆盖 X 执行后回复前退出与无控制操作静默退出，Y 未就绪/空闲/批次或归属不符先拒绝，核验 Y/7 后采信并拒绝旧 X/7，保留旧操作未知且 `replay_count == 0`，发现前窗口单列；九类负对照均由对应断言检出，产品源码未修改；主机预验证通过，V-11、V-20 尚未通过）；T025 已实现安装消费方四场景与回归（`tests/contract/consumer/main.c`/`main.cpp` 扩展 `CASE CTRL JOB RESULT PROFILE` 独立主控最小客户端与 `local` 本地配对发送，C11/C++17 分别以合法角色实际调用 open、call、recv、close 走通 S01–S04，本地配对由 STREAM_TX 服务端执行 send，主控请求句柄不发送；`tests/contract/install.py --t025` 在默认与覆盖干净安装树构建消费方并核对五函数引用、头来源、库加载与运行时宏值，经 `tests/support/run_pair.py --consumer-bin ... --consumer-lang ... --card-ld-library-path ...` 驱动同一卡端走通 S01–S04 与本地发送，收集 `paths_c`/`paths_cpp` 并断言 `paths_c == paths_cpp == {"S01","S02","S03","S04"}` 且 `failed == skipped == 0`；`scripts/verify.sh` 外层调度 `build/verify-m38` 与 `build/verify-ordered` 独立树并设嵌套递归守卫，`scripts/selftest_verify.py` 扩展至 57 项；主机预验证通过，V-03、V-12、V-17、V-18、V-20、V-21 尚未通过）；五个公开通信入口均已实现，S01–S08 主机场景夹具均已创建，双板产品测试尚未创建。本页记录验证命令、依赖、测试环境与退出码。

## 验证入口

唯一验证入口为仓库根目录下的 Bash 脚本：

~~~sh
./scripts/verify.sh
~~~

- 在仓库根目录用 Bash 执行；脚本按自身位置定位仓库根目录。
- 当前阶段执行：必需文档检查、AGENTS.md 行数检查、CLAUDE.md 与 Cursor 规则引用检查、实现计划对应的规格批准标记检查、设计文档元数据与职责边界检查、自写 C/C++ 源码基础静态规则与强制 clang-format 格式检查（发现源码时）、《辰至半导体嵌入式软件编程规范 V0.3》可机检规则检查（`scripts/check_coding_standard.py`）、设计文档 C/C++ 代码块格式与机检规则检查（`scripts/check_doc_code_format.py`）、需求追溯检查 `docs/requirements/check.py`，以及发现 `CMakeLists.txt` 时的主机构建与 CTest（见“主机构建与测试”）。
- 主机构建与测试：`verify.sh` 使用 `HOST_DEPS`（默认 `$HOME/ibcs-deps/host`）指向的主机依赖前缀；前缀中缺少 ZeroMQ/cppzmq/GTest 固定版本包配置，或缺少 `cmake`、`ctest`、`ninja` 时输出 `TOOL-MISSING` 并以退出码 2 结束。构建在 `build/verify` 进行，依次核对 CTest 注册总数、实际执行数、通过数与跳过、禁用或未运行项；零用例、计数不符、任一失败或跳过均判失败（退出码 1）。T018 起若构建树声明场景目标（`build.ninja` 含 `ibcs_scenario_host`），则在运行 CTest 前显式构建 `ibcs_scenario_host` 与 `ibcs_scenario_card`。`verify.sh` 在默认树验证后由外层依次调度 `build/verify-m38`（仅 `T013`）与 `build/verify-ordered`（仅 `T023`，并显式构建场景目标），每棵树只允许注册并执行对应单例用例且拒绝跳过/禁用；脚本导出 `IBCS_VERIFY_ACTIVE=1`，若测试或子进程递归调用 `verify.sh` 则立即失败，CTest 内部不调用验证脚本。
- 改动验证逻辑后必须同时运行自测：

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
- 主机依赖前缀为隔离的绝对路径（默认 `$HOME/ibcs-deps/host`，本次记录 `/home/tangyp/ibcs-deps/host`；源码在 `/home/tangyp/ibcs-deps/src`，构建在 `/home/tangyp/ibcs-deps/build`）。源码按固定标签从上游 GitHub 克隆到独立目录，提交与 `refs/` 固定版本一致但不复用 `refs/`；实际安装文件的 SHA-256 记录于 `evidence/V-03/2026-12-23-dev/T001/01/environment.txt`。
- 项目配置 `CMakeLists.txt` 只从 `CMAKE_PREFIX_PATH` 给出的前缀查找 `ZeroMQ 4.3.5 EXACT CONFIG`、`cppzmq 4.10.0 EXACT CONFIG` 与主机测试用 `GTest 1.14.0 EXACT CONFIG`（`PATHS ... NO_DEFAULT_PATH`）；并核对包目录、头文件、共享库均在前缀内，libzmq SONAME 为 `libzmq.so.5`、ELF 架构与 `CMAKE_SYSTEM_PROCESSOR` 一致、cppzmq 传递链接 `libzmq`。系统 GTest 1.11.0-3 与其他系统包不会被选用。
- 编译期配置覆盖（[06 §3.4](superpowers/specs/2026-12-22-ibcs-06-detailed-design.md)）：CMake 缓存变量 `IBCS_MAX_MESSAGE_BYTES`、`IBCS_SNDHWM`、`IBCS_RCVHWM`、`IBCS_DEFAULT_TIMEOUT_MS`、`IBCS_RESULT_PREFER_LATEST` 默认空串（使用 `ibcs_config.h` 默认值）；非空字符串按原值收集为 `IBCS_CONFIG_DEFINITIONS`，显式 `0` 不算空值。T002 的覆盖编译单元目标使用该定义；T003 起 `ibcs_core` 以 PRIVATE 接收该定义；T007 起共享库 `ibcs` 以 PUBLIC 接收该定义并向消费方传播，直接链接 core 的内部单测使用一致定义。非法值由 `ibcs_config.h` 的预处理与静态断言拒绝构建。
- clang-format（强制格式检查工具，本环境版本 14.0.6 安装于 `~/.local/bin/clang-format`）：`verify.sh` 依次取 `CLANG_FORMAT` 环境变量指定的可执行文件、PATH 中的 `clang-format`、`$HOME/.local/bin/clang-format`，均不可用时输出 `TOOL-MISSING` 并以退出码 2 结束。仓库根 `.clang-format` 按《辰至半导体嵌入式软件编程规范 V0.3》配置（4 空格缩进、80 列、Allman 大括号、禁止 TAB），是自写 C/C++ 源文件与设计文档 C/C++ 代码块的唯一风格来源；源码不合规输出 `FAIL: 源码格式不符合 .clang-format`，用 `clang-format -i <file>` 修正。`scripts/check_coding_standard.py` 对自写源码检查行宽不超过 80、禁止直接调用 `printf`/`assert`、禁止 `union`、C 文件禁止 `//` 注释；`scripts/check_doc_code_format.py` 对设计文档代码块执行同样的格式与机检规则。公开头 `ibcs.h`、`ibcs_config.h` 须与设计文档对应代码块逐字一致，调整格式时同步更新。

## 主机依赖准备

在 WSL2 Ubuntu-22.04 内使用独立前缀准备固定版本依赖（不复制、不引用 `refs/`）：

~~~sh
DEPS="$HOME/ibcs-deps"
mkdir -p "$DEPS/src" "$DEPS/build" "$DEPS/host"
git clone --depth 1 --branch v4.3.5 https://github.com/zeromq/libzmq.git "$DEPS/src/libzmq"
git clone --depth 1 --branch v4.10.0 https://github.com/zeromq/cppzmq.git "$DEPS/src/cppzmq"
git clone --depth 1 --branch v1.14.0 https://github.com/google/googletest.git "$DEPS/src/googletest"
cmake -S "$DEPS/src/libzmq" -B "$DEPS/build/libzmq" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$DEPS/host" -DBUILD_SHARED=ON -DBUILD_STATIC=OFF -DBUILD_TESTS=OFF \
  -DWITH_DOC=OFF -DWITH_DOCS=OFF -DENABLE_DRAFTS=OFF -DENABLE_CPACK=OFF \
  -DWITH_OPENPGM=OFF -DWITH_NORM=OFF -DWITH_VMCI=OFF -DWITH_LIBSODIUM=OFF \
  -DENABLE_WS=OFF -DWITH_TLS=OFF -DENABLE_CURVE=OFF -DWITH_PERF_TOOL=OFF -DWITH_LIBBSD=OFF
cmake --build "$DEPS/build/libzmq" && cmake --install "$DEPS/build/libzmq"
cmake -S "$DEPS/src/cppzmq" -B "$DEPS/build/cppzmq" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$DEPS/host" -DCMAKE_INSTALL_PREFIX="$DEPS/host" \
  -DCPPZMQ_BUILD_TESTS=OFF -DENABLE_DRAFTS=OFF
cmake --build "$DEPS/build/cppzmq" && cmake --install "$DEPS/build/cppzmq"
cmake -S "$DEPS/src/googletest" -B "$DEPS/build/googletest" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$DEPS/host" -DBUILD_GMOCK=ON -DINSTALL_GTEST=ON \
  -Dgtest_build_tests=OFF -Dgtest_build_samples=OFF
cmake --build "$DEPS/build/googletest" && cmake --install "$DEPS/build/googletest"
pip3 install --user clang-format==14.0.6
~~~

## 主机构建与测试

在 WSL 仓库根目录执行；`HOST_DEPS` 为隔离依赖前缀的绝对路径。`configure_host`、`check_case`、`regress_host` 与实施计划执行约定一致：

~~~sh
export HOST_DEPS="$HOME/ibcs-deps/host"
configure_host() {
  cmake -S . -B "$1" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_PREFIX_PATH="$HOST_DEPS" -DIBCS_BUILD_TESTS=ON "${@:2}"
}
configure_host build/host
check_case() (
  set -eu
  tree=${2:-build/host}
  cmake --build "$tree"
  cd "$tree"
  ctest -N -R "^$1$" | grep -Eq 'Total Tests: 1$'
  ctest -V -R "^$1$" --output-on-failure
)
check_case T001
regress_host() (
  set -eu
  cmake --build build/host
  cd build/host
  ctest -N
  ctest --output-on-failure
)
regress_host
~~~

T018 起场景程序为 `EXCLUDE_FROM_ALL` 目标，运行场景前须显式构建两个场景目标；`verify.sh` 在 CTest 前自动构建它们，单独复查或运行 `check_case T018`、`check_case T019`、`check_case T020`、`check_case T021`/`regress_host` 前先执行：

~~~sh
build_pair() {
  cmake --build "$1" --target ibcs_scenario_host ibcs_scenario_card
}
pair() {
  build_pair "${2:-build/host}" &&
    python3 tests/support/run_pair.py --bin-dir "${2:-build/host}" --case "$1"
}
build_pair build/host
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
build_pair build/host
check_case T023
pair S07
configure_host build/ordered -DIBCS_RESULT_PREFER_LATEST=0
build_pair build/ordered
check_case T023 build/ordered
pair S07 build/ordered
~~~

T013 的最小限额树由外层单独配置、构建和运行，只包含边界例（`ibcs`、`ibcs_core`、`ibcs_peer`、`ibcs_integration_tests` 与 CTest `T013`），CTest 内部不递归调用构建或验证脚本：

~~~sh
configure_host build/m38 -DIBCS_MAX_MESSAGE_BYTES=38
check_case T013 build/m38
~~~

当前注册的主机测试为 `T001`、`T002`、`T003`、`T004`、`T005`、`T006`、`T007`、`T008`、`T009`、`T010`、`T011`、`T012`、`T013`、`T014`、`T015`、`T016`、`T017`、`T018`、`T019`、`T020`、`T021`、`T022`、`T023`、`T024`、`T025`：

- `T001`：`tests/contract/deps.py` 正反配置检查加 `ibcs_peer` 探针（`tests/tools/peer.cpp` 无参数入口经 cppzmq PUSH/PULL 在本地 TCP 传送 `41 00 42`）。
- `T002`：`tests/contract/config.py` 驱动 C11/C++17 默认值、边界覆盖矩阵（首次包含前定义与命令行 `-D`）、合法表达式、非法域与特殊输入拒绝、缺失头文件负例，并以覆盖缓存变量配置独立构建运行专用编译单元 `tests/unit/config.cpp` 的 `Config.ZeroOverride` GTest；另以仅显式 `IBCS_DEFAULT_TIMEOUT_MS=0` 的独立 CMake 构建核对缓存保留、6 个产品编译单元定义传播、策略未被误改且不误建双零覆盖目标（`Config.TimeoutZero`）（`ibcs_config_override_tests` 仅在 `-DIBCS_RESULT_PREFER_LATEST=0 -DIBCS_DEFAULT_TIMEOUT_MS=0` 的覆盖构建中定义）。
- `T003`：`ibcs_unit_tests`（`tests/unit/endpoint.cpp`）运行 `IBCS_ENDPOINT_T.*` GTest：规范 IPv4 端点复制到独立固定缓冲，篡改输入后副本不变，失败逐字节比对输出不变；表驱动拒绝空串、通配、主机名、IPv6、首段 0/224、段值 256、端口 0/080/65536、超长/未终止及前后缀异常；接受回环与边界正例。
- `T004`：`ibcs_unit_tests`（`tests/unit/deadline.cpp`）运行 `IBCS_DEADLINE_T.*` GTest：固定起点下 1 ns 余量向上取整为 1 ms、恰好到期为 0，多次分片与中断共享同一截止点，显式 0 预算与正预算已耗尽的区分，`UINT64_MAX−5` 起点的饱和加法、`INT32_MAX` 截断与 `steady_clock` 纳秒换算。
- `T005`：`ibcs_unit_tests`（`tests/unit/context.cpp`）运行 `Context.*` GTest：独立进程内两线程经屏障并发首次调用 `getContext` 返回同一稳定引用（`Context.FirstUse`）；不同线程各自打开测试 socket、关闭其一后引用仍稳定且两个 socket 句柄不同（`Context.IndependentSockets`）。
- `T006`：`ibcs_unit_tests`（`tests/unit/socket_open.cpp`、`tests/support/ports.hpp`/`ports.cpp`）运行 `SocketOpen.*` GTest：RPC_SERVER/STREAM_TX 绑定且同地址有意重复绑定返回 `IO`、输出为空、首个 socket 可关闭并在释放后重绑（`SocketOpen.Rollback`、`SocketOpen.BindRoles`）；RPC_CLIENT/STREAM_RX 无对端离线打开且不占用端口（`SocketOpen.ConnectRoles`）；互补角色同端点配对（`SocketOpen.RolePairs`）；原始 socket 占用端口导致绑定失败后无残留（`SocketOpen.FailureRollback`）；析构、`closeFailure`、`closeNormal` 释放端点（`SocketOpen.CloseCleanup`）；无效角色拒绝（`SocketOpen.InvalidRole`）；端口辅助由 OS 分配回环空闲端口，竞争 `IO` 时有限重选并在 `NOMEM` 停止（`SocketOpen.PortReselect`）。
- `T007`：`ibcs_contract_tests`（`tests/contract/lifetime.cpp`，仅经 `ibcs` 的 PUBLIC include 使用公开头 `ibcs.h` 并链接共享库 `libibcs.so`，不暴露 `src/` 与 `ibcs_core`）运行 `Lifetime.*` GTest：四角色合法打开与关闭；已占用槽返回 `INVALID`、原句柄不变且随后可关闭置空（`Lifetime.Occupied`）；外层空指针 `INVALID`；空槽重复关闭 `OK`；非法角色、空端点与错误前缀返回 `INVALID` 且不改槽；绑定冲突返回 `IO`、空槽不变、原通道在关闭前保持绑定并可在关闭后重绑（`Lifetime.BindConflict`）。
- `T008`：`ibcs_contract_tests`（`tests/contract/stream.cpp`，与 `lifetime.cpp` 同一消费边界，仅公开头与共享库 `ibcs`）运行 `Stream.*` GTest：配对 `STREAM_TX`/`STREAM_RX` 空消息（`Stream.Empty`）；未连接立即发送与短正预算超时且随后同一句柄可用（`Stream.UnconnectedSend`）；无消息立即接收超时为长度零且缓冲区不变，再传 `41 00 FF 42`（`Stream.ImmediateRecvThenPayload`）；零长、单字节、内嵌零与 256 字节载荷往返及哨兵不变（`Stream.PayloadLengths`）；容量小 1 与零容量 `TOO_SMALL` 报告所需长度、数据不变、整条已消费且后续接收正常（`Stream.TooSmallConsumes`）；流方向、空参数、`M+1` 本地 `LIMIT`、RPC 客户端与未收先答服务端 `STATE`（`Stream.DirectionAndLimits`）；两个独占线程经条件变量就绪同步完成空接收检查后顺序收发零长与内嵌零载荷，无固定睡眠（`Stream.ThreadedExchange`）。
- `T009`：`ibcs_contract_tests`（`tests/contract/rpc.cpp`，与 `lifetime.cpp`/`stream.cpp` 同一消费边界，仅公开头与共享库 `ibcs`）运行 `Rpc.*` GTest：客户端 4 字节请求遇服务端 3 字节缓冲返回 `TOO_SMALL`、所需长度 4、哨兵不变、待答阶段重复接收本地 `STATE` 且仍可发送一次通用拒绝并处理下一笔正常请求（`Rpc.ShortRequest`）；`replyLen` 必填、空通道与非零长度空数据/回复指针入口保护及长度槽清零（`Rpc.EntryGuards`）；未收先答 `STATE`、待答时 `INVALID`/`LIMIT` 保持阶段并可换发合法回复、回复成功回待收后再发 `STATE`（`Rpc.ServerPhase`）；客户端回复容量小 1 返回 `TOO_SMALL`、所需长度 5 与哨兵不变、整条已消费不可重取且下一笔请求以相等容量成功（`Rpc.ReplyTooSmall`）；未连接 `call` 在显式 0 与短正预算下 `TIMEOUT`、长度槽 0、缓冲区不变，随后上线的服务端只收到新请求（`Rpc.UnconnectedTimeout`）；已提交请求等待 100 ms `TIMEOUT` 后丢弃旧 REQ、释放并隔离迟到应答、下一笔调用重建新 REQ 后成功（`Rpc.TimeoutRebuild`）；两个独占线程经互斥量与条件变量同步服务端打开、收尾与释放，无固定睡眠。
- `T010`：`ibcs_contract_tests`（`tests/contract/arguments.cpp`，与 `lifetime.cpp`/`stream.cpp`/`rpc.cpp` 同一消费边界，仅公开头与共享库 `ibcs`）运行 `Arguments.*` GTest：`Arguments.Guard` 验证流发送端接收返回 `STATE`、长度槽预置 99 清零、缓冲哨兵不变，并以四角色表驱动非法 call/send/recv 及错误后合法操作 `TIMEOUT` 证明阶段保持；`Arguments.ParameterGuards` 覆盖空句柄、必填长度槽、非零长度空数据指针的 `INVALID` 与长度槽清零，以及零长度空指针/零容量空缓冲允许进入 M2；`Arguments.RoleSequences` 以配对独占线程覆盖 RPC 服务端待收/待答/回待收、客户端就绪及流角色非法顺序与后续合法收发；`Arguments.Limit` 以合法 `M+1` 缓冲覆盖四角色 `LIMIT`/`STATE` 优先级、不提交与待答阶段保持；`Arguments.Capacity` 表驱动覆盖流与 RPC 请求/回复的零容量、少 1、相等、更大及空帧与整条消费；`Arguments.RebuildPhase` 覆盖提交超时需重建后非法操作保持阶段、下次调用重建并隔离迟到应答。经源码审计与临时副本负对照（移除 `ibcsRecvMessage` 长度槽清零、交换 `sendMessage` 阶段/上限顺序、放宽 `recvMessage` 阶段守卫），确认现有 M1/M2 守卫完整，未修改 `src/api.cpp`/`src/channel.cpp`。
- `T011`：`tests/contract/install.py` 向全新临时前缀执行 `cmake --install`，检查前缀仅含 `include/ibcs.h`、`include/ibcs_config.h`、`lib/libibcs.so` 与 `lib/cmake/IBCS/` 包配置（无内部头、`ibcs_core`、shim 或 GTest），核对公开头与源码一致；`Install.Exports` 以 `nm -D --defined-only` 断言导出集合恰为五个公开符号，`readelf --dyn-syms`/`-Ws`/`-d` 核对五个 `GLOBAL DEFAULT FUNC`、内部 C++ 符号为 `LOCAL`、`NEEDED` 含 `libzmq.so.5` 且无源码/构建树 RPATH；清空源码树与依赖搜索环境后以 `-DIBCS_DIR=<prefix>/lib/cmake/IBCS` 配置 `tests/contract/consumer`（C11 `main.c`、C++17 `main.cpp`），检查编译头搜索仅安装前缀、编译/链接命令不含源码/构建目录且链接安装库，运行消费方校验五函数精确类型绑定、角色与状态码以及 `ldd`/`readelf` 仅加载安装前缀库和依赖前缀 `libzmq.so.5`；另建显式覆盖构建（M=8388608、SNDHWM=2、RCVHWM=3、默认超时=0、择新=0）验证 `ibcs_core` PRIVATE 与 `ibcs` PUBLIC 定义传播到六个产品编译单元、`IBCSTargets.cmake` 与消费方编译命令，并直接以 `cc`/`c++` 链接安装库显式传入匹配宏运行通过。
- `T012`：`ibcs_peer` 改为 `tests/tools/peer.cpp`（不链接 `ibcs`，无参数保留 T001 探针；带参数 `ROLE ENDPOINT MODE` 为独立 cppzmq 对端，`ROLE` 为 `req`/`rep`/`push`/`pull`，`MODE` 为 `echo`/`capture`/`inject`，`rep`/`push` 绑定、`req`/`pull` 连接，stdin 传长度前缀测试向量、stdout 传长度、MORE 与载荷观察记录）；`ibcs_integration_tests`（`tests/integration/wire.cpp`、`tests/support/peer_process.hpp`/`peer_process.cpp`，仅经公开头链接 `ibcs` 与 `GTest::gtest_main`，不链接 `ibcs_core`/`cppzmq`）运行 `Wire.*` GTest：`Wire.NoEnvelope`（IBCS RPC_CLIENT 对 peer `rep echo`）、`Wire.RpcInjectedReply`（peer `rep inject` 返回独立字节）、`Wire.RpcServerWithPeerClient`（peer `req inject` 对 IBCS RPC_SERVER）、`Wire.StreamTxWithPeerPull`（IBCS STREAM_TX 对 peer `pull capture`）与 `Wire.StreamRxWithPeerPush`（peer `push inject` 对 IBCS STREAM_RX），逐向量核对 0、1、255、256、300 字节及含 `00` 向量的长度、内容与 MORE，且断言独立对端返回值多一字节时被拒绝。
- `T013`：`ibcs_peer` 增加 `multipart`（stdin 两帧记录对构成一条两帧消息，首帧 MORE、尾帧最终，发送端在两帧之间阻塞等下一条记录）与 `oversize`（单帧记录，对端 `maxmsgsize` 为 64 MiB，大于最小 IBCS M=38）模式；`ibcs_integration_tests` 增加 `tests/integration/frame.cpp`，`tests/contract/small_limit.py` 作为 CTest `T013` 外层驱动，核对构建缓存与 `build.ninja` 中 M 定义传播（产品与 `frame.cpp`、独立 peer 不受限）、预期用例名与数量，再直接运行测试二进制并检查退出码、执行/通过/失败/跳过/禁用计数，不递归调用 ctest 或 verify.sh。默认树按当前 M 运行 6 个 `Frame.*` GTest：`Frame.MoreFirst`（peer 发送 4 字节首段与尾段、容量 3 时流/RPC 服务端/客户端均返回 `PROTOCOL`、长度清零、输出不变，随后仅可关闭）；`Frame.PartialFirstWait`（只发首段在有限预算内 `TIMEOUT`，补尾段后完整多帧先判 `PROTOCOL`）；`Frame.StreamSizes`、`Frame.RpcClientSizes`、`Frame.RpcServerSizes`（流与 RPC 双向 0、M、M+1 边界：合法整数传输、M+1 本地 `LIMIT`、M+1 入站仅 `IO`/`TIMEOUT` 且不交付）；`Frame.TooSmallConsumes`（M 字节帧写入容量 M-1 返回 `TOO_SMALL`、所需长度 M、缓冲哨兵不变，整条消费后下一帧/下一笔正常）。`build/m38` 最小限额树只定义边界所需目标和 CTest `T013`，此时 M=38 并额外编译运行 `Frame.MinimumHandshake`（四角色 38 字节握手与收发），通用边界自然核对 0、38、39 与容量 37。
- `T014`：默认树 CTest 以 `cmake -E env LD_PRELOAD=<build>/libibcs_fault_shim.so ibcs_integration_tests --gtest_filter=Fault.*` 运行 `Fault.*` GTest（最小限额树不构建 shim 且不注册）：`Fault.Close` 仅让健康关闭阶段正常 LINGER 设置失败一次，断言返回 `IBCS_IO`、槽置空、命中 1 次并核对命中记录的进程/线程/阶段/符号/调用序号/socket/errno/选项值，随后正常关闭另一通道（一次性规则）并重复关闭空槽 `OK`；`Fault.OpenSocket` 对初次 `zmq_socket` 注入 `ENOMEM`→`NOMEM`、`EFAULT`→`IO`，输出槽保持空且正常打开随后成功；`Fault.RecvFault` 对初次 `zmq_msg_recv` 注入 `ENOMEM`/`EFAULT` 验证 `NOMEM`/`IO`、长度清零、缓冲不变与失效仅可关闭；`Fault.CtrlSurvives` 让另一通道关闭失败后独立 CTRL 仍通过独立对端获得自己的答复并可重开结果通道；`Fault.Selectors` 验证符号/线程/阶段/序号/socket 任一不匹配时不触发故障；`Fault.ReplSend` 对待答 REP 的 `zmq_send` 注入一次 `EAGAIN`，零预算返回 `TIMEOUT` 并保留首次错误，随后仅可关闭且关闭路径不设置 LINGER。CTest `T014` 以 `FAIL_REGULAR_EXPRESSION` 拒绝零匹配、跳过或禁用输出。
- `T015`：默认树 CTest 同样以 `cmake -E env LD_PRELOAD=<build>/libibcs_fault_shim.so ibcs_integration_tests --gtest_filter=Budget.*` 运行 `Budget.*` GTest（最小限额树不构建 shim、budget 用例且不注册），`ibcs_fault_shim` 扩展拦截 `zmq_poll`/`zmq_connect`、按规则模式注入 EINTR/提前返回 0/虚假就绪并可配置延迟，同时记录调用事件（单调时间戳、符号、序号、socket、poll 超时/事件掩码、返回值与是否注入）。8 个用例：`Budget.Offline` 先向离线端点发 A 耗尽 100 ms 预算返回 `TIMEOUT`（无接收尝试与重建），启动 REP 后同一句柄发 B 成功、仅 B 被对端收到且回复等于 `id_b`，并核对 REQ 的 `ZMQ_IMMEDIATE=1` 设置在 `zmq_connect` 之前；`Budget.Eintr` 注入 poll EINTR 于 70 ms 后返回并确认命中，第二次等待仅约 30 ms 且显式时钟截止检查不越界；`Budget.EarlyZero` 注入 poll 于 70 ms 后提前返回 0，第二次等待只用剩余约 30 ms 而非提前超时或重置预算；`Budget.Spurious` 注入 poll 虚假就绪，接收重试后仍在原预算耗尽才 `TIMEOUT`；`Budget.Split` 注入一次延迟 70 ms 的发送 EAGAIN，发送阶段用去约 70 ms 后接收只使用剩余约 30 ms，总耗时约 100 ms 且对端收到请求；`Budget.SendThenNoReply` 发送成功后无回复只用剩余预算等待；`Budget.ZeroAndOne` 覆盖离线 0 ms（无 poll、无接收尝试）、离线 1 ms（向上取整为 1 ms poll）与已连接 0 ms 已提交超时后旧 REQ 隔离并由下次调用重建；`Budget.LongSlice` 在 300 ms 预算中以 250 ms 长分片核对显式时钟算术并记录真实耗时调度偏差。CTest `T015` 以 `FAIL_REGULAR_EXPRESSION` 拒绝零匹配、跳过或禁用输出。
- `T016`：默认树 CTest 以 `cmake -E env LD_PRELOAD=<shim>` 运行 `tests/integration/rebuild.cpp` 的 4 个 `Rebuild.*` GTest（`tests/support/delay_peer.hpp`/`delay_peer.cpp` 为测试内置双连接 ZMTP 时序夹具，仅用于 S03/S06 故障实验，不作直连证据；最小限额树不编译且不注册）：`Rebuild.LateA` 在握手后缓冲 A 完整请求，A 提交后超时并由原句柄重建新 REQ 发起查询 B，断言 `reply_b==id_b`、无 A 请求交付、A 未执行且 `a_pending_after_idle` 保留未决标志，B 空闲回复后才放行 A，`executions_a==1` 且 A 旧连接回复尝试丢弃、A 未被重发（同一夹具事件顺序记录 handshake/buffered/B request+reply/A request+execute+reply）；`Rebuild.LateReply` 让对端执行 A 后等待旧连接断开再释放延迟回复并回到待收，随后 B 只收到自身回复、事件顺序为 A execute→old closed→reply A→await receive→B request→B reply；`Rebuild.Fault` 对重建时的 `zmq_socket` 单独注入 `ENOMEM`/`EFAULT`，断言分别返回 `NOMEM`/`IO`、命中 1 次且命中记录匹配、无 B 发送/提交、A 未重发且无额外对端观察、未决标志保留、随后仅可关闭（再次调用 `STATE`、关闭 `OK`）；`Rebuild.Budget` 对重建 `zmq_socket` 注入一次 200 ms 延迟直通，在 500 ms 单预算下核对 B 已提交但接收等待只余约 300 ms（显式截止点算术与真实耗时均在预算内），证明重建计入 B 预算。CTest `T016` 以 `FAIL_REGULAR_EXPRESSION` 拒绝零匹配、跳过或禁用输出。
- `T017`：默认树 CTest 直接运行 `tests/integration/concurrency.cpp` 的 `Concurrency.*` GTest（`Concurrency.Reopen` 与 `Concurrency.RebindBusy`；仅公开头、共享库 `ibcs` 与测试端口辅助，不加载 shim，最小限额树不编译且不注册）：`Concurrency.Reopen` 由六个独占线程分别拥有 CTRL/JOB/RESULT 的客户端/接收端与模拟算法服务端/发送端句柄；CTRL/JOB/RESULT 使用不同标记 token，JOB 服务端接收请求后在释放屏障前保持不应答，CTRL 在 JOB 等待及 RESULT 关闭窗口内持续查询并核对 `ctrl_reply==ctrl_token`、`result_token!=ctrl_reply`、`implicit_stops==0` 与算法运行状态/实例不变；RESULT 接收线程收到本地退出标志后由所有者关闭并按有界重试重开，发送端监听端点在两轮重绑中快速关闭并同址重开（有界重试显式 IO，失败后改选新地址并记录原/新地址、尝试次数、IO 次数、关闭/重绑耗时与通道代次），三批结果逐帧核对批次、序号、代次、token、实例与新旧不串包，并记录查询响应延迟、通道地址与六个所有者线程标识；断言每个句柄仅由打开者操作且无跨线程销毁，关闭 RESULT 不影响 CTRL/JOB 且共享 context 不终止；`Concurrency.RebindBusy` 先快速关闭监听端并让另一监听占用同址端口，核对再次打开返回显式 `IBCS_IO` 且输出为空，释放占用后经有界重试同址打开成功并记录尝试次数、IO 次数与重试耗时；临时副本负对照（关闭时 shutdown 共享 context、跨线程关闭、关闭触发 STOP/清除运行状态、新旧批次混用）均被对应断言检出，产品源码未修改。CTest `T017` 以 `FAIL_REGULAR_EXPRESSION` 拒绝零匹配、跳过或禁用输出。
- `T018`：默认树 CTest 直接调用 `tests/support/run_pair.py --bin-dir <build> --case loop --protocol-binary <ibcs_unit_tests>`（最小限额树不声明场景目标且不注册）；驱动先运行 `tests/unit/wire.cpp` 的 `Fixture.Decode` GTest 并核对执行 1 个、通过 1 个、退出 0，再分配三个互异回环端口（同时绑定分配，竞争重选上限 32 次）、创建含 `case`/`source`/`count`/`input_bytes`/`output_bytes`/`interval_ms`/`processing_ms`/`pause_at`/`payload_hex` 与共享 `vector_hex` 的 PROFILE，启动 `ibcs_scenario_card`（绑定 JOB、写就绪标记并打印 ready）后启动 `ibcs_scenario_host`（仅按需打开 JOB RPC 客户端），核对两个独立 PID、退出码、卡端就绪先于主控、双端独立 JSON Lines 事件文件（操作、实例、批次、序号、长度、状态、本地单调时间及帧/载荷十六进制，时间单调）与清理；`wire.{hpp,cpp}` 固定 46 字节网络序头（kind/status 两个 u8、op/instance/run/source/seq 五个 u64、data_len 一个 u32 后接数据，`data_len` 等于剩余量且 API 实参含头），`Fixture.Decode` 覆盖含 `00` 向量往返、伪造 `data_len` 大 1、截短头、截短体/尾随字节及 `0xFFFFFFFF`/回绕维度拒绝，场景配置按 `IBCS_MAX_MESSAGE_BYTES` 校验可容纳完整帧；`loop` 由两端对同一组六条向量（合法含 `00`、长度大 1、截短头、`0xFFFFFFFF`、回绕维度、截短体）各自 `decode` 并写一致判定，再经公开 C ABI 传输一条合法 Event（整帧 50 字节、载荷 `41 00 FF 42`），核对双端帧十六进制逐字节相同、固定字段与载荷回显、进程独立退出；临时副本负对照覆盖缺失解码行为、移除长度校验、错误字节序、卡端判定不一致与卡端挂起超时回收，均被对应断言检出，产品源码未修改。
- `T019`：默认树 CTest 直接调用 `tests/support/run_pair.py --bin-dir <build> --case S01`（最小限额树不声明场景目标且不注册）；`tests/scenarios/locate.{hpp,cpp}` 定义 S01 测试业务载荷（12 字节请求、48+8×目标数应答、48 字节观测、28 字节触发、80+8×目标数决策）、共享卡端采集时钟与可靠触发标记，`host.cpp`/`card.cpp` 扩展 `S01` 分支；`pair S01` 共 13 步：A 注入触发后合格流帧（缓存帧 81 捕获 tick 10，推理延迟到触发 tick 之后完成）选 82 得目标 `[201,202]` 而非 81，B 触发新采 83（标记等于 B 操作号）得成功空集合且不沿用 A 位姿，`stale_only`（仅触发前缓存）为 `UNAVAILABLE`，`no_qualified` 为 `UNAVAILABLE`；另核对工件切换（请求工件 2、决策前切到 3、回复工件 2 被拒）、模型未就绪与推理失败均 `call` 状态 `OK` 且清空旧位姿；允许历史观测的 `ALLOW_HISTORY` 分支仅在 `validForHistory` 有效域内接受缓存 81，单列为 V-23 候选对照（不推定 R-30 已批准）；临时副本基线通过，负对照 `arrival_only`（仅按到达次序/忽略触发边界误收 81）、`reuse_old_pose`（失败/空集合沿用旧位姿）与 `ignore_artifact_switch`（跳过工件切换校验）构建成功且 `check_case T019` 退出 8，均被对应断言检出，产品源码未修改。
- `T020`：默认树 CTest 直接调用 `tests/support/run_pair.py --bin-dir <build> --case S03 --case S06`（最小限额树不声明场景目标且不注册）；`tests/scenarios/control.{hpp,cpp}` 定义 S03/S06 控制业务载荷（12 字节请求、48 字节应答、104 字节主机决策、56 字节卡端服务快照）、S03 29 步脚本（26 次线上请求、3 次本地受阻冲突）与 S06 两阶段子例，`host.cpp`/`card.cpp` 扩展 `S03`/`S06` 分支，`delay_peer.{hpp,cpp}` 增加固定回环端口监听与业务应答钩子以复用 T016 双连接延迟逻辑。`Control.Pending` 断言 `accepted != running` 且 `pending_a and conflicting_starts == 0`：S03 先受理 START A（`ACCEPTED/STARTING`、`accepted=1`、`running=0`）后在待生效时令 QUERY 返回空闲采样，主控保留未决操作并本地阻止冲突 START（`conflicting_starts=0`、`auto_retries=0`），如实记录卡端真状态（待激活 Starting）与旧批次观测；另覆盖立即成功、未就绪拒绝（`call` 仍 `OK`、业务 `REJECTED`）、不可抢占停止中（STOP `ACCEPTED/STOPPING`、停止中 QUERY、STOP 完成后 IDLE、旧批次 7 观测拒绝进入批次 8）及执行后回包超时（卡端执行 run 9、门控后迟到回复，主控超时记未知且不声明失败，随后 QUERY 确认 run 9）。`S06` 延迟请求到达子例中 peer 缓冲 A、B QUERY 返回空闲，主控保留未决并阻止冲突，放行后 A 执行且 B 不串收；旧连接断开后延迟回复子例按 execute→oldClosed→replyA→awaitReceive→B request→B reply 顺序验证旧回复不进入重建连接上的 B，旧连接写失败，A 仅执行一次。临时副本基线通过，六类负对照（空闲清除 pending/放行冲突、超时直接声明失败、旧回复串入 B、自动重发 A、受理当运行、旧批次观测进入下一批）构建成功且 `check_case T020` 退出 8，均被对应断言检出，产品源码未修改。
- `T021`：默认树 CTest 直接调用 `tests/support/run_pair.py --bin-dir <build> --case S02 --case S05`（最小限额树不声明场景目标且不注册）；`tests/scenarios/result.{hpp,cpp}` 定义 S02/S05 观测业务载荷（版本/标志/保留/目标数 8 字节头后接网络序目标列表）、控制请求 12 字节、应答 40 字节、S05 查询决策 64 字节与主机汇总 168 字节，以及双本地观察者与事件记录；`host.cpp`/`card.cpp` 扩展 `S02`/`S05` 分支。S02 主控先打开 RESULT 再打开 CTRL 并发 START，卡端先发送启动前旧批次观测（主控以无生效批次拒绝），START 生效后依次发送 2、0、0、3 个正常目标（两次成功空集合序号 101、102 不同且严格递增）、一次业务失败（`Event.status=1`，不得当作成功空帧）、一次错误来源观测、一次接收超时（120 ms 单预算返回 `TIMEOUT`，卡端无心跳帧）、STOP 前本地撤销批次资格后卡端发送的停止后旧批次观测，以及新批次 START 后切换期间的旧批次观测与新批次 2、0 目标；主控按实例、批次、来源、来源序号与业务状态校验，合格结果分发给两个本地观察者，无逐帧请求；`Result.Empty` 断言 `counts == [2,0,0,3]`、`seq[1] != seq[2]` 且 `stale_deliveries == 0`。S05 由控制线程与结果接收线程分别独占 CTRL 与 RESULT 句柄并在事件中记录所有者线程标识，结果线程在采信 2 条批次一观测后置退出标志并由所有者关闭 RESULT，控制线程在关闭窗口内持续 QUERY 至少 3 次并记录回复，随后结果线程重新打开 RESULT 继续接收、核对批次后恢复，批次切换前撤销原批次资格并拒绝旧批次观测，两个通道所有者互异且只关闭自身句柄。临时副本基线通过，八类负对照（失败伪造成功空帧、复用序号、超时伪造空帧、过期批次仍分发、START 生效前采信、忽略来源校验、先打开 CTRL 后打开 RESULT、S05 跳过关闭窗口查询等待）构建成功且 `check_case T021` 退出 8，均被对应断言检出，产品源码未修改。
- `T022`：默认树 CTest 直接调用 `tests/support/run_pair.py --bin-dir <build> --case S04`（最小限额树不声明场景目标且不注册）；`tests/scenarios/binary.{hpp,cpp}` 定义 S04 测试业务协议（Event.data 为原始张量字节的反转操作；16 字节版本/保留/行/列/元素字节数元数据加输入张量的逆序循环非等长操作，目标长度先做零维度、乘法溢出与最大载荷校验；空输入统一按约定业务拒绝 `EMPTY_INPUT`；业务拒绝回带任务号，短头或服务端接收区不足无法取得内容时回约定无任务号通用拒绝 `GENERIC_REJECT`），`tests/scenarios/wire.{hpp,cpp}` 增加 `decodeHeader` 与溢出安全的 `validateEventFrame`（最小头长、声明长度等于剩余、头加声明长度不溢出且不超过 M），`host.cpp`/`card.cpp` 扩展 `S04` 分支；`pair S04` 共 20 步脚本（19 次线上交换与 1 次本地 M+1 探针）：首步 `41 00 FF 42` 整帧 50 字节、数据段 4 字节，卡端反转输出 `42 FF 00 41` 且 `reply.op == request.op`，`Binary.Reverse` 断言 `reply.data == bytes.fromhex("42 FF 00 41") and reply.op == request.op`；另核对空段拒绝（seq 5/15）、等长容量（seq 1/2/4/12/20）、回复容量少 1（seq 3 `TOO_SMALL`、长度 50、哨兵不变、不可重取后 seq 4 新向量成功）、接收容量少 1（seq 11 卡端 `TOO_SMALL`、实际长度 50、哨兵不变并回通用拒绝，seq 12 恢复）、回复容量余量哨兵（seq 13 容量 64 对 56）、本地 M+1（seq 19 帧 4194305 字节 `LIMIT`、长度 0、哨兵不变、卡端无记录且 seq 20 恢复）、短头 45 字节（seq 6 通用拒绝）、声明长度大 1/0xFFFFFFFF/回绕 0xFFFFFFD6（seq 7–9 业务拒绝不计算）、未知操作（seq 10）、维度为零/相乘溢出/超限（seq 16–18 拒绝不计算）、逆序循环扩展 `42 FF 00 41 42 FF 00 41 42 FF`（seq 13）与收缩 `05 04 03`（seq 14）及不同长度向量不复用旧响应；临时副本八类负对照（`accept_length_mismatch`、`string_read`、`compute_invalid_dims`、`empty_returns_ok`、`reuse_old_response`、`truncate_output`、`overwrite_sentinel`、`cyclic_wrong_order`）覆盖接受长度不符、按零截断字符串读取、非法/超限维度仍计算、空段返回成功、不同长度复用旧响应、输出截断、`TOO_SMALL` 覆盖哨兵与循环顺序错误八类，均被对应断言检出，产品源码未修改。
- `T023`：默认树 CTest 直接调用 `tests/support/run_pair.py --bin-dir <build> --case S07`（最小限额树不声明场景目标且不注册；`build/ordered` 顺序树只注册并执行 `T023`）；`tests/scenarios/result.{hpp,cpp}` 的 S07 夹具在公开 C ABI 上实现慢消费策略：同一批次先产生 1 至 5 条小观测，再按序号把载荷从 256 KiB 升级到 512 KiB、1 MiB、2 MiB、3 MiB 形成有限持续压力，直到卡端 `ibcsSendMessage` 返回 `TIMEOUT` 取得背压证据（未触发则写失败标记且不宣称通过）；卡端 RESULT 与 CTRL 分属两个所有者线程，主控 RESULT 与 CTRL 分属两个所有者线程。主控先暂停消费并写 `pause`，控制线程每 2 ms 并行 QUERY 并记录回复延迟；卡端取得背压后写 `.s07.pressure`，默认配置（`IBCS_RESULT_PREFER_LATEST=1`）只覆盖尚未提交的待发旧值（`overwrite` 旧序号无发送成功记录）并由主控按至多 4 条/轮清理积压，轮内只采信最新有效观测（`supersede` 旧观测并记录缺口 `gap_delta`），旧结果不回写当前状态；顺序配置（`=0`）不覆盖、暂停上游、超时后重试同一序号同一帧，并在 CTRL 回复中显式反馈背压/过载/暂停/重试计数，主控逐条核对连续 1..25 且缺口上报。两种配置恢复前均等待压力标记与 CTRL 反馈可见，恢复后 `accepted_seq == sorted(set(accepted_seq))`、`rpc_missing == 0`，记录等待、到达间隔（不虚构跨板帧龄）、CTRL 延迟与双端 VmHWM 内存峰值；`tests/support/run_pair.py` 从构建 `CMakeCache.txt` 核对编译策略，并验证策略记录、标记、RPC 关联、默认每轮最新选择/最终最新状态、顺序连续无跳过、过载/重试/覆盖归属、背压证据、资源记录与 `SlowConsumer.Order` 断言；默认树与 `build/ordered` 分别显式构建场景目标且不共用缓存或二进制；临时副本负对照覆盖 `latest_pick_oldest`、`old_result_rewrites_state`、`ordered_reuse_duplicate`、`ordered_silent_drop_no_overload`、`no_pressure_claim`、`rpc_missing_reply`、`cross_batch_mix` 与 `timeout_zero_dropped`，均构建成功且对应 `check_case` 退出 8、由断言检出，产品源码未修改。
- `T024`：默认树 CTest 直接调用 `tests/support/run_pair.py --bin-dir <build> --case S08`（最小限额树不声明场景目标且不注册；`build/ordered` 顺序树只注册并执行 `T023`）；`tests/scenarios/control.{hpp,cpp}` 定义 S08 12 字节控制请求、48 字节应答与主机状态机，`tests/scenarios/result.{hpp,cpp}` 定义 S08 72 字节记录、18 字段主机汇总、观测窗口资格与双端脚本，`tests/scenarios/wire.{hpp,cpp}` 支持可选 `instance=` PROFILE 键，`host.cpp`/`card.cpp` 扩展 `S08` 分支。`pair S08` 分 `execute` 与 `silent` 两相位：X=`0x58303031`、Y=`0x59303032` 为两个不同整型实例代号（符号标签 X/Y），复用 run 7 与 seq 7。`execute` 相位卡端 X 接收 START 后执行 `RUNNING/7/70`、发送旧 X/7 seq 7 观测并在回复前关闭退出；主控 START 超时结束等待并记录发现、撤销旧资格、保留旧操作结果未知；驱动以 Y 重启卡端后主控 QUERY 依次得到 Y 未就绪（先拒绝采信）、空闲（保留未决与未知、不自动发出冲突 START 并记录 guard）、run 8 批次不符、owner 99 归属不符与 Y/7/70 核验恢复，恢复后先采信 `Y/7` seq 7 与 seq 8 并拒绝注入旧 X/7 seq 7。`silent` 相位主控先确认 X/7 并采信 seq 5、6，卡端 X 在无控制操作时等待标记后静默退出，驱动以 Y 重启；卡端 Y 先注入旧 X/7 seq 7（在发现前窗口单列采信，时间位于重启后、发现前），再发送未知实例 Y/7 seq 7 触发发现并撤销旧资格；QUERY 未就绪先拒绝，Y/7/70 核验恢复后采信 Y/7 seq 7、seq 8 并拒绝旧 X/7。驱动核对双端事件、`Restart.Timeline`（`x_exit<=restart<=y_ready` 且 `restart<discover<recover<first_accept`，同主机单调时钟不虚构跨板帧龄）、`Restart.Instance` 断言 `all(e.instance == "Y" for e in accepted_after_recovery)` 与 `replay_count == 0`、恢复前零采信、发现前窗口单列与主机汇总（execute 保留 `old_operation_unknown=1`）；初始红灯（占位夹具仅写 decode/ready，`check_case T024` 退出 8 且由 `Restart.Instance: no valid Y sample accepted after recovery` 等断言检出）与临时副本九类负对照（`accept_old_x_after_discovery`、`accept_before_recovery`、`recovery_at_discovery`、`auto_replay_start`、`accept_not_ready`、`silent_skip_discovery_wait`、`pre_discovery_as_post_recovery`、`clear_old_unknown_on_recovery`、`skip_batch_owner_verify`）均构建成功且 `check_case T024` 退出 8、由对应断言检出，产品源码未修改。
- `T025`：默认树 CTest 直接调用 `tests/contract/install.py --t025`（最小限额树与顺序策略树不注册）；消费方 `main.c`/`main.cpp` 无参数模式保留 T011 五函数类型绑定与入口状态检查，带 `CASE CTRL JOB RESULT PROFILE` 时分别以 C11/C++17 独立主控最小客户端经 T018 46 字节测试协议驱动 `ibcs_scenario_card`：主控按合法角色调用 open、call、recv、close（S01 13 次 call、S02 先开 RESULT 后 CTRL 并 4 次 call/12 次 recv/2 次 close、S03 26 次 call 含 120 ms 执行后回包超时与 `.gate.timeout` 门控、S04 20 步含本地 `IBCS_MAX_MESSAGE_BYTES+1` `LIMIT`、反转 `42 FF 00 41` 与逆序循环长度校验），另以 `local` 本地配对 STREAM_TX（bind 服务端）/STREAM_RX 执行一次合法 send/recv（主控请求句柄不发送）；每种语言各链接全部五函数（`nm -D --undefined-only` 恰含五公开符号）。`install.py --t025` 在默认与覆盖（M=8388608、SNDHWM=2、RCVHWM=3、默认超时=0、择新=0）干净安装树构建消费方，复用布局/导出/库/RPATH/头来源/宏传播检查，核对运行时 `CONSUMER_CONFIG` 宏值与 `CONSUMER_OPS` 合法角色调用计数，收集 `CONSUMER_PATH`/`CONSUMER_LOCAL` 输出并断言 `paths_c == paths_cpp == {"S01","S02","S03","S04"}`、`failed == 0`、`skipped == 0`；卡端夹具经 `--card-ld-library-path` 加载构建树默认库，安装消费方加载对应干净前缀库。初始红灯（占位消费方缺场景行为，`check_case T025` 退出 8）与临时副本基线通过、七类负对照（`missing_binding` 缺 `ibcsSendMessage` 引用、`missing_scenario` 漏 S04、`skipped_case` 跳过 S03、`failed_case` S02 目标不符、`header_origin` 额外源码头路径、`macro_override` 额外 `IBCS_SNDHWM=7`、`library_load` 链接构建树库）均构建成功且 `check_case T025` 退出 8、由对应断言检出，产品源码未修改；`verify.sh` 外层另调度 m38/ordered 独立树并拒绝嵌套递归，自测 57 项。
`ibcs_peer` 仅在 `IBCS_BUILD_TESTS=ON` 时构建，供测试复用；T012 起同一目标提供独立对端模式，T013 起支持 `multipart`/`oversize` 模式并设置 64 MiB 的 `maxmsgsize`（大于最小 M=38），仍只链接 `cppzmq`（传递 `libzmq`）而不链接 `ibcs`，无参数时保留 T001 探针入口；T014 起测试专用共享库 `ibcs_fault_shim`（`tests/support/fault_shim.cpp`、`tests/support/fault_shim.hpp`）仅在默认树构建并单独链接 `dl`，由 CTest `T014`/`T015` 通过 `cmake -E env LD_PRELOAD=<shim>` 仅注入 WSL 测试子进程；T015 起该 shim 增加 `zmq_poll`/`zmq_connect` 拦截、poll 提前返回 0/虚假就绪/延迟注入与调用事件日志，T016 起增加 `IBCS_FAULT_INJECT_DELAY` 延迟直通模式（延迟后转发真实调用，用于重建预算核对），不安装、不链接进产品、不进入最小限额树。`ibcs_core` 为默认隐藏符号的 PIC 静态库（T003 起含 `src/endpoint.cpp`，T004 起加入 `src/deadline.cpp`，T005 起加入 `src/context.cpp` 并以 PRIVATE 链接 `cppzmq`，T006 起加入 `src/transport.cpp`，T007 起加入 `src/channel.cpp`，以 PRIVATE 接收 `IBCS_CONFIG_DEFINITIONS`），由测试与共享库 `ibcs` 私有链接；`ibcs` 为 T007 建立的 `src/api.cpp` 共享库，默认隐藏与 `VISIBILITY_INLINES_HIDDEN`，PRIVATE include `src/`、PRIVATE 链接 `ibcs_core`，PUBLIC include 使用构建与安装接口并提供 `include/` 与 `IBCS_CONFIG_DEFINITIONS`，链接 `-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/src/ibcs.map` 限定仅五个公开名称可导出（当前实现并导出 `ibcsOpenChannel`、`ibcsCloseChannel`、`ibcsCallChannel`、`ibcsSendMessage`、`ibcsRecvMessage` 五个公开名称；T011 起按 `cmake/IBCSConfig.cmake.in` 安装到 `<prefix>/include/ibcs.h`、`<prefix>/include/ibcs_config.h`、`<prefix>/lib/libibcs.so` 与 `<prefix>/lib/cmake/IBCS/IBCSConfig.cmake`，导出目标 `IBCS::ibcs` 并传播 `IBCS_CONFIG_DEFINITIONS`，`ibcs_core`、测试目标与 `ibcs_peer` 不安装）。T008 在 `src/transport.cpp` 实现流 `send`/`recv` 与预算等待，在 `src/channel.cpp` 实现流 `sendMessage`/`recvMessage` 与失败失效，在 `src/api.cpp` 增加两 C 入口；T009 在 `src/channel.cpp` 实现 `callChannel` 与 REP `sendMessage`/`recvMessage` 阶段，在 `src/api.cpp` 实现 `ibcsCallChannel` 入口保护。`ibcs_unit_tests` 仅在 `IBCS_BUILD_TESTS=ON` 时构建（T006 起含 `tests/support/ports.cpp`，T018 起含 `tests/unit/wire.cpp` 与 `tests/scenarios/wire.cpp` 场景事件协议夹具），包含 `tests/` 头文件目录以引用 `tests/support/ports.hpp`，直接引用内部头时单独链接 `cppzmq`；`ibcs_contract_tests` 仅在 `IBCS_BUILD_TESTS=ON` 时构建（T008 起含 `tests/contract/stream.cpp`，T009 起含 `tests/contract/rpc.cpp`，T010 起含 `tests/contract/arguments.cpp`），仅链接 `ibcs` 与 `GTest::gtest_main`；`ibcs_integration_tests` 仅在 `IBCS_BUILD_TESTS=ON` 时构建（T012 起含 `tests/integration/wire.cpp` 与 `tests/support/peer_process.cpp`，T013 起默认树加入 `tests/integration/frame.cpp`，T014 起默认树加入 `tests/integration/fault.cpp`、单独链接 `dl` 并依赖 `ibcs_fault_shim`，T015 起默认树加入 `tests/integration/budget.cpp`，T016 起默认树加入 `tests/integration/rebuild.cpp` 与 `tests/support/delay_peer.cpp`（测试内置时序夹具，不新增独立目标、不安装），T017 起默认树加入 `tests/integration/concurrency.cpp` 与 `tests/support/ports.cpp`（端口辅助解除内部端点依赖，新增文本地址解析辅助，仅测试支持且不安装），T018 起默认树加入 `tests/unit/wire.cpp` 与 `tests/scenarios/wire.cpp`，最小限额树只含 `frame.cpp` 与 `peer_process.cpp`；仅通过 `tests/` 与 `ibcs` 的 PUBLIC include 获得公开头，链接共享库 `ibcs` 与 `GTest::gtest_main`，并以编译定义传入 `ibcs_peer` 可执行文件路径）。场景可执行文件 `ibcs_scenario_host` 与 `ibcs_scenario_card` 在非最小限额树以 `EXCLUDE_FROM_ALL` 声明（`tests/scenarios/host.cpp`/`card.cpp` 与 `wire.cpp`/`locate.cpp`/`control.cpp`/`result.cpp`/`binary.cpp`，并复用测试支持 `tests/support/delay_peer.cpp` 作为 S06 时序夹具），只包含公开头并链接 `ibcs`，不依赖 GTest、内部头或 cppzmq；`wire.{hpp,cpp}` 的 PROFILE 支持可选 `instance` 键供 S08 驱动在重启时重写实例代号；`tests/support/run_pair.py` 仅使用 Python 标准库，支持 `loop`、`S01`、`S02`、`S03`、`S04`、`S05`、`S06`、`S07` 与 `S08` 场景驱动（`S06` 夹具仅用于故障实验，不作 V-18/V-19 直连证据）。

## 安装与独立消费方

`ibcs` 目标可安装到独立前缀，导出两个公开头、共享库与 CMake 包配置 `IBCS::ibcs`：

~~~sh
export HOST_STAGE="$PWD/build/stage"
cmake --install build/host --prefix "$HOST_STAGE"
cmake -S tests/contract/consumer -B build/consumer -G Ninja \
  -DIBCS_DIR="$HOST_STAGE/lib/cmake/IBCS"
cmake --build build/consumer
LD_LIBRARY_PATH="$HOST_STAGE/lib:$HOST_DEPS/lib" \
  build/consumer/ibcs_consumer_c
LD_LIBRARY_PATH="$HOST_STAGE/lib:$HOST_DEPS/lib" \
  build/consumer/ibcs_consumer_cpp
~~~

消费工程 `tests/contract/consumer/CMakeLists.txt` 仅使用 `find_package(IBCS CONFIG REQUIRED)` 与 `IBCS::ibcs`，C11 与 C++17 源文件分别绑定五函数精确类型并核对角色与状态码；`tests/contract/install.py` 还会配置显式覆盖构建检查宏定义传播。T025 起同一消费方支持无参数入口检查与 `CASE CTRL JOB RESULT PROFILE` 场景模式（`S01`/`S02`/`S03`/`S04`/`local`），可经 `run_pair.py --consumer-bin CONSUMER --consumer-lang c11|cpp --card-ld-library-path PATH --case local --case S01 ...` 驱动；`install.py --t025 [--t025-artifacts DIR]` 在默认与覆盖干净安装树构建并运行两种语言消费方，收集四场景路径与本地服务端发送正例（工件含干净安装树清单、导出符号、消费方未定义符号、`ldd`、编译命令、宏值与双端事件）。T026 将复用同一消费工程做目标交叉链接。运行时 `libibcs.so` 安装产物不内嵌构建树 RPATH，部署按 06 §4.3 由安装前缀、`LD_LIBRARY_PATH` 或 `ldconfig` 提供 `libibcs.so` 与 `libzmq.so.5` 的搜索路径。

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

## 后续接入

主机构建与 CTest 已于 T001 接入 `./scripts/verify.sh`；T011 起同一入口经 CTest `T011` 执行安装与独立消费验证，T012 起经 CTest `T012` 执行独立对端透明传输验证，T013 起经 CTest `T013` 执行容量边界与多帧污染验证，T014 起经 CTest `T014` 以 `LD_PRELOAD` 子进程执行关闭及分配故障注入，T015 起经 CTest `T015` 以 `LD_PRELOAD` 子进程执行离线与单预算验证，T016 起经 CTest `T016` 以 `LD_PRELOAD` 子进程执行迟到请求、旧应答与重建验证，T017 起经 CTest `T017` 执行并发通道隔离验证，T018 起经 CTest `T018` 由 `tests/support/run_pair.py` 先运行协议夹具 `Fixture.Decode` 再驱动两场景进程执行 `loop`（`verify.sh` 在 CTest 前显式构建两场景目标；`build/m38` 最小限额树由外层单独调度），T019 起经 CTest `T019` 由同一驱动执行 `S01` 单次定位及取帧反例，T020 起经 CTest `T020` 由同一驱动以 `--case S03 --case S06` 执行启停、查询和未决操作及 S06 延迟子例，T021 起经 CTest `T021` 由同一驱动以 `--case S02 --case S05` 执行连续观测与有效空结果及 RESULT 独立重开子例，T022 起经 CTest `T022` 由同一驱动以 `--case S04` 执行主控供数往返与 S04 反转/逆序循环、容量/维度/非法输入拒绝子例，T023 起经 CTest `T023` 由同一驱动以 `--case S07` 执行双配置慢消费与背压验证（默认树与独立 `build/ordered` 顺序树分别配置、显式构建与调度，顺序树只注册并执行 `T023`；`verify.sh` 仍构建默认树并核对 23 项实际用例计数），T024 起经 CTest `T024` 由同一驱动以 `--case S08` 执行重启隔离两相位（`execute` 与 `silent`）验证，驱动重启卡端并核对 `Restart.Instance` 断言与三时刻时间线（`verify.sh` 仍构建默认树并核对 24 项实际用例计数），T025 起经 CTest `T025` 由 `tests/contract/install.py --t025` 在默认及覆盖干净安装树构建 C11/C++17 独立消费方并驱动四条主场景与本地配对发送（`verify.sh` 构建默认树场景目标后核对 25 项实际用例计数，并由外层调度 `build/verify-m38` 仅 `T013` 与 `build/verify-ordered` 仅 `T023`，设置嵌套递归守卫），后续任务继续注册同名 CTest 并保持实际用例计数核对，同步更新本页与 [testing.md](testing.md)。
