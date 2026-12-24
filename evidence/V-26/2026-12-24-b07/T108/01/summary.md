# V-26 Stream 队列模式选择、错误处理与兼容 · 主机预验证

- 时间：2026-12-24
- 代码版本：基线提交 `be3f671` + B07 工作区改动
- 平台：WSL2 Ubuntu-22.04，x86_64，GCC/G++ 11.4.0
- 输入与预期：`ibcs.h` 公开 `IBCS_QUEUE_POLICY_DEFAULT=0`、`IBCS_QUEUE_POLICY_DROP_OLDEST=1`、`IBCS_CHANNEL_CONFIG_T`、`ibcsOpenChannelWithConfig`；`ibcsOpenChannel` 与空配置等价默认模式且既有五函数签名不变；非法策略、N=0、N=1025、RPC 角色丢旧入新、非法端点均返回 `IBCS_INVALID` 且输出槽不变/不创建资源；`libibcs.so` 恰导出六个公开 C 符号。
- 实际：
  - `T105` `StreamQueue.ConfigValidation` / `DefaultBehaviorUnchanged` / `DirectionLimitsAndTooSmall` 通过（非法配置后置条件、默认策略深度忽略与阻塞行为、角色/参数错误）。
  - `T011` 安装与独立链接通过：`nm -D --defined-only` 恰为 `ibcsOpenChannel`、`ibcsOpenChannelWithConfig`、`ibcsCloseChannel`、`ibcsCallChannel`、`ibcsSendMessage`、`ibcsRecvMessage` 六个 GLOBAL DEFAULT FUNC，安装前缀仅含公开头/库/包配置，C11/C++17 消费方类型绑定与运行通过。
  - `T025` 安装消费方四场景与回归通过：C11/C++17 消费方引用恰六个公开符号，`paths_c == paths_cpp == {"S01","S02","S03","S04"}`且 `failed == skipped == 0`。
  - 导出记录见 `evidence/V-24/2026-12-24-b07/T108/01/host-tests-and-env.log` 的 `nm` 段；完整默认树 `ctest` 29/29 通过。
- 结论：主机预验证通过。V-26 在验证清单保持“未执行”，双板安装与运行另测。
