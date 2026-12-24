# V-24 Stream 丢旧入新队列 · 主机预验证

- 时间：2026-12-24
- 代码版本：基线提交 `be3f671` + B07 工作区改动（T101–T108）
- 平台：WSL2 Ubuntu-22.04，x86_64，GCC/G++ 11.4.0，CMake 3.22.1；真实本机回环 TCP，不替代双板 PCIe 验证
- 输入与预期：N=1、N=3、N=6 等深度下连续发送超过 N 条；TX 无对端时 `ibcsSendMessage(..., 0)` 返回 `OK` 且只保留最近 N 条，恢复接收后按 FIFO 交付；RX 应用暂停消费期间工作线程持续拉取覆盖，恢复后按 FIFO 只交付最近 N 条；零长、内嵌零字节、4 KiB 载荷保持原字节；`LIMIT`/`TOO_SMALL`/方向/阶段语义与默认模式及 RPC 不变。
- 实际：
  - `T103` `StreamQueueRing.*` 通过：固定槽位环容量/顺序、N=1/N=3/回绕满队列丢旧入新、零长/内嵌零/4 KiB 所有权移动、`head`/`popHead`。
  - `T105` `StreamQueue.*` 通过：配置校验与后置条件、默认策略及非零深度忽略、TX 无对端连续入队保留最近 N、RX 暂停消费保留最近 N、零长/内嵌零、方向/`LIMIT`/`TOO_SMALL`。
  - `T106` `StreamQueueIo.*` 通过：真实回环 TCP 双向丢旧入新、暂停 RX 最近 3 条、关闭有界回收、独立 cppzmq 对端 multipart 触发 RX 工作线程 `PROTOCOL` 并使通道失效。
  - 运行日志：`evidence/V-24/2026-12-24-b07/T108/01/host-tests-and-env.log`（`ctest -V -R "^(T103|T105|T106|T107)$"`，100% tests passed, 4/4；完整默认树 `ctest` 29/29）。
- 结论：主机预验证通过。V-24 在验证清单保持“未执行”，真实双板与性能/资源实测另行留证。
