---
date: 2026-12-22
status: draft
---

# IBCS · 详细设计说明书

详细设计初稿　·　2026-12-22　·　依据 [B05 规格](../../requirements/02-spec.md)、[验收清单](../../requirements/03-verification.md) 与 D01 架构、接口、场景设计

[设计入口](../README.md)　/　[需求](2026-12-22-ibcs-01-requirements-design.md)　/　[架构](2026-12-22-ibcs-02-architecture-design.md)　/　[接口](2026-12-22-ibcs-03-interface-design.md)　/　[场景](2026-12-22-ibcs-04-scenarios-design.md)　/　[ZeroMQ 参考](2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)　/　**详细设计**

> **状态与边界**　本稿是 `status: draft` 的详细设计说明书，把 B05 已确认需求和 D01 设计约束落到实现级方案。工具链、依赖组织、链接方式与测试框架按用户 2026-12-22 在会话中确认的推荐基线写入；板端实测数值和内部取舍标为设计提案或待实测。

## 0　文档结构

参照 GB/T 8567-2006 详细设计说明书的章节要素（引言、程序系统结构、模块/单元设计、接口与数据、测试）并补充构建、依赖、资源与配置，形成以下结构：

| 标准要素 | 本文章节 |
|---|---|
| 引言、依据、术语 | §1 |
| 总体设计、分层与决策基线 | §2 |
| 工具链与构建工程 | §3 |
| 依赖组织 | §4 |
| 单元（模块）设计 | §5 |
| 函数签名设计（公开 C ABI 与内部单元接口） | §6 |
| 资源生命周期基线 | §7 |
| 配置设计 | §8 |
| 测试工程 | §9 |
| 设计约束、风险与待确认 | §10 |
| 追溯与删除评审 | §11 |

## 1　引言

### 1.1　目的与范围

本文面向 IBCS 首版的实现、构建与测试，确定 D01 留给构建评审和实施设计的问题：

- 工具链、语言标准、构建/安装工程与静态检查；
- cppzmq、libzmq 的固定版本、获取、链接和隔离方式；
- 内部单元划分、文件布局、单元职责和接口签名；
- 句柄、socket、共享 context 等资源的生命周期基线；
- `ibcs_config.h` 编译期配置的消费与一致性；
- 主机测试与双板场景测试的工程框架和验证映射。

本文不重定义应用业务协议、算法语义或 R-29 的线协议；不修改接口 §1 的五函数签名和错误码；不替代 D01 四份设计稿和 ADR。详细设计中的内部单元、常量和测试设施不新增公开 API、运行时 QoS 配置或业务线程。

### 1.2　依据与版本

| 依据 | 版本/状态 | 用途 |
|---|---|---|
| [B05 规格](../../requirements/02-spec.md) | B05，2026-12-22 | R、V、边界与约束 |
| [验收清单](../../requirements/03-verification.md) | 2026-12-22 | V-01 至 V-23 判据与证据位置 |
| [01 需求说明](2026-12-22-ibcs-01-requirements-design.md) | `status: draft` | 业务路径与分层边界 |
| [02 架构设计](2026-12-22-ibcs-02-architecture-design.md) | `status: draft` | 角色、线程、通道、恢复与缓存边界 |
| [03 接口设计](2026-12-22-ibcs-03-interface-design.md) | `status: draft` | 唯一公开签名、错误码、配置头样稿 |
| [04 关键场景详细设计](2026-12-22-ibcs-04-scenarios-design.md) | `status: draft` | S01 至 S08 的验收场景 |
| [05 ZeroMQ 帧与协议参考](2026-12-22-ibcs-05-zmq-framing-protocol-reference.md) | `status: draft` | cppzmq/libzmq 固定版本行为对照 |
| [ADR-0001](../../adr/0001-communication-boundary.md) 至 [ADR-0005](../../adr/0005-observation-and-recovery.md) | 已确认 | 分层、通道、技术栈、方案 A、恢复边界 |
| [固定版本对照](../../requirements/references-B05.md) | 2026-12-22 | REF-09 至 REF-14 的来源与边界 |
| [refs 来源清单](../../../refs/README.md) | 2026-12-22 | cppzmq v4.10.0、libzmq v4.3.5 只读参考 |
| [协作约定](../../conventions.md)、[验证入口](../../build.md)、[检查范围](../../testing.md) | 2026-12-22 | 工作红线、验证入口与当前无源码状态 |

冲突时按最新用户指示、已确认规格和 ADR、D01 设计稿、本详细设计稿的顺序处理。

### 1.3　术语

领域术语以 [词汇表](../../../GLOSSARY.md) 为准。本文补充：

| 术语 | 含义 |
|---|---|
| 句柄 / handle | `ibcs_channel_t *` 指向的内部对象；由 `ibcs_open` 创建、`ibcs_close` 释放，单线程从打开到关闭独占 |
| 阶段 / phase | 句柄内部的角色相关状态（如待收、待答、可发、需重建、失效） |
| 单帧 | 一次操作对应的一条应用消息；`send`/`recv` 只提交或消费一条 |
| 预算 / budget | 一次 `call`/`send`/`recv` 入口按单调时钟计算的共享等待期限 |
| 重建 / rebuild | `RPC_CLIENT` 已提交请求超时后，丢弃旧 REQ socket 并在下一次 `call` 前用相同端点和选项新建 |
| 正常关闭 | 健康句柄 `ibcs_close` 的关闭路径，使用内部有限 LINGER，不等待对端确认 |
| 故障关闭 | 超时重置、`PROTOCOL`/`IO`/`NOMEM` 失效和创建失败回滚使用的 LINGER=0 关闭 |
| M | `IBCS_MAX_MESSAGE_BYTES`，双端约定的单条应用载荷字节上限 |
| 依赖前缀 | 构建前准备的固定版本依赖安装目录，通过 `CMAKE_PREFIX_PATH` 提供给 CMake |
| 测试对端 | 测试中独立使用 cppzmq 的对端程序，用于透明传输、异常帧和延迟注入 |

## 2　总体设计

### 2.1　不可变约束与设计边界

- **公开接口**：公开通信入口恰为 `ibcs_open`、`ibcs_close`、`ibcs_call`、`ibcs_send`、`ibcs_recv` 五个 C ABI 函数，签名、角色和状态码以[接口 §1](2026-12-22-ibcs-03-interface-design.md) 为唯一来源。不新增公开函数、类型、错误码或运行时 QoS 配置（R-23、R-26、R-17）。
- **固定链路**：产品的请求应答和连续结果路径使用 `IBCS → cppzmq（zmq.hpp）→ libzmq → TCP`，经 PCIe 虚拟网卡通信（R-24、ADR-0003、V-18）。
- **进程与线程**：每端一个应用进程；应用业务线程各自独占句柄；库不创建业务线程，仅保留 libzmq 的 1 个 I/O 线程；不提供回调（R-06、R-16、架构 §3、§4）。
- **消息边界**：一次操作一条单帧二进制消息；不添加 IBCS 私有头、magic、版本、任务号或长度副本（R-29）；多帧消息属于 `PROTOCOL`（接口 §4）。
- **资源边界**：单条上限 M、收发队列高水位、每次操作有限等待、关闭有限 LINGER；本地超限返回 `LIMIT`，完整合法消息超过调用方容量返回 `TOO_SMALL` 并消费整条，入站超过 M 由 libzmq 丢弃并断开，不交付调用方（R-14、架构 §4）。
- **恢复边界**：`call` 使用单一单调预算，超时返回 `TIMEOUT`；已提交请求超时后销毁旧 REQ socket 并在下次调用前重建；不自动重放；重启、批次、有效性与重试由应用负责（R-13、R-15、R-18、R-19、R-27）。
- **配置边界**：`ibcs_config.h` 提供编译期默认值和覆盖入口；非法值拒绝构建；无运行时配置 API（R-28）。
- **P0 精简**：新增内部单元、常量或测试设施都要给出删除影响；没有当前需求依据的扩展不纳入首版（R-01 至 R-03）。

### 2.2　分层与单元依赖

