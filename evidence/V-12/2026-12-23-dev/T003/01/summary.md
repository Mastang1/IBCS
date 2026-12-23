# T003 端点解析与复制 · V-12 证据

- 任务：T003（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场：main 分支，基准提交 `9f0beb8c6de9c2409dc7451c1392c79cea8abe8c`；工作区含本项改动未提交，见 [git-state.txt](git-state.txt)
- 时间：2026-12-23（UTC 07:11–07:17）
- 平台：WSL2 Ubuntu 22.04.5（内核 6.18.58.1-microsoft-standard-WSL2，x86_64）；GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、Git 2.34.1、clang-format 14.0.6；主机依赖前缀 `/home/tangyp/ibcs-deps/host`（libzmq 4.3.5、cppzmq 4.10.0、GTest 1.14.0）
- 候选版本标识：`dev`（未打版本号的开发工作树，基于 `9f0beb8`）

## 共享原件

- [environment.txt](environment.txt)：工具链、依赖前缀、文件 SHA-256
- [red.log](red.log)：实现前占位实现 `check_case T003` 失败（`check_case_exit=8`，`IBCS_ENDPOINT_T.Copy` 与 `AcceptTable` 因 `parseEndpoint` 返回 `false` 失败）
- [green.log](green.log)：`configure_host build/host`、`check_case T003`（exit 0，`IBCS_ENDPOINT_T.*` 3 个 GTest 通过）、`regress_host`（3/3 通过，exit 0）
- [core-inspect.log](core-inspect.log)：`ibcs_core` 编译命令（`-fPIC -fvisibility=hidden -fvisibility-inlines-hidden`）、对象符号 `parseEndpoint` 为 `GLOBAL HIDDEN`、覆盖构建中 `ibcs_core` 与 `ibcs_unit_tests` 收到五个 `-D` 配置定义
- [verify.log](verify.log)：`./scripts/verify.sh` 输出与 `verify_exit=0`（8 个 C/C++ 源文件静态规则/格式/编码规范机检、9 个设计文档代码块、CTest `T001`/`T002`/`T003` 3 个用例全部执行）
- [self-test.log](self-test.log)：`./scripts/verify.sh --self-test` 输出与 `self_test_exit=0`（50 / 50）
- [git-state.txt](git-state.txt)：Git SHA 与工作区状态

## 输入、预期、实际

| 项 | 输入 | 预期 | 实际 |
|---|---|---|---|
| 合法副本 `IBCS_ENDPOINT_T.Copy` | `"tcp://223.255.255.254:65535"`（27 字符合法最长端点），随后篡改输入缓冲；再以 `"tcp://010.0.0.1:80"` 失败解析 | 返回 true，副本独立且以 NUL 结尾；篡改输入后副本不变；失败后逐字节比对副本不变 | 通过；见 [green.log](green.log) |
| 非法端点表 `RejectTable` | 空串、`tcp://`、首段 0/224/239/255、通配 `*`/`0.0.0.0`、主机名、IPv6、段值 256、端口 0/080/00080/65536/123456、各段前导零、缺段/多段、缺端口、后缀/前缀空白/大小写/路径、符号端口、换行、超长（28 字符）、字段内空白、无 NUL 终止的 40 字节缓冲 | 全部返回 false，输出 32 字节逐字节保持哨兵值 | 全部通过；见 [green.log](green.log) |
| 合法端点表 `AcceptTable` | 回环 `127.0.0.1:1`/`:65535`/`127.255.255.254:5555`、`1.2.3.4:80`、`10.0.0.255:65535`、`172.16.0.1:55555`、`192.168.1.255:80`、`1.0.0.0:1`、`223.0.0.1:1`、`223.255.255.254:65535`、`223.255.255.255:12345` | 全部返回 true，副本与输入一致且 NUL 结尾，指针独立 | 全部通过；见 [green.log](green.log) |
| 固定缓冲与边检 | 32 字节缓冲（含终止符），最长合法文本 27 字符，最多检查 28 字节 | 先完整验证再复制；未终止/超长拒绝且不改输出 | 实现按 06 §5.5；测试覆盖超长与未终止输入；见 [src/endpoint.cpp](../../../../../src/endpoint.cpp) |
| `ibcs_core` 目标 | `src/endpoint.cpp`、PRIVATE 配置定义 | 隐藏符号 PIC 静态库，配置定义与直接链接单测一致 | 编译命令含 `-fPIC -fvisibility=hidden -fvisibility-inlines-hidden`；`readelf` 显示 `parseEndpoint` 为 `GLOBAL HIDDEN`；覆盖构建两目标均收到五个 `-D`（含显式 0）；见 [core-inspect.log](core-inspect.log) |
| 回归与验证入口 | `regress_host`、`./scripts/verify.sh`、`./scripts/verify.sh --self-test` | 退出码 0 | `regress_host` 3/3；`verify.sh` 退出码 0；自测 50 / 50；见 [green.log](green.log)、[verify.log](verify.log)、[self-test.log](self-test.log) |

## 结论

- T003 主机预验证通过：`parseEndpoint` 按 06 §5.5 严格校验规范 IPv4 端点并复制到 32 字节固定缓冲；合法副本独立，失败不改输出；`ibcs_core` 为隐藏符号的 PIC 静态库并接收一致配置定义；`IBCS_ENDPOINT_T.*` 3 个 GTest 与 `T001`/`T002` 回归全部通过。
- 本证据仅覆盖 V-12 的端点格式 `INVALID` 判定与内部 M4 单元主机预验证；V-12 要求的四角色合法操作与非法顺序 `STATE`、REQ/REP 与 PUSH/PULL 方向、bind/connect、线程独占与并行通道隔离、以及“没有新增运行时 QoS 接口”未在本项执行。`docs/requirements/03-verification.md` 中 V-02、V-12、V-18 保持“未执行”，未修改追溯矩阵。
- 未执行双板、真实网络路由或性能验证；定向广播等部署侧地址约束留待部署与 V-02 复核。
