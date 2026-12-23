# IBCS 首版开发与验证 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**版本**　v1.0 · 2026-12-23 · **已批准**（2026-12-23，用户明确批准，范围 T001–T036；P2 复核无阻塞遗漏）。按[单步约定](../handoffs/NEXT.md#step) 每次「下一步」只执行一个编号。执行进度只写入 [STATUS.md](../handoffs/STATUS.md)。

**Goal:** 两端通过五个 C 函数完成单次定位、持续回传、算法控制和二进制推理，交付同一候选版本的四份真实双板记录。

**Architecture:** 应用拥有业务协议和运行状态。M1 保护 C ABI，M2 控制句柄阶段，M3 经 cppzmq 驱动 libzmq。M4 解析端点、M5 计算预算、M6 提供共享上下文、M7 提供编译期常量。

**Tech Stack:** A53 Linux 双端、PCIe 虚拟网卡、TCP、cppzmq 4.10.0、libzmq 4.3.5、GCC/G++ ≥ 9、C11/C++17、CMake ≥ 3.16、Ninja、CTest、GoogleTest 1.14.0。

**Spec:** 基准提交 `bd66bfab19c3965d566ec660cfe1c4b288f84319`。2026-12-23 批准的 [01 需求](../specs/2026-12-22-ibcs-01-requirements-design.md)、[02 架构](../specs/2026-12-22-ibcs-02-architecture-design.md)、[03 接口](../specs/2026-12-22-ibcs-03-interface-design.md)、[04 场景](../specs/2026-12-22-ibcs-04-scenarios-design.md)、[05 协议](../specs/2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)、[06 详细设计](../specs/2026-12-22-ibcs-06-detailed-design.md)。按 [B05 规格](../../requirements/02-spec.md) 与[验证清单](../../requirements/03-verification.md)判定范围和证据。决策依据为 [0001](../../adr/0001-communication-boundary.md)、[0002](../../adr/0002-point-to-point-channels.md)、[0003](../../adr/0003-ibcs-api-and-tcp-stack.md)、[0004](../../adr/0004-channel-contract-and-boundaries.md)、[0005](../../adr/0005-observation-and-recovery.md)。

## Global Constraints

- 每一项执行和评审均遵守 [`docs/conventions.md` §5](../../conventions.md) 与唯一编码规范《[辰至半导体嵌入式软件编程规范 V0.3](../../coding-standard.md)》。任务说明和授权后的实现或评审子代理提示词原样携带“遵循 docs/conventions.md §5 与唯一编码规范 docs/coding-standard.md，逐项核对规范符合性”。不自行提交、推送、合并或创建 worktree。每次「下一步」只执行一个获批编号。
- 按 06 §3–§4 构建。主机及交叉构建都在 WSL2 Ubuntu-22.04 内，测试使用本地 IPv4、动态端口、真实 TCP。单板一个业务进程。模拟两端分进程。保留真实主控和 TPU 卡独立实测。环境见 [testing.md](../../testing.md)。
- 固定 cppzmq `c94c20743ed7d4aa37835a5c46567ab0790d4acc`、libzmq `622fc6dde99ee172ebaa9c8628d85a7a1995a21d`。从独立来源准备安装前缀，禁止将 `refs/` 用于构建或复制进产品。产品仅 M3/M6 接触 ZeroMQ。禁用 C++ 扩展，保持异常开启。产品隐藏内部符号，五个 C 定义显式 default 可见。项目源码开启 `-Wall -Wextra -Wpedantic -Werror`，按 06 §3.1 格式化。
- 按 03 §1 原样发布 `ibcs.h`，按 §6 发布 `ibcs_config.h`。仅五个函数。消息上限 4194304 字节、收发高水位各 4、应用默认 1000 ms、RESULT 择新 1 是开发初值。合法域分别为 38…2147483647、1…2147483646、0…4294967295 和 0/1。量产值须有业务与测量依据。
- 单线程独占句柄、每个 RPC 通道一笔在途。卡端 REP/PUSH 绑定，主控 REQ/PULL 连接。调用共用一个单调截止点，显式 0 每阶段最多非阻塞尝试一次。单帧透明，不引入运行时 QoS、私有消息头、业务重放、日志 API 或库内业务线程。按 06 §5.9 由应用和测试留证。
- R-30/V-23 仍为候选。T019 分别验证业务策略，未决时只保存对照结果。最大输入输出、平均与峰值频率、持续时间、最长消费暂停、允许帧龄、控制预算及内存限制由业务给依据，T027 核对，T028–T033 测量。缺依据不得自行设门槛。未就绪时记录阻塞，保留已完成主机结果。

## Review Focus

1. T002 · 缓存值为字符 `0` 容易被当作空值，检查策略与超时在库和消费方均为 0。
2. T009 · REP 收到容量不足的请求仍须回复，重复接收必须在本地拒绝。
3. T013 · 首段超过容量且带 MORE 时，协议错误优先，长度清零且输出不变。
4. T016 · 查询 B 返回空闲之后才到达 START A，不能解除 A 的未决状态。
5. T024 · 重启后实例变化但批次和序号重用，发现变化后旧实例的结果必须隔离。

---

## 文件与接口

下表及任务明细的路径相对仓库根。首次出现的预定文件在该项测试先行时创建，后续任务增量修改。已有文件先核对差异。缩写 `src/x.{hpp,cpp}` 对应两个同名文件。新增目标和用例的任务同时修改根 `CMakeLists.txt`，不预建占位模块。

| 文件 | 责任及使用者 |
|---|---|
| `include/ibcs.h`、`include/ibcs_config.h`、`src/config.hpp` | C 契约、预处理校验、M7 的三个类型化常量 |
| `src/api.cpp`、`src/channel.{hpp,cpp}` | M1 五个定义和 M2 阶段判断。全局 `::IBCS_CHANNEL_T` 仅在库内定义 |
| `src/transport.{hpp,cpp}`、`src/context.{hpp,cpp}` | M3 独占 socket，M6 只管理进程内 context |
| `src/endpoint.{hpp,cpp}`、`src/deadline.{hpp,cpp}` | 纯解析和单调时间运算，供 M2、M3 复用 |
| `CMakeLists.txt`、`src/ibcs.map`、`cmake/IBCSConfig.cmake.in` | 静态 PIC 核心、共享库、安装包与导出控制 |
| `tests/unit/`、`tests/contract/`、`tests/integration/` | 分别构建 `ibcs_unit_tests`、`ibcs_contract_tests`、`ibcs_integration_tests`。仅内部测试链接 core，消费方仅见安装头与共享库 |
| `tests/support/`、`tests/tools/`、`tests/scenarios/` | 端口、故障注入、独立对端及跨平台场景程序。产品不链接这些目标，板端不依赖 GTest |

**接口索引**　以下声明摘自获批的 03 §1、06 §6.3。任务内的同名接口均引用这里的完整形参和返回类型。以设计中的类型、可见性、异常说明及常量为准。

<details>
<summary>展开五函数、角色、错误码和内部单元声明</summary>

```c
typedef struct IBCS_CHANNEL_T IBCS_CHANNEL_T;
typedef enum
{
    IBCS_RPC_CLIENT = 1,
    IBCS_RPC_SERVER = 2,
    IBCS_STREAM_TX = 3,
    IBCS_STREAM_RX = 4
} IBCS_ROLE_E;
typedef enum
{
    IBCS_OK = 0,
    IBCS_INVALID = -1,
    IBCS_STATE = -2,
    IBCS_TIMEOUT = -3,
    IBCS_TOO_SMALL = -4,
    IBCS_LIMIT = -5,
    IBCS_IO = -6,
    IBCS_PROTOCOL = -7,
    IBCS_NOMEM = -8
} IBCS_STATUS_E;

IBCS_STATUS_E ibcsOpenChannel(IBCS_CHANNEL_T **channelOut, IBCS_ROLE_E role,
                              const char *endpoint);
IBCS_STATUS_E ibcsCloseChannel(IBCS_CHANNEL_T **channel);
IBCS_STATUS_E ibcsCallChannel(IBCS_CHANNEL_T *channel, const void *request,
                              uint32_t requestLen, void *reply,
                              uint32_t replyCap, uint32_t *replyLen,
                              uint32_t timeoutMs);
IBCS_STATUS_E ibcsSendMessage(IBCS_CHANNEL_T *channel, const void *data,
                              uint32_t len, uint32_t timeoutMs);
IBCS_STATUS_E ibcsRecvMessage(IBCS_CHANNEL_T *channel, void *data, uint32_t cap,
                              uint32_t *actualLen, uint32_t timeoutMs);
```

**M4**

```cpp
namespace ibcs::internal
{
/* Maximum endpoint text buffer length in bytes, including terminator. */
inline constexpr std::uint32_t IBCS_ENDPOINT_MAX_LEN = 32U;

/* Internal fixed-buffer endpoint representation. */
struct IBCS_ENDPOINT_T;

/*
 * Validate a NUL-terminated endpoint text and copy it into out.
 * Returns false without modifying out when the text is invalid.
 */
bool parseEndpoint(const char *text, IBCS_ENDPOINT_T &out) noexcept;

}  // namespace ibcs::internal
```

**M5**

```cpp
namespace ibcs::internal
{
/*
 * Single monotonic wait budget with a saturated deadline.
 */
class IBCS_DEADLINE_T
{
public:
    /*
     * Create a budget from the current monotonic clock; timeoutMs == 0
     * performs one immediate attempt.
     */
    explicit IBCS_DEADLINE_T(std::uint32_t timeoutMs) noexcept;

    /*
     * Create a budget from an explicit start time for internal tests;
     * this constructor does not read the real clock.
     */
    IBCS_DEADLINE_T(std::uint64_t nowNs, std::uint32_t timeoutMs) noexcept;

    bool immediate() const noexcept;
    bool expired(std::uint64_t nowNs) const noexcept;
    /*
     * Return 0 when expired, otherwise remaining milliseconds rounded up
     * and clamped to INT32_MAX.
     */
    std::int32_t remainingMs(std::uint64_t nowNs) const noexcept;
    /* Convert steady_clock to nanoseconds. */
    static std::uint64_t nowNs() noexcept;
};

}  // namespace ibcs::internal
```