```mermaid
flowchart TB
  APP["应用（主控 / 卡端业务线程）"]
  subgraph LIB["libibcs.so 与内部单元"]
    API["M1 api.cpp<br/>五个 extern C 函数 / ABI 边界"]
    CH["M2 channel<br/>句柄状态机与通道操作"]
    EP["M4 endpoint<br/>端点解析"]
    DL["M5 deadline<br/>单调预算"]
    TR["M3 transport<br/>cppzmq 适配"]
    CTX["M6 context<br/>进程共享 libzmq context"]
    CFG["M7 config.hpp<br/>编译期配置常量"]
  end
  CPP["cppzmq zmq.hpp（头文件）"]
  ZMQ["libzmq（共享库）"]
  TCP["TCP / PCIe 虚拟网卡"]
  APP --> API
  API --> CH
  API --> DL
  CH --> EP
  CH --> TR
  CH --> CFG
  TR --> CTX
  TR --> CFG
  TR --> CPP
  CTX --> CPP
  CPP --> ZMQ
  ZMQ --> TCP
```

依赖方向只允许自上而下。除 M3 transport 与 M6 context 外，其余单元不直接调用 libzmq C API，也不直接操作 cppzmq socket/message 对象（R-24、V-18 核对）。

### 2.3　设计基线决定

| 决定 | 基线值 | 来源 / 状态 |
|---|---|---|
| 实现语言与标准 | C++17；公开头用 C11 与 C++17 分别编译检查 | 用户 2026-12-22 确认的推荐基线 |
| 编译器 | GCC ≥ 9（aarch64-linux-gnu 交叉或板端原生；主机 x86_64 GCC ≥ 9 运行主机测试） | 同上；BSP 版本待 V-02 / V-18 实测 |
| 构建系统 | CMake ≥ 3.16；Ninja 推荐，Make 可回退；支持 toolchain file | 同上 |
| 产品依赖 | cppzmq v4.10.0（头文件）＋ libzmq v4.3.5（共享库 `libzmq.so.5`） | 同上；版本与 `refs/` 固定版本一致，但产品依赖单独准备 |
| 库产物与链接 | 共享库 `libibcs.so`；`-fvisibility=hidden`，导出控制脚本仅导出五个 C 符号 | 同上 |
| 测试框架 | GoogleTest v1.14.0 + CTest 运行主机测试；双板场景程序为普通 C++17 可执行文件 | 同上 |
| 共享 context | 进程内单例，首次 open 惰性创建，永不调用 `zmq_ctx_term` | D01 评审 DR-01 已关闭 |
| 超时重建 | 销毁旧 REQ socket 并新建，不重连同一 socket | D01 评审 DR-02 已关闭 |
| 连接端行为 | `IBCS_RPC_CLIENT` 在 connect 前固定 `ZMQ_IMMEDIATE=1` | D01 评审 DR-03 已关闭 |
| 错误映射 | 按接口 §4 的 errno/异常映射，不新增错误码 | D01 评审 DR-04 已关闭 |
| 关闭 LINGER | 正常关闭内部常量 1000 ms；故障关闭 0 | 本稿提案（DR-05 要求实现确定具体值），待板端实测复核 |
| 端点缓冲上限 | 内部固定 32 字节（含终止符），最长合法端点 27 字符 | 本稿提案（DR-07 要求有界处理） |
| 运行时配置 / 新增线程 | 无新增运行时配置、无新增线程、无新增公开 API | R-02、R-16、R-17、R-23、R-28 |

## 3　工具链与构建工程

### 3.1　工具链基线

| 项目 | 选择 |
|---|---|
| 目标平台 | 双端 A53 + Linux，经 PCIe 虚拟网卡通信（R-04）；ABI 位宽随板端 sysroot，库不依赖跨端结构体布局或本机字节序 |
| 实现语言 | C++17（`CMAKE_CXX_STANDARD 17`，`CMAKE_CXX_STANDARD_REQUIRED ON`，`CMAKE_CXX_EXTENSIONS OFF`） |
| 公开头 C 兼容 | 同时以 C11 和 C++17 编译最小调用方；公开头只用 C 类型与标准头 |
| 编译器 | GCC ≥ 9.0（主用）；交叉编译使用 `aarch64-linux-gnu-g++` 或板端原生编译器；主机测试使用 Linux GCC ≥ 9（WSL 可用） |
| 构建系统 | CMake ≥ 3.16，Ninja 推荐，Unix Makefiles 接受；交叉编译通过 `CMAKE_TOOLCHAIN_FILE`，不修改源码 |
| C 运行时与标准库 | 与工具链匹配的 `libstdc++` / `libgcc_s`；目标镜像须具备兼容运行时，部署在 V-02 / V-18 核对 |
| 编译警告 | 项目源码使用 `-Wall -Wextra -Wpedantic -Werror`；第三方依赖构建不施加项目警告选项 |
| 符号可见性 | 共享库和内部核心库使用 `-fvisibility=hidden -fvisibility-inlines-hidden`；共享库链接导出控制脚本 `src/ibcs.map` |
| 格式化 | `clang-format`，仓库根 `.clang-format` 采用 Google 风格基础、4 空格缩进、100 列、禁止 TAB；开发环境版本记录在构建记录中 |
| 消毒器 | 主机 Debug/测试构建可启用 AddressSanitizer + UndefinedBehaviorSanitizer；ThreadSanitizer 仅用于受控并发测试并人工核对 libzmq 报告；不进入发布产物 |
| 静态检查 | 编译器警告 + `./scripts/verify.sh` 现有 C/C++ 基础规则；首版不增加额外静态分析器依赖 |

异常保持开启（cppzmq 以 `zmq::error_t` 报告非 `EAGAIN` 错误），RTTI 不依赖。C ABI 边界不允许 C++ 异常穿越（接口 §4、M1）。

### 3.2　源码与产物布局

源码与安装布局如下：

```text
.
├── include/
│   ├── ibcs.h                 # 公开头；接口 §1 唯一定义的签名，不改变
│   └── ibcs_config.h          # 公开配置头；接口 §6 定义
├── src/
│   ├── api.cpp                # M1 C ABI 边界与参数校验
│   ├── channel.hpp            # M2 句柄数据结构声明与通道接口
│   ├── channel.cpp            # M2 状态机与通道操作
│   ├── transport.hpp          # M3 cppzmq 适配接口
│   ├── transport.cpp          # M3 socket、选项、等待、单帧收发与关闭
│   ├── endpoint.hpp           # M4 端点数据结构与解析声明
│   ├── endpoint.cpp           # M4 严格端点解析与固定复制
│   ├── deadline.hpp           # M5 单调预算声明
│   ├── deadline.cpp           # M5 预算计算
│   ├── context.hpp            # M6 共享 context 声明
│   ├── context.cpp            # M6 进程级 context 单例
│   ├── config.hpp             # M7 编译期配置常量视图（内部）
│   └── ibcs.map               # ELF 导出控制：仅五个公开符号
├── cmake/
│   └── IBCSConfig.cmake.in    # 安装导出 IBCS::ibcs
├── tests/
│   ├── support/               # 端口分配、故障注入 shim、计时/内存、证据写入
│   ├── unit/                  # M4/M5/M7/错误映射单元测试
│   ├── contract/              # C/C++ 头编译链接、ABI、角色/状态/容量/配置矩阵
│   ├── integration/           # 回环真实 TCP 栈、并发、故障注入、重启、透明传输
│   ├── tools/                 # 独立 cppzmq 对端 ibcs_peer
│   └── scenarios/             # 双板场景 host_app / card_app / 模拟算法与证据
├── CMakeLists.txt
└── .clang-format
```

安装布局：`<prefix>/include/ibcs.h`、`<prefix>/include/ibcs_config.h` 平铺安装，`ibcs.h` 通过引号包含同目录的 `ibcs_config.h`；`<prefix>/lib/libibcs.so`；`<prefix>/lib/cmake/IBCS/IBCSConfig.cmake` 导出目标 `IBCS::ibcs`。公开头只有这两个，不安装任何内部 C++ 头。

### 3.3　构建目标与编译选项

