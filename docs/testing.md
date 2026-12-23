# IBCS · 检查范围与测试

2026-12-23 · 当前阶段为实现与验证（六份设计文档与 [IBCS 实施计划 v1.0](superpowers/plans/2026-12-23-ibcs-implementation.md) 已获批，范围 T001–T036）。T001 已建立主机依赖前缀、CMake 主机构建与 CTest 入口；T002 已创建公开头 `include/ibcs.h`、`include/ibcs_config.h`、内部 M7 配置常量 `src/config.hpp` 与配置矩阵主机测试；T003 已实现 M4 端点解析与复制、隐藏 PIC 的 `ibcs_core` 静态库与单元测试 `tests/unit/endpoint.cpp`；T004 已实现 M5 单调等待预算 `IBCS_DEADLINE_T` 与单元测试 `tests/unit/deadline.cpp`；T005 已实现 M6 共享 context `src/context.hpp`/`src/context.cpp` 与单元测试 `tests/unit/context.cpp`；T006 已实现 M3 四角色 socket 创建与回滚 `src/transport.hpp`/`src/transport.cpp`、端口辅助 `tests/support/ports.hpp`/`tests/support/ports.cpp` 与单元测试 `tests/unit/socket_open.cpp`；T007 已实现 M2 句柄开关 `src/channel.hpp`/`src/channel.cpp`、M1 C ABI 保护 `src/api.cpp`、共享库 `ibcs`（`src/ibcs.map` 导出白名单）与契约测试 `tests/contract/lifetime.cpp`；T008 已实现 M3 单帧流收发与预算等待 `IBCS_SOCKET_T::send`/`recv`、M2 流方向/上限/阶段 `sendMessage`/`recvMessage`、M1 `ibcsSendMessage`/`ibcsRecvMessage` 与 `Stream.*` 契约测试 `tests/contract/stream.cpp`；其余通信入口与产品测试尚未创建。本页记录测试环境、当前检查范围、尚未验证的事项与缺口，以及后续产品测试的接入方式。

## 测试环境

按用户 2026-12-23 指示，所有测试用例（含模拟场景）的开发、构建与模拟测试运行均在当前 Windows 主机的 WSL 内完成，单台主机内的各角色进程通过本地网络 IP 经 TCP 通信：

- **环境**：WSL2 `Ubuntu-22.04`（内核 `6.18.58.1-microsoft-standard-WSL2`）；仓库在 WSL 中的路径为 `/mnt/c/tangyapeng/wsl_workspace/ibcs`（对应 Windows 路径 `C:\tangyapeng\wsl_workspace\ibcs`）。
- **通信方式**：模拟测试通过本地网络 IP 经 TCP 通信，使用回环地址（`127.0.0.1`）或 WSL 本地网卡 IP（2026-12-23 快照：`eth0 172.18.58.243/20`），不依赖物理双板或 PCIe 虚拟网卡。IP 为当日快照，WSL 重启后可能变化；用例使用测试辅助分配的空闲端口，不写死 IP 或端口（与[06 详细设计 §9.1](superpowers/specs/2026-12-22-ibcs-06-detailed-design.md)一致）。
- **工具链与依赖快照（2026-12-23 T001 核对）**：系统工具链 GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1。主机依赖安装于独立前缀 `/home/tangyp/ibcs-deps/host`（源码 `/home/tangyp/ibcs-deps/src`，2026-12-23 按固定标签从 GitHub 克隆并核对提交）：libzmq 4.3.5（提交 `622fc6dde99ee172ebaa9c8628d85a7a1995a21d`，`lib/libzmq.so.5.2.5`，ELF64 x86_64，SONAME `libzmq.so.5`）、cppzmq 4.10.0（提交 `c94c20743ed7d4aa37835a5c46567ab0790d4acc`，`include/zmq.hpp`）、GoogleTest 1.14.0（提交 `f8d7d77c06936315286eb55f8de22cd23c188571`，仅主机测试）、clang-format 14.0.6（`~/.local/bin/clang-format`）。系统 `libzmq3-dev`、`cppzmq-dev` 仍缺；系统 GTest 1.11.0-3 不满足 1.14.0 EXACT。项目配置只用 `CMAKE_PREFIX_PATH` 前缀的 `CONFIG EXACT`（`NO_DEFAULT_PATH`），不选用系统包；准备命令与已核对校验值见 [build.md](build.md) 与 `evidence/V-03/2026-12-23-dev/T001/01/environment.txt`。
- **边界**：WSL 模拟测试用于开发、构建与预验证，不能替代 R-25 / V-19 要求的真实主控 + TPU 卡经 PCIe 虚拟网卡的四场景实测门禁；WSL 环境运行结果不得作为 V-19 通过证据。

