# V-25 流队列低拷贝/O(1) 与性能对照 · 主机预验证

- 时间：2026-12-24
- 代码版本：基线提交 `be3f671` + B07 工作区改动
- 平台：WSL2 Ubuntu-22.04，x86_64，GCC/G++ 11.4.0，Debug/默认测试构建，本机回环 TCP；性能数值仅为主机对照记录，不是板端指标
- 输入与预期：审查 `src/stream_queue.{hpp,cpp}`：槽位保存 `zmq::message_t`，满队列 `slots[head] = std::move(message)` 并推进头指针，未满尾部移动，出队移动，均 O(1) 且无 payload 复制；TX 入队一次从调用方缓冲复制到消息对象，RX 出队后解锁再复制一次到调用方缓冲。`T107` `StreamQueuePerf.CompareNaive` 以 32 B 与 4096 B 载荷对比丢旧入新 TX 入队路径与测试内应用层 `std::deque<std::vector<uint8_t>>` 拷贝后调用默认 `ibcsSendMessage` 的朴素实现。
- 实际：`T107` 通过。本次日志实测：
  - 小消息 32 B：`queue_ns=25119820`，`naive_ns=51883810`，`ratio=0.484`（120000 次）
  - 中等消息 4096 B：`queue_ns=9346920`，`naive_ns=21448680`，`ratio=0.436`（30000 次）
  - 重复运行（`--repeat until-fail:5`）均通过，ratio 曾测得小消息约 0.38、中消息约 0.50，均低于基线。
  - 日志：`evidence/V-24/2026-12-24-b07/T108/01/host-tests-and-env.log`。
- 结论：实现特征与主机对照基准满足 R-32；V-25 在验证清单保持“未执行”，板端吞吐/内存/线程资源另测。
