# T003 端点解析与复制 · V-02 证据索引

- 任务：T003（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-12 共享原件 summary](../../../../V-12/2026-12-23-dev/T003/01/summary.md)：main 分支基准提交 `9f0beb8c6de9c2409dc7451c1392c79cea8abe8c`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 07:11–07:17）

## 共享原件（位于 V-12 目录）

- [summary.md](../../../../V-12/2026-12-23-dev/T003/01/summary.md)、[environment.txt](../../../../V-12/2026-12-23-dev/T003/01/environment.txt)、[red.log](../../../../V-12/2026-12-23-dev/T003/01/red.log)、[green.log](../../../../V-12/2026-12-23-dev/T003/01/green.log)、[core-inspect.log](../../../../V-12/2026-12-23-dev/T003/01/core-inspect.log)、[verify.log](../../../../V-12/2026-12-23-dev/T003/01/verify.log)、[self-test.log](../../../../V-12/2026-12-23-dev/T003/01/self-test.log)、[git-state.txt](../../../../V-12/2026-12-23-dev/T003/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| 端点文本格式校验 | 仅接受规范 `tcp://<IPv4>:<port>`；拒绝通配、主机名、IPv6、首段 0/224、段值 256、端口 0/080/65536 与超长/未终止文本 | 主机单元测试表驱动全部通过；见 [green.log](../../../../V-12/2026-12-23-dev/T003/01/green.log) |
| 实际目的地址、子网与路由 | 双端按部署地址核对（V-02） | 未在本项执行（仅解析文本语法）；定向广播由应用按网卡掩码排除，留待部署复核 |

## 结论

- 本证据只证明端点字符串语法与固定缓冲复制符合 06 §5.5，属 V-02 的主机预验证部分。
- V-02 要求的双端 CPU、系统、进程与 PCIe 虚拟网卡实际路由检查未在本项执行；`docs/requirements/03-verification.md` 中 V-02 保持“未执行”。未执行双板验证。