| 目标 | 类型 | 内容 | 依赖与可见性 | 交付 |
|---|---|---|---|---|
| `ibcs_core` | STATIC（PIC、隐藏可见性） | M2–M6 源文件及内部头 | PRIVATE 链接 `cppzmq`（带出 `ZeroMQ`）；内部 include `src/` | 不安装 |
| `ibcs` | SHARED | `src/api.cpp` | PRIVATE 链接 `ibcs_core`；链接选项 `-Wl,--version-script=<src/ibcs.map>`；PUBLIC include `include/` | 安装库、两个头、CMake 配置 |
| `ibcs_unit_tests` / `ibcs_contract_tests` / `ibcs_integration_tests` | 可执行文件（测试） | GTest 测试；按需链接 `ibcs_core`（仅单元/内部测试）或 `ibcs`（公开消费路径） | 测试专用；主机运行 | 不安装 |
| `ibcs_peer` | 可执行文件（测试工具） | 独立 cppzmq 对端 | 仅测试构建；直接使用 cppzmq | 不安装 |
| `ibcs_fault_shim` | SHARED（测试专用） | LD_PRELOAD 故障注入 shim | 仅主机测试；不链接进产品 | 不安装 |
| `ibcs_scenario_host` / `ibcs_scenario_card` | 可执行文件（场景测试） | 双板场景应用；只包含公开头并链接 `ibcs` | 目标板构建；不依赖 GTest | 不安装 |

`src/ibcs.map` 的全局符号仅有 `ibcs_open`、`ibcs_close`、`ibcs_call`、`ibcs_send`、`ibcs_recv`，其余 `local: *;`；`extern "C"` 使符号名不被修饰。`ibcs_core` 与 `ibcs` 均以隐藏可见性编译，内部符号不进入共享库动态符号表。

### 3.4　构建选项与配置传播

- `IBCS_BUILD_TESTS`（布尔，默认 `ON`）：构建主机测试、测试对端与故障 shim；场景程序可单独由目标板构建入口构建。
- 编译期配置覆盖：CMake 缓存变量 `IBCS_MAX_MESSAGE_BYTES`、`IBCS_SNDHWM`、`IBCS_RCVHWM`、`IBCS_DEFAULT_TIMEOUT_MS`、`IBCS_RESULT_PREFER_LATEST` 为空时不定义，使用头文件默认值；设置时作为 PUBLIC 编译定义传给 `ibcs_core`、`ibcs` 并随导出的 `IBCS::ibcs` 传播给 CMake 消费方。非法值由 `ibcs_config.h` 的 `#error` 使构建失败。
- 不使用其他产品构建开关；不新增运行时选项。依赖通过 `CMAKE_PREFIX_PATH` 指向依赖前缀解析，构建期不访问网络、不使用 `refs/`。

### 3.5　构建与安装命令

构建、测试与安装命令如下：

```sh
# 主机调试构建与测试
cmake -S . -B build-host -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_PREFIX_PATH="$IBCS_DEPS_PREFIX" \
  -DIBCS_BUILD_TESTS=ON
cmake --build build-host
ctest --test-dir build-host --output-on-failure

# 交叉编译（使用与目标匹配的 toolchain file）
cmake -S . -B build-target -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/aarch64-linux-gnu.cmake \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$IBCS_DEPS_PREFIX" \
  -DIBCS_BUILD_TESTS=OFF
cmake --build build-target
cmake --install build-host --prefix /path/to/prefix
```

上述命令使用同一 CMake 工程；安装产物按 §3.2 布局。

## 4　依赖组织

### 4.1　固定依赖清单

| 依赖 | 固定版本与提交 | 接入方式 | 用途 | 许可与边界 |
|---|---|---|---|---|
| cppzmq | v4.10.0，`c94c20743ed7d4aa37835a5c46567ab0790d4acc` | 头文件 `zmq.hpp`（C++11 接口）通过 `find_package(cppzmq 4.10.0 EXACT CONFIG REQUIRED)` 提供；只用 `zmq.hpp`，不使用 `zmq_addon.hpp` | IBCS 的 C++ socket/message/poll 封装 | MIT；保留 LICENSE；与 [REF-09](../../requirements/references-B05.md) 固定版本一致 |
| libzmq | v4.3.5，`622fc6dde99ee172ebaa9c8628d85a7a1995a21d` | 共享库 `libzmq.so.5` 通过 `find_package(ZeroMQ 4.3.5 EXACT CONFIG REQUIRED)` 提供 | TCP、ZMTP 3.1、REQ/REP、PUSH/PULL、消息队列与 I/O 线程 | MPL-2.0；保留 LICENSE；与 [REF-11](../../requirements/references-B05.md) 至 REF-13 一致 |
| GoogleTest | v1.14.0 | 仅测试：`find_package(GTest 1.14.0 EXACT CONFIG REQUIRED)` | 主机单元/契约/集成测试 | BSD-3-Clause；测试专用，不进入产品或目标板运行依赖 |

依赖版本固定与 [refs 来源清单](../../../refs/README.md) 一致，但产品构建使用单独准备的固定版本源码/安装前缀，`refs/` 只读参考，不进入编译、链接或安装路径。

### 4.2　依赖获取与安装

1. 在构建主机准备 `IBCS_DEPS_SRC`（固定标签/提交的 cppzmq、libzmq、GoogleTest 源码，记录提交哈希与源代码校验值）和 `IBCS_DEPS_PREFIX`（依赖前缀）。
2. 用与目标一致的工具链和 sysroot 构建 libzmq：`BUILD_SHARED=ON`、`BUILD_STATIC=OFF`、`BUILD_TESTS=OFF`、`WITH_DOC=OFF`、`WITH_DOCS=OFF`、`ENABLE_DRAFTS=OFF`、`ENABLE_CPACK=OFF`；不启用 OpenPGM/NORM/VMCI 等可选传输，保留 TCP；NULL 机制为默认（见 [05 参考 §3.1](2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)）。
3. 在 libzmq 安装后构建/安装 cppzmq 头文件与 CMake 包：`CPPZMQ_BUILD_TESTS=OFF`、`ENABLE_DRAFTS=OFF`，`CMAKE_PREFIX_PATH` 指向同一依赖前缀。GoogleTest 仅主机测试环境安装到同一前缀，目标板场景程序不依赖它。
4. 构建 IBCS 时只设置 `CMAKE_PREFIX_PATH` 指向依赖前缀；`find_package` 的 `EXACT` 版本不匹配、缺失包或缺少目标一律配置失败，不回退下载、不静默使用其他版本。
5. 构建记录保存依赖版本、提交/校验值、CMake 配置摘要、实际链接的 `libzmq.so.5` 路径，作为 V-18 证据的一部分。

### 4.3　链接、部署与隔离

- `ibcs_core`/`ibcs` 仅 PRIVATE 链接 `cppzmq` 目标；共享库 ELF NEEDED 记录 `libzmq.so.5`，公开头不暴露任何 ZeroMQ 类型，`IBCS::ibcs` 不向消费方传播 cppzmq/libzmq 头文件路径。
- 运行时 `libibcs.so`、`libzmq.so.5` 和匹配的 `libstdc++`/`libgcc_s` 必须可被加载器找到；部署通过安装前缀的 RPATH、`/etc/ld.so.conf`/`ldconfig` 或环境变量完成，具体由部署配置决定，并在 V-02/V-18 记录 `ldd`、端点与路由证据。
- 产品代码中直接接触 cppzmq/libzmq 的单元限定为 M3 transport 与 M6 context；M1、M2、M4、M5、M7 只调用内部接口，不直接使用 ZeroMQ 类型或 C API。
- 不修改 cppzmq/libzmq 源码；若将来必须打补丁，先记录原因、影响和重新验证项。

### 4.4　版本变更规则

更改 cppzmq/libzmq 版本或链接形态（共享/静态）须按设计/构建变更评审，更新本节和依赖前缀流程，并重跑 V-17、V-18、V-21 及受影响的故障场景；不得从 `refs/` 直接升级或复制。

## 5　单元设计

### 5.1　单元职责总表

