---
date: 2026-12-22
status: approved
approved: 2026-12-24
review: 已评审
revision: 2026-12-25 U20 独立工程与私有 SDK，B09 API V3 不变
---
# IBCS · 详细设计说明书

详细设计　·　2026-12-22　·　**已评审、已批准**（2026-12-23；2026-12-24 并入 B07 队列策略及 B09 API V3）　·　依据 [B09 规格](../../requirements/02-spec.md)、[验收清单](../../requirements/03-verification.md) 与 D01 架构、接口、场景设计

[设计入口](../README.md)　/　[需求](2026-12-22-ibcs-01-requirements-design.md)　/　[架构](2026-12-22-ibcs-02-architecture-design.md)　/　[接口](2026-12-22-ibcs-03-interface-design.md)　/　[场景](2026-12-22-ibcs-04-scenarios-design.md)　/　[ZeroMQ 参考](2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)　/　**详细设计**

> **适用范围**　B09 执行 U15 的方案二。保留 B07 的流队列与 B08 的借用式描述符，七个函数及角色约束以接口 §1 为准。

## 0　文档结构

参照 GB/T 8567-2006 详细设计说明书的章节要素（引言、程序系统结构、模块/单元设计、接口与数据、测试）并补充构建、依赖、资源与配置，形成以下结构：

