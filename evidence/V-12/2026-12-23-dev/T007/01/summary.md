# T007 句柄开关与 ABI 保护 · V-12 证据索引

- 任务：T007（[IBCS 实施计划 v1.0](../../../../../docs/superpowers/plans/2026-12-23-ibcs-implementation.md)）
- 现场与平台同 [V-08 共享原件 summary](../../../../V-08/2026-12-23-dev/T007/01/summary.md)：main 分支基准提交 `1ea755a4da1f93d66f2a34debaf45c705746b1bd`，工作区未提交；WSL2 Ubuntu 22.04.5 x86_64，GCC/G++ 11.4.0、CMake 3.22.1、Ninja 1.10.1、Python 3.10.12、clang-format 14.0.6；候选版本标识 `dev`。
- 时间：2026-12-23（UTC 08:50–08:54）

## 共享原件（位于 V-08 目录）

- [summary.md](../../../../V-08/2026-12-23-dev/T007/01/summary.md)、[environment.txt](../../../../V-08/2026-12-23-dev/T007/01/environment.txt)、[red.log](../../../../V-08/2026-12-23-dev/T007/01/red.log)、[green.log](../../../../V-08/2026-12-23-dev/T007/01/green.log)、[exports-inspect.log](../../../../V-08/2026-12-23-dev/T007/01/exports-inspect.log)、[verify.log](../../../../V-08/2026-12-23-dev/T007/01/verify.log)、[self-test.log](../../../../V-08/2026-12-23-dev/T007/01/self-test.log)、[git-state.txt](../../../../V-08/2026-12-23-dev/T007/01/git-state.txt)

## 输入、预期、实际

| 项 | 预期 | 实际 |
|---|---|---|
| open 非法角色/格式/空端点 | 非法角色、空端点 `""`/`nullptr`、错误前缀与多余后缀返回 `IBCS_INVALID`，输出槽保持为空 | 通过（`Lifetime.InvalidArguments`）；见 [green.log](../../../../V-08/2026-12-23-dev/T007/01/green.log) |
| open 已占用槽 | 返回 `IBCS_INVALID`，原句柄不变，随后可正常关闭置空 | 通过（`Lifetime.Occupied`、`Lifetime.BindConflict`）；见 [green.log](../../../../V-08/2026-12-23-dev/T007/01/green.log) |
| open 失败不改槽与绑定冲突 | 空槽保持空；绑定冲突返回 `IBCS_IO`，原通道保持可用且关闭后可重绑 | 通过（`Lifetime.BindConflict`）；见 [green.log](../../../../V-08/2026-12-23-dev/T007/01/green.log) |
| close 空槽与外层空指针 | 空槽重复关闭返回 `IBCS_OK`；外层空指针返回 `IBCS_INVALID` | 通过（`Lifetime.EmptySlot`、`Lifetime.NullOuter`）；见 [green.log](../../../../V-08/2026-12-23-dev/T007/01/green.log) |
| 四角色合法开关与句柄所有权 | 四角色均可经公开 C ABI 合法打开与关闭；句柄持有端点副本、角色、阶段与唯一 socket | 通过（`Lifetime.OpenCloseAllRoles` 与源码/符号检查）；见 [green.log](../../../../V-08/2026-12-23-dev/T007/01/green.log) 与 [exports-inspect.log](../../../../V-08/2026-12-23-dev/T007/01/exports-inspect.log) |
| 四角色合法/非法操作与阶段 STATE、单在途、独立通道并行与关闭隔离 | M2 阶段机、收发方向、call/send/recv 与并发关闭隔离 | 未在本项执行（T007 仅实现 open/close）；留待 T008、T009、T010、T017 等后续任务 |
| 无运行时 QoS 接口 | 公开头未新增接口或配置 | 公开头未修改；沿用 03 §1；见 [git-state.txt](../../../../V-08/2026-12-23-dev/T007/01/git-state.txt) |

## 结论

- 本证据只证明 M2 句柄开关与 M1 open/close 的开放/关闭契约、非法参数拒绝、绑定冲突隔离与失败不改槽符合 03 §3、06 §5.3/§7.2，属 V-12 的主机预验证部分。
- V-12 要求的 M2 阶段 STATE、每 RPC 单在途、独立通道并行与关闭隔离、无运行时 QoS 等完整核对未在本项执行；`docs/requirements/03-verification.md` 中 V-12 保持“未执行”。未修改追溯矩阵，未执行双板验证。