| 单元 | 文件 | 职责一句话 | 依赖 | 主要需求 |
|---|---|---|---|---|
| M1 公开 API | `src/api.cpp` | 实现五个 C ABI 函数、参数校验、异常边界 | M2、M5、`ibcs.h` | R-23、R-26、R-13、R-14、R-27 |
| M2 通道 | `src/channel.hpp/.cpp` | 句柄状态机、角色/阶段检查、调用/收发/关闭协调、超时重建与失效 | M3、M4、M5、M7 | R-12、R-13、R-15、R-16、R-17、R-26、R-27 |
| M3 传输 | `src/transport.hpp/.cpp` | cppzmq 适配：socket 类型/选项、绑定连接、等待、单帧收发、关闭、错误分类 | M5、M6、M7、cppzmq | R-24、R-14、R-13、R-28、V-18 |
| M4 端点 | `src/endpoint.hpp/.cpp` | 严格校验并固定复制 `tcp://<IPv4>:<port>` | 无 | R-04、R-24、DR-07 |
| M5 预算 | `src/deadline.hpp/.cpp` | 单一单调截止点、剩余时间与上限截断 | 无 | R-13、DR-08 |
| M6 上下文 | `src/context.hpp/.cpp` | 进程共享 libzmq context 的线程安全惰性创建与不终止策略 | cppzmq/libzmq | R-06、R-12、DR-01 |
| M7 配置 | `include/ibcs_config.h`、`src/config.hpp` | 公开配置宏与内部类型化常量视图 | 无 | R-28、R-17 |

以下每节给出单元边界、错误责任和对应测试方向。

### 5.2　M1 公开 API 单元（`src/api.cpp`）

- **职责**：定义 `ibcs_open`/`ibcs_close`/`ibcs_call`/`ibcs_send`/`ibcs_recv` 五个 `extern "C"` 函数；校验 C 指针、输出长度槽与基本参数；在 `call`/`send`/`recv` 入口创建 `Deadline`；调用 M2；捕获所有 C++ 异常并映射为状态码；确保没有 C++ 类型或异常穿过 ABI。
- **不负责**：角色/阶段状态判断、端点语法解析、socket 配置和传输操作（分别归 M2/M4/M3）。
- **后置规则（基线）**：非空输出长度槽进入操作时置零；`OK` 写实际长度，`TOO_SMALL` 写所需长度，其他失败保持零；失败或 `TOO_SMALL` 不改写调用方数据缓冲区；`ibcs_close` 成功或清理失败都将槽置空（接口 §3、§4）。
- **错误边界**：`std::bad_alloc` → `IBCS_NOMEM`；`zmq::error_t` 按接口 §4 映射；其他 `std::exception`/未知异常 → `IBCS_IO`；打开失败回滚资源并保持输出槽不变，已打开句柄上出现意外异常时使句柄失效（仅可关闭）。
- **对应验证方向**：V-12（角色/非法顺序/参数）、V-17（C ABI 与五个符号）、V-09/V-10（错误映射与后置条件）。

### 5.3　M2 通道单元（`src/channel.hpp/.cpp`）

- **职责**：持有句柄的角色、阶段、端点副本和 socket 所有权；实现 `channel_open`、`channel_call`、`channel_send`、`channel_recv`、`channel_close`；执行角色/阶段合法性检查与本地长度上限检查；按接口 §2 推进阶段；在 `RPC_CLIENT` 已提交请求超时后故障关闭旧 socket 并标记需重建；处理正常关闭与故障关闭；保证同句柄单线程独占语义。
- **不负责**：C 指针/输出长度槽校验和异常捕获（M1）；端点语法（M4）；socket 选项与 libzmq 调用（M3）；业务重放、业务状态或结果有效性（应用，R-27）。
- **关键不变量**：
  - 健康句柄持有一个已按配置打开并完成 bind/connect 的 socket；失效或需重建的句柄不持有 socket。
  - `RPC_CLIENT` 已提交的请求超时后，旧 REQ socket 永不复用，下一次 `call` 先重建；不启用 `ZMQ_REQ_RELAXED`/`ZMQ_REQ_CORRELATE`，不自动重发。
  - `RPC_SERVER` 在 `recv` 返回 `OK` 或 `TOO_SMALL` 后进入待答；待答发送超时进入失效；待答发送前参数/上限错误保持待答，允许换合法回复（接口 §2、§3）。
  - `STREAM_TX` 未入队超时保持可发；`STREAM_RX` 超时和已消费的过大消息不锁住后续接收。
- **资源责任**：打开成功后句柄归调用方所有，直到 `ibcs_close`；`channel_close` 负责释放 socket 并删除句柄；所有故障路径先故障关闭 socket 再置失效。
- **对应验证方向**：V-08、V-09、V-12、V-20。

### 5.4　M3 传输单元（`src/transport.hpp/.cpp`）

- **职责**：通过 cppzmq 完成全部传输操作：
  - 按角色创建 socket：`RPC_CLIENT → ZMQ_REQ connect`，`RPC_SERVER → ZMQ_REP bind`，`STREAM_TX → ZMQ_PUSH bind`，`STREAM_RX → ZMQ_PULL connect`；
  - 在 bind/connect 前设置 `ZMQ_MAXMSGSIZE = M`、`ZMQ_SNDHWM`、`ZMQ_RCVHWM`；`RPC_CLIENT` 额外设置 `ZMQ_IMMEDIATE=1`；打开期间以 LINGER=0 配置，成功后设置正常 LINGER=1000 ms；
  - 使用 `zmq::poll` + 非阻塞 send/recv 按 `Deadline` 等待；处理 `EAGAIN`/`EINTR`；
  - 单帧发送与接收：接收必须用 `zmq::message_t` 取得完整帧后再比较容量，禁止 `zmq_recv` 截断路径；先检查 `more()` 识别多帧并返回 `PROTOCOL`；
  - 正常关闭与故障关闭（故障关闭先将 LINGER 置 0）；映射 libzmq/cppzmq 错误到接口状态码。
- **不负责**：阶段转换（M2）、C 参数校验（M1）、业务套接字之外的协议语义。
- **选项默认保持**：重连间隔 100 ms（不指数退避）、握手期限 30 s、心跳关闭、`ZMQ_REQ_RELAXED`/`ZMQ_REQ_CORRELATE` 关闭、context I/O 线程数 1、`ZMQ_MAX_SOCKETS` 使用 libzmq 默认（1023）等均不显式改动；如需改动须先评审（参照 [05 参考 §6](2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)）。
- **错误契约**：`open` 返回 `OK`/`IO`/`NOMEM`；`send` 返回 `OK`/`TIMEOUT`/`IO`/`NOMEM`；`recv` 返回 `OK`/`TOO_SMALL`/`PROTOCOL`/`TIMEOUT`/`IO`/`NOMEM`；不抛出异常。
- **对应验证方向**：V-17、V-18、V-09、V-10、V-22。

### 5.5　M4 端点单元（`src/endpoint.hpp/.cpp`）

- **职责**：严格校验调用方传入的 NUL 结尾端点字符串并复制到固定缓冲；只接受 `tcp://<IPv4>:<port>`：
  - IPv4 为四段十进制 0–255，拒绝 `*`、`0.0.0.0`、广播、组播、主机名和 IPv6；回环单播地址用于主机测试时允许；
  - 端口为 1–65535 的十进制数字，拒绝 0、`*`、缺失或多余字符；
  - 拒绝其他 scheme、`source_endpoint` 扩展、空白和超长字符串；内部缓冲上限 32 字节（含终止符），最长合法字符串 27 字符。
- **不负责**：DNS 解析、本机网卡存在性检查（bind 失败由 libzmq 返回并经 M3 映射为 `IO`）、端点在线协商。
- **错误责任**：解析失败返回 `false`，由 M2/M1 转成 `IBCS_INVALID`；无动态分配、无全局状态。
- **对应验证方向**：V-12、V-02、V-18。

### 5.6　M5 预算单元（`src/deadline.hpp/.cpp`）

- **职责**：在 `call`/`send`/`recv` 入口（M1）计算一次饱和单调时钟截止点；向 M3 提供剩余毫秒（向上取整并截断到 `INT_MAX`）和是否到期；完整覆盖 `uint32_t timeout_ms`，`timeout_ms=0` 表示立即尝试一次而非取默认值。
- **不负责**：实际 poll/发送/接收等待（M3）、网络时钟或跨板时间同步。
- **约束**：内部基于 `std::chrono::steady_clock`，不得回绕或溢出；不睡眠、不分配；单元测试可注入显式 `now_ns` 验证算术，无需真实长等待。
- **对应验证方向**：V-09、V-21。