| 标准要素 | 本文章节 |
|---|---|
| 引言、依据、术语 | §1 |
| 总体设计、分层与决策基线 | §2、[§12 代码分层与设计模式](#code-guide) |
| 工具链与构建工程 | §3 |
| 依赖组织 | §4 |
| 单元（模块）设计 | §5 |
| 函数签名设计（公开 C ABI 与内部单元接口） | §6 |
| 资源生命周期基线 | §7 |
| 配置设计 | §8 |
| 测试工程 | §9 |
| 设计约束、风险与待确认 | §10 |
| 追溯与删除评审 | §11 |

**B09**　[ADR-0008](../../adr/0008-rpc-server.md) 规定卡端 RPC 回调、自动应答与关闭同步，取代旧的服务端手动收发；客户端与 Stream 线协议不变。

## 1　引言

### 1.1　目的与范围

本文面向 IBCS 首版的实现、构建与测试，确定 D01 留给构建评审和实施设计的问题：

- 工具链、语言标准、构建/安装工程与静态检查；
- cppzmq、libzmq 的固定版本、获取、链接和隔离方式；
- 内部单元划分、文件布局、单元职责和接口签名；
- 句柄、socket、共享 context 等资源的生命周期基线；
- `ibcs_config.h` 编译期配置的消费与一致性；
- Stream 固定深度丢旧入新队列的槽位、拷贝、工作线程与生命周期；
- 主机测试与双板场景测试的工程框架和验证映射。

本文不重定义应用协议或算法语义。RPC 处理函数由独占 REP 的工作线程执行。Stream 工作线程仍仅用于丢旧入新。

### 1.2　依据与版本

| 依据 | 版本/状态 | 用途 |
|---|---|---|
| [B09 规格](../../requirements/02-spec.md) | B08，2026-12-24 | R、V、边界与约束 |
| [验收清单](../../requirements/03-verification.md) | 2026-12-24 | V-01 至 V-27 判据与证据位置 |
| [01 需求说明](2026-12-22-ibcs-01-requirements-design.md) | `status: approved` | 业务路径与分层边界 |
| [02 架构设计](2026-12-22-ibcs-02-architecture-design.md) | `status: approved` | 角色、线程、通道、恢复与缓存边界 |
| [03 接口设计](2026-12-22-ibcs-03-interface-design.md) | `status: approved`（2026-12-24 并入 B07 §8 与 B08 §1） | 唯一公开签名、错误码、配置头样稿、流队列策略 |
| [04 关键场景详细设计](2026-12-22-ibcs-04-scenarios-design.md) | `status: approved`（2026-12-24 并入 S09） | S01 至 S09 的验收场景 |
| [05 ZeroMQ 帧与协议参考](2026-12-22-ibcs-05-zmq-framing-protocol-reference.md) | `status: approved` | cppzmq/libzmq 固定版本行为对照 |
| [ADR-0001](../../adr/0001-communication-boundary.md) 至 [ADR-0005](../../adr/0005-observation-and-recovery.md)、[ADR-0006](../../adr/0006-stream-queue-policy.md)、[ADR-0007](../../adr/0007-api-v2.md) | 已确认（含 B08） | 分层、通道、技术栈、方案 A、恢复边界、Stream 队列策略 |
| [固定版本对照](../../requirements/references-B05.md) | 2026-12-22 | REF-09 至 REF-14 的来源与边界 |
| [refs 来源清单](../../../refs/README.md) | 2026-12-22 | cppzmq v4.10.0、libzmq v4.3.5 只读参考 |
| [协作约定](../../conventions.md)、[验证入口](../../build.md)、[检查范围](../../testing.md) | 测试环境更新至 2026-12-23 | 协作边界、WSL2 模拟环境、当前验证入口与双板门禁 |

冲突时按最新用户指示、已确认规格和 ADR、D01 设计稿、本详细设计稿的顺序处理。

### 1.3　术语

领域术语以 [词汇表](../../../GLOSSARY.md) 为准。本文补充：

| 术语 | 含义 |
|---|---|
| 句柄 / handle | `IBCS_CHANNEL_T *` 指向的内部对象；由 `ibcsOpen` 创建、`ibcsClose` 释放，单线程从打开到关闭独占 |
| 阶段 / phase | 句柄内部的角色相关状态（如待注册、服务运行、可发、需重建、失效） |
| 单帧 | 一次操作对应的一条应用消息；`send`/`recv` 只提交或消费一条 |
| 预算 / budget | 一次 `call`/`send`/`recv` 入口按单调时钟计算的共享等待期限 |
| 重建 / rebuild | `RPC_CLIENT` 已提交请求超时后，丢弃旧 REQ socket 并在下一次 `call` 前用相同端点和选项新建 |
| 正常关闭 | 健康句柄 `ibcsClose` 的关闭路径，使用内部有限 LINGER，不等待对端确认 |
| 故障关闭 | 超时重置、`PROTOCOL`/`IO`/`NOMEM` 失效和创建失败回滚使用的 LINGER=0 关闭 |
| M | `IBCS_MAX_MESSAGE_BYTES`，双端约定的单条应用载荷字节上限 |
| 依赖前缀 | 固定版本依赖安装目录，默认由仓内源码在配置期构建，也可显式指定 `CMAKE_PREFIX_PATH` |
| 测试对端 | 测试中独立使用 cppzmq 的对端程序，用于透明传输、异常帧和延迟注入 |

## 2　总体设计

### 2.1　已确认约束与本稿实现边界

本节中带 R 编号的职责范围以 B08 为准。socket 选项、状态迁移细节、模块边界及数值是实现草案，来源分列于 §2.3。

- **公开接口**：公开通信入口为 `ibcsOpen`、`ibcsClose`、`ibcsCall`、`ibcsSetRequestHandler`、`ibcsStartServer`、`ibcsSend`、`ibcsRecv` 七个 C ABI 函数；使用 `IBCS_CONFIG_T`、`IBCS_INPUT_T`、`IBCS_OUTPUT_T`，签名、角色、策略和状态码以[接口 §1、§8](2026-12-22-ibcs-03-interface-design.md) 为唯一来源。不新增其他公开函数、错误码或通用运行时 QoS 配置（R-23、R-26、R-33）。
- **固定链路**：产品的请求应答和连续结果路径使用 `IBCS → cppzmq（zmq.hpp）→ libzmq → TCP`，经 PCIe 虚拟网卡通信（R-24、ADR-0003、V-18）。
- **进程与线程**　每端一个应用进程，业务线程独占句柄。每个已启动的 RPC Server 有一个分发线程，客户端和默认 Stream 不增加线程；丢旧入新 Stream 通道每通道一个内部工作线程独占 socket，应用线程仍独占句柄（R-06、R-16、R-31）。libzmq 默认启动 1 个 I/O 线程，另有 1 个 reaper 回收线程（§7.3）。
- **消息边界**：一次操作一条单帧二进制消息；不添加 IBCS 私有头、magic、版本、任务号或长度副本（R-29）；可读的完整多帧应用消息属于 `PROTOCOL`（接口 §4）。
- **资源边界**：单条上限 M、收发队列高水位、Stream 丢旧入新固定深度 N（1 至内部上限 1024）、每次操作有限等待、关闭有限 LINGER；本地超限返回 `LIMIT`，完整合法消息超过调用方容量返回 `TOO_SMALL` 并消费整条，入站超过 M 由 libzmq 丢弃并断开，不交付调用方（R-14、R-31、架构 §4）。
- **恢复边界**：`call` 使用单一单调预算，超时返回 `TIMEOUT`；已提交请求超时后销毁旧 REQ socket 并在下次调用前重建；不自动重放；重启、批次、有效性与重试由应用负责（R-13、R-15、R-18、R-19、R-27）。丢旧入新队列只保证本地 IBCS 队列最近 N 条，不撤回已进入传输链路的数据。
- **配置边界**：`ibcs_config.h` 提供编译期默认值和覆盖入口；非法值拒绝构建；宏不新增流队列参数。Stream 队列策略与运行时深度只在打开通道时通过 `IBCS_CONFIG_T` 选择（R-28、R-33）。
- **P0 精简**：新增内部单元、常量或测试设施都要给出删除影响；没有当前需求依据的扩展不纳入首版（R-01 至 R-03）。

### 2.2　分层与单元依赖

```mermaid
flowchart TB
  APP["应用（主控 / 卡端业务线程）"]
  subgraph LIB["libibcs_v3.so 与内部单元"]
    API["M1 api.cpp<br/>七个 extern C 函数 / ABI 边界"]
    CH["M2 channel<br/>句柄状态机与通道操作"]
    EP["M4 endpoint<br/>端点解析"]
    DL["M5 deadline<br/>单调预算"]
    TR["M3 transport<br/>cppzmq 适配"]
    SQ["M8 stream_queue<br/>固定深度队列与工作线程"]
    CTX["M6 context<br/>进程共享 libzmq context"]
    CFG["M7 config.hpp<br/>编译期配置常量"]
  end
  CPP["cppzmq zmq.hpp（头文件）"]
  ZMQ["libzmq（共享库）"]
  TCP["TCP / PCIe 虚拟网卡"]
  APP --> API --> CH
  API --> DL
  CH --> EP
  TR -. 只读端点 .-> EP
  CH --> DL
  CH --> TR
  TR --> DL
  CH --> CFG
  TR --> CTX
  TR --> CFG
  TR --> SQ
  TR --> CPP
  SQ --> DL
  SQ --> CFG
  SQ --> CPP
  CTX --> CPP
  CPP --> ZMQ
  ZMQ --> TCP
```

箭头表示依赖方向。M2 调用 M4 解析端点，M3 只读取解析后的 `IBCS_ENDPOINT_T`。M3 默认模式直接使用 cppzmq socket；丢旧入新模式由 M3 创建并配置 socket 后交给 M8 stream_queue，M8 用 `zmq::message_t` 槽位与工作线程收发。除 M3 transport、M8 stream_queue 与 M6 context 外，其余单元不直接调用 libzmq C API，也不直接操作 cppzmq socket/message 对象（R-24、V-18 核对）。

### 2.3　设计取舍与来源

表中“推荐基线”指采用的起草选项，“D01 取舍”指已纳入草稿的评审处理结果。R-28 确定配置职责，宏名与具体校验值见 §8 草案。R-30 保持候选。

| 决定 | 基线值 | 来源 / 状态 |
|---|---|---|
| 实现语言与标准 | C++17；公开头用 C11 与 C++17 分别编译检查 | 推荐基线（2026-12-22） |
| 编译器 | GCC ≥ 9（WSL2 x86_64 原生与 A53 交叉构建） | 同上；BSP 版本待 V-02 / V-18 实测 |
| 构建系统 | CMake ≥ 3.16；Ninja 推荐，Make 可回退；支持 toolchain file | 同上 |
| 产品依赖 | cppzmq v4.10.0（头文件）＋ libzmq v4.3.5（共享库 `libzmq.so.5`） | 同上；版本与 `refs/` 固定版本一致，但产品依赖单独准备 |
| 库产物与链接 | 共享库 `libibcs_v3.so`；默认隐藏，七个 C 定义显式可见并用版本脚本限导出 | 同上 |
| 测试框架 | GoogleTest v1.14.0 + CTest 运行主机测试；双板场景程序为普通 C++17 可执行文件 | 同上 |
| 共享 context | 进程内单例，首次 open 惰性创建，永不调用 `zmq_ctx_term` | D01 取舍，评审 DR-01 已关闭 |
| 超时重建 | 销毁旧 REQ socket 并新建，不重连同一 socket | D01 取舍，评审 DR-02 已关闭 |
| 连接端行为 | `IBCS_RPC_CLIENT` 在 connect 前固定 `ZMQ_IMMEDIATE=1` | D01 取舍，评审 DR-03 已关闭 |
| 错误映射 | 按接口 §4 的 errno/异常映射，不新增错误码 | D01 取舍，评审 DR-04 已关闭 |
| 关闭 LINGER | 正常关闭内部常量 1000 ms；故障关闭 0 | 本稿提案（DR-05 要求实现确定具体值），待板端实测复核 |
| 端点缓冲上限 | 内部固定 32 字节（含终止符），最长合法端点 27 字符 | 本稿提案（DR-07 要求有界处理） |
| 运行时配置 / 新增线程 | 无通用运行时配置；丢旧入新 Stream 通道按打开配置增加一个内部工作线程与固定队列 | B07/R-16、R-17、R-23、R-28、R-31、R-33，ADR-0006 |
| 流队列结构 | 固定 N 槽位循环缓冲保存 `zmq::message_t`，满时覆盖最旧、O(1) 移动；深度上限 1024 | B07/R-31、R-32，ADR-0006 |
| 队列策略 | `ibcsOpen` 读取 `IBCS_CONFIG_T` 中的策略与深度，默认策略忽略深度 | R-33、ADR-0006、ADR-0007 |

## 3　工具链与构建工程

### 3.1　工具链基线

| 项目 | 选择 |
|---|---|
| 目标平台 | 双端 A53 + Linux，经 PCIe 虚拟网卡通信（R-04）；ABI 位宽随板端 sysroot，库不依赖跨端结构体布局或本机字节序 |
| 实现语言 | C++17（`CMAKE_CXX_STANDARD 17`，`CMAKE_CXX_STANDARD_REQUIRED ON`，`CMAKE_CXX_EXTENSIONS OFF`） |
| 公开头 C 兼容 | 同时以 C11 和 C++17 编译最小调用方；公开头只用 C 类型与标准头 |
| 编译器 | 当前 Windows 主机 WSL2 `Ubuntu-22.04` 内使用 GCC/G++ ≥ 9，x86_64 原生构建主机程序，按板端 ABI 和 BSP 选择交叉工具链（AArch64 示例为 `aarch64-linux-gnu-g++`） |
| 构建系统 | CMake ≥ 3.16，Ninja 推荐，Unix Makefiles 接受；交叉编译通过 `CMAKE_TOOLCHAIN_FILE`，不修改源码 |
| C 运行时与标准库 | 与工具链匹配的 `libstdc++` / `libgcc_s`；目标镜像须具备兼容运行时，部署在 V-02 / V-18 核对 |
| 编译警告 | 项目源码使用 `-Wall -Wextra -Wpedantic -Werror`；第三方依赖构建不施加项目警告选项 |
| 符号可见性 | 两个库默认 `-fvisibility=hidden -fvisibility-inlines-hidden`，仅 `api.cpp` 的七个 C 定义显式 `__attribute__((visibility("default")))`，共享库再以 `src/ibcs.map` 限定导出 |
| 格式化 | `clang-format`，仓库根 `.clang-format` 按《辰至半导体嵌入式软件编程规范 V0.3》配置：4 空格缩进、80 列、Allman 大括号、禁止 TAB；开发环境版本记录在构建记录中 |
| 消毒器 | 主机 Debug/测试构建可启用 AddressSanitizer + UndefinedBehaviorSanitizer；ThreadSanitizer 仅用于受控并发测试并人工核对 libzmq 报告；不进入发布产物 |
| 静态检查 | 编译器警告 + `./scripts/verify.sh` 现有 C/C++ 基础规则、格式检查与《辰至半导体嵌入式软件编程规范 V0.3》可机检规则；首版不增加额外静态分析器依赖 |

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
│   ├── transport.hpp          # M3 cppzmq 适配接口（含排队打开入口）
│   ├── transport.cpp          # M3 socket、选项、等待、单帧收发与关闭
│   ├── stream_queue.hpp       # M8 固定深度流队列与工作线程声明
│   ├── stream_queue.cpp       # M8 槽位环、消息所有权与后台收发
│   ├── endpoint.hpp           # M4 端点数据结构与解析声明
│   ├── endpoint.cpp           # M4 严格端点解析与固定复制
│   ├── deadline.hpp           # M5 单调预算声明
│   ├── deadline.cpp           # M5 预算计算
│   ├── context.hpp            # M6 共享 context 声明
│   ├── context.cpp            # M6 进程级 context 单例
│   ├── config.hpp             # M7 编译期配置常量视图（内部）
│   ├── server.cpp             # 注册、启动、阻塞分发与停止
│   └── ibcs.map               # ELF 导出控制：仅七个公开符号
├── cmake/
│   └── IBCSConfig.cmake.in    # 安装导出 IBCS::ibcs
├── third_party/               # 产品离线依赖
├── tests/
│   ├── CMakeLists.txt          # 独立主机测试入口
│   ├── third_party/            # GoogleTest
│   ├── support/               # 端口分配、故障注入 shim、计时/内存、证据写入
│   ├── unit/                  # M4/M5/M7/错误映射单元测试
│   ├── contract/              # C/C++ 头编译链接、ABI、角色/状态/容量/配置矩阵
│   ├── integration/           # 回环真实 TCP 栈、并发、故障注入、重启、透明传输
│   ├── tools/                 # 独立 cppzmq 对端 ibcs_peer
│   └── scenarios/             # 共用两端程序，WSL 模拟与双板实测分开留证
├── CMakeLists.txt
└── .clang-format
```

安装布局：`<prefix>/include/ibcs.h`、`<prefix>/include/ibcs_config.h` 平铺安装，`ibcs.h` 通过引号包含同目录的 `ibcs_config.h`；`<prefix>/lib/libibcs_v3.so`；`<prefix>/lib/cmake/IBCS/IBCSConfig.cmake` 导出目标 `IBCS::ibcs`。公开头只有这两个，不安装任何内部 C++ 头。

[私有 SDK](../../adr/0009-private-sdk.md) 在默认安装上增加独立示例工程、四个 C11 示例、三份手册、匹配的 libzmq.so.5 及真实库、许可和 manifest.txt。libibcs_v3.so 的安装 RUNPATH 为 `$ORIGIN`。精简安装和七个导出保持不变。

### 3.3　构建目标与编译选项

| 目标 | 类型 | 内容 | 依赖与可见性 | 交付 |
|---|---|---|---|---|
| `ibcs_core` | STATIC（PIC、默认隐藏） | M2–M6、M8 及 M7 内部头 | PRIVATE include 本树 `src/`、`include/`，PRIVATE 链接 `cppzmq`（传递链接 `libzmq`） | 不安装 |
| `ibcs_api` | OBJECT（PIC） | M1 `src/api.cpp` | PRIVATE include `src/`、`include/`，使用与库一致的配置宏 | 不安装 |
| `ibcs` | SHARED | 复用 `ibcs_api` 对象 | PRIVATE 链接 `ibcs_core`，PUBLIC include 使用 `$<BUILD_INTERFACE:${IBCS_ROOT}/include>` 和 `$<INSTALL_INTERFACE:include>`，链接 `-Wl,--version-script=${IBCS_ROOT}/src/ibcs.map` | 安装库、两个头、CMake 配置 |
| `ibcs_unit_tests` / `ibcs_contract_tests` / `ibcs_integration_tests` | 可执行文件（测试） | GTest 测试。单元测试复用 `ibcs_api` 对象进行分配失败注入。按需链接 `ibcs_core`（仅单元/内部测试）或 `ibcs`（公开消费路径） | 测试专用；主机运行 | 不安装 |
| `ibcs_peer` | 可执行文件（测试工具） | 独立 cppzmq 对端 | 仅测试构建；直接使用 cppzmq | 不安装 |
| `ibcs_fault_shim` | SHARED（测试专用） | LD_PRELOAD 故障注入 shim | 仅主机测试；不链接进产品 | 不安装 |
| `ibcs_scenario_host` / `ibcs_scenario_card` | 场景可执行文件 | 只用公开头并链接 `ibcs`，不依赖 GTest | tests 工程直接构建，独立 tests/scenarios 工程通过已安装 SDK 构建 | 单独部署，不随库安装 |

`extern "C"` 固定链接名。七个公开定义必须具有 default 可见性：七个通信入口 `ibcsOpen`、`ibcsClose`、`ibcsCall`、`ibcsSetRequestHandler`、`ibcsStartServer`、`ibcsSend`、`ibcsRecv`，版本脚本仅保留这七个名称，其余 `local: *;`。脚本不能提升隐藏定义。内部单测自行添加所需 `src/`、`include/`，不从消费目标反推 core 的搜索路径。用干净前缀的 `nm -D --defined-only`、`readelf -Ws` 与独立 C11/C++17 调用方检查七个公开定义、可链接性及头来源（V-17、V-26）。

### 3.4　构建选项与配置传播

- 根工程构建产品。tests 工程单独配置主机 GTest、peer、故障 shim 和场景。M=38 专项树不声明场景目标。两个工程复用 src/CMakeLists.txt。
- 编译期配置覆盖：CMake 缓存变量 `IBCS_MAX_MESSAGE_BYTES`、`IBCS_SNDHWM`、`IBCS_RCVHWM`、`IBCS_DEFAULT_TIMEOUT_MS`、`IBCS_RESULT_PREFER_LATEST` 按字符串长度判断，空串时不定义，使用头文件默认值；非空（含 `0`）时给 `ibcs_core` 设 PRIVATE、给 `ibcs` 设 PUBLIC 编译定义，并随导出的 `IBCS::ibcs` 传播给 CMake 消费方。直接链接 core 的内部单测使用与 core 相同的编译定义。非法值由 `ibcs_config.h` 的预处理与静态断言使构建失败。B07 的 Stream 队列策略与深度不是编译期宏，不增加缓存变量。
- 不使用其他产品构建开关；不新增运行时选项。依赖通过 `CMAKE_PREFIX_PATH` 指向依赖前缀解析，构建期不访问网络、不使用 `refs/`。

### 3.5　构建与安装命令

下列命令在 WSL2 `Ubuntu-22.04` 仓库根目录执行。主机默认从仓内源码构建。显式 `TARGET_DEPS` 为目标依赖前缀的绝对路径，`BSP_TOOLCHAIN` 由板端 SDK 提供并指定编译器、sysroot 和目标包搜索根。`HOST_STAGE` 与 `TARGET_STAGE` 为不同安装前缀。

```sh
# WSL 主机测试及两角色模拟程序
cmake -S tests -B build-host -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-host
(cd build-host && ctest --output-on-failure)
cmake --install build-host --prefix "$HOST_STAGE"

# 在同一 WSL 内交叉构建，板上独立运行
cmake -S . -B build-target -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$BSP_TOOLCHAIN" \
  -DCMAKE_PREFIX_PATH="$TARGET_DEPS"
cmake --build build-target --target ibcs
cmake --install build-target --prefix "$TARGET_STAGE"
cmake --install build-target --prefix "$TARGET_STAGE" --component SDK
cmake -S tests/scenarios -B board-pair -G Ninja -DCMAKE_TOOLCHAIN_FILE="$BSP_TOOLCHAIN" \
  -DIBCS_DIR="$TARGET_STAGE/lib/cmake/IBCS"
cmake --build board-pair
```

命令兼容 CMake 3.16。运行器在构建树核对 CTest 注册数与实际执行结果，分列失败、禁用、跳过及未执行项。零注册、零执行、全部跳过或缺必需用例均不得报告通过。两个场景程序从对应构建树取用，只有目标树产物部署到双板。

## 4　依赖组织

### 4.1　固定依赖清单

| 依赖 | 固定版本与提交 | 接入方式 | 用途 | 许可与边界 |
|---|---|---|---|---|
| cppzmq | v4.10.0，`c94c20743ed7d4aa37835a5c46567ab0790d4acc` | 头文件 `zmq.hpp`（C++11 接口）通过 `find_package(cppzmq 4.10.0 EXACT CONFIG REQUIRED)` 提供；只用 `zmq.hpp`，不使用 `zmq_addon.hpp` | IBCS 的 C++ socket/message/poll 封装 | MIT；保留 LICENSE；与 [REF-09](../../requirements/references-B05.md) 固定版本一致 |
| libzmq | v4.3.5，`622fc6dde99ee172ebaa9c8628d85a7a1995a21d` | 共享库 `libzmq.so.5` 通过 `find_package(ZeroMQ 4.3.5 EXACT CONFIG REQUIRED)` 提供 | TCP、ZMTP 3.1、REQ/REP、PUSH/PULL、消息队列与 I/O 线程 | MPL-2.0；保留 LICENSE；与 [REF-11](../../requirements/references-B05.md) 至 REF-13 一致 |
| GoogleTest | v1.14.0 | 仅测试：`find_package(GTest 1.14.0 EXACT CONFIG REQUIRED)` | 主机单元/契约/集成测试 | BSD-3-Clause；测试专用，不进入产品或目标板运行依赖 |

依赖版本固定与 [refs 来源清单](../../../refs/README.md) 一致，但产品构建使用单独准备的固定版本源码/安装前缀，`refs/` 只读参考，不进入编译、链接或安装路径。

### 4.2　依赖获取与安装

U16 要求离线构建和测试。主工程在未指定依赖前缀时，先用独立 CMake 工程读取 [third_party](../../../third_party/README.md) 内的固定提交源码归档。所有选用的归档都须通过 SHA-256 校验。子工程使用本地路径、独立缓存和构建树私有的 `_deps/prefix`，上游安装规则不进入 IBCS 的安装清单。测试树另从 tests/third_party 准备 GoogleTest。生产树只准备两项产品依赖。显式给出前缀时跳过源码准备，保留相同的来源与 ABI 检查。任何路径均不从网络下载。

1. 在 WSL 分别准备主机和目标依赖前缀。依赖源码与 `refs/` 隔离，按固定提交或发布标签记录实际提交与校验值。两种构建禁止混用头文件、导入目标和缓存。
2. 用与目标一致的工具链和 sysroot 构建 libzmq：`BUILD_SHARED=ON`、`BUILD_STATIC=OFF`、`BUILD_TESTS=OFF`、`WITH_DOC=OFF`、`WITH_DOCS=OFF`、`ENABLE_DRAFTS=OFF`、`ENABLE_CPACK=OFF`；不启用 OpenPGM/NORM/VMCI 等可选传输，保留 TCP；NULL 机制为默认（见 [05 参考 §3.2](2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)）。
3. 在各自前缀安装 cppzmq（`CPPZMQ_BUILD_TESTS=OFF`、`ENABLE_DRAFTS=OFF`），令其解析本前缀的 ZeroMQ。只在主机测试前缀准备 GoogleTest 1.14.0。WSL 系统包 1.11.0-3 不满足 EXACT。
4. `CMAKE_PREFIX_PATH` 只提供候选位置。按所选前缀限定 CONFIG 搜索（显式 `PATHS` 和 `NO_DEFAULT_PATH`），先找精确 ZeroMQ，再找精确 cppzmq。其配置内部还会再次查找 ZeroMQ 并可能回退 pkg-config，须复核实际包目录、`cppzmq` 的接口依赖 `libzmq`、头文件及共享库解析后的真实路径与目标架构。对主机 GTest 同样检查来源。任何缺失、越界、版本或架构不符均配置失败，指定前缀缺包但系统有包也不得通过。
5. 保存配置摘要、版本、提交及文件校验值。核对最终链接行、目标 ELF 架构和 NEEDED。部署后在各自运行环境核对加载器实际选中的库路径、文件校验值及版本，单凭 `libzmq.so.5` 不能认定为 4.3.5（V-18）。

### 4.3　链接、部署与隔离

- 在产品目标中，只有 `ibcs_core` PRIVATE 链接 `cppzmq`，`ibcs` 私有链接 core 并在最终链接时解析其 libzmq 依赖；共享库 ELF NEEDED 记录 `libzmq.so.5`，公开头不暴露任何 ZeroMQ 类型，`IBCS::ibcs` 不向消费方传播 cppzmq/libzmq 头文件路径。
- 运行时 `libibcs_v3.so`、`libzmq.so.5` 和匹配的 `libstdc++`/`libgcc_s` 必须可被加载器找到；部署通过安装前缀的 RPATH、`/etc/ld.so.conf`/`ldconfig` 或环境变量完成，具体由部署配置决定，并在 V-02/V-18 记录 `ldd`、端点与路由证据。
- 产品代码中直接接触 cppzmq/libzmq 的单元限定为 M3 transport、M8 stream_queue 与 M6 context；M1、M2、M4、M5、M7 只调用内部接口，不直接使用 ZeroMQ 类型或 C API。`stream_queue.hpp` 只由 `transport.cpp` 包含，M2 通过 `transport.hpp` 的前向声明持有队列所有者，公开头不暴露 ZeroMQ 类型。
- 不修改 cppzmq/libzmq 源码；若将来必须打补丁，先记录原因、影响和重新验证项。

### 4.4　版本变更规则

更改 cppzmq/libzmq 版本或链接形态（共享/静态）须按设计/构建变更评审，更新本节和依赖前缀流程，并重跑 V-17、V-18、V-21 及受影响的故障场景；不得从 `refs/` 直接升级或复制。

## 5　单元设计

### 5.1　单元职责总表

| 单元 | 文件 | 职责一句话 | 依赖 | 主要需求 |
|---|---|---|---|---|
| M1 公开 API | `src/api.cpp` | 实现七个 C ABI 函数、参数校验、异常边界 | M2、M5、`ibcs.h` | R-23、R-26、R-13、R-14、R-27、R-33 |
| M2 通道 | `src/channel.hpp/.cpp` | 句柄状态机、角色/阶段检查、调用/收发/关闭协调、超时重建与失效 | M3、M4、M5、M7 | R-12、R-13、R-15、R-16、R-17、R-26、R-27 |
| M3 传输 | `src/transport.hpp/.cpp` | cppzmq 适配：socket 类型/选项、绑定连接、等待、单帧收发、关闭、错误分类 | M4（只读 `IBCS_ENDPOINT_T`）、M5、M6、M7、M8、cppzmq | R-24、R-14、R-13、R-28、R-31、V-18 |
| M4 端点 | `src/endpoint.hpp/.cpp` | 严格校验并固定复制 `tcp://<IPv4>:<port>` | 无 | R-04、R-24、DR-07 |
| M5 预算 | `src/deadline.hpp/.cpp` | 单一单调截止点、剩余时间与上限截断 | 无 | R-13、DR-08 |
| M6 上下文 | `src/context.hpp/.cpp` | 进程共享 libzmq context 的线程安全惰性创建与不终止策略 | cppzmq/libzmq | R-06、R-12、DR-01 |
| M7 配置 | `include/ibcs_config.h`、`src/config.hpp` | 公开配置宏与内部类型化常量视图 | 无 | R-28、R-17 |
| M8 流队列 | `src/stream_queue.hpp/.cpp` | Stream 丢旧入新固定深度消息环、发送/接收工作线程与队列生命周期 | M5、M7、cppzmq | R-16、R-31、R-32、R-33、V-24、V-25、V-26 |

以下每节给出单元边界、错误责任和对应测试方向。跨单元的代码组织和典型错误路径见 [§12](#code-guide)。

### 5.2　M1 公开 API 单元（`src/api.cpp`）

- **职责**：定义 `ibcsOpen`/`ibcsClose`/`ibcsCall`/`ibcsSetRequestHandler`/`ibcsStartServer`/`ibcsSend`/`ibcsRecv` 七个 `extern "C"` 函数；校验 C 指针、输入输出描述符与基本参数；在 `call`/`send`/`recv` 入口创建 `IBCS_DEADLINE_T`；调用 M2；兜底捕获本层 C++ 异常并映射为状态码；确保没有 C++ 类型或异常穿过 ABI。`ibcsOpen` 校验非空配置后按引用转交 M2。
- **不负责**：角色/阶段状态判断、端点语法解析、socket 配置和传输操作（分别归 M2/M4/M3）。
- **后置规则（基线）**：非空输出描述符的 len 在入口置零，data 和 capacity 保持原值；`OK` 写实际长度，`TOO_SMALL` 写所需长度，其他失败保持零；失败或 `TOO_SMALL` 不改写调用方数据缓冲区；`ibcsClose` 成功或清理失败都将槽置空（接口 §3、§4）。
- **错误边界**　M1 只兜底 `std::bad_alloc` → `NOMEM`、其他未知异常 → `IO`，不依赖 `zmq.hpp`。打开时只在成功后交付句柄，意外失败须回滚。已打开句柄上的意外故障由 M2 失效处理，关闭始终置空合法槽。内部 `noexcept` 函数在本层消化异常，禁止依赖外层捕获逃逸的异常。
- **对应验证方向**：V-12（角色/非法顺序/参数）、V-17（C ABI 与七个通信函数）、V-26（配置入口与兼容）、V-09/V-10（错误映射与后置条件）。

### 5.3　M2 通道单元（`src/channel.hpp/.cpp`）

- **职责**：持有句柄的角色、阶段、端点副本和 socket 所有权；实现 `openChannel`、`callChannel`、`sendMessage`、`recvMessage`、`closeChannel`；执行角色/阶段合法性检查、打开配置校验（B07：默认策略、丢旧入新仅 Stream 且 1 <= N <= 1024）与本地长度上限检查；按接口 §2 推进阶段；在 `RPC_CLIENT` 已提交请求超时后故障关闭旧 socket 并标记需重建；处理正常关闭与故障关闭；保证同句柄单线程独占语义。
- **责任边界**　指针与描述符校验归 M1，端点语法归 M4，配置字段合法性归 M2，底层类型与错误转换归 M3/M8，业务重放和结果有效性归应用。M2 在 `noexcept` 内就地捕获句柄分配及其他可抛操作，`std::bad_alloc` 返回 `NOMEM`，其余异常返回 `IO`。临时资源由唯一所有者回滚，已有通道遇此类错误进入仅可关闭状态。
- **关键不变量**：
  - 健康句柄持有一个已按配置打开并成功调用 bind/connect 的 socket；失效或需重建的句柄不持有 socket。
  - `RPC_CLIENT` 已提交的请求超时后，旧 REQ socket 永不复用，下一次 `call` 先重建；不启用 `ZMQ_REQ_RELAXED`/`ZMQ_REQ_CORRELATE`，不自动重发。
  - `RPC_SERVER` 初始空闲，注册时保存处理函数，启动时把 REP 移交给服务线程。公开 send/recv 不得操作 REP。
  - `STREAM_TX` 未入队超时保持可发；`STREAM_RX` 超时和已消费的过大消息不锁住后续接收。
  - 丢旧入新 Stream 通道仍使用 `SENDABLE`/`RECEIVABLE` 阶段；`sendMessage` 的 `OK` 表示进入本地固定队列，`recvMessage` 的 `TIMEOUT` 表示本地队列在预算内为空；工作线程异步错误在下一次操作返回并走既有失效路径。
- **资源责任**　打开成功后句柄归调用方。M2 在调用 M3 后处理阶段，重建失败保留 `NOMEM` 或 `IO`，不提交新请求。`closeChannel` 保存 `closeNormal` 的结果再释放句柄并置空槽。需重建或已失效且无 socket 的句柄直接释放。故障路径保留首个操作错误。
- **对应验证方向**：V-08、V-09、V-12、V-20。

### 5.4　M3 传输单元（`src/transport.hpp/.cpp`）

- **职责**：通过 cppzmq 完成全部传输操作：
  - 按角色创建 socket：`RPC_CLIENT → ZMQ_REQ connect`，`RPC_SERVER → ZMQ_REP bind`，`STREAM_TX → ZMQ_PUSH bind`，`STREAM_RX → ZMQ_PULL connect`；
  - 打开丢旧入新 Stream 通道：复用同一角色映射、选项顺序与 bind/connect 逻辑，成功后把已配置的 socket 所有权交给 M8 `IBCS_STREAM_QUEUE_T::open`；M3 的 `IBCS_SOCKET_T` 在排队模式下不持有 socket，把 `send`/`recv`/`closeNormal`/`closeFailure` 委托给队列对象；默认模式路径保持不变；
  - 创建后首先设置 `linger=0`，然后在 bind/connect 前设置 `maxmsgsize`（M 转 `int64_t`）、`sndhwm`、`rcvhwm`（均为 `int`）。仅 `RPC_CLIENT` 加设 `immediate=1`。任一设置失败即回滚。若首个设置本身失败，尚未绑定、连接或发送。
  - 使用可变 poll 项与 `zmq::poll` 的 `std::chrono::milliseconds` 重载。发送固定用 `send(const_buffer, send_flags::dontwait)`，接收用 `recv(message_t&, recv_flags::dontwait)`。有值且长度为 0 表示成功，空 optional 表示 `EAGAIN`。
  - 单帧发送与接收：接收必须用 `zmq::message_t` 取得完整帧后再比较容量，禁止 `zmq_recv` 截断路径；先检查 `more()` 识别多帧并返回 `PROTOCOL`；
  - 所有 `noexcept` 操作内捕获 M6 和 cppzmq 的 `zmq::error_t` 及标准异常。等待中断规则见 §5.6。创建、重建或收发时 `ENOMEM` / `std::bad_alloc` → `NOMEM`，其余不可恢复错误或未知异常 → `IO`。正常关闭的可观察清理失败单独归为 `IO`。第三方内部致命断言无法转换为返回码。
- **不负责**：阶段转换（M2）、C 参数校验（M1）、业务套接字之外的协议语义。
- **选项默认保持**：重连间隔 100 ms（不指数退避）、握手期限 30 s、心跳关闭、`ZMQ_REQ_RELAXED`/`ZMQ_REQ_CORRELATE` 关闭、context I/O 线程数 1、`ZMQ_MAX_SOCKETS` 使用 libzmq 默认（1023）等均不显式改动；如需改动须先评审（参照 [05 参考 §6](2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)）。
- **错误契约**：`open` 返回 `OK`/`IO`/`NOMEM`；`openQueued` 角色或深度非法在 M2 已拒绝，失败返回 `IO`/`NOMEM` 并回滚 socket；`send` 返回 `OK`/`TIMEOUT`/`IO`/`NOMEM`（排队模式不返回 `TIMEOUT`）；`recv` 返回 `OK`/`TOO_SMALL`/`PROTOCOL`/`TIMEOUT`/`IO`/`NOMEM`；不抛出异常。 健康关闭返回 `OK` 或 `IO`，故障关闭沿用已设的零 LINGER，具体见 §7.2。
- **对应验证方向**：V-17、V-18、V-09、V-10、V-22。

### 5.5　M4 端点单元（`src/endpoint.hpp/.cpp`）

- **职责**：严格校验调用方传入的 NUL 结尾端点字符串并复制到固定缓冲；只接受 `tcp://<IPv4>:<port>`：
  - IPv4 恰为四段 ASCII 十进制数（每段 1–3 位，0–255，除单个 0 外不得有前导零）。拒绝通配、首段 0、组播及保留段（首段 ≥224，含全 1 广播）、主机名与 IPv6。主机测试允许回环。子网定向广播依赖前缀长度，部署时由应用按网卡掩码排除。
  - 端口为 1–5 位 ASCII 十进制数字，值 1–65535，无前导零，拒绝符号、通配、缺失或多余字符。
  - 只接受精确的 `tcp://` 前缀，拒绝 `source_endpoint`、空白及后缀。6 + 15 + 1 + 5 = 27 个字符，最多检查到第 28 字节，见 NUL 即停。未终止或超长即拒绝，合法时连 NUL 复制到 32 字节缓冲。
- **不负责**：DNS 解析、本机网卡存在性检查（bind 失败由 libzmq 返回并经 M3 映射为 `IO`）、端点在线协商。
- **错误责任**：解析失败返回 `false`，由 M2/M1 转成 `IBCS_INVALID`；无动态分配、无全局状态。
- **复核**　V-12 覆盖 `010.0.0.1`、`080` 端口、超过 5 位的端口、27 字符合法端点和超长串。V-02/V-18 对照实际目的地址、子网与路由。

### 5.6　M5 预算单元（`src/deadline.hpp/.cpp`）

- **预算**　M1 在每次操作入口取得一个饱和截止点，覆盖整个 `uint32_t` 范围。M2 重建、连接等待、发送与接收共享该截止点。M5 提供向上取整且限制到 `INT_MAX` 的剩余毫秒数。
- **零预算**　不阻塞。对每个可达收发阶段立即尝试一次，空 optional 或中断且未完成时返回 `TIMEOUT`。请求已提交但立即收不到答复也须隔离旧 REQ。
- **正预算**　每次尝试及等待前检查剩余时间，尤其在重建之后、提交之前。空 optional 时按当前方向等待可读或可写。poll 就绪后再尝试，`EINTR`、虚假就绪、分片返回 0 都回到同一截止点重算。仍有时间就继续，耗尽才返回 `TIMEOUT`。不重复已成功的发送，不以 poll 可写推断 REP 回程仍存在。
- **不负责**：实际 poll/发送/接收等待（M3）、网络时钟或跨板时间同步。
- **约束**：内部基于 `std::chrono::steady_clock`，不得回绕或溢出；不睡眠、不分配；单元测试可注入显式 `nowNs` 验证算术，无需真实长等待。
- **对应验证方向**：V-09、V-21。

### 5.7　M6 上下文单元（`src/context.hpp/.cpp`）

- **职责**　函数局部静态指针通过 `new zmq::context_t()` 惰性创建唯一实例。使用无参构造，沿用固定版本默认 I/O 线程数和 socket 限额。成功后不删除该指针指向的对象，进程退出回收，任一路径均不调用 `zmq_ctx_term`。
- **不负责**：socket 生命周期（各句柄独立拥有）、全局管理锁或引用计数回收。
- **失败与并发**：首次创建失败抛出 `zmq::error_t`/分配异常，由 M3 在 `IBCS_SOCKET_T::open` 内映射为 `NOMEM`/`IO`，不遗留部分资源；创建成功后仅读取稳定引用，热路径不加锁；context 可按 libzmq 约定跨线程共享，但各 socket 仍由所属线程独占操作。
- **对应验证方向**：V-08、V-12。

### 5.8　M7 配置单元（`include/ibcs_config.h`、`src/config.hpp`）

- **职责**：公开头原样提供接口 §6 的五个宏及预处理与类型校验；内部 `config.hpp` 把 `IBCS_MAX_MESSAGE_BYTES`、`IBCS_SNDHWM`、`IBCS_RCVHWM` 转为类型化常量供 M2/M3 使用，并定义 M2/M8 的队列深度上限与 M3/M8 共用的关闭 LINGER；Server 自动应答用 `IBCS_DEFAULT_TIMEOUT_MS`，库不读取 `IBCS_RESULT_PREFER_LATEST` 改变行为。
- **不负责**：运行时配置、在线协商、可变 QoS；内部常量（端点上限、关闭 LINGER）不放入公开配置头。
- **对应验证方向**：V-21、V-10。

### 5.9　M8 流队列单元（`src/stream_queue.hpp/.cpp`）

- **职责**　实现 R-31 至 R-33 的 Stream 本地固定深度队列：`IBCS_MESSAGE_RING_T` 保存 N 个 `zmq::message_t` 槽位、头索引与消息数；`IBCS_STREAM_QUEUE_T` 持有已配置 socket、消息环、互斥量、条件变量、停止标志、首个致命错误和每通道工作线程，提供入队发送、按预算出队接收、正常/故障关闭。仅由 `IBCS_SOCKET_T::openQueued` 创建，并只由 `transport.cpp` 使用；默认模式与 RPC 不实例化。
- **不负责**：socket 类型映射与选项设置（M3 创建后移交）、角色/阶段与参数校验（M1/M2）、端点解析（M4）、预算算术（M5）、业务结果判定（应用）。
- **槽位与拷贝模型**　`IBCS_MESSAGE_RING_T` 以 `std::vector<zmq::message_t>` 预分配 N 个空消息槽位；`push(zmq::message_t &)` 未满时与 `(head+count)%N` 处的空槽交换并增加计数，满时与 `slots[head]` 交换后推进 `head`。入参接管被淘汰的消息，在退出锁区后析构。两种路径都只操作固定大小的描述符。TX 入队时以 `zmq::message_t(len)` 构造消息并从调用方缓冲区 `memcpy` 一次；工作线程持锁尝试 `zmq::send(message_t &, dontwait)`，成功时 libzmq 接管消息缓冲并使槽位为空，随后 `popHead` 前进；`EAGAIN` 时消息留在槽位，期间新入队按满队列规则覆盖。RX 工作线程以 `zmq::recv(message_t &, dontwait)` 从 libzmq 迁移消息，检查 `more()` 后移动到环槽位；应用 `recv` 从槽位移动取出消息后释放锁，再按容量比较并复制到调用方缓冲区一次；`TOO_SMALL` 丢弃取出消息并报告所需长度。小消息可内联在描述符内，交换时会移动内联字节。TX 大消息仍需分配消息缓冲，环内不再为载荷分配副本。
- **工作线程模型**　丢旧入新通道每通道一个 `std::thread`，独占 socket 的全部收发操作；应用线程只通过队列互斥量与条件变量访问消息环和错误状态。TX 工作线程在环非空时尝试非阻塞发送；`EAGAIN` 时在无锁状态用 `zmq::poll` `POLLOUT` 以 5 ms 分片等待并检查停止标志，避免长阻塞关闭；环空时在条件变量等待入队或停止。RX 工作线程循环非阻塞接收；空闲时 `POLLIN` 分片等待，收到单帧则入环覆盖最旧并唤醒等待的接收者。工作线程不调用应用回调、不访问句柄的公开状态，异常在入口捕获并映射为首个致命状态。
- **阶段与错误**　`send` 在角色非 `STREAM_TX` 时返回 `STATE`；本地长度上限与参数检查仍在 M2/M1。致命 `PROTOCOL`/`IO`/`NOMEM` 记录首个错误、唤醒应用等待者并结束工作线程；后续 `send`/`recv` 返回该错误，M2 走既有失效路径并调用 `closeFailure` 回收线程与 socket。关闭先置停止标志、唤醒条件变量并 `join` 工作线程，再正常设置有限 LINGER 关闭 socket；故障关闭沿用零 LINGER。关闭丢弃仍在环中的消息，已提交给传输层的数据不可撤回，不保证排空。
- **预算**　RX `recv` 使用 M5 的单一截止点：入口 `timeoutMs=0` 立即尝试一次，队列为空即 `TIMEOUT`；正预算按剩余毫秒在条件变量上等待并被新消息、停止或错误唤醒，每次唤醒后按同一截止点重算，耗尽才 `TIMEOUT`。TX 入队不等待，忽略 `timeoutMs`。
- **对应验证方向**　V-24（丢旧入新语义与默认/RPC 兼容）、V-25（低拷贝/O(1)/性能对照）、V-26（配置与错误）、可复用既有 V-12/V-17 导出与角色检查。

#### 5.9.1　消息环不变量与并发顺序

同一把互斥锁保护 `headIndex`、`count`、`stopRequested` 与 `failureStatus`。任何可观察状态都满足 `0 <= count <= N` 和 `headIndex < N`。仅逻辑区间内的槽位可交付，空消息也占一个槽位，判空只看计数。

| 事件 | 锁内操作 | 锁外操作 |
|---|---|---|
| TX 提交 | 再查首错与停止标志，交换入环，通知工作线程 | 先准备完整消息，成功后才可能淘汰旧值。解锁后释放被替换的消息 |
| TX 工作线程 | 对当前队头尝试 `dontwait`。成功才出队，`EAGAIN` 保留可覆盖队头 | 等待 `POLLOUT`，醒后重新取队头，禁止缓存旧指针或另存一条待重发消息 |
| RX 工作线程 | 将完整单帧交换入环，通知等待者 | 接收并检查 `more()`。多帧记 `PROTOCOL`，不发布部分数据 |
| RX 交付 | 首错优先。交换取出队头，清空槽位并减计数 | 比较容量，再复制或返回 `TOO_SMALL`。复用非空输出对象时，旧缓冲不能留在已释放槽位 |

例如 N=3，队头 1 遇到 `EAGAIN`，环为 [1,2,3]。应用此时入队 4，环变为 [2,3,4]。再次可写时从 2 开始提交。若 1 已先提交成功，4 只补空位，传输层仍可交付 1。

**固定版本依据**　cppzmq v4.10.0 的 `refs/cppzmq/zmq.hpp:499–503,729–733` 中，移动赋值和 `swap` 都交换 `zmq_msg_t`，源对象可能持有旧内容。`zmq.hpp:1978–1987` 的发送重载调用 `zmq_msg_send`。libzmq v4.3.5 的 `refs/libzmq/src/lb.cpp:105–130` 在 PUSH 单帧无可写管道时返回 `EAGAIN`，成功后重新初始化消息。这里的 O(1) 指随队列深度不变的槽位操作，未计入边界复制、分配器、锁竞争和系统调度。

#### 5.9.2　打开失败与关闭顺序

M3 在 socket 仍为零 LINGER 时转交所有权。M8 私有构造函数必须允许槽位分配或同步原语初始化抛出异常。`open` 在异常边界内构造消息环并启动线程，最后才发布对象。`std::bad_alloc` 映射为 `NOMEM`，线程启动的其他标准异常映射为 `IO`，局部对象析构回收 socket，输出槽保持为空。已启动线程的两个循环允许异常传至 `runWorker` 统一映射，不能让异常越过线程入口。首个致命错误唤醒等待者，由 M2 在有效收发操作观察到后回收并失效句柄。

关闭按“锁内设置停止 → 解锁并通知 → 等待线程退出 → 设置相应 LINGER 并关闭 socket → 释放环”执行。禁止持锁等待线程退出。轮询分片 5 ms 只控制再次检查停止的间隔，不承诺关闭硬时限。

### 5.10　M2/M3 服务线程（src/server.cpp）

M2 保留注册、上下文、线程和独立的本地停止管道。创建线程前初始化全部状态，失败时释放通知描述符并恢复空闲。线程启动交接已绑定的 REP，应用此后只发停止通知。M3 通过 cppzmq 无限期阻塞等 REP 可读或停止通知，两者同时就绪时优先停止。EINTR 重新等待。收整帧后检查多段标识，直接借用请求，首次请求分配 M 字节回复区并复用。串行回调，按接口 §4 校验输出并通过 M3 发送。失败按零 LINGER 关闭，正常退出按有限 LINGER 关闭。线程退出结果经 join 同步给所有者。关闭先写入一个停止字节，随后关闭写端，写失败仍通过管道挂断唤醒并报告 IO。读端保留到 join 之后。若刚提交过应答，正常关闭前等待至最后一次本地提交后 10 ms，空闲已超出该窗口时不额外等待。该窗口不保证客户端收到。禁止通过关闭共享 context 中止单通道。

### 5.11　诊断与日志边界

库通过七个公开入口返回通信状态，应用在调用点记录业务标识、操作、状态和时间，测试夹具记录注入点及底层错误以便复核。仅凭 `IO` 无法还原所有底层原因。产生项目日志时遵守[辰至半导体嵌入式软件编程规范 V0.3](../../coding-standard.md) §8 的模块或行号、分级开关和默认关闭要求。库不直接写标准输出。当前没有必须由库单独产生日志的已确认场景，暂不增加日志模块、公开入口或配置。该适用范围经用户 2026-12-23 批准纳入首版基线，未豁免项目规范。

## 6　函数签名设计

### 6.1　公开 C ABI

公开签名以[接口 §1](2026-12-22-ibcs-03-interface-design.md) 为唯一来源，`ibcs.h`（guard `IBCS_H`）必须与该代码块一致，不自增导出宏或额外函数；定义的可见性与版本脚本共同控制导出（§3.3）：

```c
/**********************************************************************
 * Copyright 2026 Beijing Chenzhi Semiconductor Co., Ltd.
 * All rights reserved.
 * THIS IS UNPUBLISHED PROPRIETARY SOURCE CODE OF Beijing Chenzhi
 * Semiconductor Co., Ltd.
 * The copyright notice above does not evidence any actual or intended
 * publication of such source code.
 *
 * Subsystem:   IBCS
 * File:        ibcs.h
 * Author:      IBCS Team
 * Description: Public C ABI for IBCS cross-board communication.
 * History:     2026-12-23  T002  initial public interface.
 *              2026-12-23  V0.3  align names, types and style.
 *              2026-12-24  B07   add stream queue policy configuration.
 *              2026-12-24  B08   unify open and borrow data descriptors.
 *              2026-12-24  B09   add asynchronous RPC request handlers.
 **********************************************************************/
#ifndef IBCS_H
#define IBCS_H
#include <stddef.h>
#include <stdint.h>

#include "ibcs_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque channel handle owned by one application thread. */
typedef struct IBCS_CHANNEL_T IBCS_CHANNEL_T;

/* Channel roles used by ibcsOpen. */
typedef enum
{
    IBCS_RPC_CLIENT = 1,
    IBCS_RPC_SERVER = 2,
    IBCS_STREAM_TX = 3,
    IBCS_STREAM_RX = 4
} IBCS_ROLE_E;

/* Status codes returned by all public IBCS functions. */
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

/* Stream queue policies selected when opening a channel. */
typedef enum
{
    IBCS_QUEUE_POLICY_DEFAULT = 0,    /* Wait with timeout; no dropping. */
    IBCS_QUEUE_POLICY_DROP_OLDEST = 1 /* Fixed depth; drop oldest on full. */
} IBCS_QUEUE_POLICY_E;

/* Zero-initialize before assigning the required role and endpoint. */
typedef struct
{
    IBCS_ROLE_E role;                /* RPC client/server or Stream TX/RX. */
    const char *endpoint;            /* tcp://<IPv4>:<port>, copied on open. */
    IBCS_QUEUE_POLICY_E queuePolicy; /* Zero selects default behavior. */
    uint32_t queueDepth;             /* Only for Stream DROP_OLDEST: 1..1024. */
} IBCS_CONFIG_T;

/* Borrowed input, reusable after the operation returns. */
typedef struct
{
    const void *data; /* May be NULL only when len is zero. */
    uint32_t len;     /* Number of bytes to send. */
} IBCS_INPUT_T;

/* Caller-owned output, or library-owned reply in a server callback. */
typedef struct
{
    void *data;        /* May be NULL only when capacity is zero. */
    uint32_t capacity; /* Available bytes, unchanged across calls. */
    uint32_t len; /* Actual or required length; set by handler for replies. */
} IBCS_OUTPUT_T;

/* Borrow one complete frame and a writable reply until return. */
typedef IBCS_STATUS_E (*IBCS_REQUEST_HANDLER_T)(const IBCS_INPUT_T *request,
                                                IBCS_OUTPUT_T *reply,
                                                void *userData);

/*
 * Function Name:    ibcsSetRequestHandler
 * Input:            channel - idle RPC server; handler - required callback;
 *                   userData - optional context kept alive through close.
 * Output:           Stored registration, replaceable before start.
 * Returns:          OK, INVALID, STATE or NOMEM.
 * Description:      Set the handler without starting a worker.
 */
IBCS_STATUS_E ibcsSetRequestHandler(IBCS_CHANNEL_T *channel,
                                    IBCS_REQUEST_HANDLER_T handler,
                                    void *userData);

/*
 * Function Name:    ibcsStartServer
 * Input:            channel - registered RPC server.
 * Output:           One asynchronous worker on success.
 * Returns:          OK, INVALID, STATE, IO or NOMEM.
 * Description:      Dispatch serially. Fill only reply bytes and len,
 *                   return OK to send. Do not call back into this channel.
 *                   Failure stops dispatch and is reported at close.
 */
IBCS_STATUS_E ibcsStartServer(IBCS_CHANNEL_T *channel);

/*
 * Function Name:    ibcsOpen
 * Input:            config - required role, endpoint and queue options.
 * Output:           channelOut - empty slot populated only on success.
 * Returns:          OK, INVALID, IO or NOMEM.
 * Description:      Copy the endpoint and open a single-owner channel.
 */
IBCS_STATUS_E ibcsOpen(IBCS_CHANNEL_T **channelOut,
                       const IBCS_CONFIG_T *config);

/*
 * Function Name:    ibcsClose
 * Input:            channel - address of the owner slot.
 * Output:           channel - cleared after worker join and cleanup.
 * Returns:          OK, INVALID, IO or the first server error.
 * Description:      Wait for callbacks. Self-close returns STATE without
 * release.
 */
IBCS_STATUS_E ibcsClose(IBCS_CHANNEL_T **channel);

/*
 * All descriptors are required, even for empty messages. Supply disjoint
 * input and output storage. Zero timeout means an immediate attempt.
 * On TOO_SMALL, the message was consumed, data is untouched and len is
 * the required size. Never retry a command just to retrieve its reply.
 */

/*
 * Function Name:    ibcsCall
 * Input:            channel - client; request - bytes; timeoutMs - budget.
 * Output:           reply - caller storage and received or required length.
 * Returns:          OK or a communication status. No automatic replay.
 * Description:      Share one deadline across request and response.
 */
IBCS_STATUS_E ibcsCall(IBCS_CHANNEL_T *channel, const IBCS_INPUT_T *request,
                       IBCS_OUTPUT_T *reply, uint32_t timeoutMs);

/*
 * Function Name:    ibcsSend
 * Input:            channel - Stream TX; message - bytes; timeoutMs.
 * Output:           None. The input is reusable upon return.
 * Returns:          OK indicates local acceptance, not delivery.
 * Description:      Send a Stream observation. DROP_OLDEST never waits.
 */
IBCS_STATUS_E ibcsSend(IBCS_CHANNEL_T *channel, const IBCS_INPUT_T *message,
                       uint32_t timeoutMs);

/*
 * Function Name:    ibcsRecv
 * Input:            channel - Stream RX; timeoutMs - wait budget.
 * Output:           message - caller storage and actual or required length.
 * Returns:          OK or TOO_SMALL consumes a frame. TIMEOUT consumes none.
 * Description:      Receive a Stream observation.
 */
IBCS_STATUS_E ibcsRecv(IBCS_CHANNEL_T *channel, IBCS_OUTPUT_T *message,
                       uint32_t timeoutMs);

#ifdef __cplusplus
}
#endif
#endif
```

### 6.2　公开函数契约摘要

完整参数顺序、错误码与操作语义见接口 §3、§4；实现约束摘要：

| 函数 | 调用者、所有权与前置 | 成功含义 | 失败与状态副作用 |
|---|---|---|---|
| `ibcsOpen` | 空句柄槽地址和配置均非空。四角色之一，合法 TCP 端点。默认忽略深度，丢旧入新仅限 Stream 且深度 1 至 1024 | 复制端点并交付句柄，connect 异步进行。丢旧入新时先创建槽位与工作线程 | 非法参数返回 INVALID 且不改槽。IO 或 NOMEM 回滚资源 |
| `ibcsClose` | `channel` 为非空指针；无进行中的本句柄操作；其他线程不共享该句柄 | 释放本地句柄、socket、端点副本；`*channel = NULL`；健康句柄使用有限 LINGER，不等待对端确认 | 外层空指针 `INVALID`；`*channel == NULL` 返回 `OK`；可观察的清理错误返回 `IO` 但仍置空；不等价远端 STOP |
| `ibcsCall` | 仅 `RPC_CLIENT`；请求/应答缓冲区不重叠；两个描述符必填，输入长度或输出容量为正时对应数据地址非空 | 一次请求应答完成，交付完整应答字节与长度；业务成功/失败由应用解码 | `INVALID`/`STATE`/`LIMIT`/`TIMEOUT`/`TOO_SMALL`/`IO`/`PROTOCOL`/`NOMEM`；已提交后超时使句柄进入需重建，下次调用前新建 REQ socket；不自动重发；`TOO_SMALL` 已消费完整应答，输出区不变 |
| `ibcsSetRequestHandler` | 空闲 Server，函数非空 | 设置或替换回调 | INVALID、STATE、NOMEM |
| `ibcsStartServer` | 已注册 | 交给工作线程串行收答，Close 等待并返回首错 | INVALID、STATE、IO、NOMEM |
| `ibcsSend` | 仅 `STREAM_TX`；输入描述符必填，`len > 0` 时 `data` 非空；输入长度不超过 M | 默认模式 PUSH 成功表示本地接收提交。丢旧入新 Stream 发送成功表示进入本地固定队列（满时最旧被覆盖），不等待且忽略 `timeoutMs`，不保证写入 libzmq。返回后输入均可复用 | `INVALID`/`STATE`/`LIMIT` 不提交；默认 `STREAM_TX` 超时保持可发；丢旧入新模式工作线程致命错误在下一次操作返回并失效；`IO`/`NOMEM` 失效 |
| `ibcsRecv` | 仅 `STREAM_RX` 或 `RPC_SERVER` 待注册阶段；输出描述符必填；`capacity > 0` 时 `data` 非空；容量不足时整条消息已消费 | 默认模式消费传输层下一条完整单帧；丢旧入新 Stream 从本地固定队列按 FIFO 交付保留的最近 N 条之一并交付长度 | `INVALID`/`STATE`/`TIMEOUT`/`TOO_SMALL`/`PROTOCOL`/`IO`/`NOMEM`；丢旧入新队列为空时按 `timeoutMs` 等待，0 立即 `TIMEOUT`；`TOO_SMALL` 写所需长度、不改数据、不能重取 |

### 6.3　内部单元函数签名

B09 的服务入口由 M1 转发至 M2。setRequestHandler 与 startServer 沿用对应公开函数的参数与返回类型。inOwnCallback 检查当前线程的服务句柄身份。M2 的 stopServer 负责通知、join 及状态回收。M3 的 IBCS_SOCKET_T::runServer 接收 IBCS_SERVER_T 引用，返回首个服务错误或正常停止状态。实现与线程边界见 §5.10。

内部实现使用命名空间 `ibcs::internal`，内部头不安装。下列签名为单元间稳定接口；结构体成员布局、私有成员和实现细节属于内部实现，不构成公开 ABI。 各段仅展示签名，省略的标准头、内部类型声明及类的存储成员由对应内部头提供。`IBCS_CHANNEL_T` 始终引用 `ibcs.h` 在全局声明的同一类型。

**M4 端点（`src/endpoint.hpp`）**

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

**M5 预算（`src/deadline.hpp`）**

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

**M6 上下文（`src/context.hpp`）**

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

**M3 传输（`src/transport.hpp`）**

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
     * Create the configured socket for a drop-oldest STREAM role and hand
     * it to M8 together with an N-slot ring and worker thread. Only
     * STREAM_TX and STREAM_RX with 1 <= depth <= 1024 are accepted.
     * Returns OK and sets out on success, or INVALID/IO/NOMEM with empty
     * out.
     */
    static IBCS_STATUS_E openQueued(
        IBCS_ROLE_E role, const IBCS_ENDPOINT_T &endpoint, std::uint32_t depth,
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

**M2 通道（`src/channel.hpp`）**

```cpp
#include "ibcs.h"

namespace ibcs::internal
{
/*
 * Validate role, queue configuration and endpoint and create a
 * channel handle. The DEFAULT policy keeps the existing
 * path; DROP_OLDEST is accepted only for STREAM_TX/STREAM_RX with
 * 1 <= queueDepth <= 1024. Returns INVALID/IO/NOMEM on failure without
 * modifying out (caller passes empty).
 */
IBCS_STATUS_E openChannel(const IBCS_CONFIG_T &config,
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

**M7 配置（`src/config.hpp`）**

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
    IBCS_CONFIG_RCVHWM = static_cast<std::uint32_t>(IBCS_RCVHWM),
    IBCS_CONFIG_STREAM_QUEUE_MAX_DEPTH = 1024U
};

inline constexpr std::int32_t IBCS_CLOSE_LINGER_MS = 1000;

}  // namespace ibcs::internal
```

**M8 流队列（`src/stream_queue.hpp`）**

```cpp
#include <cstdint>
#include <memory>
#include <zmq.hpp>

#include "deadline.hpp"
#include "ibcs.h"

namespace ibcs::internal
{
/*
 * Fixed-depth FIFO ring of zmq::message_t slots. push() moves a message
 * into the newest slot and, when full, replaces the oldest slot in O(1)
 * without copying payload bytes.
 */
class IBCS_MESSAGE_RING_T
{
public:
    explicit IBCS_MESSAGE_RING_T(std::uint32_t depth);

    std::uint32_t capacity() const noexcept;
    std::uint32_t size() const noexcept;
    bool empty() const noexcept;

    /*
     * Swap message into the ring. If full, return true and transfer
     * the evicted message to the input object for disposal.
     */
    bool push(zmq::message_t &message) noexcept;

    /* Return the oldest slot for an attempted send, or NULL when empty. */
    zmq::message_t *head() noexcept;

    /* Remove the oldest slot after it was consumed or dropped. */
    void popHead() noexcept;

    /* Move the oldest message into out and remove it; false when empty. */
    bool pop(zmq::message_t &out) noexcept;
};

/*
 * Drop-oldest STREAM queue with one internal worker thread owning the
 * configured socket. Created only by IBCS_SOCKET_T::openQueued.
 */
class IBCS_STREAM_QUEUE_T
{
public:
    /*
     * Take ownership of a bound/connected STREAM socket, allocate depth
     * slots and start the worker thread. Returns OK or INVALID/IO/NOMEM
     * with out empty and the socket released on failure.
     */
    static IBCS_STATUS_E open(
        IBCS_ROLE_E role, std::uint32_t depth,
        std::unique_ptr<zmq::socket_t> socket,
        std::unique_ptr<IBCS_STREAM_QUEUE_T> &out) noexcept;

    /*
     * TX only: copy data once into a zmq::message_t and enqueue it,
     * dropping the oldest message when full. Never waits; deadline is
     * unused. Returns OK/STATE/IO/NOMEM.
     */
    IBCS_STATUS_E send(const void *data, std::uint32_t len,
                       const IBCS_DEADLINE_T &deadline) noexcept;

    /*
     * RX only: dequeue the oldest retained message FIFO within deadline,
     * copy into buffer once and write actualLen. Returns OK/TOO_SMALL/
     * TIMEOUT/STATE/IO/PROTOCOL/NOMEM.
     */
    IBCS_STATUS_E recv(void *buffer, std::uint32_t cap,
                       std::uint32_t &actualLen,
                       const IBCS_DEADLINE_T &deadline) noexcept;

    IBCS_STATUS_E closeNormal() noexcept;
    void closeFailure() noexcept;
    ~IBCS_STREAM_QUEUE_T() noexcept;

    IBCS_STREAM_QUEUE_T(const IBCS_STREAM_QUEUE_T &) = delete;
    IBCS_STREAM_QUEUE_T &operator=(const IBCS_STREAM_QUEUE_T &) = delete;
};

}  // namespace ibcs::internal
```

**M1 公开函数（`src/api.cpp`）**：实现 §6.1 的七个 `extern "C"` 签名；入口参数校验、输出长度槽清零、`IBCS_DEADLINE_T` 创建、调用 M2、仅对本层通用异常兜底，不允许任何异常离开 C ABI。

### 6.4　所有权与调用边界摘要

- 应用拥有输入/输出缓冲区与长度槽，操作返回后不再被库引用；输入在 `send` 返回 `OK` 后可立即复用。
- `ibcsOpen` 成功转移句柄所有权给调用方；`ibcsClose` 释放句柄与内部 socket；端点被复制到句柄内固定缓冲，不保留调用方字符串指针。
- M2 内部接口不获取调用方缓冲区所有权；`IBCS_SOCKET_T` 由所属句柄独占拥有；context 由进程共享且不转移所有权。
- 同一句柄从 open 到 close 仅由一个线程操作；不同句柄可被不同线程并行操作；见 §7。

## 7　资源生命周期设计（基线）

### 7.1　资源归属与释放

| 资源 | 归属 | 创建 | 释放 | 边界/备注 |
|---|---|---|---|---|
| libzmq context、I/O 与 reaper | 进程单例（M6） | 首次 `ibcsOpen` 的 socket 创建前线程安全惰性创建 | 永不显式释放；进程退出回收 | 首个 socket 触发 1 个 I/O 线程和 1 个 reaper；任何路径不调用 `zmq_ctx_term`；不使用 `context_t` 析构 |
| 句柄 全局 `::IBCS_CHANNEL_T`（`IBCS_CHANNEL_T`） | 调用方通过 `IBCS_CHANNEL_T*` 持有（M2） | `ibcsOpen` | `ibcsClose` 释放 | 单线程独占；打开失败不留下部分句柄 |
| 端点副本 | 句柄内固定缓冲（M4） | `ibcsOpen` 解析后复制 | 句柄释放 | 32 字节含终止符；不动态分配 |
| libzmq socket | 句柄独占（M3） | open 成功，或 `RPC_CLIENT` 超时后重建 | 正常关闭或故障关闭 | 每句柄一个；进程默认最多约 1023 个 socket（libzmq 默认） |
| 传输队列中的消息 | libzmq 管道 | 成功写入管道时 | 传输、丢弃或管道回收 | REP 成功未必写入。HWM 计完整消息，不等于进程内存上限 |
| 单次接收的 `zmq::message_t` | M3 临时对象 | 收到消息时由 libzmq 分配 | 该次接收结束 | 整帧消费；`TOO_SMALL` 时不复制到调用方；无持久存储 |
| 应用输入/输出缓冲 | 应用 | 应用自管 | 应用自管 | 操作期间有效，库不保留 |
| 流队列消息槽位（M8） | 句柄独占的 `std::vector<zmq::message_t>`，N 个槽位 | 打开丢旧入新 Stream 通道时预分配空槽位 | 句柄释放；槽位内消息随移动/覆盖/关闭释放 | 只保存消息所有权；满队列覆盖销毁最旧消息，不复制 payload |
| RPC 服务线程 | 每个启动后的 Server 一个 | 线程独占 REP，首次请求分配 M 字节回复区，回调借用请求 | 关闭时用私有管道通知并等待当前回调和应答结束 | 每通道增加线程栈及两个描述符，板上计量 |
| 流队列工作线程（M8） | 丢旧入新 Stream 句柄独占 | 打开成功时为每通道创建 1 个内部线程 | 关闭时置停止标志、唤醒并 join；线程函数返回后释放 | 默认模式与 RPC 不创建；socket 完全由该线程使用 |
| 队列中/已提交消息缓冲 | 槽位或 libzmq 消息所有权 | TX 入队一次；RX 从 libzmq 迁移 | 覆盖丢弃、交付复制后释放、libzmq 发送完成后释放 | 小消息使用 libzmq 内联存储；大消息每条一次消息缓冲分配；不设额外 payload 副本 |

首版没有磁盘持久化、配置存储或跨进程共享内存结构；全部状态位于进程内。

### 7.2　句柄生命周期基线

1. **打开**　校验、复制端点并分配临时句柄。M3 获取共享 context，创建 socket，按 §5.4 设置选项并 bind/connect。全部成功后才写入 `*out`。失败时清理临时所有者，合法空槽保持为空。已占用槽拒绝且原值不变。
2. **正常使用**：按角色进入初始阶段（`RPC_CLIENT` 就绪，`RPC_SERVER` 待注册，`STREAM_TX` 可发，`STREAM_RX` 可收）；操作遵守接口 §2 的角色和阶段约束；每次 `call`/`send`/`recv` 共享同一入口预算。
3. **请求端超时**：`RPC_CLIENT` 已提交请求后超时，旧 REQ socket 以 LINGER=0 销毁并丢弃本地未发队列，句柄进入“需重建”；下一次 `call` 先用相同端点和选项新建 REQ socket，再提交新请求；未提交即超时则保留现有阶段（新 REQ 尚未建立时仍需重建，已建立时保持就绪）。重建失败区分 `NOMEM` 与 `IO` 并使句柄失效（仅可关闭）。
4. **失效**：`PROTOCOL`、`IO`、`NOMEM`、重建失败或应答端回复发送超时使 socket 以 LINGER=0 故障关闭，句柄进入“失效”，仅保留 `ibcsClose` 可用。
5. **丢旧入新打开**　M2 校验配置（空/默认走原路径；丢旧入新仅 Stream 且 `1 <= N <= 1024`）。M3 按既有顺序创建并配置 socket、bind/connect，成功后把 socket 所有权交给 M8；M8 预分配 N 个槽位并启动工作线程。任一步失败回滚 socket、槽位与线程，输出槽保持空；坏配置返回 `INVALID`，分配失败 `NOMEM`，线程创建等失败 `IO`。
6. **关闭**　健康路径先请求 M8 停止并 join 工作线程（TX 丢弃环中未提交消息），再把 LINGER 从 0 改为内部有限值（提案 1000 ms）并关闭 socket；若设置失败，保留原来的 0，仍关闭并返回 `IO`。故障和回滚路径直接置停止、join 并以零 LINGER 关闭，保留原操作错误。M3 仅由拥有者调用一次 cppzmq close，M2 销毁句柄并置空槽，不等对端确认，不停止远端算法。
7. **工作线程故障**　M8 工作线程遇致命错误时在互斥量下记录首个状态并唤醒等待者，线程退出；下一次 `send`/`recv` 返回该状态，M2 走既有失效路径调用 `closeFailure` 回收线程与 socket，句柄仅可关闭。关闭时仍未报告的错误不覆盖调用方先前错误。
8. **可观察边界**　cppzmq v4.10.0 的 `socket_t::close()` 返回 void，见 `refs/cppzmq/zmq.hpp:2219–2234`。有效 socket 的原生路径返回 0 并转交 reaper（`refs/libzmq/src/zmq.cpp:241–248`）。不承诺捕获底层断言或事后回收错误，不手工关闭 cppzmq 持有的裸句柄。


### 7.3　并发基线

- 句柄从 ibcsOpen 成功返回至 `ibcsClose` 期间由单一业务线程独占；库不检测跨线程并发误用（接口 §2 已声明调用方责任）。
- 不同业务线程可同时打开/使用/关闭各自句柄；`ibcsClose` 一个句柄不释放共享 context，也不影响其他句柄。
- 首次并发打开通道时由函数局部静态初始化保证只创建一个 context；后续热路径不持全局管理锁。
- RPC Server 独占线程执行回调。客户端与默认 Stream 由调用线程等待收发，丢旧入新路径由 M8 工作线程轮询 socket。首次创建 socket 时 libzmq 启动默认 1 个 I/O 线程和独立 reaper，随共享 context 存续（05 §2）。
- 停止阻塞循环由应用设置本地退出标志，所属线程在有限等待后自行关闭；禁止跨线程直接销毁正在使用的句柄。
- 丢旧入新 Stream 通道：应用线程独占句柄并访问 M8 的消息环/错误状态（内部互斥量与条件变量保护）；每个启用端的工作线程独占 socket 收发。TX 工作线程在锁内检查停止标志、读取队头并尝试非阻塞发送，在锁外等待可写；RX 工作线程接收后在锁内把消息移入槽位并唤醒应用，应用出队后解锁再复制到调用方缓冲区。工作线程不触碰句柄阶段字段，关闭由拥有者先停线程再释放资源。

## 8　配置设计

### 8.1　公开配置宏（接口 §6）

`include/ibcs_config.h` 内容严格采用[接口 §6](2026-12-22-ibcs-03-interface-design.md) 的样稿定义，不增删宏；下表是消费映射（初值仅供开发验证，不是产品指标，最终由板端预算和 V-21 确定）。B07 的 Stream 队列策略与深度不新增宏，由打开通道时的公开配置结构传入，每通道独立：

| 宏 | 初值 | 合法性校验 | 库内消费者 | 应用侧使用 |
|---|---|---|---|---|
| `IBCS_MAX_MESSAGE_BYTES` | `(4U * 1024U * 1024U)` | 38 至 2147483647（当前握手） | `config.hpp`、M2 本地长度检查、M3 `ZMQ_MAXMSGSIZE` | 构造输入/输出缓冲的上限参考；双端须约定一致 |
| `IBCS_SNDHWM` | `4` | 1 至 2147483646，禁止 0 无限 | M3 设置 `ZMQ_SNDHWM` | 与对端容量规划核对 |
| `IBCS_RCVHWM` | `4` | 1 至 2147483646，禁止 0 无限 | M3 设置 `ZMQ_RCVHWM` | 同上 |
| `IBCS_DEFAULT_TIMEOUT_MS` | `1000U` | 0 至 4294967295 | 自动应答发送预算，不替换显式 `timeoutMs` | 应用作为显式超时实参的默认值；传 0 仍立即尝试 |
| `IBCS_RESULT_PREFER_LATEST` | `1` | 0 或 1 | 不读取、不丢帧 | 应用 `RESULT` 消费循环策略；0 为顺序处理，库始终返回下一条完整消息 |

### 8.2　覆盖、传播与一致性

- **统一构建入口**：通过 §3.4 的 CMake 缓存变量覆盖宏；同一构建树内库与消费方通过 §3.4 同源编译定义取得相同值。也可按 R-28 在首次包含 `ibcs.h` 前预定义宏，但所有相关编译单元与预编译库必须使用相同值；只改应用宏不会改变已构建库的内部上限。
- **合法域**　以 03 §6 的预处理和 C11/C++17 常量断言双重检查。固定版本 NULL 握手中最大默认 READY 正文为 REQ 的 38 字节，故 M 至少为 38。32 位 int 下 HWM 上界取 `INT_MAX - 1`，避免低水位计算加一溢出（05 §3.2、§6）。这两项均为当前实现约束。V-21 对照 §9.3 记录实际值。
- **两端一致**：两端构建须核对有效宏清单、载荷上限和版本，禁止假定在线协商；宏不进入线协议（R-28、R-29）。预编译库与不同宏的应用混用不在支持范围，应由部署记录核对。
- **无通用运行时 QoS 配置**：宏只控制编译期默认值与容量；`IBCS_RESULT_PREFER_LATEST` 是应用消费策略，默认模式库的 `recv` 始终返回下一条完整消息，不遍历或丢弃未知载荷（架构 §3.3、R-18）。B07 只增加打开通道时的 Stream 队列策略与深度配置（`ibcsOpen`），运行中不可更改，不提供其他运行时 QoS 对象。

### 8.3　内部常量（非公开配置）

| 常量 | 取值 | 所属单元 | 原因 | 变更条件 |
|---|---|---|---|---|
| `IBCS_ENDPOINT_MAX_LEN` | 32 字节（含终止符；最长合法文本 27 字符） | M4 | 固定上限保证端点无界拷贝/越界可避免（DR-07） | 修改须更新端点契约与 V-12/V-18 |
| `IBCS_CLOSE_LINGER_MS` | 1000 ms | M7 定义，M3/M8 使用 | 给正常关闭一个有限后台保留上限，避免 libzmq 默认无限 LINGER（DR-05）；故障路径恒为 0 | 本稿提案；板端实测后可调整常量，不新增公开宏 |
| context 线程数 | 沿用默认 1 | M6 | 无独立常量或 setter，reaper 另计 | 更换版本须核对默认值与线程清单 |
| 等待分片上限 | `INT_MAX` ms | M3/M5 | 限制单次等待，适配 int 毫秒和 poll 后端；按同一截止点循环 | 由平台 ABI 决定 |
| `IBCS_CONFIG_STREAM_QUEUE_MAX_DEPTH` | 1024 槽位 | M7/M2/M8 | 约束运行时 N 与每通道队列控制元数据上限；非法深度返回 `INVALID` | 板端内存与业务深度确认后可调整，不新增公开宏 |
| `IBCS_STREAM_POLL_SLICE_MS` | 5 ms | M8 | 丢旧入新工作线程在无数据/不可写时等待 poll 的分片；限定关闭与停止响应延迟并检查停止标志，非性能指标 | 关闭时延与 CPU 占用实测后可调整 |

内部常量不进入 `ibcs_config.h`，不新增公开配置；调整内部常量须同步本文对应单元与相关验证项。

## 9　测试工程

### 9.1　原则与分工

- **主机测试**　所有用例开发、构建与模拟运行均在当前 Windows 主机 WSL2 `Ubuntu-22.04` 内完成。原生模拟的两端程序为单机独立进程，通过本地 IP 走 `IBCS → cppzmq → libzmq → TCP`。板端程序同样在此交叉构建，真实双板运行单独留证。
- **双板场景测试**：在真实主控 + TPU 卡、PCIe 虚拟网卡上运行，使用真实 libibcs/cppzmq/libzmq/TCP；算法和传感器输入可按 U11 Q2 / DQ-3 模拟，但业务流程和数据量级须匹配；V-04 至 V-07 全部通过且证据有效才允许 V-19 通过（R-25）。
- **第三方使用边界**：公开消费路径测试只包含 `ibcs.h`（及 `ibcs_config.h`）并链接 `ibcs`，不引用内部头；内部单元测试可链接 `ibcs_core`。测试对端和故障 shim 仅存在于测试构建，不安装、不链接进产品。
- **确定性**　用例选回环 `127.0.0.1` 或运行时取得的 WSL 本地网卡 IPv4，由辅助程序分配空闲端口并传给两个角色。不得固化网卡快照或固定端口。绑定竞争时有界重选。故障注入有截止点，耗时敏感用例串行并记录环境。
- **验收边界**：主机测试通过只代表对应范围验证结果，不能替代 V-19 双板门禁。

### 9.2　测试层次、工具与目录

| 层次 | 位置 | 主要工具/目标 | 覆盖内容 | 主要 V |
|---|---|---|---|---|
| 构建与静态检查 | 主机 | CMake 配置/构建、C/C++ 编译检查、`nm`/`readelf`/`ldd`、源码依赖扫描 | 公开头 C 兼容、七符号导出、版本/链接、配置矩阵、cppzmq 使用范围 | 支撑 V-03、V-17、V-18、V-21 |
| 单元测试 | 主机 | `ibcs_unit_tests`（GTest，链接 `ibcs_core`） | 端点语法、预算算术、配置常量、错误映射纯函数、M8 消息环 O(1) 覆盖与 FIFO | 支撑 V-09、V-10、V-12、V-21、V-25 |
| 契约测试 | 主机 | `ibcs_contract_tests`（GTest/C，链接 `ibcs` 与公开头） | 七个入口的参数、角色/阶段、容量边界、超时/重建、配置覆盖、ABI 编译链接、流队列配置与丢旧入新语义 | V-09、V-10、V-12、V-17、V-21、V-24、V-26 |
| 集成测试 | WSL 本地 IP 真实 TCP 栈 | `ibcs_integration_tests` + `ibcs_peer` + `ibcs_fault_shim` | 多线程隔离、关闭重开、迟到应答、离线/重启、多帧/超大入站、慢消费、透明传输、丢旧入新工作线程与性能对照 | V-03、V-08、V-09、V-10、V-11、V-20、V-22、V-24、V-25 |
| 场景测试 | WSL 两进程预验证，主控 + TPU 卡实测 | `ibcs_scenario_host` / `ibcs_scenario_card`（仅公开头） | S01–S08、四场景门禁、慢消费双配置、空观测、重启恢复 | V-02、V-03、V-04 至 V-07、V-11、V-13、V-14、V-17、V-18、V-19、V-23 辅助 |
| 文档检查 | 主机 | `./scripts/verify.sh` 调用 `check.py`，人工复核另记 | 入口、元数据、职责边界、引用与矩阵。人工核对输入语义及相对链接 | V-16 的结构部分，V-15 单独人工复核 |

测试目录布局见 §3.2。工具约定：

- **GoogleTest v1.14.0 + CTest**：主机单元/契约/集成测试；不链接进产品，目标板场景程序不依赖 GTest。
- **独立测试对端 `ibcs_peer`**：测试程序直接使用 cppzmq（仅测试代码允许），支持回显、延迟、乱序/不匹配、多帧、超大帧、抓取原始字节等模式，用于 V-10、V-22 和协议异常注入。
- **故障注入**　仅 WSL 测试进程用 `LD_PRELOAD` 加载 `ibcs_fault_shim`。记录进程、目标线程、操作阶段、符号、调用序号、命中次数和 errno。限定目标句柄或重建时点，避免首次 open 或并发 CTRL 消耗注入。M3 的固定重载对应 `zmq_send` 与 `zmq_msg_recv`。分别让 `zmq_poll` 中断一次、重建的 `zmq_socket` 返回 ENOMEM 或 EFAULT、正常关闭的 `zmq_setsockopt` 失败。REP 超时可对零预算回复注入一次 EAGAIN。未命中或误命中不能判通过。
- **S03/S06 时序**　在独立 WSL 故障用例中用测试夹具控制两个 TCP 连接。首连接完成握手后暂存 A 的请求字节，保留面向服务端的连接。A 本地超时后允许新连接上的 B 先到达并完成，再释放 A。另测服务端已收到 A 后延迟应答。分别记录提交、到达、执行、回复及重建顺序，确认 B 未收到 A 的回复。夹具只用于故障实验，不能计作 V-18 或 V-19 的真实直连证据。
- **双板场景程序**：只包含公开头并链接 `ibcs`；实现测试专用的业务编码（定长字段、显式长度、统一字节序，承载 `op`、`instance`、`run`、`source`、`seq`、业务状态和载荷）；该编码属于测试夹具，不进入 IBCS 接口或线协议（R-29）。

### 9.3　验证映射摘要

| 验证 | 主机层 | 双板层 | 备注 |
|---|---|---|---|
| V-01、V-02、V-23 | 四业务删除评审，S01 采集反例 | 进程、网卡和路由实查，采集证据另评 | R-30 候选，V-23 待评审 |
| V-03、V-17、V-18 | 两种载荷复用同一库。安装后独立 C11 与 C++17 消费方分别链接七个入口并走 S01–S04 及默认配置打开 | 两端头、导出、实际库、调用路径、RPC 与流的 PCIe 路由证据 | 只检查头文件不足以验收 |
| V-08、V-09、V-12、V-20 | 独占与并发开关、快速重绑、关闭失败、分片预算、中断、离线、迟到、重建错误和七项取舍 | 按场景复核恢复及其他通道可用性 | 分开记录 PUSH 入队、REP 本地完成、业务拒绝与已执行未回包 |
| V-10、V-21、V-22 | 配置矩阵、容量哨兵、透明传输、多帧与入站越界 | 板端测量内存、背压和恢复，用于产品定值 | 主机边界验证不提供板端容量预算 |
| V-24、V-25、V-26 | 公开配置校验与兼容、消息环 N=1/N>1 覆盖语义、真实 TCP 下 TX/RX 队列行为、工作线程关闭与异步错误、对照基准 | 板端复核队列深度、线程资源与吞吐/时延分布 | 基准只比较相对开销并记录数值，不虚构产品门槛 |
| V-11、V-13、V-14 | 旧实例同批次号、两种消费策略、成功空观测与失败 | S08 记录重启、发现、恢复三时刻。发现后排除旧实例，核验新实例、批次和状态。S07 记录缺口、时延和内存 | 应用决定恢复采信，不自动重放。无目标使用新序号 |
| V-04 至 V-07、V-19 | 仅调试与预验证 | 同一候选版本逐项保留双端事件、业务量级依据、目标区间和实测分布 | 仅四项全部实测通过且证据有效时门禁才通过 |

**边界样例**　V-21 分别经 CMake 覆盖及首次包含前预定义测试。对照默认版与覆盖版，用 37/38/2147483647/2147483648 检查 M，用 0、1、2147483646、2147483647 分别检查两方向 HWM。另测 `2 & 1` 用作 HWM、未定义标识符、超时越界及策略 2 均拒绝，合法表达式和显式 0 按宏的合法域保留。极值仅作编译检查。用 M=38 复核两种模式握手及零长、M、M+1，超 M 入站由上限更大的测试对端注入。完整多帧优先判协议错误，未完成分段按预算处理。V-26 对空配置、默认策略（含非零深度忽略）、丢旧入新 N=0/1/1024/1025、未知策略、RPC 角色组合与占用槽逐项核对 INVALID/OK 及输出槽后置条件。

### 9.4　证据与验证入口

- **证据目录提案**：`evidence/<V-id>/<YYYY-MM-DD>-<候选版本>/`，包含 `environment.txt`（双端 CPU/系统/工具链/依赖版本、`ip -4 addr` 与路由）、构建日志、双端事件 CSV/JSON、`summary.md`（输入、预期、实际、注入点、结论）。只有实际执行并保存证据后才更新 [验证清单](../../requirements/03-verification.md) 的状态与路径，不覆盖旧证据。
- **验证入口**　`./scripts/verify.sh` 执行 [testing.md](../../testing.md) 所列文档与静态检查、WSL 主机构建和 CTest，分别运行默认配置、最小限额和顺序策略测试。该入口不遍历全部 Markdown 链接。验证逻辑变动时运行 `--self-test`。双板测试与 V-19 独立执行和报告。
- 场景测试的负载参数（单次输入/输出最大字节、结果频率、最长消费暂停、允许帧龄、控制响应预算）由业务提供或由双板测量记录，不在本文虚构门槛。

### 9.5　B07 主机测试的判定范围

- T103 用非内联消息的缓冲地址核对交换，重复使用非空输出后检查空槽。仅在 WSL 主机单测链接时包装标量 `operator new`，按线程、按槽数组尺寸触发一次分配失败，核对 `NOMEM`、空输出与原环境可重新打开。
- T105 在未接入对端时用同一输入缓冲连续发送 1–10，修改原配置后以不同深度打开 RX，验证返回 8、9、10 且读空超时。T106 检查异步协议错误和关闭。RX 暂停用例的等待仅为测试安排，不能推导通信时延上界。
- T107 在无对端时比较 32 B、4096 B 的 TX 调用耗时。队列路径返回本地 `OK`，朴素路径复制到 `std::deque` 后尝试零预算发送并返回 `TIMEOUT`。记录比值只说明该背压场景的调用成本，无法据此证明联网吞吐、后台线程成本或双板端到端性能。

## 10　设计约束、风险与待确认

### 10.1　待板端验证与待业务确认

| 项目 | 当前处理 | 确认方式 |
|---|---|---|
| BSP 工具链与系统库 | WSL 构建主机使用 GCC ≥ 9、CMake ≥ 3.16，目标镜像只需匹配的运行时及共享库。BSP 兼容性待实测 | V-02、V-18 环境记录；不兼容时按设计变更流程调整 |
| M、`IBCS_SNDHWM`、`IBCS_RCVHWM`、默认超时 | 沿用接口 §6 样稿初值，仅开发验证 | 业务给量级 + 双板 V-10/V-13/V-19 实测 |
| 关闭 LINGER | 内部提案 1000 ms | DR-05 要求的实现确定值；板端资源测试后复核 |
| 端点缓冲上限 | 内部提案 32 字节（含终止符） | 代码评审 + V-12/V-18 |
| 帧龄、内存峰值、控制时延、消费暂停容忍 | 不设数值门槛 | 双板测量记录；业务确认允许值 |
| 流队列最大深度 1024、poll 分片 5 ms 与单通道工作线程栈 | 内部基线/提案，非产品指标 | 代码评审 + 主机测试；板端内存与线程资源实测后校准 |

### 10.2　风险与已知限制

- HWM 按消息数而非字节计，进程实际内存还包含 TCP 缓冲、分配器、在途副本；在实测前不承诺硬内存上限（架构 §4、R-14）。
- LINGER 的计时从后台 session 处理终止时开始。正常关闭不保证从 API 返回起 1000 ms 内回收、立即重绑或对端收到尾条消息。故障关闭丢弃本地未发队列，无法撤回在途请求。
- 入站超 M 帧被丢弃并断连，不交付部分数据。独立越界用例只发送该帧，预期 `TIMEOUT` 或 `IO`。若期间重连并收到合法后续消息，不能据此推断从未发生越界。
- 可信对端须遵守单帧约定。完整多帧消息可读时检查首段 `more()`，优先于容量检查，返回 `PROTOCOL`、不复制并使句柄失效。只有首段而未结束时可能先 `TIMEOUT`。逐帧 M 和按完整消息计的 HWM 不能限制任意未完成多帧的累计内存。
- 不提供自建心跳或空闲失联期限；算法停滞与空闲不可由库区分，应用通过业务查询核验（架构 §3.1）。
- `ZMQ_MAX_SOCKETS` 使用 libzmq 默认值（约 1023）；极多通道场景不在首版假设内。
- 动态链接 `libzmq.so.5` 与 C++ 运行时要求目标镜像部署正确；静态链接或不同工具链方案未纳入当前基线，需另行评审。
- 丢旧入新 Stream 通道每通道增加 1 个工作线程；默认线程栈与线程数随通道数增长，需在板端实测线程资源。队列 N 槽位元数据在打开时预分配，消息内存随实际消息分配，最坏 N 条大消息接近 N×M 加上 libzmq/TCP 积压，不承诺硬内存上限。
- 丢旧入新仅保证本地 IBCS 队列最近 N 条；已进入 libzmq 传输队列或 TCP 在途的旧消息可能先到达，再由 RX 队列覆盖。TX 返回 `OK` 不代表已写入 libzmq 或远端收到；关闭丢弃本地队列消息且不保证排空。
- 丢旧入新工作线程的致命错误异步发生，在下一次应用操作返回并失效；若应用不再操作直到关闭，错误可能不由 API 返回。关闭丢弃环中消息；需要交付确认或排空的业务不适用该模式。

## 11　追溯与删除评审

### 11.1　需求追溯摘要

| 依据 | 本文落点 |
|---|---|
| R-23、R-26、R-33、V-17、V-26（七个 C 导出符号） | §3.2、§3.3、§6.1、§6.2 |
| R-24、V-18（技术栈） | §2.2、§3.3、§4 |
| R-04、V-02、DR-07（端点与环境） | §5.5、§8.3 |
| R-28、V-21、R-17（配置与无运行时 QoS） | §3.4、§5.8、§8 |
| R-13、V-09、DR-02/03/04/08 | §5.3、§5.6、§6.3、§7.2 |
| R-14、V-10、DR-05/06 | §2.1、§5.4、§7、§8.3 |
| R-15、V-11（重启恢复） | §5.3、§7.2 的通道恢复与 §9.3、04 S08 的应用隔离 |
| R-06、R-12、R-16、R-17、V-08、V-12 | §2.1、§5.3、§5.7、§7.3 |
| R-18、R-19、V-13、V-14 | §8.1、§9 |
| R-27、R-29、V-20、V-22 | §2.1、§5.4、§6.2 |
| R-25、V-19 | §9.1、§9.3、§9.4 |
| R-01 至 R-03、V-01（精简与删除评审） | §11.2 |
| R-31、R-32、R-33（Stream 队列增强） | §2.1、§2.2、§2.3、§5.3、§5.4、§5.9、§6.1、§6.2、§6.3、§7、§8.3、§9.2、§9.3、§11.2、§12 |

### 11.2　删除评审（本稿新增内部项）

| 项 | 删除后的影响 | 结论 |
|---|---|---|
| M1 与 M2 | 缺少 ABI 保护会暴露异常。缺少角色阶段校验可能重复收请求、串用失效句柄 | 两项职责保留，独立文件便于隔离公开边界 |
| M3 与 M6 | 缺少传输适配易绕开 cppzmq。逐句柄终止共享 context 会影响并发通道 | 保留适配和进程常驻 context，关闭仅处理本句柄 |
| M4 与 M5 | 缺少端点校验可能误连。分段重置预算可能使 call 等待超出预算 | 可并入 M2，独立纯逻辑便于 V-12、V-09 边界复核 |
| M7 | 删除公开配置头破坏 R-28。去掉内部视图仍可显式转换宏 | 保留配置头，内部视图仅集中三项类型转换 |
| 静态 core | 合并仍可限导出，但内部单测不能直接链接隐藏定义，需重复编译内部单元 | 共用一个 PIC 核心供单测和共享库使用，不安装 core |
| 端点缓冲 | 无界复制有越界风险。规范端点含 NUL 只需 28 字节 | 32 字节为内部提案，可缩至 28 |
| LINGER | 去掉有限策略可能回到无限等待，始终为零则失去正常关闭的排空窗口 | 保留故障 0 和健康有限值，1000 ms 仅供板测 |
| 显式设置 I/O 线程数 | 删除后固定版本默认仍为 1 | 使用默认构造，移除重复常量与 setter |
| GTest 与 CTest | 手写断言也能测试，但需另行组织用例筛选和结果汇总 | 沿用推荐工具，仅用于主机测试 |
| 独立 peer | 两端都用 IBCS 难以发现成对添加又剥离的私有头 | V-22 独立核对 RPC 双向与流单向原始字节 |
| 故障 shim 与时序夹具 | 真实断连不能稳定制造重建分配失败、REP 发送超时或 A 晚于 B 到达 | 仅用于 V-09、V-20 受控注入，记录命中 |
| 场景程序 | 单次收发不能提供四条独立业务及负载证据 | 两端共用业务夹具，V-19 只采信真实双板 |
| 库内日志模块 | 返回码可报告通信失败，不能还原全部底层细节。尚无必须在库内定位的已确认业务 | §5.10 采用应用留证，不额外增加公开 API。R-23 本身不排除内部日志 |
| M8 消息环与流队列 | 删除后无法满足任意 N 的丢旧入新；改用应用层队列违背“对应用透明”（R-31） | 保留固定 N 槽位循环缓冲，入队/覆盖 O(1) 移动 |
| 丢旧入新工作线程 | 删除后 TX 队列在应用停止发送后不排空，RX 无法在应用暂停消费时阻止旧消息滞留，R-31 不可满足 | 仅丢旧入新 Stream 通道每通道一个内部线程；默认模式/RPC 不创建 |
| `IBCS_CONFIG_T` 队列字段 | 删除后无法按通道选择模式和深度 | 复用唯一打开操作，不增加通用 QoS API |
| 流队列深度上限 1024 | 删除上限后任意 N 可导致槽位预分配溢出或异常大内存；上限过小会限制业务 | 内部常量校验，非法值 INVALID；板端业务确认后可调整 |

**四条路径**　S01、S03、S04 使用主控 call 和卡端请求回调和自动应答，分别承载定位、控制与二进制输入。S02 使用卡端 send、主控 recv。各路径独立 open/close 支持 S05 动态重开。删除 call 将分散单预算与迟答隔离职责，删除独立收发会阻断服务端处理和连续推送。七个公开入口已能表达四条业务。

<a id="code-guide"></a>

## 12　代码分层与设计模式

[用户输入](../../requirements/01-input.md) IN-12、IN-13、IN-17、IN-18 要求算法解耦、按任务开关通道、由应用分发结果。IN-29、IN-30、IN-32 至 IN-35 固定七函数、通信栈与职责边界。B07 以 IN-48 至 IN-50 引入队列选项与 M8，B08 合并打开入口。以下按 §5 八个单元说明分工。分层和模式属于 D01 实现指导，沿用[唯一编码规范](../../coding-standard.md)和 §11.2 的精简取舍，仅丢旧入新通道需要 M8 工作线程。

### 12.1　按变化原因划分代码

库内主调用链为 **M1 公开入口 → M2 通道控制 → M3 传输适配**。应用决定要完成什么任务，M2 决定当前句柄允许什么操作，M3 负责如何收发字节。M4 至 M7 按 §2.2 供各层直接使用，无需逐层转发。

| 变化来源 | 代码位置 | 依赖与边界 |
|---|---|---|
| 任务、批次、业务字段或消费策略变化 | 库外主控与卡端应用 | 选择角色、端点与超时，编码业务载荷，核验实例和批次，决定是否重试及向谁分发。仅使用公开头，不访问句柄内部 |
| C 调用约定与参数保护 | M1 · `src/api.cpp` | 检查指针和长度槽，为每次 `call/send/recv` 建立一次 M5 预算，调用 M2，向 C 调用方交付状态和输出。不得跳过 M2 直接操作 socket |
| 角色、阶段或恢复规则变化 | M2 · `src/channel.cpp` | 打开时调用 M4 解析并保存端点。操作前检查角色、阶段和 M7 长度上限，操作后依据 M3 的结果及请求是否已提交更新阶段。只在这里决定保留、重建或失效 |
| socket 选项、轮询或帧处理变化 | M3 · `src/transport.cpp` | 从 M6 取得 context，按 M7 配置 socket，读取 M4 端点，按 M5 剩余时间等待。将底层错误映射为 §5.4 的状态，不解析任务字段 |
| Stream 队列槽位与后台收发变化 | M8 · `src/stream_queue.cpp` | 只处理固定槽位环、`zmq::message_t` 所有权移动、互斥/条件变量与工作线程；角色/阶段与配置校验留在 M1/M2，不解析业务字段 |
| 打开配置策略校验变化 | M2 · `src/channel.cpp` | 校验 `queuePolicy`、Stream 角色限制与 `1 <= N <= 1024`，默认策略忽略深度并委托 M3 默认打开；丢旧入新委托 `openQueued` |

**头文件边界**　公开头 `ibcs.h` 只前置声明句柄并提供 C 契约，`ibcs_config.h` 提供编译期配置。全局 `struct IBCS_CHANNEL_T` 的完整定义留在 M2，M1 只传递指针。M3 的 `transport.hpp` 向 M2 提供 §6.3 的 `IBCS_SOCKET_T` 接口，签名不出现 `zmq::` 类型。M4、M5、M7 不反向包含通道或传输头。M6 只提供共享 context，不持有句柄、socket 或当前请求。

### 12.2　模式的用法与取舍

| 模式或惯用法 | 在本库中的写法 | 解决的问题与限制 |
|---|---|---|
| 外观模式（Facade）与不透明句柄 | M1 将七个入口委托给 M2，统一打开配置传给 `openChannel`。内部对象布局和异常处理留在库内 | C 调用方无需知道 C++ 类型。导出七个 V3 函数，内部辅助函数隐藏（V-17、V-26） |
| 显式有限状态机 | M2 用角色、阶段枚举和穷尽分支表达[接口 §2](2026-12-22-ibcs-03-interface-design.md)的转换。非法顺序在访问 M3 前返回 `STATE` | 例如 RPC_SERVER 拒绝直接收发及重复启动。四个角色共用守卫和清理逻辑，无需为每个状态派生类（V-12） |
| 适配器（Adapter）与静态工厂 | M3 用具体类 `IBCS_SOCKET_T` 封装 cppzmq。首次打开和超时重建共用 `IBCS_SOCKET_T::open`，按 §5.4 的同一顺序设置选项并绑定或连接 | 防止重建遗漏 `immediate` 或资源上限。传输栈已固定，无需抽象后端、注册表或运行时选择器（V-09、V-18） |
| RAII 与独占所有权 | 构造期间由局部所有者托管资源，全部成功后才移交。M2 用 `std::unique_ptr<IBCS_SOCKET_T>` 独占传输对象，正常关闭显式取得 `closeNormal` 结果，析构仅清理仍持有的资源 | 创建中途失败不泄漏，也不交付半成品。正常关闭可报告 `IO`，故障清理保留首个错误，避免二次关闭（§7.1、§7.2） |
| 共享资源的惰性初始化 | M6 用线程安全的 `getContext()` 返回进程内稳定引用。不同句柄共享 context，各自独占 socket，单个句柄由一个业务线程从打开持有到关闭 | 关闭一个通道不终止其他通道，不设置全局当前句柄或全局收发锁（§5.7、V-08） |
| 固定槽位环与所有权移动 | M8 用 `IBCS_MESSAGE_RING_T` 保存 `zmq::message_t`，满时移动覆盖最旧槽位；工作线程用移动把消息提交给 libzmq 或从 libzmq 迁入 | 避免 payload 拷贝与每次重排，固定 N 内存元数据；仍在应用边界复制一次（§5.9、V-24、V-25） |

按 IN-23 至 IN-25，模式只用于解释已有职责。若直接调用已满足四条业务、七个公开入口的契约和 §9 的验证需要，优先使用直接调用。故障注入留在测试进程，无需给产品接口增加测试开关。

### 12.3　跨层处理示例

下列例子沿用[关键场景](2026-12-22-ibcs-04-scenarios-design.md)的编号，区分传输结果、句柄状态与业务结论。

**S03 / S06 · 请求 A 超时，随后发起 B（IN-40 至 IN-42，V-09、V-20）**

1. M1 为 A 创建一个 `IBCS_DEADLINE_T`。M2 将同一个截止点传给 M3 的发送与接收，轮询中断也不重置预算。
2. M2 以 M3 发送成功为提交分界。未提交即超时，按 §7.2 保留现有阶段。已提交后等待回复超时，故障关闭旧 REQ，标记需重建。两条路径均向应用返回 `TIMEOUT`。
3. B 有独立预算。若需重建，M2 先调用 `IBCS_SOCKET_T::open`，重建时间计入 B 的预算。重建失败时返回 `NOMEM` 或 `IO`，句柄仅可关闭。库不重发 A。
4. 若 A 为启动命令，应用把执行结果记为未知。即使 B 是一次返回空闲的 QUERY，也不能排除 A 迟到执行。应用在结果未决期间阻止冲突操作。

**S04 · 接收容量不足（IN-45，V-10、V-12）**　M3 收到完整帧后先检查 `more()`，多帧按 `PROTOCOL` 处理。合法单帧超过调用方容量时，M3 消费整条并报告所需长度，M1 向调用方返回 `TOO_SMALL` 和该长度，数据区保持原样。M2 根据消费发生的位置推进阶段。

| 消费位置 | 返回后允许的操作 |
|---|---|
| 卡端 `RPC_SERVER` 收到请求 | 回调借用完整帧，业务容量不足时按协议回复拒绝，致命错误停止通道 |
| 主控 `RPC_CLIENT` 收到回复 | 本轮应答已结束，可以发起新调用，不能扩大缓冲区重取旧回复 |
| `STREAM_RX` 收到流消息（同一规则适用于 S02） | 仍可接收，下一次读取后续消息 |

**S02 / S07 · 结果积压（IN-38、IN-39、IN-44，V-13、V-14、V-21）**　默认模式库的 `recv` 每次取一条完整消息。应用按 `IBCS_RESULT_PREFER_LATEST` 选择顺序处理或在有限预算内择新。只有可替代观测参与择新，完成新推理产生的有效空结果也能替换旧目标。控制命令不参与该策略。调整帧龄或批次判定只改应用，调整队列上限走 M7 配置和 M3 选项设置；需要库内固定 N 丢旧入新时按 S09 在打开 Stream 通道时选择 R-33 策略。

**S09 · Stream 丢旧入新（IN-48 至 IN-50，V-24 至 V-26）**　M1 将配置传给 M2；M2 校验策略、角色与深度后让 M3 创建 socket，并把 socket 交给 M8。TX 应用调用复制一次数据到消息对象后入环，满时 M8 移动覆盖最旧槽位；工作线程在 socket 可写时以移动提交队头。RX 工作线程从 libzmq 迁入消息，满时覆盖最旧；应用调用按单一预算从环中 FIFO 取出并在解锁后复制到调用方缓冲区。默认 Stream 与 RPC 不使用 M8 队列，Server 的分发线程按 §5.10 独立管理。关闭先停线程再关闭 socket。