**M6**

```cpp
#include <zmq.hpp>

namespace ibcs::internal
{
/*
 * Return the process-wide context with one I/O thread; the first call
 * creates it in a thread-safe way. The reference stays stable and
 * zmq_ctx_term is never called.
 */
zmq::context_t &getContext();

}  // namespace ibcs::internal
```

**M3**

```cpp
namespace ibcs::internal
{
/*
 * Exclusive cppzmq socket adapter used by M2.
 */
class IBCS_SOCKET_T
{
public:
    /*
     * Create, configure and bind/connect a socket for role and endpoint.
     * Returns OK and sets out on success, or IO/NOMEM with empty out.
     */
    static IBCS_STATUS_E open(IBCS_ROLE_E role, const IBCS_ENDPOINT_T &endpoint,
                              std::unique_ptr<IBCS_SOCKET_T> &out) noexcept;

    /*
     * Submit one single-frame message; len is already checked by M2.
     * Returns OK/TIMEOUT/IO/NOMEM; REP OK only confirms local completion.
     */
    IBCS_STATUS_E send(const void *data, std::uint32_t len,
                       const IBCS_DEADLINE_T &deadline) noexcept;

    /*
     * Consume one complete single frame, checking multipart before
     * capacity. Returns OK/TOO_SMALL/PROTOCOL/TIMEOUT/IO/NOMEM; writes
     * actualLen only on OK/TOO_SMALL and leaves buffer unchanged otherwise.
     */
    IBCS_STATUS_E recv(void *buffer, std::uint32_t cap,
                       std::uint32_t &actualLen,
                       const IBCS_DEADLINE_T &deadline) noexcept;

    /* Set finite LINGER on normal close; failure still closes and returns IO.
     */
    IBCS_STATUS_E closeNormal() noexcept;
    /* Use the existing zero LINGER while preserving the triggering failure. */
    void closeFailure() noexcept;
    /* Clean up a still-held socket on destruction. */
    ~IBCS_SOCKET_T() noexcept;

    IBCS_SOCKET_T(const IBCS_SOCKET_T &) = delete;
    IBCS_SOCKET_T &operator=(const IBCS_SOCKET_T &) = delete;

private:
    /* Empty owner; open constructs the object and then the socket. */
    IBCS_SOCKET_T() noexcept;
};

}  // namespace ibcs::internal
```

**M2**

```cpp
#include "ibcs.h"

namespace ibcs::internal
{
/*
 * Validate role and endpoint and create a channel handle. Returns
 * INVALID/IO/NOMEM on failure without modifying out (caller passes empty).
 */
IBCS_STATUS_E openChannel(IBCS_ROLE_E role, const char *endpoint,
                          IBCS_CHANNEL_T **out) noexcept;

/*
 * M1 has validated channel, replyLen and buffer pointers and cleared
 * *replyLen. Returns OK/INVALID/STATE/TIMEOUT/TOO_SMALL/LIMIT/IO/PROTOCOL/
 * NOMEM; writes *replyLen on OK/TOO_SMALL and handles phase checks,
 * rebuild, send, receive and failure transitions.
 */
IBCS_STATUS_E callChannel(IBCS_CHANNEL_T *channel, const void *request,
                          std::uint32_t requestLen, void *reply,
                          std::uint32_t replyCap, std::uint32_t *replyLen,
                          const IBCS_DEADLINE_T &deadline) noexcept;

/*
 * Returns OK/INVALID/STATE/TIMEOUT/LIMIT/IO/NOMEM; performs phase checks
 * and local limit checks.
 */
IBCS_STATUS_E sendMessage(IBCS_CHANNEL_T *channel, const void *data,
                          std::uint32_t len,
                          const IBCS_DEADLINE_T &deadline) noexcept;

/*
 * Returns OK/INVALID/STATE/TIMEOUT/TOO_SMALL/IO/PROTOCOL/NOMEM; writes
 * *actualLen on OK/TOO_SMALL.
 */
IBCS_STATUS_E recvMessage(IBCS_CHANNEL_T *channel, void *data,
                          std::uint32_t cap, std::uint32_t *actualLen,
                          const IBCS_DEADLINE_T &deadline) noexcept;

/* Close the socket and release the handle; sets *channel to NULL. */
IBCS_STATUS_E closeChannel(IBCS_CHANNEL_T **channel) noexcept;

}  // namespace ibcs::internal
```

**M7**

```cpp
#include <cstdint>

#include "ibcs_config.h"

namespace ibcs::internal
{
/* Typed configuration constants for M2 and M3 consumers. */
enum IBCS_CONFIG_E : std::uint32_t
{
    IBCS_CONFIG_MAX_MESSAGE_BYTES =
        static_cast<std::uint32_t>(IBCS_MAX_MESSAGE_BYTES),
    IBCS_CONFIG_SNDHWM = static_cast<std::uint32_t>(IBCS_SNDHWM),
    IBCS_CONFIG_RCVHWM = static_cast<std::uint32_t>(IBCS_RCVHWM)
};

}  // namespace ibcs::internal
```

</details>

## 执行及证据约定

1. 先读根目录 AGENTS.md、当前断点、获批计划和对应设计，核对上游任务证据与本地改动。每项任务说明由总表该行、接口索引、明细和 Global Constraints 共同组成。方框供当次执行核对，跨会话只依赖 STATUS.md。每轮结束写回版本、编号、结果、证据和下一项。失败或设备缺失时下次先恢复原项。
2. 行为变更按 `superpowers:test-driven-development` 逐例进行。先加断言并运行，确认是预期行为缺失导致失败，再做最小实现、同例复测、重构、回归。新接口尚未声明时可记录目标符号缺失，补齐可调用边界后仍须验证行为。依赖、路径、测试框架错误不能当红灯。已有行为先核实负对照能检出错误，不破坏正确实现来制造失败。实测和审查按判据直接取证。
3. 在 WSL 仓库根运行以下命令。变量为本次记录的绝对路径，`HOST_DEPS`、`TARGET_DEPS`、`HOST_STAGE`、`TARGET_STAGE` 彼此隔离，`BSP_TOOLCHAIN` 取自 SDK。构建目录放在 `build/` 下，避免扫描生成的编译器识别文件。T001 同步记录命令。各项的 CTest 名称严格等于任务号，每个条目运行对应 GTest 过滤器、脚本或场景，不可注册空测试。

```bash
configure_host() {
  cmake -S . -B "$1" -G Ninja -DCMAKE_BUILD_TYPE=Debug \
    -DCMAKE_PREFIX_PATH="$HOST_DEPS" -DIBCS_BUILD_TESTS=ON "${@:2}"
}
check_case() (
  set -eu
  tree=${2:-build/host}
  cmake --build "$tree"
  cd "$tree"
  ctest -N -R "^$1$" | grep -Eq 'Total Tests: 1$'
  ctest -V -R "^$1$" --output-on-failure
)
regress_host() (
  set -eu
  cmake --build build/host
  cd build/host
  ctest -N
  ctest --output-on-failure
)
```

4. 每次改动后运行 `./scripts/verify.sh`，实现与验证阶段再运行 `./scripts/verify.sh --self-test`。主机回归使用 `regress_host`。按实际已交付的注册清单核对每一项的启动、断言数、返回值和结束状态。目标零匹配、零执行、禁用、未命中注入、超时或跳过不能判通过。测试夹具设有限退出和清理路径，时序测试串行。测试超时只保护测试进程，不代表产品时延指标。
5. 每条明细的证据编号展开成 `evidence/<V-id>/<YYYY-MM-DD>-<候选版本>/<任务号>/<运行号>/summary.md`，多 V 项各自建索引指向共享原件。保存 environment.txt、命令与退出码、红绿灯日志、输入、预期、实际、结论，场景另存双端事件和负载文件。记录 Git SHA、工作区差异与二进制校验值，重跑换运行号。未执行不能填通过。仅对已取得有效证据的项更新 `docs/requirements/03-verification.md` 的实际文件路径和状态。按[追溯流程](../../requirements/README.md)先 `python3 docs/requirements/check.py`，核对语义后有变更才加 `--write`，再只读复查，禁止手改矩阵。
6. **评审提示词**　“遵循 docs/conventions.md §5 与唯一编码规范 docs/coding-standard.md（按 §10 清单逐项核对），核对本任务 R/S/V、接口签名与前置依赖。检查错误路径、所有权、跨线程边界、测试是否真正命中和证据时效。区分通过、失败、跳过、未执行，给出文件与位置，不擅自修改批准范围。”

## 总表

点击编号跳到任务明细。H 为 WSL 主机，X 为 WSL 交叉构建，B 为主控与 TPU 真实双板，D 为证据审查。表中列出直接前置任务，按编号顺序单步执行，已完成上游项不重复。R、S、V 指任务所覆盖的依据，不表示已经通过。具体路径见同号明细。

