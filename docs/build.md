# IBCS · 验证与构建

2026-12-23 · 当前阶段：实施计划（设计已获用户批准，`status: approved`），尚无产品源码与构建配置。本页记录验证命令、依赖、测试环境与退出码。

## 验证入口

唯一验证入口为仓库根目录下的 Bash 脚本：

~~~sh
./scripts/verify.sh
~~~

- 在仓库根目录用 Bash 执行；脚本按自身位置定位仓库根目录。
- 当前阶段执行：必需文档检查、AGENTS.md 行数检查、CLAUDE.md 与 Cursor 规则引用检查、实现计划对应的规格批准标记检查、设计文档元数据与职责边界检查、自写 C/C++ 源码基础静态规则检查（发现源码时）以及需求追溯检查 `docs/requirements/check.py`。
- 改动验证逻辑后必须同时运行自测：

~~~sh
./scripts/verify.sh --self-test
~~~

## 依赖

- Bash、grep、awk、find：结构检查（运行验证所用工具不限定产品技术选型）。
- Python 3.9+ 标准库：运行 `docs/requirements/check.py` 与自测脚本 `scripts/selftest_verify.py`（自测要求 Python 3.8+）。Windows 也可用 `py -3` 单独调用 `check.py`；`verify.sh` 查找 `python3` 或 `python`。
- 产品设计采用 C ABI 与 C++ 实现，依赖 cppzmq 和 libzmq。尚无产品构建配置；工具链和依赖版本见 [06 详细设计](superpowers/specs/2026-12-22-ibcs-06-detailed-design.md)（已于 2026-12-23 获批，`status: approved`）。

## 测试环境

所有测试用例的开发、构建与模拟测试运行在当前 Windows 主机的 WSL2 `Ubuntu-22.04` 内完成，仓库路径 `/mnt/c/tangyapeng/wsl_workspace/ibcs`；模拟测试通过本地网络 IP 经 TCP 通信。在 WSL 内于仓库根目录运行 `./scripts/verify.sh`。环境快照、工具链与边界见 [testing.md](testing.md) “测试环境”。

## 退出码

| 退出码 | 含义 |
|---|---|
| 0 | 当前模式检查通过 |
| 1 | 参数、文件、流程检查或自测失败 |
| 2 | 缺少必要工具 |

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

设计批准并明确构建步骤后，把实际构建、静态分析与产品测试接入 `./scripts/verify.sh`，同步更新本页与 [testing.md](testing.md)。