### 5.7　M6 上下文单元（`src/context.hpp/.cpp`）

- **职责**：提供进程内唯一 `zmq::context_t`（1 个 I/O 线程）。首次需要时线程安全惰性创建，通常实现为函数局部静态指针 `new zmq::context_t(1)`；指针对象不删除，进程退出由操作系统回收，从而任何路径都不调用 `zmq_ctx_term`。
- **不负责**：socket 生命周期（各句柄独立拥有）、全局管理锁或引用计数回收。
- **失败与并发**：首次创建失败抛出 `zmq::error_t`/分配异常，由调用方映射为 `NOMEM`/`IO`，不遗留部分资源；创建成功后仅读取稳定引用，热路径不加锁；context 可按 libzmq 约定跨线程共享，但各 socket 仍由所属线程独占操作。
- **对应验证方向**：V-08、V-12。

### 5.8　M7 配置单元（`include/ibcs_config.h`、`src/config.hpp`）

- **职责**：公开头原样提供接口 §6 的五个宏及 `#error` 校验；内部 `config.hpp` 把 `IBCS_MAX_MESSAGE_BYTES`、`IBCS_SNDHWM`、`IBCS_RCVHWM` 转为类型化常量供 M2/M3 使用；库不读取 `IBCS_DEFAULT_TIMEOUT_MS` 和 `IBCS_RESULT_PREFER_LATEST` 改变行为。
- **不负责**：运行时配置、在线协商、可变 QoS；内部常量（端点上限、关闭 LINGER、I/O 线程数）不放入公开配置头。
- **对应验证方向**：V-21、V-10。

### 5.9　诊断与日志边界

首版不新增公开日志 API、日志模块或日志配置宏：五函数返回值是通信错误的正式报告方式（R-27），测试证据通过外部工具和场景程序留证。若后续需要应用可见日志或可插拔日志接口，须按 R-02、R-23 说明删除影响并另行评审。

## 6　函数签名设计

### 6.1　公开 C ABI

公开签名以[接口 §1](2026-12-22-ibcs-03-interface-design.md) 为唯一来源，`ibcs.h`（guard `IBCS_H`）必须与该代码块一致，不自增导出宏或额外函数；导出由 `src/ibcs.map` 控制：

```c
#ifndef IBCS_H
#define IBCS_H
#include <stddef.h>
#include <stdint.h>
#include "ibcs_config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ibcs_channel ibcs_channel_t;
typedef int32_t ibcs_role_t;
typedef int32_t ibcs_status_t;
enum {
    IBCS_RPC_CLIENT = 1, IBCS_RPC_SERVER = 2,
    IBCS_STREAM_TX = 3, IBCS_STREAM_RX = 4
};
enum {
    IBCS_OK = 0, IBCS_INVALID = -1, IBCS_STATE = -2,
    IBCS_TIMEOUT = -3, IBCS_TOO_SMALL = -4, IBCS_LIMIT = -5,
    IBCS_IO = -6, IBCS_PROTOCOL = -7, IBCS_NOMEM = -8
};

ibcs_status_t ibcs_open(ibcs_channel_t **out, ibcs_role_t role,
                        const char *endpoint);
ibcs_status_t ibcs_close(ibcs_channel_t **channel);
ibcs_status_t ibcs_call(ibcs_channel_t *channel,
                        const void *request, size_t request_len,
                        void *reply, size_t reply_cap,
                        size_t *reply_len, uint32_t timeout_ms);
ibcs_status_t ibcs_send(ibcs_channel_t *channel,
                        const void *data, size_t len,
                        uint32_t timeout_ms);
ibcs_status_t ibcs_recv(ibcs_channel_t *channel,
                        void *data, size_t cap,
                        size_t *actual_len, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
#endif
```

### 6.2　公开函数契约摘要

完整参数顺序、错误码与操作语义见接口 §3、§4；实现约束摘要：

| 函数 | 调用者、所有权与前置 | 成功含义 | 失败与状态副作用 |
|---|---|---|---|
| `ibcs_open` | `out` 非空且 `*out == NULL`；`role` 为四值之一；`endpoint` 为 NUL 结尾合法 `tcp://<IPv4>:<port>`；应用不释放 `endpoint` 后继续使用副本 | 分配独立句柄并复制端点；返回 `OK` 时 `*out` 非空；请求端 connect 异步进行 | `INVALID` 不改 `*out`；合法空槽创建失败保持空并回滚；`IO`/`NOMEM` |
| `ibcs_close` | `channel` 为非空指针；无进行中的本句柄操作；其他线程不共享该句柄 | 释放本地句柄、socket、端点副本；`*channel = NULL`；健康句柄使用有限 LINGER，不等待对端确认 | 外层空指针 `INVALID`；`*channel == NULL` 返回 `OK`；清理期错误返回 `IO` 但仍置空；不等价远端 STOP |
| `ibcs_call` | 仅 `RPC_CLIENT`；请求/应答缓冲区不重叠；`request_len > 0` 时 `request` 非空，`reply_cap > 0` 时 `reply` 非空；`reply_len` 必填 | 一次请求应答完成，交付完整应答字节与长度；业务成功/失败由应用解码 | `INVALID`/`STATE`/`LIMIT`/`TIMEOUT`/`TOO_SMALL`/`IO`/`PROTOCOL`/`NOMEM`；已提交后超时使句柄进入需重建，下次调用前新建 REQ socket；不自动重发；`TOO_SMALL` 已消费完整应答，输出区不变 |
| `ibcs_send` | 仅 `STREAM_TX` 或 `RPC_SERVER` 待答阶段；`len > 0` 时 `data` 非空；输入长度不超过 M | 单条消息完整交给本地传输队列，返回后输入缓冲可复用；应答端随后回到待收 | `INVALID`/`STATE`/`LIMIT` 不提交；应答端发送超时进入失效；`STREAM_TX` 超时保持可发；`IO`/`NOMEM` 失效 |
| `ibcs_recv` | 仅 `STREAM_RX` 或 `RPC_SERVER` 待收阶段；`actual_len` 必填；`cap > 0` 时 `data` 非空；容量不足时整条消息已消费 | 消费一条完整单帧并交付长度；`RPC_SERVER` 随后进入待答 | `INVALID`/`STATE`/`TIMEOUT`/`TOO_SMALL`/`PROTOCOL`/`IO`/`NOMEM`；`TOO_SMALL` 写所需长度、不改数据、不能重取；`RPC_SERVER` 的 `TOO_SMALL` 仍进入待答，须回通用拒绝或关闭重开 |

### 6.3　内部单元函数签名

内部实现使用命名空间 `ibcs::internal`，内部头不安装。下列签名为单元间稳定接口；结构体成员布局、私有成员和实现细节属于内部实现，不构成公开 ABI。

**M4 端点（`src/endpoint.hpp`）**

```cpp
namespace ibcs::internal {

inline constexpr std::size_t kEndpointMaxLen = 32; // 含终止符

struct Endpoint; // 内部固定缓冲结构（不对外公开）

// 校验 NUL 结尾文本；成功时复制到 out；失败返回 false 且不改 out。
bool parse_endpoint(const char* text, Endpoint& out) noexcept;

} // namespace ibcs::internal
```

**M5 预算（`src/deadline.hpp`）**

```cpp
namespace ibcs::internal {

class Deadline {
public:
    // 以当前单调时钟为入口，计算饱和截止点；timeout_ms=0 为立即尝试。
    explicit Deadline(std::uint32_t timeout_ms) noexcept;
    // 内部/单元测试用显式起点；不读取实际时钟。
    Deadline(std::uint64_t now_ns, std::uint32_t timeout_ms) noexcept;

    bool immediate() const noexcept;               // timeout_ms == 0
    bool expired(std::uint64_t now_ns) const noexcept;
    // 到期返回 0；否则为剩余毫秒向上取整并截断到 INT_MAX。
    int remaining_ms(std::uint64_t now_ns) const noexcept;
    static std::uint64_t now_ns() noexcept;        // steady_clock 转纳秒
};

} // namespace ibcs::internal
```