| 编号 | 交付行为 | 前置 | 主要文件 | R / S / V | 验收条件 | 环境 |
|---|---|---|---|---|---|---|
| [T001](#t001) | 主机依赖与测试入口 | 无 | `CMakeLists.txt`、`.clang-format` | R-05、R-24 / S01–S04 / V-03、V-18 | 错误前缀拒绝，真实收发探针成功 | H |
| [T002](#t002) | 公开头与预处理配置 | T001 | `include/ibcs.h`、`include/ibcs_config.h` | R-17、R-23、R-26、R-28 / S01–S04、S07 / V-12、V-17、V-21 | 两语言默认值、覆盖值、非法域判定一致 | H |
| [T003](#t003) | 端点解析与复制 | T002 | `src/endpoint.{hpp,cpp}`、`tests/unit/endpoint.cpp` | R-04、R-24、R-26 / S05 / V-02、V-12、V-18 | 规范 IPv4 独立副本，失败保持原值 | H |
| [T004](#t004) | 单调等待预算 | T003 | `src/deadline.{hpp,cpp}`、`tests/unit/deadline.cpp` | R-13、R-17、R-28 / S06 / V-09、V-21 | 零预算、向上取整、饱和与分片无溢出 | H |
| [T005](#t005) | 共享 context | T003 | `src/context.{hpp,cpp}`、`tests/unit/context.cpp` | R-06、R-12、R-16、R-24 / S05 / V-08、V-12、V-18 | 并发首次调用返回同一引用 | H |
| [T006](#t006) | 四角色创建与回滚 | T003、T004、T005 | `src/transport.{hpp,cpp}`、`tests/unit/socket_open.cpp` | R-12、R-16、R-17、R-24、R-28 / S05、S06 / V-08、V-12、V-18、V-21 | 角色方向正确，重复绑定失败无半成品 | H |
| [T007](#t007) | 句柄开关与 ABI 保护 | T006 | `src/channel.{hpp,cpp}`、`src/api.cpp` | R-11、R-12、R-16、R-23、R-26 / S05 / V-08、V-12、V-17 | 合法开关、失败不改槽、空槽可重复关闭 | H |
| [T008](#t008) | 单帧流与非阻塞等待 | T007 | `src/transport.cpp`、`src/channel.cpp` | R-08、R-13、R-14、R-17、R-26、R-29 / S02、S07 / V-05、V-09、V-10、V-12、V-22 | 流方向、零长和内嵌零字节正确 | H |
| [T009](#t009) | RPC 往返与服务端阶段 | T008 | `src/channel.cpp`、`src/api.cpp` | R-07、R-09、R-10、R-13、R-14、R-16、R-26 / S01、S03、S04、S06 / V-04、V-06、V-07、V-09、V-10、V-12 | 一问一答，容量不足仍待答 | H |
| [T010](#t010) | 参数和后置条件矩阵 | T009 | `tests/contract/arguments.cpp`、`src/api.cpp` | R-14、R-16、R-17、R-23、R-26 / S04、S05 / V-10、V-12、V-17 | 四角色拒绝非法操作，失败不写数据 | H |
| [T011](#t011) | 安装与独立链接 | T010 | `cmake/IBCSConfig.cmake.in`、`tests/contract/install.py` | R-05、R-23、R-24、R-26、R-28 / S01–S04 / V-03、V-17、V-18、V-21 | 只安装公开头和动态库，C/C++ 独立链接 | H |
| [T012](#t012) | 独立对端核对透明传输 | T011 | `tests/tools/peer.cpp`、`tests/integration/wire.cpp` | R-05、R-24、R-29 / S01、S02、S04 / V-03、V-18、V-22 | 四角色与独立 cppzmq 对端字节一致 | H |
| [T013](#t013) | 容量边界与多帧污染 | T012 | `tests/tools/peer.cpp`、`tests/integration/frame.cpp` | R-14、R-28、R-29 / S04、S07 / V-10、V-21、V-22 | 最小 M 握手、整条消费、协议优先级正确 | H |
| [T014](#t014) | 关闭及分配故障 | T013 | `tests/support/fault_shim.cpp`、`tests/integration/fault.cpp` | R-12、R-13、R-16、R-27 / S05、S06 / V-08、V-09、V-20 | 清理失败仍清槽，首次错误保留 | H |
| [T015](#t015) | 离线与单预算 | T014 | `tests/integration/budget.cpp`、`tests/support/fault_shim.cpp` | R-13、R-17、R-27 / S06 / V-09、V-12、V-20 | 离线不排队，中断不重置预算 | H |
| [T016](#t016) | 迟到请求、旧应答与重建 | T015 | `tests/support/delay_peer.cpp`、`tests/integration/rebuild.cpp` | R-09、R-13、R-15、R-27 / S03、S06 / V-06、V-09、V-20 | B 不收到 A，重建失败时 B 未提交 | H |
| [T017](#t017) | 并发通道隔离 | T016 | `tests/integration/concurrency.cpp`、`tests/support/ports.hpp` | R-06、R-11、R-12、R-16 / S05 / V-02、V-08、V-12 | 关停 RESULT 不影响 CTRL，JOB 等待时可查询 | H |
| [T018](#t018) | 场景协议与两进程驱动 | T017 | `tests/scenarios/wire.{hpp,cpp}`、`tests/scenarios/host.cpp` | R-05、R-10、R-24、R-27、R-29 / S01–S08 / V-03、V-07、V-18、V-20、V-22 | 定长字段往返，错误长度被拒，程序独立退出 | H |
| [T019](#t019) | 单次定位及取帧反例 | T018 | `tests/scenarios/locate.cpp`、`tests/scenarios/host.cpp` | R-04、R-07、R-11、R-30 / S01 / V-04、V-23 | A 有目标、B 成功空集合，缓存不能冒充新采 | H |
| [T020](#t020) | 启停、查询和未决操作 | T016、T018 | `tests/scenarios/control.cpp`、`tests/scenarios/host.cpp` | R-09、R-13、R-15、R-27 / S03、S06 / V-06、V-09、V-20 | 受理和生效分开，冲突命令受阻 | H |
| [T021](#t021) | 连续观测与有效空结果 | T017、T020 | `tests/scenarios/result.cpp`、`tests/scenarios/host.cpp` | R-08、R-11、R-18、R-19、R-27 / S02、S05 / V-05、V-08、V-14、V-20 | 无逐帧请求，空结果带新序号，过期批次不分发 | H |
| [T022](#t022) | 主控供数往返 | T018 | `tests/scenarios/binary.cpp`、`tests/scenarios/host.cpp` | R-05、R-10、R-14、R-29 / S04 / V-03、V-07、V-10、V-22 | 完整反转数据段，非法或超限输入不计算 | H |
| [T023](#t023) | 双配置慢消费与背压 | T021、T022 | `tests/scenarios/result.cpp`、`tests/support/run_pair.py` | R-14、R-17、R-18、R-28 / S02、S03、S07 / V-10、V-13、V-21 | 两种构建的观测策略不同，RPC 均完整 | H |
| [T024](#t024) | 重启隔离 | T021 | `tests/scenarios/control.cpp`、`tests/scenarios/result.cpp` | R-09、R-15、R-27 / S03、S08 / V-11、V-20 | 实例 X/7 与 Y/7 不混用 | H |
| [T025](#t025) | 安装消费方四场景与回归 | T019、T020、T021、T022、T023、T024 | `tests/contract/consumer/main.c`、`tests/contract/consumer/main.cpp` | R-05、R-07、R-08、R-09、R-10、R-23、R-24、R-26、R-27、R-28 / S01–S08 / V-03、V-12、V-17、V-18、V-20、V-21 | 独立 C11、C++17 消费方各走通四条主场景 | H |
| [T026](#t026) | 目标包交叉构建 | T025 | `CMakeLists.txt`、`tests/contract/install.py` | R-04、R-05、R-23、R-24、R-26 / S01–S04 / V-02、V-03、V-17、V-18 | 目标 ABI 正确，无主机库混入 | X |
| [T027](#t027) | 双板环境和负载基线 | T026 | `docs/testing.md`、`tests/scenarios/host.cpp` | R-04、R-05、R-06、R-23、R-24、R-25 / S01–S04 / V-02、V-03、V-17、V-18 | 两端实际库、路由、进程与负载依据可追溯 | B |
| [T028](#t028) | 双板单次视觉定位 | T027 | `tests/scenarios/locate.cpp`、`docs/requirements/03-verification.md` | R-04、R-07、R-11、R-25、R-30 / S01 / V-04、V-23 | A 和 B 的答复可区分，空集合为成功 | B |
| [T029](#t029) | 双板持续视觉回传 | T027 | `tests/scenarios/result.cpp`、`docs/requirements/03-verification.md` | R-08、R-11、R-19、R-25 / S02 / V-05、V-14 | 持续单向产出并由一个接收者分发 | B |
| [T030](#t030) | 双板控制闭环 | T027 | `tests/scenarios/control.cpp`、`docs/requirements/03-verification.md` | R-09、R-15、R-25、R-27 / S03 / V-06、V-20 | 启动、查询、停止、再查询与真实服务状态相符 | B |
| [T031](#t031) | 双板二进制供数 | T027 | `tests/scenarios/binary.cpp`、`docs/requirements/03-verification.md` | R-05、R-10、R-14、R-25 / S04 / V-03、V-07、V-10 | 含零字节及最大合法输入输出可逐字节复算 | B |
| [T032](#t032) | 双板异常恢复与并发 | T028、T029、T030、T031 | `tests/scenarios/control.cpp`、`tests/scenarios/result.cpp` | R-06、R-11、R-12、R-13、R-15、R-16、R-27 / S05、S06、S08 / V-08、V-09、V-11、V-12、V-20 | 独立通道可重开，迟答不串单，发现重启后隔离 | B |
| [T033](#t033) | 双板慢消费与容量校准 | T032 | `tests/scenarios/result.cpp`、`docs/testing.md` | R-14、R-17、R-18、R-28 / S03、S07 / V-10、V-13、V-21 | 两种宏配置均有背压与资源记录 | B |
| [T034](#t034) | 双板独立消费方与技术链 | T033 | `tests/contract/consumer/main.c`、`tests/contract/consumer/main.cpp` | R-05、R-23、R-24、R-26、R-29 / S01–S04 / V-03、V-17、V-18、V-22 | 安装的 C/C++ 消费方真实链接同一库并走通四路 | B |
| [T035](#t035) | 四场景同版门禁 | T028、T029、T030、T031、T034 | `docs/requirements/03-verification.md`、`docs/requirements/04-trace.md` | R-07、R-08、R-09、R-10、R-25 / S01–S04 / V-19 | 四项齐全且同版才汇总 | D |
| [T036](#t036) | 交付审查与追溯 | T035 | `docs/requirements/03-verification.md`、`docs/requirements/04-trace.md` | R-01、R-02、R-03、R-17、R-20、R-21、R-22、R-23、R-27 / S01–S08 / V-01、V-15、V-16、V-20 | 每个交付行为可从原始输入追到证据 | D |

## 九组覆盖与任务接口

| NEXT 覆盖组 | 任务 | 从上游取得 → 向下游交付 |
|---|---|---|
| 工程与依赖 | T001、T011、T025–T027 | 固定版本前缀 → 主机测试入口、可安装共享库、双板同版清单 |
| 配置与端点 | T002、T003、T013、T023 | 编译定义与地址文本 → M7 三常量、M4 的 IBCS_ENDPOINT_T、独立覆盖构建 |
| 时间与资源 | T004–T007、T014 | M5 截止点、M6 引用、M3 IBCS_SOCKET_T → 可独立关闭的唯一句柄 |
| 公开契约 | T007–T011、T025、T034 | M2 阶段与错误映射 → M1 五个 C 入口、安装后双语言消费 |
| 单帧传输 | T008、T009、T012、T013 | 原始载荷与容量 → 完整帧、所需长度或明确错误 |
| 故障与恢复 | T014–T017、T020、T024、T032 | 注入命中和双端时间线 → 迟答隔离、未决保留、重启恢复 |
| 主机业务路径 | T018–T025 | 测试协议与双进程驱动 → S01–S08 预验证和双配置记录 |
| 真实双板 | T026–T035 | 目标程序与负载依据 → 四份独立结果、异常证据、V-19 汇总 |
| 评审与追溯 | T035、T036、F | 候选版本与有效记录 → 逐项结论、未决清单及最终复核 |

### 主机执行约定

- 各明细的“实现”段给出新增或修改接口，未重列的内部声明均由上方接口索引提供。纯测试任务以测试名称和验收断言为交付接口，只有红灯确认产品偏差才修改已实现的产品文件。
- T001–T025 每项注册一个同名 CTest，GTest 用例名按下文的套件与用例名实现。断言片段给出关键输入与谓词，C++ 使用 GTest，驱动端使用 Python 3 断言。T011 的 exports 和 T025 的 paths 由安装脚本收集。T002 的 static_assert 位于显式 0 的专用覆盖编译单元。T019–T024 的断言读取两端事件，场景逻辑留在 C++ 测试程序。
- T001 先建立仅测试的 ibcs_peer 探针目标，T012 用同一目标增加对端模式，保留探针入口。T003 起增加 PIC core，T007 起逐步接入共享库。只构建当前任务及前置已经定义的文件。所有 GTest 目标只在主机构建。先为当前项注册红灯测试，始终保留全部已有用例，T001 的探针复用独立测试对端的例外，T001 的依赖负例使用独立临时配置目录，禁止嵌套运行验证脚本。
- T013 默认树用当前 M 做通用边界，38 字节专例限定在 build/m38。T013 的 38 字节树只构建和运行边界例。新测试先完成注册和测试侧最小夹具。T018 首个红灯先单独构建测试协议用例，缺少场景可执行文件不作行为失败。T018 起每次运行场景前显式构建两个场景目标。T023 的顺序树只执行对应策略用例。主机总入口从外层依次调度各树，CTest 内部不再调用 verify.sh。完整验证需检查测试名匹配、用例数和退出码。特殊树不调用依赖默认宏或 46 字节业务头的无关用例。
- T018 定义测试命令 `ibcs_scenario_{host,card} CASE CTRL JOB RESULT PROFILE`。CASE 为 loop 或 S01–S08，后三个端点使用卡端地址，PROFILE 为两端相同的负载文件路径。主机驱动按运行创建文件，记录案例、源、次数、输入输出字节、间隔、处理时长和暂停点，缺省仅用功能向量。按需打开端点，卡端就绪后再启动主控。两端用独立事件文件记录操作、实例、批次、序号、长度、状态和本地单调时间。数字示例只供夹具使用。
- 驱动接收下列参数，超时必须回收其启动的子进程。控制、JOB、RESULT 端口不同，端口冲突重选有上限。`pair` 用于单独复查。T018 的 loop 及 T019–T024 的场景编号按出现顺序加入驱动，测试环境的 CTRL/JOB/RESULT 只作部署别名。CTest 注册项直接调用驱动，不从测试中重建当前树。

```bash
build_pair() {
  cmake --build "$1" --target ibcs_scenario_host ibcs_scenario_card
}
pair() {
  build_pair "${2:-build/host}" &&
    python3 tests/support/run_pair.py --bin-dir "${2:-build/host}" --case "$1"
}
```

### 交叉编译与双板命令

T026 在 WSL 中执行，BSP 工具链指定板端 sysroot 和目标搜索根。顺序对照版以独立前缀安装。C11 和 C++17 客户端也由该工具链构建。主机只能检查目标 ELF，实际加载结果在两板取证。

```bash
build_board() (
  set -eu
  cmake -S . -B "$1" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$BSP_TOOLCHAIN" -DCMAKE_PREFIX_PATH="$TARGET_DEPS" \
    -DIBCS_BUILD_TESTS=OFF "${@:3}"
  cmake --build "$1" --target ibcs ibcs_scenario_host ibcs_scenario_card
  cmake --install "$1" --prefix "$2"
  readelf -h -d "$2/lib/libibcs.so"
  nm -D --defined-only "$2/lib/libibcs.so"
)
build_board build/target "$TARGET_STAGE"
build_board build/target-ordered "$ORDERED_STAGE" -DIBCS_RESULT_PREFER_LATEST=0
```

T027 起在各板的候选部署目录执行。`ROLE` 取 host 或 card，`PEER_IP` 为对端虚拟网卡 IP，`CTRL`、`JOB`、`RESULT` 为按部署生成的完整 TCP 端点，`PROFILE` 来自对应场景负载清单。先在卡端运行并确认绑定，再在主控运行同一 CASE。S08 按测试事件重启卡端并换实例。在另一终端记录连接。T034 主控程序替换为 `./consumer_c` 和 `./consumer_cpp`，沿用同一参数顺序。

```bash
uname -a
ip -4 addr
ip route get "$PEER_IP"
ldd "./ibcs_scenario_$ROLE"
sha256sum "./ibcs_scenario_$ROLE" "$IBCS_SO" "$ZMQ_SO"
# IBCS_SO、ZMQ_SO 取自该板 ldd 实际路径
"./ibcs_scenario_$ROLE" "$CASE" "$CTRL" "$JOB" "$RESULT" "$PROFILE"
# 通信期间在另一个终端采集
ss -tnp
```

板端命令退出 0 只说明进程正常完成。每项还须按下列验收条件核对双端事件，保存清单及原始分布。环境工具缺失时使用 BSP 等效取证手段，记录来源。未取得有效记录不得给出通过结论。

## 逐项任务

<a id="t001"></a>
### T001　主机依赖与测试入口

**文件**　`CMakeLists.txt`、`.clang-format`、`.gitignore`、`scripts/verify.sh`、`scripts/selftest_verify.py`、`AGENTS.md`、`docs/build.md`、`docs/testing.md`、`tests/contract/deps.py`、`tests/tools/deps.cpp`

- [ ] **用例**　`Deps.Exact`　`assert configure(missing_prefix) != 0; assert configure(valid_prefix) == 0`
- [ ] **红灯或负对照**　先运行 `python3 tests/contract/deps.py`。空前缀即使能找到系统包也必须失败，缺少正确工程时正例失败。
- [ ] **实现**　先更新 AGENTS、构建与测试入口和源码检查范围，忽略 /build/。按 06 §4.2 在独立前缀准备共享 ZeroMQ、cppzmq、主机 GTest 和格式工具。核对实际路径、提交、ELF 架构、传递链接，限定 CONFIG EXACT 和 NO_DEFAULT_PATH。新增 `tests/tools/deps.cpp`，用 cppzmq 建 PUSH/PULL，以本地 TCP 传 41 00 42，有限等待，核对三字节。只给项目代码加警告。
- [ ] **复测**　`configure_host build/host && check_case T001` 退出 0，错误前缀拒绝，真实收发探针成功。
- [ ] **重构与回归**　用 `configure_host build/host`，核对已注册的 T001 同时执行 Python 正反例和探针，子配置不递归执行 CTest。verify.sh 接入构建和实际用例计数，自测覆盖无测试、缺依赖及原文档副本。系统 GTest 1.11 不能替代 1.14。复跑 `regress_host`。
- [ ] **留证**　V-03、V-18，按约定保存 `T001/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t002"></a>
### T002　公开头与预处理配置

**文件**　`include/ibcs.h`、`include/ibcs_config.h`、`src/config.hpp`、`tests/contract/config.py`、`tests/unit/config.cpp`

- [ ] **用例**　`Config.ZeroOverride`　`static_assert(IBCS_RESULT_PREFER_LATEST == 0); static_assert(IBCS_DEFAULT_TIMEOUT_MS == 0);`
- [ ] **红灯或负对照**　运行 `check_case T002`。指定两宏为 0 的编译应成功，策略 2、未定义标识符及 HWM 表达式 `2 & 1` 必须被拒绝，缺失头文件不能算负例成功。
- [ ] **实现**　逐字使用 03 §1/§6，M7 给出 `IBCS_CONFIG_MAX_MESSAGE_BYTES`、`IBCS_CONFIG_SNDHWM`、`IBCS_CONFIG_RCVHWM`。先用 C11/C++17 对照首次 include 前定义和命令行覆盖。CMake 按非空字符串传播，显式 0 保留。
- [ ] **复测**　`check_case T002` 退出 0，两语言默认值、覆盖值、非法域判定一致。
- [ ] **重构与回归**　对 M 运行 37/38/2147483647/2147483648，收发 HWM 各跑 0/1/2147483646/2147483647，超时跑 0/4294967295/4294967296，策略跑 0/1/2。大值只编译。用默认正例排除工具故障。复跑 `regress_host`。
- [ ] **留证**　V-12、V-17、V-21，按约定保存 `T002/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t003"></a>
### T003　端点解析与复制

**文件**　`src/endpoint.{hpp,cpp}`、`tests/unit/endpoint.cpp`

- [ ] **用例**　`IBCS_ENDPOINT_T.Copy`　`ASSERT_TRUE(parseEndpoint("tcp://223.255.255.254:65535", ep)); EXPECT_FALSE(parseEndpoint("tcp://010.0.0.1:80", ep));`
- [ ] **红灯或负对照**　运行 `check_case T003`。先保存合法副本，篡改输入后副本不得变化。失败后逐字节比对副本。
- [ ] **实现**　按 06 §5.5 实现 `parseEndpoint`，32 字节固定缓冲，至多检查 28 字节。先验证再复制。以本项建立隐藏 PIC 的 ibcs_core，接收 M7 三项常量及一致的编译定义。
- [ ] **复测**　`check_case T003` 退出 0，规范 IPv4 独立副本，失败保持原值。
- [ ] **重构与回归**　表驱动补空串、通配、主机名、IPv6、首段 0/224、段值 256、端口 0/080/65536、超长及回环正例。定向广播在部署时复核。复跑 `regress_host`。
- [ ] **留证**　V-02、V-12、V-18，按约定保存 `T003/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t004"></a>
### T004　单调等待预算

**文件**　`src/deadline.{hpp,cpp}`、`tests/unit/deadline.cpp`

- [ ] **用例**　`IBCS_DEADLINE_T.Slice`　`EXPECT_EQ(IBCS_DEADLINE_T(0,100).remainingMs(70000000),30); EXPECT_EQ(IBCS_DEADLINE_T(0,UINT32_MAX).remainingMs(0),INT_MAX);`
- [ ] **红灯或负对照**　运行 `check_case T004`。先用固定起点检查剩 1 ns 仍为 1 ms、恰好到期为 0。误按两个完整预算或截断会失败。
- [ ] **实现**　实现 `IBCS_DEADLINE_T` 两构造及查询。steady_clock 转纳秒，饱和加法，比较后作差，先除再按余数上取整。区分显式 0 和正预算已耗尽。加入 T003 的 core。
- [ ] **复测**　`check_case T004` 退出 0，零预算、向上取整、饱和与分片无溢出。
- [ ] **重构与回归**　固定 UINT64_MAX−5 为起点测饱和，演算多次分片和时钟中断后的剩余量，禁止靠长时睡眠覆盖极值。复跑 `regress_host`。
- [ ] **留证**　V-09、V-21，按约定保存 `T004/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t005"></a>
### T005　共享 context

**文件**　`src/context.{hpp,cpp}`、`tests/unit/context.cpp`

- [ ] **用例**　`Context.FirstUse`　`EXPECT_EQ(address_a,address_b); EXPECT_EQ(address_a,&getContext());`
- [ ] **红灯或负对照**　运行 `check_case T005`。在独立进程用屏障同时启动两个线程，分别取得地址并在 join 后断言，仅单线程成功不足以通过。
- [ ] **实现**　实现 `getContext`，函数局部静态指针惰性构造默认 context。core 私有链接 cppzmq，单测直接引用内部头时单独补依赖。进程内不调用 term。
- [ ] **复测**　`check_case T005` 退出 0，并发首次调用返回同一引用。
- [ ] **重构与回归**　重复打开不同线程各自的测试 socket，关闭其一再检查引用稳定。确认无全局收发锁，无共享 socket。复跑 `regress_host`。
- [ ] **留证**　V-08、V-12、V-18，按约定保存 `T005/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t006"></a>
### T006　四角色创建与回滚

**文件**　`src/transport.{hpp,cpp}`、`tests/unit/socket_open.cpp`、`tests/support/ports.hpp`

- [ ] **用例**　`SocketOpen.Rollback`　`ASSERT_EQ(IBCS_SOCKET_T::open(IBCS_RPC_SERVER,ep,a),IBCS_OK); EXPECT_EQ(IBCS_SOCKET_T::open(IBCS_RPC_SERVER,ep,b),IBCS_IO); EXPECT_FALSE(b);`
- [ ] **红灯或负对照**　运行 `check_case T006`。同地址持有首个绑定再创建第二个，检查失败输出和首个 socket 可关闭。
- [ ] **实现**　实现 `IBCS_SOCKET_T::open`、析构、`closeNormal`、`closeFailure`。M6 取 context，先 LINGER=0，再 M、双 HWM，只有 REQ 设置 IMMEDIATE=1，卡端 bind，主控 connect。临时唯一所有者成功才移交。健康关闭先设有限 1000 ms，设置失败仍关闭。
- [ ] **复测**　`check_case T006` 退出 0，角色方向正确，重复绑定失败无半成品。
- [ ] **重构与回归**　端口辅助在本机分配空闲端口，竞争时有限重选。覆盖 REP/PUSH 均绑定、REQ/PULL 均可离线打开。对有意制造的重复绑定不重选。复跑 `regress_host`。
- [ ] **留证**　V-08、V-12、V-18、V-21，按约定保存 `T006/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t007"></a>
### T007　句柄开关与 ABI 保护

**文件**　`src/channel.{hpp,cpp}`、`src/api.cpp`、`src/ibcs.map`、`tests/contract/lifetime.cpp`

- [ ] **用例**　`Lifetime.Occupied`　`EXPECT_EQ(ibcsOpenChannel(&h,IBCS_RPC_CLIENT,uri),IBCS_INVALID); EXPECT_EQ(h,original); EXPECT_EQ(ibcsCloseChannel(&h),IBCS_OK); EXPECT_EQ(h,nullptr);`
- [ ] **红灯或负对照**　运行 `check_case T007`。预先打开保存 original，再传已占用槽。外层空指针为 INVALID，第二次关闭空槽为 OK。
- [ ] **实现**　M1 委托 `openChannel/closeChannel`，复用全局句柄标签，成功转移 IBCS_ENDPOINT_T、角色、阶段和唯一 IBCS_SOCKET_T。各 noexcept 层就地映射异常，关闭先存状态再清槽。建立共享 ibcs，五名导出白名单，已实现的定义显式可见。未实现的入口不提供假成功桩，T009 前不交付。
- [ ] **复测**　`check_case T007` 退出 0，合法开关、失败不改槽、空槽可重复关闭。
- [ ] **重构与回归**　测非法角色、空端点、错误前缀和 bind 冲突，失败后原通道仍有效。公开头只通过 ibcs 传播，core 私有。复跑 `regress_host`。
- [ ] **留证**　V-08、V-12、V-17，按约定保存 `T007/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t008"></a>
### T008　单帧流与非阻塞等待

**文件**　`src/transport.cpp`、`src/channel.cpp`、`src/api.cpp`、`tests/contract/stream.cpp`

- [ ] **用例**　`Stream.Empty`　`EXPECT_EQ(ibcsSendMessage(tx,nullptr,0,ms),IBCS_OK); EXPECT_EQ(ibcsRecvMessage(rx,nullptr,0,&n,ms),IBCS_OK); EXPECT_EQ(n,0u);`
- [ ] **红灯或负对照**　运行 `check_case T008`。配对 PUSH/PULL 后验证空消息，未连接时立即发送返回 TIMEOUT。把有值 0 当未就绪会失败。
- [ ] **实现**　实现 `IBCS_SOCKET_T::send/recv`、`sendMessage/recvMessage` 和两 C 入口的流路径。M1 清长度，M2 校验方向和上限，M3 用 dontwait、可变 poll 项及 chrono 毫秒重载。EAGAIN/EINTR/虚假就绪重算同一预算，接收先查 more 再比较容量，仅成功复制。
- [ ] **复测**　`check_case T008` 退出 0，流方向、零长和内嵌零字节正确。
- [ ] **重构与回归**　对无消息立即 recv 检查 TIMEOUT 和长度零，再传 41 00 FF 42。用两个独占线程及就绪同步，消除固定睡眠。PROTOCOL、IO、NOMEM 故障清理。复跑 `regress_host`。
- [ ] **留证**　V-05、V-09、V-10、V-12、V-22，按约定保存 `T008/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t009"></a>
### T009　RPC 往返与服务端阶段

**文件**　`src/channel.cpp`、`src/api.cpp`、`tests/contract/rpc.cpp`

- [ ] **用例**　`Rpc.ShortRequest`　`ASSERT_EQ(ibcsRecvMessage(rep,buf,3,&n,ms),IBCS_TOO_SMALL); EXPECT_EQ(n,4u); EXPECT_EQ(ibcsRecvMessage(rep,buf,3,&n,0),IBCS_STATE);`
- [ ] **红灯或负对照**　运行 `check_case T009`。客户端发 4 字节，服务端仅 3 字节容量。验证哨兵、重复 recv 被拒、一次通用拒绝和下一笔正常应答。
- [ ] **实现**　实现 `callChannel`、`ibcsCallChannel` 及 REP 收发分支。共用一个 IBCS_DEADLINE_T，按 M3 发送成功判提交。已提交超时丢弃旧 REQ，下次携原端点和选项重建。REP 收到 OK 或 TOO_SMALL 进待答，回复成功回待收，回复超时失效。
- [ ] **复测**　`check_case T009` 退出 0，一问一答，容量不足仍待答。
- [ ] **重构与回归**　先测未收先答，待答时 INVALID/LIMIT 保持阶段，合法换答。客户端回复容量小 1 时不可重取，随后新请求应成功。确认五函数均有真实定义。复跑 `regress_host`。
- [ ] **留证**　V-04、V-06、V-07、V-09、V-10、V-12，按约定保存 `T009/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t010"></a>
### T010　参数和后置条件矩阵

**文件**　`tests/contract/arguments.cpp`、`src/api.cpp`、`src/channel.cpp`

- [ ] **用例**　`Arguments.Guard`　`EXPECT_EQ(ibcsRecvMessage(tx,buf,4,&n,0),IBCS_STATE); EXPECT_EQ(n,0u); EXPECT_EQ(buf[0],0xA5);`
- [ ] **红灯或负对照**　运行 `check_case T010`。为四个角色分别列出不合法的 call/send/recv。有效长度槽预置 99，检查错误路径清零。
- [ ] **实现**　补齐 M1 非零长度空数据指针、必填长度槽和空句柄检查，M2 阶段守卫在网络操作前。用合法缓冲测试 M+1 本地拒绝，避免依赖越界读或已释放指针。
- [ ] **复测**　`check_case T010` 退出 0，四角色拒绝非法操作，失败不写数据。
- [ ] **重构与回归**　表驱动完整覆盖零容量、容量相等、少 1、非法顺序、失效仅可关。错误后按原角色执行合法操作证明未越阶段。复跑 `regress_host`。
- [ ] **留证**　V-10、V-12、V-17，按约定保存 `T010/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t011"></a>
### T011　安装与独立链接

**文件**　`cmake/IBCSConfig.cmake.in`、`tests/contract/install.py`、`tests/contract/consumer/CMakeLists.txt`、`tests/contract/consumer/main.c`、`tests/contract/consumer/main.cpp`

- [ ] **用例**　`Install.Exports`　`assert exported == {"ibcsOpenChannel","ibcsCloseChannel","ibcsCallChannel","ibcsSendMessage","ibcsRecvMessage"}`
- [ ] **红灯或负对照**　运行 `check_case T011`。先向全新前缀安装，调用方移除 src 和源码树搜索路径。缺符号、额外导出、泄漏私有头或动态库找错均失败。
- [ ] **实现**　按 06 §3.2–3.5 安装共享库、两个头和 IBCS::ibcs 包。core 编译定义 PRIVATE，ibcs 使用 PUBLIC 且随导出传播。用 C11 和 C++17 分别按 03 §1 绑定五个准确类型的函数指针，逐项比角色和状态码。
- [ ] **复测**　`check_case T011` 退出 0，只安装公开头和动态库，C/C++ 独立链接。
- [ ] **重构与回归**　检查 nm -D --defined-only、readelf -Ws/-d、ldd 与实际文件摘要。对覆盖构建再验证编译宏，直接链接调用方显式匹配。独立前缀不得有内部头、core、shim 或 GTest。复跑 `regress_host`。
- [ ] **留证**　V-03、V-17、V-18、V-21，按约定保存 `T011/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t012"></a>
### T012　独立对端核对透明传输

**文件**　`tests/tools/peer.cpp`、`tests/integration/wire.cpp`、`tests/support/peer_process.hpp`

- [ ] **用例**　`Wire.NoEnvelope`　`EXPECT_EQ(observed,input); EXPECT_FALSE(more); EXPECT_EQ(observed.size(),input.size());`
- [ ] **红灯或负对照**　运行 `check_case T012`。独立对端给返回值加一个字节做负对照，断言必须拒绝。测试正向和反向不能都只用 IBCS。
- [ ] **实现**　构建不链接 ibcs 的 ibcs_peer。命令行 `ibcs_peer ROLE ENDPOINT MODE`，ROLE 为 req/rep/push/pull，MODE 为 echo/capture/inject。stdin、stdout 传测试向量与观察记录，线上单帧。RPC 客户端和服务端分别与 peer 对接，流的两端分别换 peer。
- [ ] **复测**　`check_case T012` 退出 0，四角色与独立 cppzmq 对端字节一致。
- [ ] **重构与回归**　用 0、1、255、256、300 字节及带 00 的向量核对两端长度、内容和 more。禁止将 ZMTP 信封计入应用载荷。复跑 `regress_host`。
- [ ] **留证**　V-03、V-18、V-22，按约定保存 `T012/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t013"></a>
### T013　容量边界与多帧污染

**文件**　`tests/tools/peer.cpp`、`tests/integration/frame.cpp`、`tests/contract/small_limit.py`、`src/transport.cpp`

- [ ] **用例**　`Frame.MoreFirst`　`EXPECT_EQ(rc,IBCS_PROTOCOL); EXPECT_EQ(n,0u); EXPECT_EQ(buffer,before);`
- [ ] **红灯或负对照**　运行 `check_case T013`。用 peer 发送 4 字节首段和尾段，输出容量 3。若先检查容量会误报 TOO_SMALL。另测只发首段的有限等待。
- [ ] **实现**　在独立树运行 `configure_host build/m38 -DIBCS_MAX_MESSAGE_BYTES=38`，仅构建边界所需目标。peer 扩展 multipart/oversize 模式，限额大于 38。RPC 与流均核对 0、38、39。必要时修正 M3 校验顺序。
- [ ] **复测**　`check_case T013` 退出 0，最小 M 握手、整条消费、协议优先级正确。
- [ ] **重构与回归**　`check_case T013 build/m38`，脚本由外层驱动，禁止同一测试递归。39 本地 LIMIT，独立入站 39 只允许 IO/TIMEOUT 且不交付。38 对容量 37 返回 TOO_SMALL、长度 38、哨兵不变。完整多帧失效仅可关闭。复跑 `regress_host`。
- [ ] **留证**　V-10、V-21、V-22，按约定保存 `T013/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t014"></a>
### T014　关闭及分配故障

**文件**　`tests/support/fault_shim.cpp`、`tests/integration/fault.cpp`、`src/transport.cpp`、`src/channel.cpp`

- [ ] **用例**　`Fault.Close`　`EXPECT_EQ(ibcsCloseChannel(&h),IBCS_IO); EXPECT_EQ(h,nullptr); EXPECT_EQ(hits,1);`
- [ ] **红灯或负对照**　运行 `check_case T014`。限定目标线程和健康关闭阶段，仅让正常 LINGER 设置失败一次。未命中也必须失败。
- [ ] **实现**　为测试工具目标单独链接 dl，仅 WSL 子进程 LD_PRELOAD 加载 ibcs_fault_shim，按符号、线程、阶段、序号和 socket 选择一次故障，其他调用交给真实库。记录 errno 与次数。验证初次 zmq_socket 返回 ENOMEM 时 NOMEM、输出空，其他不可恢复错误 IO。
- [ ] **复测**　`check_case T014` 退出 0，清理失败仍清槽，首次错误保留。
- [ ] **重构与回归**　同进程独立 CTRL 继续工作，重复 close 空槽 OK。对待答 REP 的 zmq_send 注入一次 EAGAIN，零预算 TIMEOUT 后仅可 close。关闭路径不覆盖先前错误。复跑 `regress_host`。
- [ ] **留证**　V-08、V-09、V-20，按约定保存 `T014/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t015"></a>
### T015　离线与单预算

**文件**　`tests/integration/budget.cpp`、`tests/support/fault_shim.cpp`、`src/transport.cpp`、`src/channel.cpp`

- [ ] **用例**　`Budget.Offline`　`ASSERT_EQ(rc,IBCS_TIMEOUT); EXPECT_EQ(received_before_b,0); EXPECT_EQ(reply_b,id_b);`
- [ ] **红灯或负对照**　运行 `check_case T015`。先连接离线端点发 A，预算耗尽才启动 REP。新连接应只收到 B。注入 poll EINTR 并确认命中。
- [ ] **实现**　记录 M1 入口、发送、接收及每次等待剩余值。用 100 ms 示例分配约 70 ms 发送等待，接收只能使用剩余预算。正预算 EINTR、提前返回 0 和虚假就绪回到原截止点。
- [ ] **复测**　`check_case T015` 退出 0，离线不排队，中断不重置预算。
- [ ] **重构与回归**　另测 0、1 ms、发送成功后立即无回复。用显式时钟算术检查长分片，真实耗时记录调度偏差。确认 REQ 的 IMMEDIATE 在 connect 前生效。复跑 `regress_host`。
- [ ] **留证**　V-09、V-12、V-20，按约定保存 `T015/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t016"></a>
### T016　迟到请求、旧应答与重建

**文件**　`tests/support/delay_peer.cpp`、`tests/integration/rebuild.cpp`、`tests/support/fault_shim.cpp`、`src/channel.cpp`

- [ ] **用例**　`Rebuild.LateA`　`EXPECT_EQ(reply_b,id_b); EXPECT_EQ(executions_a,1); EXPECT_TRUE(a_pending_after_idle);`
- [ ] **红灯或负对照**　运行 `check_case T016`。分别延迟 A 请求和回复。故意将迟到回复当 B 的测试替身必须被关联断言识别。
- [ ] **实现**　用 06 §9.2 双连接测试夹具，在握手后缓冲 A 的完整请求，B 查询空闲后才放行 A。另让 REP 已接收 A，旧连接断开后再回复并回待收，再验证 B。按 06 §7.2 丢弃旧 REQ，重建计入 B 预算。
- [ ] **复测**　`check_case T016` 退出 0，B 不收到 A，重建失败时 B 未提交。
- [ ] **重构与回归**　重建时单独注入 ENOMEM/EFAULT，应分别返回 NOMEM/IO 且无 B 提交，随后仅可关闭。核对未重发 A、测试驱动保留未决标志。T020 用实际场景状态机复核，夹具不作直连证据。复跑 `regress_host`。
- [ ] **留证**　V-06、V-09、V-20，按约定保存 `T016/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t017"></a>
### T017　并发通道隔离

**文件**　`tests/integration/concurrency.cpp`、`tests/support/ports.hpp`、`src/channel.cpp`

- [ ] **用例**　`Concurrency.Reopen`　`EXPECT_EQ(ctrl_reply,ctrl_token); EXPECT_NE(result_token,ctrl_reply); EXPECT_EQ(implicit_stops,0);`
- [ ] **红灯或负对照**　运行 `check_case T017`。用不同标记并发处理 CTRL/JOB/RESULT。主动卡住 JOB，结果线程收到退出标志后自行关闭重开。
- [ ] **实现**　用屏障固定开关次序，每个句柄由其所有者操作。新旧结果分批核对，允许快速重绑显式 IO 和有界重试。只有发现实际缺陷才修正 M2。
- [ ] **复测**　`check_case T017` 退出 0，关停 RESULT 不影响 CTRL，JOB 等待时可查询。
- [ ] **重构与回归**　记录各轮重绑耗时、查询响应与通道标识，检查没有跨线程销毁、实例被动 STOP 或一条路关闭导致共享 context 终止。复跑 `regress_host`。
- [ ] **留证**　V-02、V-08、V-12，按约定保存 `T017/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t018"></a>
### T018　场景协议与两进程驱动

**文件**　`tests/scenarios/wire.{hpp,cpp}`、`tests/scenarios/host.cpp`、`tests/scenarios/card.cpp`、`tests/support/run_pair.py`、`tests/unit/wire.cpp`

- [ ] **用例**　`Fixture.Decode`　`EXPECT_FALSE(decode(truncated,out)); ASSERT_TRUE(decode(encode(in),out)); EXPECT_EQ(out.data,in.data);`
- [ ] **红灯或负对照**　运行 `check_case T018`。输入含 00，伪造长度大 1、截短头及溢出维度。两个进程必须对同一向量给出一致判定。
- [ ] **实现**　仅测试夹具定义 `Bytes encode(const Event&)` 与 `bool decode(const Bytes&,Event&)`。Bytes 为字节向量，Event 按网络序写 kind/status 两个 u8，op/instance/run/source/seq 五个 u64，data_len 一个 u32 后接数据。固定头 46 字节，data_len 等于剩余量，API 实参含头。场景配置须容纳完整载荷。
- [ ] **复测**　`build_pair build/host && check_case T018` 退出 0，定长字段往返，错误长度被拒，程序独立退出。
- [ ] **重构与回归**　建立两场景 EXCLUDE_FROM_ALL 目标及下面的 CLI，先跑 loop 模式收发一条合法 Event，校验二进制、进程隔离与清理。M=38 的边界测试只传原始帧，不编码 Event。复跑 `regress_host`。
- [ ] **留证**　V-03、V-07、V-18、V-20、V-22，按约定保存 `T018/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t019"></a>
### T019　单次定位及取帧反例

**文件**　`tests/scenarios/locate.cpp`、`tests/scenarios/host.cpp`、`tests/scenarios/card.cpp`、`tests/support/run_pair.py`

- [ ] **用例**　`Locate.Trigger`　`assert a.op != b.op and b.targets == [] and b.ok; assert stale_only.status == UNAVAILABLE`
- [ ] **红灯或负对照**　运行 `build_pair build/host && check_case T019`。缓存帧 81，延迟到触发后完成推理。仅靠到达次序的选择会误收 81。
- [ ] **实现**　实现 S01。主控到位发 JOB，卡端分别注入触发前缓存、触发后合格流帧、触发新采和无合格帧。以同一采集时基或可靠标记核对。业务允许历史观测时单列有效域分支。
- [ ] **复测**　`build_pair build/host && check_case T019` 退出 0，A 有目标、B 成功空集合，缓存不能冒充新采。
- [ ] **重构与回归**　在 `pair S01` 核对工件切换、模型未就绪和失败。禁止沿用旧位姿。V-23 未决时仅交付候选对照和证据，不能推定取帧要求已获批。复跑 `regress_host`。
- [ ] **留证**　V-04、V-23，按约定保存 `T019/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t020"></a>
### T020　启停、查询和未决操作

**文件**　`tests/scenarios/control.cpp`、`tests/scenarios/host.cpp`、`tests/scenarios/card.cpp`、`tests/support/run_pair.py`

- [ ] **用例**　`Control.Pending`　`assert accepted != running; assert pending_a and conflicting_starts == 0`
- [ ] **红灯或负对照**　运行 `build_pair build/host && check_case T020`。在 START 未决时令 QUERY 返回空闲，错误清除 pending 会放行冲突 START。
- [ ] **实现**　实现 S03 的业务控制。分别保存服务观测与未决操作，覆盖立即成功、先受理再生效、拒绝、停止中及已执行但回包超时。时序夹具复用 T016 的延迟逻辑做 S06 子例。
- [ ] **复测**　`build_pair build/host && check_case T020` 退出 0，受理和生效分开，冲突命令受阻。
- [ ] **重构与回归**　`pair S03` 和 `pair S06`，记录 START/QUERY/STOP/QUERY，旧回复不串入 B。空闲采样不消除未决状态，不自动重试。复跑 `regress_host`。
- [ ] **留证**　V-06、V-09、V-20，按约定保存 `T020/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t021"></a>
### T021　连续观测与有效空结果

**文件**　`tests/scenarios/result.cpp`、`tests/scenarios/host.cpp`、`tests/scenarios/card.cpp`、`tests/support/run_pair.py`

- [ ] **用例**　`Result.Empty`　`assert counts == [2,0,0,3] and seq[1] != seq[2]; assert stale_deliveries == 0`
- [ ] **红灯或负对照**　运行 `build_pair build/host && check_case T021`。正常负载依次产生 2、0、0、3 个目标，另注入失败、停止和超时。伪造空帧或复用序号应失败。
- [ ] **实现**　实现 S02，先打开 RESULT，START 生效后按实例、批次、来源及序号核对。PUSH 发往唯一 PULL，由主控应用分发给两个本地观察者。S05 子例让 RESULT 独立重开，CTRL 持续查询。
- [ ] **复测**　`build_pair build/host && check_case T021` 退出 0，无逐帧请求，空结果带新序号，过期批次不分发。
- [ ] **重构与回归**　`pair S02` 和 `pair S05`。分别记录生成、发送、接收和采信。停机前撤销原批次资格，检查切换期间无跨批次覆盖。复跑 `regress_host`。
- [ ] **留证**　V-05、V-08、V-14、V-20，按约定保存 `T021/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t022"></a>
### T022　主控供数往返

**文件**　`tests/scenarios/binary.cpp`、`tests/scenarios/host.cpp`、`tests/scenarios/card.cpp`、`tests/support/run_pair.py`、`tests/scenarios/wire.cpp`

- [ ] **用例**　`Binary.Reverse`　`assert reply.data == bytes.fromhex("42 FF 00 41") and reply.op == request.op`
- [ ] **红灯或负对照**　运行 `build_pair build/host && check_case T022`。输入 41 00 FF 42，夹具整帧 50 字节，数据段 4 字节。长度混淆、截断或按字符串读取会失败。
- [ ] **实现**　实现 S04，卡端校验头、剩余字节及维度乘法边界，反转数据段后原样关联。非法请求给业务拒绝，未取得内容时使用约定通用拒绝。为双板非等长负载实现可选的已知算法，非空输入按逆序循环取字节直到目标长度，主控独立按索引重算。空输入单独按约定拒绝或返回空段。
- [ ] **复测**　`build_pair build/host && check_case T022` 退出 0，完整反转数据段，非法或超限输入不计算。
- [ ] **重构与回归**　`pair S04`，覆盖空段、等长、少 1、M+1，原缓冲区哨兵不变。合法请求后再发不同长度向量，不能复用旧响应。复跑 `regress_host`。
- [ ] **留证**　V-03、V-07、V-10、V-22，按约定保存 `T022/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t023"></a>
### T023　双配置慢消费与背压

**文件**　`tests/scenarios/result.cpp`、`tests/support/run_pair.py`、`tests/contract/config.py`

- [ ] **用例**　`SlowConsumer.Order`　`assert accepted_seq == sorted(set(accepted_seq)); assert rpc_missing == 0`
- [ ] **红灯或负对照**　运行 `build_pair build/host && check_case T023`。同批次 1 至 5 后有限持续施压直到有背压证据；未触发压力需要重设负载，不能假定五条足够。
- [ ] **实现**　实现 S07。默认按有限条数或时间择新，0 按顺序并显式反馈过载。运行 `configure_host build/ordered -DIBCS_RESULT_PREFER_LATEST=0`。先用 `build_pair build/ordered && check_case T023 build/ordered` 验证覆盖版，两个构建分别显式构建场景程序，不能共用缓存或二进制。
- [ ] **复测**　`build_pair build/host && check_case T023` 退出 0，两种构建的观测策略不同，RPC 均完整。
- [ ] **重构与回归**　`pair S07` 及 `pair S07 build/ordered`。记录缺口、拒绝、内存峰值、等待与 CTRL 延迟。无可比跨板时钟时只记间隔与序号。另用 T002 验证超时宏显式 0。复跑 `regress_host`。
- [ ] **留证**　V-10、V-13、V-21，按约定保存 `T023/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t024"></a>
### T024　重启隔离

**文件**　`tests/scenarios/control.cpp`、`tests/scenarios/result.cpp`、`tests/support/run_pair.py`

- [ ] **用例**　`Restart.Instance`　`assert all(e.instance == "Y" for e in accepted_after_recovery); assert replay_count == 0`
- [ ] **红灯或负对照**　运行 `build_pair build/host && check_case T024`。强制复用 run 和 seq。测试 X 执行后回复前退出，以及没有控制操作时静默退出。
- [ ] **实现**　实现 S08，用驱动重新启动卡端进程，Y 未就绪先拒绝，核验新实例、归属和批次后再允许采信。用测试业务记录注入旧 X/7，X、Y 为两个不同的整型实例代号。
- [ ] **复测**　`build_pair build/host && check_case T024` 退出 0，实例 X/7 与 Y/7 不混用。
- [ ] **重构与回归**　`pair S08` 记录重启、发现、恢复三时刻。恢复前禁止采信，恢复后先证明有有效 Y 样本再检查无 X。发现前窗口单列，不自动启动算法。复跑 `regress_host`。
- [ ] **留证**　V-11、V-20，按约定保存 `T024/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t025"></a>
### T025　安装消费方四场景与回归

**文件**　`tests/contract/consumer/main.c`、`tests/contract/consumer/main.cpp`、`tests/contract/install.py`、`tests/support/run_pair.py`、`scripts/verify.sh`、`scripts/selftest_verify.py`、`docs/build.md`、`docs/testing.md`

- [ ] **用例**　`Consumer.Paths`　`assert paths_c == paths_cpp == {"S01","S02","S03","S04"}; assert failed == skipped == 0`
- [ ] **红灯或负对照**　运行 `build_pair build/host && check_case T025`。用缺失符号、漏一个场景或禁用用例的隔离副本验证检测器确实失败。
- [ ] **实现**　为 C11 与 C++17 各实现独立主控最小客户端，按 T018 的测试协议驱动同一卡端，各链接全部五函数，主控按合法角色实际调用 open、call、recv、close，卡端按合法角色实际调用 open、recv、send、close。每种语言另以本地配对的服务端正例执行 send，禁止用主控请求句柄发送。核验符号、头来源、库加载和默认及覆盖值，分别在干净安装树运行。把主机例、两角色目标及独立消费验证接入统一入口。
- [ ] **复测**　`build_pair build/host && check_case T025` 退出 0，独立 C11、C++17 消费方各走通四条主场景。
- [ ] **重构与回归**　全量复跑，核对测试计划和实际数量、两种业务载荷复用同库、七项裁剪和无产品测试依赖。T013/T023 独立构建由外层调度，与 CTest 单例隔离。跑自测防止验证入口递归。复跑 `regress_host`。
- [ ] **留证**　V-03、V-12、V-17、V-18、V-20、V-21，按约定保存 `T025/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t026"></a>
### T026　目标包交叉构建

**文件**　`CMakeLists.txt`、`tests/contract/install.py`、`docs/build.md`

- [ ] **前置核验**　BSP 工具链、sysroot、独立目标依赖目录及 SDK 版本齐全。主机与目标包目录须隔离，以主机目录作反例，配置应拒绝。
- [ ] **执行**　按下方交叉命令构建并安装。用 T011 的独立消费工程在新目录指定相同 toolchain 与安装前缀交叉链接，保留两个客户端。重复构建策略 0 的对照树，区分产物摘要。运行 `cmake -S tests/contract/consumer -B build/target-client -DCMAKE_TOOLCHAIN_FILE="$BSP_TOOLCHAIN" -DIBCS_DIR="$TARGET_STAGE/lib/cmake/IBCS"` 后执行 `cmake --build build/target-client`。
- [ ] **验收**　目标 ELF 与板端 ABI 匹配，五个动态符号，NEEDED 含 libzmq.so.5，无 GTest/shim。保存工具链、编译宏、版本、校验值、链接行和干净安装树清单。
- [ ] **留证**　V-02、V-03、V-17、V-18，按约定保存 `T026/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t027"></a>
### T027　双板环境和负载基线

**文件**　`docs/testing.md`、`tests/scenarios/host.cpp`、`tests/scenarios/card.cpp`

- [ ] **前置核验**　真实主控与 TPU 卡可用，部署路径获授权。记录当前候选标识、两端地址、三组空闲端口及业务样本或模型形状。
- [ ] **执行**　两端执行下方环境命令。卡端绑定指定虚拟网卡，主控连接，先跑 loop，再实际跑 RPC 和流，检查连接、线程及进程。按 V-04 至 V-07 分别写出典型与峰值负载清单、依据、测量窗口及允许范围。
- [ ] **验收**　两端各一业务进程，加载库摘要与 T026 相符，路由经 PCIe 虚拟网卡。确认 M 可容纳最大业务帧。缺业务量级、设备或版本不符时停止。不得用 WSL IP 或编造参数填充。
- [ ] **留证**　V-02、V-03、V-17、V-18，按约定保存 `T027/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t028"></a>
### T028　双板单次视觉定位

**文件**　`tests/scenarios/locate.cpp`、`docs/requirements/03-verification.md`

- [ ] **前置核验**　记录触发、输入源、目标数、约定的合格条件与样本量级。保留取帧候选分支。
- [ ] **执行**　在两端执行 `S01`，按清单跑有目标 A、成功空结果 B 和失败反例。记录工件切换及延迟旧帧。
- [ ] **验收**　逐次核对请求/响应字节、采集标识、处理时延和归属。V-04 使用已确认业务判据。V-23 独立记录，未裁决不升级为通过。
- [ ] **留证**　V-04、V-23，按约定保存 `T028/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t029"></a>
### T029　双板持续视觉回传

**文件**　`tests/scenarios/result.cpp`、`docs/requirements/03-verification.md`

- [ ] **前置核验**　确认每条载荷、平均和峰值频率、运行时长与正常负载条件。
- [ ] **执行**　两端执行 `S02`，先观察多条可区分的非空结果，另跑 2、0、0、3 和失败子例。按生成、提交、消费、分发四个时点记录计数。
- [ ] **验收**　无逐帧请求，批次正确，两个空结果均为成功且有独立新序号。核对频率分布与持续时间，V-14 和过载结果不混入 V-05。
- [ ] **留证**　V-05、V-14，按约定保存 `T029/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t030"></a>
### T030　双板控制闭环

**文件**　`tests/scenarios/control.cpp`、`docs/requirements/03-verification.md`

- [ ] **前置核验**　给出控制报文大小、调用间隔、状态转换耗时的依据。
- [ ] **执行**　两端执行 `S03`，逐项记录立即完成、受理后生效、未就绪拒绝、停止中、已执行未收到答复。核对两端状态时间线。
- [ ] **验收**　能区分入队、业务拒绝、实际生效和未知，未决时没有自动重发或冲突操作。按清单比对命令间隔和耗时。
- [ ] **留证**　V-06、V-20，按约定保存 `T030/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t031"></a>
### T031　双板二进制供数

**文件**　`tests/scenarios/binary.cpp`、`docs/requirements/03-verification.md`

- [ ] **前置核验**　准备典型、最大输入输出、频次及处理时长依据。若反转不能匹配业务输入输出比例，按已确认形状准备可复算夹具。
- [ ] **执行**　执行 `S04`。小向量先对齐，再以业务量级运行。核对应用字段和总长、请求标识、输出摘要与逐字节结果。独立测少 1 容量及拒绝。
- [ ] **验收**　输入输出分布、频次和处理耗时与依据匹配。大载荷也无截断、串包或重取。只跑小向量不能通过。
- [ ] **留证**　V-03、V-07、V-10，按约定保存 `T031/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t032"></a>
### T032　双板异常恢复与并发

**文件**　`tests/scenarios/control.cpp`、`tests/scenarios/result.cpp`、`docs/requirements/03-verification.md`

- [ ] **前置核验**　使用隔离的场景进程，记录版本和初始状态。重启仅限专用测试卡端进程。
- [ ] **执行**　分别执行 `S05`、`S06` 和 `S08`，并发 CTRL、JOB、RESULT。让 A 已送达但回包延迟，另测执行后退出、静默重启和同批次旧观测。保留主机注入独有分支的独立证据。
- [ ] **验收**　独立通道继续工作，记录重绑、等待和恢复时间。B 不获得 A 回复。重启、发现和恢复时刻齐全，发现后不采信旧批次。禁止用未命中故障的正常回包代替。
- [ ] **留证**　V-08、V-09、V-11、V-12、V-20，按约定保存 `T032/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t033"></a>
### T033　双板慢消费与容量校准

**文件**　`tests/scenarios/result.cpp`、`docs/testing.md`、`docs/requirements/03-verification.md`

- [ ] **前置核验**　准备 T026 默认版与顺序版，分别核对两端宏和二进制，禁止混装。确认峰值、最长暂停与允许预算。
- [ ] **执行**　两种配置分别跑 `S07`，按 T023 施压，同步发 CTRL。记录暂停前后序号、缺口、超时、吞吐与峰值 RSS，按可比时基测帧龄。
- [ ] **验收**　默认择新且不回写旧值，顺序版反馈背压，控制无误跳。报告允许值和实测分布，未给允许值不作达标结论。参数变化生成新候选，重跑受影响项。
- [ ] **留证**　V-10、V-13、V-21，按约定保存 `T033/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t034"></a>
### T034　双板独立消费方与技术链

**文件**　`tests/contract/consumer/main.c`、`tests/contract/consumer/main.cpp`、`docs/requirements/03-verification.md`

- [ ] **前置核验**　恢复 T027 的候选，核对库和配置摘要。场景进程与独立消费方轮换运行。
- [ ] **执行**　用 T026 安装消费方依次替换主控，分别运行 S01–S04，对端仍为同版卡端程序。双端检查安装头、五个符号、实际库、RPC 与流的 TCP 地址和路由。
- [ ] **验收**　两种语言各四条路径成功。归档 M3/M6 依赖扫描、调用链和双端连接，独立 peer 的 V-22 字节记录单列。技术栈检查不取代各业务负载验收。
- [ ] **留证**　V-03、V-17、V-18、V-22，按约定保存 `T034/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t035"></a>
### T035　四场景同版门禁

**文件**　`docs/requirements/03-verification.md`、`docs/requirements/04-trace.md`

- [ ] **前置核验**　列出 V-04、V-05、V-06、V-07 的实际证据文件、候选摘要、负载依据与双端版本。
- [ ] **执行**　逐份核对输入、方向、时序、实测分布和结果。用缺任一项、换旧版本或仅有模拟证据的对照清单检查判定均被阻断，不改原件。
- [ ] **验收**　只在四份均有效通过时写 V-19 汇总并引用四份原件，其他情况记录真实状态和缺口。V-13、V-14、V-23 不能补项。按追溯流程复核。
- [ ] **留证**　V-19，按约定保存 `T035/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

<a id="t036"></a>
### T036　交付审查与追溯

**文件**　`docs/requirements/03-verification.md`、`docs/requirements/04-trace.md`、`docs/build.md`、`docs/testing.md`、`AGENTS.md`

- [ ] **前置核验**　对比获批快照及实际文件，核对隐藏符号、通道线程、七项裁剪、配置和所有新增模块的删除影响。
- [ ] **执行**　从四条业务正向查输入到代码和证据，再由失败用例反查 R、ADR 和输入。复核 V-15、V-16 原证据时效，复用原记录。另在隔离副本制造断链验证检查器拒绝。审查 C/C++ 边界、异常、内存和线程，重跑全量主机回归。
- [ ] **验收**　列出每个 V 项的实际状态、证据路径和缺口，按流程登记，不越权关闭 V-23。将版本与复核材料移交 F，真实算法、相机和抓取效果单列。未决事项未消除前保持未收尾。
- [ ] **留证**　V-01、V-15、V-16、V-20，按约定保存 `T036/<运行号>/summary.md`，运行验证脚本及自测并更新断点。

## 移交

P2 逐行复核本表、上游依赖、断言和证据要求。记录用户批准的计划版本与范围后，按 T001 起逐项执行。若候选版本改变，保留旧证据，复核影响并重跑相关任务。T036 完成后单独进入 F，按 NEXT.md 的收尾判据核实所有验收项及未决分支。
