# IBCS 私有 SDK Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 按 U20 选定的方案一独立构建通信库、测试与离线 SDK，回归通过后交付。
**Architecture:** CMake 根工程负责产品与安装，tests 独立组装测试。两者复用同一组产品目标。完整 SDK 携带相同架构的 ZeroMQ 运行库。
**Tech Stack:** CMake 3.16+、C11、C++17、Ninja、WSL2 Ubuntu-22.04。
**Spec:** [私有交付决策](../../adr/0009-private-sdk.md) 与 [接口设计](../specs/2026-12-22-ibcs-03-interface-design.md)。

## Global Constraints

- 遵守 [强制离线规则及 §5](../../conventions.md) 和[唯一编码规范](../../coding-standard.md)。禁止联网取包。Git 同步仅限用户确认的 origin/main。
- 保持 R-23、R-24、R-34 至 R-41，七符号 C ABI、S01 至 S09、精简安装及 V-27 至 V-29 覆盖。V-19、V-30 需要实际 BSP、双板和业务应用。

## Review Focus

- 缺少 tests/、GoogleTest 和 Python 查找能力时，产品仍可独立生成。
- 旧 CMake 缓存、外部前缀错配和损坏的本地归档不能导致误用依赖。
- 迁移至含空格路径后只从 SDK 加载两份动态库，不依赖原构建树。
- 验证 SONAME 链接、许可、清单与实际二进制一致。
- 关闭父工程的安装副作用，保留直接源码集成和宏覆盖。

---

### Task 1: T601 产品与测试分离并交付离线 SDK

**Files:** 根与 src、tests、third_party、tests/third_party 的 CMakeLists.txt，cmake/，scripts/verify.sh、offline.py、selftest_verify.py、perf/backend.py，tests/contract/，sdk/，docs/build.md、testing.md、requirements/。
**Interfaces:** 根工程和 tests 共用 src 目标。业务使用 IBCS::ibcs。默认安装精简库，SDK 组件补齐运行库、许可证、清单与示例。构建、消费与回归入口必须同时迁移。

- [x] 先用无 tests 的源码副本、独立 tests 配置与移动 SDK 验证旧实现的缺口。
- [x] 抽出编译选项、依赖检查、产品目标和安装规则，将测试依赖和注册迁至 tests，更新脚本及专项树。
- [x] 完整 SDK 安装真实运行库与相对链接，按产物生成清单，检查独立消费方和四个示例。
- [x] 运行 `./scripts/verify.sh --offline`，要求 32+1+1、归档负例、验证自测、性能工具自测及 Release SDK 全部通过。复查源码嵌入、纯产品安装与 SDK 搬迁。
- [x] 核对追溯、归档和变更清单，记录[主机证据](../../../evidence/V-31/host.txt)。