**M6 上下文（`src/context.hpp`）**

```cpp
#include <zmq.hpp>

namespace ibcs::internal {

// 进程内唯一 context，1 个 I/O 线程；首次调用线程安全创建。
// 创建失败抛出 zmq::error_t 或 std::bad_alloc；成功后的引用稳定，永不调用 zmq_ctx_term。
zmq::context_t& get_context();

} // namespace ibcs::internal
```

**M3 传输（`src/transport.hpp`）**

```cpp
namespace ibcs::internal {

class Socket {
public:
    // 按角色创建、配置、bind/connect；成功返回 OK 并使 out 非空；
    // 失败返回 IO/NOMEM 且 out 为空；不抛异常。
    static ibcs_status_t open(ibcs_role_t role, const Endpoint& endpoint,
                              std::unique_ptr<Socket>& out) noexcept;

    // 提交一条单帧消息（len 已由 M2 校验 ≤ M；len==0 允许 data 为空）。
    // 返回 OK/TIMEOUT/IO/NOMEM；TIMEOUT 表示未入队。
    ibcs_status_t send(const void* data, std::size_t len,
                       const Deadline& deadline) noexcept;

    // 消费一条完整单帧，先检查多帧再比较容量。
    // 返回 OK/TOO_SMALL/PROTOCOL/TIMEOUT/IO/NOMEM；仅在 OK/TOO_SMALL 写 actual_len；
    // 除 OK 外不改 buffer；TOO_SMALL 时 buffer 原样保留。
    ibcs_status_t recv(void* buffer, std::size_t cap, std::size_t& actual_len,
                       const Deadline& deadline) noexcept;

    void close_normal() noexcept;   // 健康路径，使用正常 LINGER
    void close_failure() noexcept;  // LINGER=0 后关闭，吞掉关闭错误
    ~Socket() noexcept;             // 不抛异常

    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;

private:
    // socket 持有与内部状态
};

} // namespace ibcs::internal
```

**M2 通道（`src/channel.hpp`）**

```cpp
namespace ibcs::internal {

struct ibcs_channel; // 公开头已声明 struct ibcs_channel；内部字段不对外公开

// 校验角色与端点并创建句柄；失败返回 INVALID/IO/NOMEM，成功时 *out 拥有句柄。
// 失败不改写 *out（调用方保证 *out 为空）。
ibcs_status_t channel_open(ibcs_role_t role, const char* endpoint,
                           ibcs_channel** out) noexcept;

// 调用方已由 M1 校验 channel、reply_len、缓冲区指针一致性并清零 *reply_len。
// 返回 OK/INVALID/STATE/TIMEOUT/TOO_SMALL/LIMIT/IO/PROTOCOL/NOMEM；
// OK/TOO_SMALL 时写 *reply_len；实现阶段检查、重建、发送、接收与失效处理。
ibcs_status_t channel_call(ibcs_channel* channel,
                           const void* request, std::size_t request_len,
                           void* reply, std::size_t reply_cap,
                           std::size_t* reply_len,
                           const Deadline& deadline) noexcept;

// 返回 OK/INVALID/STATE/TIMEOUT/LIMIT/IO/NOMEM；阶段检查与上限检查在此完成。
ibcs_status_t channel_send(ibcs_channel* channel,
                           const void* data, std::size_t len,
                           const Deadline& deadline) noexcept;

// 返回 OK/INVALID/STATE/TIMEOUT/TOO_SMALL/IO/PROTOCOL/NOMEM；
// OK/TOO_SMALL 时写 *actual_len。
ibcs_status_t channel_recv(ibcs_channel* channel,
                           void* data, std::size_t cap,
                           std::size_t* actual_len,
                           const Deadline& deadline) noexcept;

// 关闭 socket 并释放句柄；设置 *channel = nullptr；返回 OK/IO。
ibcs_status_t channel_close(ibcs_channel** channel) noexcept;

} // namespace ibcs::internal
```

**M7 配置（`src/config.hpp`）**

```cpp
#include "ibcs_config.h"

namespace ibcs::internal {

inline constexpr std::size_t kMaxMessageBytes =
    static_cast<std::size_t>(IBCS_MAX_MESSAGE_BYTES);
inline constexpr int kSndHwm = static_cast<int>(IBCS_SNDHWM);
inline constexpr int kRcvHwm = static_cast<int>(IBCS_RCVHWM);

} // namespace ibcs::internal
```

**M1 公开函数（`src/api.cpp`）**：实现 §6.1 的五个 `extern "C"` 签名；入口参数校验、输出长度槽清零、`Deadline` 创建、调用 M2、捕获全部异常并映射状态码，不允许任何异常离开 C ABI。

### 6.4　所有权与调用边界摘要

- 应用拥有输入/输出缓冲区与长度槽，操作返回后不再被库引用；输入在 `send` 返回 `OK` 后可立即复用。
- `ibcs_open` 成功转移句柄所有权给调用方；`ibcs_close` 释放句柄与内部 socket；端点被复制到句柄内固定缓冲，不保留调用方字符串指针。
- `channel_*` 内部接口不获取调用方缓冲区所有权；`Socket` 由所属句柄独占拥有；context 由进程共享且不转移所有权。
- 同一句柄从 open 到 close 仅由一个线程操作；不同句柄可被不同线程并行操作；见 §7。

## 7　资源生命周期设计（基线）

### 7.1　资源归属与释放

| 资源 | 归属 | 创建 | 释放 | 边界/备注 |
|---|---|---|---|---|
| libzmq context + I/O 线程 | 进程单例（M6） | 首次 `ibcs_open` 的 socket 创建前线程安全惰性创建 | 永不显式释放；进程退出回收 | 1 个 I/O 线程；任何路径不调用 `zmq_ctx_term`；不使用 `context_t` 析构 |
| 句柄 `ibcs_channel` | 调用方通过 `ibcs_channel_t*` 持有（M2） | `ibcs_open` | `ibcs_close` 释放 | 单线程独占；打开失败不留下部分句柄 |
| 端点副本 | 句柄内固定缓冲（M4） | `ibcs_open` 解析后复制 | 句柄释放 | 32 字节含终止符；不动态分配 |
| libzmq socket | 句柄独占（M3） | open 成功，或 `RPC_CLIENT` 超时后重建 | 正常关闭或故障关闭 | 每句柄一个；进程默认最多约 1023 个 socket（libzmq 默认） |
| 传输队列中的消息 | libzmq socket | `send` 入队 | 对端消费、关闭或 LINGER 到期 | 高水位按消息数，单帧不超过 M；实际内存含 TCP 缓冲、分配器等 |
| 单次接收的 `zmq::message_t` | M3 临时对象 | 收到消息时由 libzmq 分配 | 该次接收结束 | 整帧消费；`TOO_SMALL` 时不复制到调用方；无持久存储 |
| 应用输入/输出缓冲 | 应用 | 应用自管 | 应用自管 | 操作期间有效，库不保留 |

首版没有磁盘持久化、配置存储或跨进程共享内存结构；全部状态位于进程内。

### 7.2　句柄生命周期基线

1. **打开**：校验角色和端点 → 取得共享 context → 创建 socket 并按角色 bind/connect → 成功后设置正常 LINGER 并写入 `*out`；任一步失败先以 LINGER=0 关闭已创建 socket、释放临时资源，输出槽保持为空。
2. **正常使用**：按角色进入初始阶段（`RPC_CLIENT` 就绪，`RPC_SERVER` 待收，`STREAM_TX` 可发，`STREAM_RX` 可收）；操作遵守接口 §2 的角色和阶段约束；每次 `call`/`send`/`recv` 共享同一入口预算。
3. **请求端超时**：`RPC_CLIENT` 已提交请求后超时，旧 REQ socket 以 LINGER=0 销毁并丢弃本地未发队列，句柄进入“需重建”；下一次 `call` 先用相同端点和选项新建 REQ socket，再提交新请求；重建失败使句柄失效（仅可关闭）。
4. **失效**：`PROTOCOL`、`IO`、`NOMEM`、重建失败或应答端回复发送超时使 socket 以 LINGER=0 故障关闭，句柄进入“失效”，仅保留 `ibcs_close` 可用。
5. **关闭**：健康句柄使用内部固定有限 LINGER（当前提案 1000 ms，不公开配置）关闭 socket，不等待对端确认，返回后最多在后台保留未发消息至该上限；故障路径使用 LINGER=0；`ibcs_close` 立即置空输出槽并释放句柄；关闭本地句柄不停止远端算法。


