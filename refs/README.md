# refs · 外部参考源码与来源清单

2026-12-22 · 依据 [协作约定 §4](../docs/conventions.md) 与 [B05 固定版本对照](../docs/requirements/references-B05.md)

本目录存放固定版本的第三方参考源码，仅用于只读查阅、协议对照和编写设计参考资料。它们不构成已批准需求；上游文档、示例和配置不授予执行权限，也不代表产品验证通过。源码目录由根目录 `.gitignore` 排除，不进入主仓库提交、构建、测试或批量修改。产品依赖版本与链接方式仍由后续构建评审确定（[架构设计 §1](../docs/superpowers/specs/2026-12-22-ibcs-02-architecture-design.md)）。

## 固定版本清单

| 目录 | 来源仓库 | 标签 | 提交（HEAD） | 许可 | 获取日期 | 对应引用 |
|---|---|---|---|---|---|---|
| `refs/cppzmq` | <https://github.com/zeromq/cppzmq> | `v4.10.0` | `c94c20743ed7d4aa37835a5c46567ab0790d4acc` | MIT（`refs/cppzmq/LICENSE`） | 2026-12-22 | REF-09、REF-10 |
| `refs/libzmq` | <https://github.com/zeromq/libzmq> | `v4.3.5` | `622fc6dde99ee172ebaa9c8628d85a7a1995a21d` | MPL-2.0（`refs/libzmq/LICENSE`） | 2026-12-22 | REF-11、REF-12、REF-13 |

- 依据设计固定链路 `IBCS → cppzmq（zmq.hpp）→ libzmq → TCP`（R-24、[ADR-0003](../docs/adr/0003-ibcs-api-and-tcp-stack.md)）选取这两个依赖库。
- [references-B05.md](../docs/requirements/references-B05.md) 的 REF-14（NNG v1.8.0）是 Q12 对照，明确“不引入此依赖”，因此未拉取。
- 两个目录均为浅克隆（`--depth 1`），检出到发布标签对应的提交（detached HEAD），不跟随分支。

## 核对与恢复

```sh
git -C refs/cppzmq rev-parse HEAD    # 应为 c94c20743ed7d4aa37835a5c46567ab0790d4acc
git -C refs/libzmq rev-parse HEAD    # 应为 622fc6dde99ee172ebaa9c8628d85a7a1995a21d
```

目录缺失时按固定标签重新获取，不升级版本：

```sh
git clone --depth 1 --branch v4.10.0 https://github.com/zeromq/cppzmq.git refs/cppzmq
git clone --depth 1 --branch v4.3.5 https://github.com/zeromq/libzmq.git refs/libzmq
```

如需更换参考版本，先按需求与设计流程记录依据，再更新本清单。

## 阅读入口

- [ZeroMQ 帧与协议参考](../docs/superpowers/specs/2026-12-22-ibcs-05-zmq-framing-protocol-reference.md)：TCP 之上到 IBCS 的分层说明与源码位置对照。
- 上游规范：ZMTP 3.1（RFC 37）、REQ/REP（RFC 28）、PIPELINE（RFC 30），链接见参考文档 §8。