## 当前检查范围（./scripts/verify.sh）

1. 必需文档存在且非空：`AGENTS.md`、`CLAUDE.md`、`.cursor/rules/project.mdc`、`docs/architecture.md`、`docs/conventions.md`、`docs/build.md`、`docs/testing.md`、`docs/superpowers/README.md`、`docs/superpowers/handoffs/STATUS.md`、`docs/superpowers/handoffs/README.md`、`docs/superpowers/handoffs/NEXT.md`、`docs/requirements/README.md`、`docs/requirements/01-input.md`、`docs/requirements/02-spec.md`、`docs/requirements/03-verification.md`、`docs/requirements/check.py`。
2. `AGENTS.md` 不超过 100 行。
3. `CLAUDE.md` 只写一行 `@AGENTS.md`；`.cursor/rules/project.mdc` 设置 `alwaysApply: true` 且只引用仓库根目录 `AGENTS.md`。
4. 若 `docs/superpowers/plans/` 存在 `README.md` 以外的文件，则 `docs/superpowers/specs/*.md` 中必须至少有一份文件顶部元数据含唯一的 `status: approved`。正文示例、草稿和已替代版本不计。
5. 设计文档（`docs/superpowers/specs/*.md`）元数据与职责边界检查：顶部元数据须含 `date` 与唯一 `status`（`draft`/`approved`/`superseded`）；不得包含后续计划、任务清单、进度/交接、评审要点等设计职责外内容（代码块内示例除外）。规则见 [conventions.md](conventions.md) “编写或修改设计文档（Superpowers 规范）”。
6. 发现自写 C/C++ 源码时检查基础静态规则：禁止 TAB；禁止定义以 `__` 或 `_` 加大写字母开头的保留宏名。排除 `.git/`、`refs/`、`build/`、`third_party/`、`third-party/`、`3rdparty/`、`vendor/`、`external/`、`generated/`、`node_modules/`、`dist/`、`out/`、缓存目录及生成代码文件（`*.generated.*`、`*_generated.*`、`*.g.*`、`*.pb.*`）。当前自写 C/C++ 源码为 `include/ibcs.h`、`include/ibcs_config.h`、`src/config.hpp`、`src/endpoint.hpp`、`src/endpoint.cpp`、`src/deadline.hpp`、`src/deadline.cpp`、`src/context.hpp`、`src/context.cpp`、`src/transport.hpp`、`src/transport.cpp`、`src/channel.hpp`、`src/channel.cpp`、`src/api.cpp`、`tests/tools/deps.cpp`、`tests/unit/config.cpp`、`tests/unit/endpoint.cpp`、`tests/unit/deadline.cpp`、`tests/unit/context.cpp`、`tests/support/ports.hpp`、`tests/support/ports.cpp`、`tests/unit/socket_open.cpp`、`tests/contract/lifetime.cpp`、`tests/contract/stream.cpp`（24 个文件）。同一组文件还执行强制格式检查：以仓库根 `.clang-format`（4 空格、80 列、Allman、无 TAB）运行 `clang-format --dry-run --Werror`，任一文件不合规失败；并由 `scripts/check_coding_standard.py` 检查《辰至半导体嵌入式软件编程规范 V0.3》可机检规则：单行不超过 80 字符、禁止直接调用 `printf`/`assert`、禁止 `union`、C 文件禁止 `//` 注释。
7. 设计文档（`docs/superpowers/specs/*.md`）中标记为 `c`、`cpp`、`c++`、`h`、`hpp`、`cc` 的围栏代码块同样以仓库根 `.clang-format` 执行 `clang-format --dry-run --Werror`，并检查行宽不超过 80、禁止直接调用 `printf`/`assert`、禁止 `union`、C 代码块禁止 `//` 注释（`scripts/check_doc_code_format.py`），不合规失败。`clang-format` 依次取 `CLANG_FORMAT`、PATH、`$HOME/.local/bin`，缺失时退出码 2。
8. 需求追溯检查 `python docs/requirements/check.py`：只校验记录、引用与矩阵一致性。
9. 发现 `CMakeLists.txt` 时执行产品构建与主机测试：要求 `HOST_DEPS`（默认 `$HOME/ibcs-deps/host`）含 ZeroMQ 4.3.5、cppzmq 4.10.0、GTest 1.14.0 包配置及 `cmake`、`ctest`、`ninja`，缺失时退出码 2；在 `build/verify` 配置并构建，运行全部 CTest 并核对注册数、实际执行数、失败数与跳过/禁用/未运行项。当前注册 8 项：`T001`（`tests/contract/deps.py` 正反配置检查 + `ibcs_peer` 探针）、`T002`（`tests/contract/config.py` 配置矩阵与覆盖构建 `Config.ZeroOverride` GTest）、`T003`（`ibcs_unit_tests` 运行 `IBCS_ENDPOINT_T.*` GTest：端点解析、独立固定缓冲复制、失败保持不变与边界表驱动）、`T004`（`ibcs_unit_tests` 运行 `IBCS_DEADLINE_T.*` GTest：向上取整与截断、分片共享截止点、显式 0 与正预算耗尽区分、饱和加法与 `steady_clock` 纳秒换算）、`T005`（`ibcs_unit_tests` 运行 `Context.*` GTest：独立进程内并发首次调用返回同一 context 引用、不同线程独立 socket 关闭其一后引用稳定）、`T006`（`ibcs_unit_tests` 以 `tests/unit/socket_open.cpp` 与 `tests/support/ports.cpp` 运行 `SocketOpen.*` GTest：四角色绑定/连接方向、同地址重复绑定回滚与首个 socket 可关闭、离线打开、析构与关闭清理、无效角色拒绝、端口辅助有限重选）、`T007`（`ibcs_contract_tests` 以 `tests/contract/lifetime.cpp` 运行 `Lifetime.*` GTest：四角色合法打开与关闭、已占用槽 `INVALID` 且原句柄不变、外层空指针 `INVALID`、空槽重复关闭 `OK`、非法角色/空端点/错误前缀 `INVALID` 不改槽、绑定冲突 `IO` 且原通道仍有效并可重绑；目标仅链接共享库 `ibcs` 并经其 PUBLIC include 获得公开头，`ibcs` 以 `src/ibcs.map` 白名单限制导出）、`T008`（`ibcs_contract_tests` 以 `tests/contract/stream.cpp` 运行 `Stream.*` GTest：空消息、未连接立即/短预算发送超时与句柄保持可用、无消息立即接收超时且长度为 0 与缓冲区不变后续传 `41 00 FF 42`、零长/单字节/内嵌零/256 字节载荷与哨兵不变、容量小 1 和零容量 `TOO_SMALL` 消费整条并报告长度且不锁后续接收、流方向/空参数/`M+1` 本地 `LIMIT`/RPC 客户端与未收先答服务端 `STATE`、两个独占线程经条件变量就绪同步完成空接收检查后顺序收发零长与内嵌零载荷；与 `T007` 同一公开头与共享库消费边界）。
10. 自测 `./scripts/verify.sh --self-test`：在临时目录模拟文件缺失、错误引用、参数错误、不同审批状态、设计文档元数据与职责边界、C/C++ 静态规则、强制格式检查（源码与设计文档代码块）、编码规范机检（行宽、printf/assert、union、C 文件 `//` 注释）、clang-format 缺失、排除目录，以及产品构建缺依赖、零测试、跳过用例、原文档副本与单测试通过（50 项）。