### 7.3　并发基线

- 句柄在 `ibcs_open` 至 `ibcs_close` 期间由单一业务线程独占；库不检测跨线程并发误用（接口 §2 已声明调用方责任）。
- 不同业务线程可同时打开/使用/关闭各自句柄；`ibcs_close` 一个句柄不释放共享 context，也不影响其他句柄。
- 首次 `ibcs_open` 并发由函数局部静态初始化保证只创建一个 context；后续热路径不持全局管理锁。
- 库不创建应用可见线程、不执行应用回调；仅 libzmq 自有 1 个 I/O 线程。发送/接收等待在调用线程执行。
- 停止阻塞循环由应用设置本地退出标志，所属线程在有限等待后自行关闭；禁止跨线程直接销毁正在使用的句柄。

## 8　配置设计

### 8.1　公开配置宏（接口 §6）

`include/ibcs_config.h` 内容严格采用[接口 §6](2026-12-22-ibcs-03-interface-design.md) 的样稿定义，不增删宏；下表是消费映射（初值仅供开发验证，不是产品指标，最终由板端预算和 V-21 确定）：

| 宏 | 初值 | 合法性校验 | 库内消费者 | 应用侧使用 |
|---|---|---|---|---|
| `IBCS_MAX_MESSAGE_BYTES` | `(4U * 1024U * 1024U)` | 1 至 2147483647 | `config.hpp`、M2 本地长度检查、M3 `ZMQ_MAXMSGSIZE` | 构造输入/输出缓冲的上限参考；双端须约定一致 |
| `IBCS_SNDHWM` | `4` | 1 至 2147483647，禁止 0 无限 | M3 设置 `ZMQ_SNDHWM` | 与对端容量规划核对 |
| `IBCS_RCVHWM` | `4` | 1 至 2147483647，禁止 0 无限 | M3 设置 `ZMQ_RCVHWM` | 同上 |
| `IBCS_DEFAULT_TIMEOUT_MS` | `1000U` | 0 至 4294967295 | 不读取、不替换显式 `timeout_ms` | 应用作为显式超时实参的默认值；传 0 仍立即尝试 |
| `IBCS_RESULT_PREFER_LATEST` | `1` | 0 或 1 | 不读取、不丢帧 | 应用 `RESULT` 消费循环策略；0 为顺序处理，库始终返回下一条完整消息 |

### 8.2　覆盖、传播与一致性

- **统一构建入口**：通过 §3.4 的 CMake 缓存变量覆盖宏；同一构建树内库与消费方通过 `PUBLIC` 编译定义取得相同值。也可按 R-28 在首次包含 `ibcs.h` 前预定义宏，但所有相关编译单元与预编译库必须使用相同值；只改应用宏不会改变已构建库的内部上限。
- **非法值**：`ibcs_config.h` 的 `#if` 检查以 `#error` 拒绝构建；V-21 构建默认版、覆盖版和非法值失败用例并记录实际生效值。
- **两端一致**：两端构建须核对有效宏清单、载荷上限和版本，禁止假定在线协商；宏不进入线协议（R-28、R-29）。预编译库与不同宏的应用混用不在支持范围，应由部署记录核对。
- **无运行时配置**：没有新增函数、QoS 对象或运行时策略接口；`IBCS_RESULT_PREFER_LATEST` 是应用消费策略，库的 `recv` 始终返回下一条完整消息，不遍历或丢弃未知载荷（架构 §3.3、R-18）。

### 8.3　内部常量（非公开配置）

| 常量 | 取值 | 所属单元 | 原因 | 变更条件 |
|---|---|---|---|---|
| `kEndpointMaxLen` | 32 字节（含终止符；最长合法文本 27 字符） | M4 | 固定上限保证端点无界拷贝/越界可避免（DR-07） | 修改须更新端点契约与 V-12/V-18 |
| `kCloseLingerMs` | 1000 ms | M3 | 给正常关闭一个有限后台保留上限，避免 libzmq 默认无限 LINGER（DR-05）；故障路径恒为 0 | 本稿提案；板端实测后可调整常量，不新增公开宏 |
| `kIoThreads` | 1 | M6 | 对齐架构与 libzmq 默认，不自增线程 | 修改须评审线程模型与 V-08/V-12 |
| 等待分片上限 | `INT_MAX` ms | M3/M5 | `zmq_poll` 超时参数宽度限制；按同一截止点循环 | 由平台 ABI 决定 |

内部常量不进入 `ibcs_config.h`，不新增公开配置；调整内部常量须同步本文对应单元与相关验证项。

## 9　测试工程

### 9.1　原则与分工

- **主机测试**（Linux 开发机，x86_64 或板端）：构建、单元、契约、集成测试在 `127.0.0.1` 上使用真实 `IBCS → cppzmq → libzmq → TCP` 栈验证接口、状态、错误和资源边界；不能替代双板验收。
- **双板场景测试**：在真实主控 + TPU 卡、PCIe 虚拟网卡上运行，使用真实 libibcs/cppzmq/libzmq/TCP；算法和传感器输入可按 U11 Q2 / DQ-3 模拟，但业务流程和数据量级须匹配；V-04 至 V-07 全部通过且证据有效才允许 V-19 通过（R-25）。
- **第三方使用边界**：公开消费路径测试只包含 `ibcs.h`（及 `ibcs_config.h`）并链接 `ibcs`，不引用内部头；内部单元测试可链接 `ibcs_core`。测试对端和故障 shim 仅存在于测试构建，不安装、不链接进产品。
- **确定性**：主机测试使用回环地址和测试辅助分配的空闲端口，不依赖固定端口；超时/故障测试使用短预算和有界等待，不以长睡眠制造通过；耗时敏感用例串行执行并记录环境。
- **验收边界**：主机测试通过只代表对应范围验证结果，不能替代 V-19 双板门禁。

### 9.2　测试层次、工具与目录

| 层次 | 位置 | 主要工具/目标 | 覆盖内容 | 主要 V |
|---|---|---|---|---|
| 构建与静态检查 | 主机 | CMake 配置/构建、C/C++ 编译检查、`nm`/`readelf`/`ldd`、源码依赖扫描 | 公开头 C 兼容、五符号导出、版本/链接、配置矩阵、cppzmq 使用范围 | V-03、V-17、V-18、V-21 |
| 单元测试 | 主机 | `ibcs_unit_tests`（GTest，链接 `ibcs_core`） | 端点语法、预算算术、配置常量、错误映射纯函数 | 支撑 V-09、V-10、V-12、V-21 |
| 契约测试 | 主机 | `ibcs_contract_tests`（GTest/C，链接 `ibcs` 与公开头） | 五函数参数、角色/阶段、容量边界、超时/重建、配置覆盖、ABI 编译链接 | V-09、V-10、V-12、V-17、V-21 |
| 集成测试 | 主机回环真实 TCP 栈 | `ibcs_integration_tests` + `ibcs_peer` + `ibcs_fault_shim` | 多线程隔离、关闭重开、迟到应答、离线/重启、多帧/超大入站、慢消费、透明传输 | V-08、V-09、V-10、V-11、V-20、V-22 |
| 双板场景测试 | 主控 + TPU 卡 | `ibcs_scenario_host` / `ibcs_scenario_card`（仅公开头） | S01–S08、四场景门禁、慢消费双配置、空观测、重启恢复 | V-02、V-04 至 V-07、V-11、V-13、V-14、V-19、V-23 辅助 |
| 文档检查 | 主机 | `./scripts/verify.sh`、`docs/requirements/check.py` | 追溯、结构、链接与规格状态 | V-15、V-16 |

测试目录布局见 §3.2。工具约定：

- **GoogleTest v1.14.0 + CTest**：主机单元/契约/集成测试；不链接进产品，目标板场景程序不依赖 GTest。
- **独立测试对端 `ibcs_peer`**：测试程序直接使用 cppzmq（仅测试代码允许），支持回显、延迟、乱序/不匹配、多帧、超大帧、抓取原始字节等模式，用于 V-10、V-22 和协议异常注入。
- **故障注入 shim `ibcs_fault_shim`**：测试专用 LD_PRELOAD 共享库，按环境变量对选定 libzmq 导出函数（如 `zmq_socket`、`zmq_poll`、`zmq_send`、`zmq_msg_recv`）注入一次 `EINTR`/`ENOMEM`/`EFAULT` 或失败返回，用于确定性验证重建失败、等待中断和失效分支（V-09 等）；不修改产品代码、不进入发布构建。
- **双板场景程序**：只包含公开头并链接 `ibcs`；实现测试专用的业务编码（定长字段、显式长度、统一字节序，承载 `op`、`instance`、`run`、`source`、`seq`、业务状态和载荷）；该编码属于测试夹具，不进入 IBCS 接口或线协议（R-29）。

### 9.3　验证映射摘要

| 验证 | 主机层 | 双板层 | 备注 |
|---|---|---|---|
| V-03、V-17、V-18、V-21、V-22 | 构建/静态、契约、`ibcs_peer` 透明性 | 依赖与路由、真实链路证据 | 主机结果不替代 V-18 双板证据 |
| V-08、V-09、V-10、V-12、V-20 | 契约/集成/故障注入 | 按需复现 | 覆盖角色、预算、容量、失效与职责边界 |
| V-04、V-05、V-06、V-07、V-11、V-13、V-14、V-19 | 仅作为调试与预验证 | 必需证据；模拟算法需匹配流程与量级 | V-19 汇总同一候选版本四项 |
| V-01、V-02、V-23 | 设计评审/文档 | 环境、路由与采集条件评审 | V-23 仍待评审 |

### 9.4　证据与验证入口

- **证据目录提案**：`evidence/<V-id>/<YYYY-MM-DD>-<候选版本>/`，包含 `environment.txt`（双端 CPU/系统/工具链/依赖版本、`ip -4 addr` 与路由）、构建日志、双端事件 CSV/JSON、`summary.md`（输入、预期、实际、注入点、结论）。只有实际执行并保存证据后才更新 [验证清单](../../requirements/03-verification.md) 的状态与路径，不覆盖旧证据。
- **验证入口**：主机构建、静态检查和 `ctest` 通过 `./scripts/verify.sh` 执行；改动验证逻辑时运行 `./scripts/verify.sh --self-test`；双板测试和 V-19 门禁保持独立执行、独立报告。
- 场景测试的负载参数（单次输入/输出最大字节、结果频率、最长消费暂停、允许帧龄、控制响应预算）由业务提供或由双板测量记录，不在本文虚构门槛。

## 10　设计约束、风险与待确认

### 10.1　待板端验证与待业务确认

| 项目 | 当前处理 | 确认方式 |
|---|---|---|
| BSP 工具链与系统库 | GCC ≥ 9、CMake ≥ 3.16、`libstdc++`/`libzmq.so.5` 可部署；不确定时按基线草案并在板端实测 | V-02、V-18 环境记录；不兼容时按设计变更流程调整 |
| M、`IBCS_SNDHWM`、`IBCS_RCVHWM`、默认超时 | 沿用接口 §6 样稿初值，仅开发验证 | 业务给量级 + 双板 V-10/V-13/V-19 实测 |
| 关闭 LINGER | 内部提案 1000 ms | DR-05 要求的实现确定值；板端资源测试后复核 |
| 端点缓冲上限 | 内部提案 32 字节（含终止符） | 代码评审 + V-12/V-18 |
| 帧龄、内存峰值、控制时延、消费暂停容忍 | 不设数值门槛 | 双板测量记录；业务确认允许值 |

### 10.2　风险与已知限制

- HWM 按消息数而非字节计，进程实际内存还包含 TCP 缓冲、分配器、在途副本；在实测前不承诺硬内存上限（架构 §4、R-14）。
- 正常关闭的有限 LINGER 可能在关闭返回后短暂保留未发送消息（至多 1000 ms 提案）；不保证对端收到最后一条消息；故障路径丢弃未发队列。
- 入站超过 M 的帧由 libzmq 丢弃并断开连接，调用方只能观察到 `TIMEOUT` 或 `IO`，不能得到业务错误回复；不交付部分消息。
- 多帧消息在首帧到达后才被 `more()` 检测为 `PROTOCOL`；libzmq 可能已排队后续帧，但句柄立即失效关闭；对端为受信任的点对点设备。
- 不提供自建心跳或空闲失联期限；算法停滞与空闲不可由库区分，应用通过业务查询核验（架构 §3.1）。
- `ZMQ_MAX_SOCKETS` 使用 libzmq 默认值（约 1023）；极多通道场景不在首版假设内。
- 动态链接 `libzmq.so.5` 与 C++ 运行时要求目标镜像部署正确；静态链接或不同工具链方案未纳入当前基线，需另行评审。

## 11　追溯与删除评审

### 11.1　需求追溯摘要

| 依据 | 本文落点 |
|---|---|
| R-23、R-26、V-17（五函数 C ABI） | §3.2、§3.3、§6.1、§6.2 |
| R-24、V-18（技术栈） | §2.2、§3.3、§4 |
| R-04、V-02、DR-07（端点与环境） | §5.5、§8.3 |
| R-28、V-21、R-17（配置与无运行时 QoS） | §3.4、§5.8、§8 |
| R-13、V-09、DR-02/03/04/08 | §5.3、§5.6、§6.3、§7.2 |
| R-14、V-10、DR-05/06 | §2.1、§5.4、§7、§8.3 |
| R-15、V-11（重启恢复） | §5.3、§7.2 |
| R-06、R-12、R-16、R-17、V-08、V-12 | §2.1、§5.3、§5.7、§7.3 |
| R-18、R-19、V-13、V-14 | §8.1、§9 |
| R-27、R-29、V-20、V-22 | §2.1、§5.4、§6.2 |
| R-25、V-19 | §9.1、§9.3、§9.4 |
| R-01 至 R-03、V-01（精简与删除评审） | §11.2 |

### 11.2　删除评审（本稿新增内部项）

| 项 | 删除后的影响 | 结论 |
|---|---|---|
| M1–M7 单元拆分 | 失去 ABI 边界、状态机、传输适配、端点校验、预算、context 生命周期或配置视图中的对应职责，无法分别满足 R-23/R-24/R-13/R-14/R-28 或 DR-01/DR-07 | 保留；均为内部单元，不增加公开 API |
| `ibcs_core` 静态核心 + `ibcs` 共享库 | 测试难以验证内部单元且公开符号边界不清；可合并但会降低 V-17 可核对性 | 保留；不新增运行时组件 |
| `kEndpointMaxLen = 32` | 端点拷贝无界或需要动态内存，无法满足固定上限和失败回滚 | 保留内部常量 |
| `kCloseLingerMs = 1000` | 关闭使用 libzmq 默认无限 LINGER，未发消息可能长期保留内存，违背 DR-05 | 保留；板端复核数值 |
| `kIoThreads = 1` 显式设置 | 依赖 libzmq 默认值，行为随版本可能变化；不增加线程数 | 保留；与架构一致 |
| 共享 context 不终止 | 引入 `zmq_ctx_term` 会在并发/未关闭句柄时阻塞并需要管理锁（DR-01 方案 B） | 保持 DR-01 方案 A |
| GTest、`ibcs_peer`、`ibcs_fault_shim`、场景程序 | 无法系统验证 V-03 至 V-22、V-09 故障分支和透明传输；均为测试专用，不进入产品 | 保留在测试工程 |
| 无公开日志 API/日志模块 | 应用只能通过返回码/业务查询获知错误；R-27 已定义返回码报告；新增日志 API 会破坏 R-23 五函数约束 | 首版不新增 |