脚本只能检查状态标记与结构；执行前仍须人工核实用户批准记录、规格类型、版本，以及计划与设计的对应关系。

## 当前验证状态

- V-15、V-16 文档核对通过（见[验证清单](requirements/03-verification.md)）。
- T001 主机依赖与测试入口已通过主机验证：`Deps.Exact` 正反配置检查与 `ibcs_peer` PUSH/PULL 本地 TCP 探针（`41 00 42`）成功；证据保存于 `evidence/V-03/2026-12-23-dev/T001/01/` 与 `evidence/V-18/2026-12-23-dev/T001/01/`。该结果仅为主机预验证，V-03、V-18 仍未通过。
- T002 公开头与预处理配置已通过主机预验证：C11/C++17 默认值与覆盖值一致，M 37/38/2147483647/2147483648、HWM 0/1/2147483646/2147483647、超时 0/4294967295/4294967296、策略 0/1/2 及 `2 & 1`、未定义标识符按配置诊断接受或拒绝，缺失头文件不计为负例成功；CMake 缓存变量（含显式 0）传播到编译定义，`Config.ZeroOverride` GTest 通过。证据保存于 `evidence/V-21/2026-12-23-dev/T002/01/`（V-12、V-17 为同目录索引）。该结果仅为主机预验证，V-12、V-17、V-21 仍未通过。
- T003 端点解析与复制已通过主机预验证：`parseEndpoint` 仅接受规范 `tcp://<IPv4>:<port>`，32 字节固定缓冲最多检查 28 字节，先验证后复制；表驱动覆盖空串、通配、主机名、IPv6、首段 0/224、段值 256、端口 0/080/65536、超长/未终止与前后缀异常，失败逐字节比对输出不变，接受回环与边界正例；`ibcs_core` 为隐藏符号（`-fvisibility=hidden -fvisibility-inlines-hidden`）的 PIC 静态库并接收一致的配置编译定义。证据保存于 `evidence/V-12/2026-12-23-dev/T003/01/`（V-02、V-18 为同目录索引）。该结果仅为主机预验证，V-02、V-12、V-18 仍未通过。
- T004 单调等待预算已通过主机预验证：`IBCS_DEADLINE_T` 以 `steady_clock` 纳秒与饱和加法构造截止点，`remainingMs` 先除后按余数上取整并截到 `INT32_MAX`；固定起点剩 1 ns 为 1 ms、恰好到期为 0，分片与中断共享同一截止点，显式 0 与正预算已耗尽可区分，`UINT64_MAX−5` 起点不溢出。证据保存于 `evidence/V-09/2026-12-23-dev/T004/01/`（V-21 为同目录索引）。该结果仅为主机预验证，V-09、V-21 仍未通过。
- T005 共享 context 已通过主机预验证：`getContext` 以函数局部静态指针线程安全地惰性创建默认 `zmq::context_t`，成功创建后不删除、不调用 `zmq_ctx_term`；独立进程内两个线程经屏障并发首次调用返回同一稳定引用，两个线程各自打开测试 socket、关闭其一后引用仍稳定且 socket 句柄不同；核心静态库无全局收发锁与共享 socket 符号。证据保存于 `evidence/V-08/2026-12-23-dev/T005/01/`（V-12、V-18 为同目录索引）。该结果仅为主机预验证，V-08、V-12、V-18 仍未通过。
- T006 四角色创建与回滚已通过主机预验证：`IBCS_SOCKET_T::open` 按角色映射 REQ connect（仅此角色 `IMMEDIATE=1`）、REP bind、PUSH bind、PULL connect，先设 `LINGER=0` 再设 `maxmsgsize` 与收发 HWM；临时唯一所有者仅在成功时移交 `out`，绑定失败与无效角色返回 `IO` 且输出为空；`closeNormal` 设 1000 ms 有限 LINGER、设置失败仍关闭并返回 `IO`，`closeFailure` 沿用零 LINGER，析构清理残留 socket；RPC_SERVER/STREAM_TX 同地址有意重复绑定失败且首个 socket 可关闭重绑，RPC_CLIENT/STREAM_RX 无对端离线打开，端口辅助由 OS 分配回环空闲端口并在 `IO` 竞争时有限重选。证据保存于 `evidence/V-08/2026-12-23-dev/T006/01/`（V-12、V-18、V-21 为同目录索引）。该结果仅为主机预验证，V-08、V-12、V-18、V-21 仍未通过。
- T007 句柄开关与 ABI 保护已通过主机预验证：全局 `IBCS_CHANNEL_T` 仅在库内定义并持有端点副本、角色、阶段和唯一 socket；`openChannel` 校验角色与端点、成功才交付句柄，失败不改槽并将 `std::bad_alloc` 映射 `NOMEM`、其余异常映射 `IO`；`closeChannel` 先保存 `closeNormal` 结果再释放句柄并清槽，空槽返回 `OK`；M1 只定义并显式导出 `ibcsOpenChannel`/`ibcsCloseChannel`，外层空指针与已占用槽返回 `INVALID`，未实现入口无桩；共享库 `ibcs` 以 `-fvisibility=hidden -fvisibility-inlines-hidden` 与 `src/ibcs.map`（五名白名单、其余 `local: *;`）仅导出已实现的两个 C 符号，内部 C++ 符号均为 local，公开头只经 `ibcs` 的 PUBLIC include 传播且 `ibcs_core` 私有；`Lifetime.*` 6 个 GTest 通过。证据保存于 `evidence/V-08/2026-12-23-dev/T007/01/`（V-12、V-17 为同目录索引）。该结果仅为主机预验证，V-08、V-12、V-17 仍未通过。
- T008 单帧流与非阻塞等待已通过主机预验证：`IBCS_SOCKET_T::send`/`recv` 以 `send_flags::dontwait`/`recv_flags::dontwait`、可变 poll 项与 `std::chrono::milliseconds` 重载在单一 `IBCS_DEADLINE_T` 下等待，`EAGAIN`/`EINTR`/虚假就绪/分片返回 0 均重算同一截止点，显式 0 每阶段最多非阻塞尝试一次；有值且长度为 0 视为成功，接受先查 `more()` 再比容量且仅成功复制，超过容量返回 `TOO_SMALL` 并写所需长度；M2 仅允许 `STREAM_TX` 可发与 `STREAM_RX` 可收，校验方向/阶段后检查 M+1 本地 `LIMIT`，超时保持可发/可收，`PROTOCOL`/`IO`/`NOMEM` 以零 LINGER 关闭并失效；M1 新增 `ibcsSendMessage`/`ibcsRecvMessage` 校验指针并先清零长度槽、兜底异常，`libibcs.so` 仅新增导出这两个 C 符号（共 4 个，`ibcsCallChannel` 仍未定义）；`Stream.*` 7 个 GTest 通过并连续重复 20 次通过。证据保存于 `evidence/V-05/2026-12-23-dev/T008/01/`（V-09、V-10、V-12、V-22 为索引）。该结果仅为主机预验证，V-05、V-09、V-10、V-12、V-22 仍未通过。
- 2026-12-23 按用户指示统一设计文档 C/C++ 代码块与公开头格式，并在 `verify.sh` 强制 clang-format 检查（自写 C/C++ 源码与设计文档代码块）；验证见 `evidence/V-21/2026-12-23-dev/T002/02/`。
- 2026-12-23 按用户 U12（IN-47）指示将[辰至半导体嵌入式软件编程规范 V0.3](coding-standard.md)设为唯一编码规范：公开接口名称、类型与排版按规范调整（五函数改为 `ibcsOpenChannel` 等），设计/计划/需求/测试同步；格式基线改为 80 列、Allman 大括号并重新格式化；`verify.sh` 新增 `scripts/check_coding_standard.py` 并扩展 `scripts/check_doc_code_format.py`，自测 50 项；验证见 `evidence/V-21/2026-12-23-dev/T002/03/`。V-12、V-17、V-21 仍为“未执行”（仅主机预验证）。
- V-01 至 V-14、V-17 至 V-22 未执行。V-23 为 Q3 采集条件评审。
- 通信库已实现 M4 端点单元、M5 预算单元、M6 共享 context 单元、M3 四角色 socket 创建与关闭及单帧流 `send`/`recv`、M2 句柄开关与流 `sendMessage`/`recvMessage`、M1 `ibcsOpenChannel`/`ibcsCloseChannel`/`ibcsSendMessage`/`ibcsRecvMessage` 及 `ibcs_core` 静态库、共享库 `ibcs` 与 `ibcs_contract_tests`；`callChannel`/`ibcsCallChannel` 与 RPC_SERVER/REQ 路径及剩余产品测试尚未创建；零测试、全部禁用或全部跳过不能作为产品测试通过的证据。

## 四场景产品门禁与职责检查

[R-25](requirements/02-spec.md) 要求同一候选版本的单次视觉、持续结果、算法控制、主控供数四项在目标双板分别实测。V-04 至 V-07 全部有有效通过证据后，才允许 V-19 通过。算法可模拟，业务流程与数据量级必须匹配。需按[验证清单](requirements/03-verification.md)给出各场景量级来源和实测对照。当前无产品证据，不能放行。

方案 A 另按 V-12 核对通道约束，V-17 验收 C ABI，V-18 核对技术链，V-20 走查职责。依据见[验证清单](requirements/03-verification.md)。文档检查不执行上述产品验证。

## 尚未验证与缺口

- 通信功能、性能、双板运行与真实算法联调均未验证。
- 方案 A 已确定 C ABI 与 C++ 实现；工具链与依赖版本见 [06 详细设计](superpowers/specs/2026-12-22-ibcs-06-detailed-design.md)（已获批）。T001 已接入主机构建与 CTest 入口，T002 已创建公开头与配置常量，T003 已实现端点解析与复制及 `ibcs_core`，T004 已实现单调等待预算，T005 已实现共享 context，T006 已实现 M3 四角色 socket 创建与回滚，T007 已实现 M2 句柄开关、M1 open/close ABI 保护、共享库 `ibcs` 与导出白名单；T008 已实现 M3 单帧流 `send`/`recv` 与预算等待、M2 流 `sendMessage`/`recvMessage` 与失效清理、M1 `ibcsSendMessage`/`ibcsRecvMessage`；通信库其余实现、静态分析目标与其余产品测试尚未创建。
- V-13、V-14 分别测试慢消费双配置和有效空集合。V-21、V-22 复核宏覆盖与透明传输。
- Harness 检查通过不代表设计已批准或产品通过；主机探针与构建检查不代表 V-03、V-18 已通过或双板已验证。

## 后续接入产品测试

1. 主机构建与 CTest 入口已按 T001 接入 `./scripts/verify.sh`；后续任务按获批验收条件（[03-verification.md](requirements/03-verification.md) 中的 V 项）继续注册同名 CTest，并同步更新 [build.md](build.md) 与本页。
2. 新增或改变行为时补充能检出回归的测试；不得为通过检查而删减测试或跳过范围。
3. 分别报告实际通过、失败、跳过和未执行的范围；记录环境、代码版本、平台、输入、预期、实际与证据路径。
4. 按验证清单登记证据，状态未满足前不得标记已通过。
