# B05 开源实现对照与适用边界

2026-12-22 · [U11](01-input.md) · [需求](02-spec.md) · [ADR-0005](../adr/0005-observation-and-recovery.md)

逐文件静态核对。链接固定到提交或发布标签和行号。许可链接指向对应版本的仓库许可。未引入外部源码，未运行上游测试或板端基准。参考版本不指定产品依赖版本。

| 编号 | 源码与许可 | 适用场景 | 已核实行为和限制 |
|---|---|---|---|
| REF-01 | [Interbotix 机械臂抓取](https://github.com/Interbotix/interbotix_ros_manipulators/blob/0bb2b0e6d0e619bff02cf74dbd5af5681dcf80c9/interbotix_ros_xsarms/interbotix_xsarm_perception/scripts/pick_place.py#L20-L39) · [BSD-3-Clause](https://github.com/Interbotix/interbotix_ros_manipulators/blob/0bb2b0e6d0e619bff02cf74dbd5af5681dcf80c9/LICENSE) | S01 | pick_place.py 先移动机械臂，再通过 get_cluster_positions 取目标，按目标列表抓取。业务发起一次查询，单凭此调用无法断定何时曝光。 |
| REF-02 | [Interbotix 感知管线](https://github.com/Interbotix/interbotix_ros_toolboxes/blob/af96d28bcdf23fccd94a922bd23fb74f8156d914/interbotix_perception_toolbox/interbotix_perception_modules/src/perception_pipeline.cpp#L182-L224) · [BSD-3-Clause](https://github.com/Interbotix/interbotix_ros_toolboxes/blob/af96d28bcdf23fccd94a922bd23fb74f8156d914/LICENSE) | S01 | cloud_cb 更新输入，启用时连续处理。srv_get_cluster_positions 在未启用连续处理时才主动运行处理，再返回聚类结果。服务请求和已有观测可以共存，未保证触发后才取图。 |
| REF-03 | [Interbotix 采样封装](https://github.com/Interbotix/interbotix_ros_toolboxes/blob/af96d28bcdf23fccd94a922bd23fb74f8156d914/interbotix_perception_toolbox/interbotix_perception_modules/src/interbotix_perception_modules/pointcloud.py#L246-L278) · [BSD-3-Clause](https://github.com/Interbotix/interbotix_ros_toolboxes/blob/af96d28bcdf23fccd94a922bd23fb74f8156d914/LICENSE) | S01 | get_cluster_positions 默认配置了多样本处理。一次业务调用不等于一次传感器采集。 |
| REF-04 | [Zivid 采集检测服务](https://github.com/zivid/zivid-ros/blob/1c67a65a6230bb8cacb58d92b47a483bd4ab5d32/zivid_camera/src/detector_controller.cpp#L92-L119) · [BSD-3-Clause](https://github.com/zivid/zivid-ros/blob/1c67a65a6230bb8cacb58d92b47a483bd4ab5d32/LICENSE) | S01 | detectMarkersHandler 内先调用 camera_.capture，再检测并回复。这是服务内触发采集的实例。其无标记状态按特定业务定义，不直接移植到 S02。 |
| REF-05 | [RealSense v2.55.1](https://github.com/realsenseai/librealsense/blob/v2.55.1/include/librealsense2/hpp/rs_pipeline.hpp#L494-L529) · [Apache-2.0](https://github.com/realsenseai/librealsense/blob/v2.55.1/LICENSE) | S02 / S07 | wait_for_frames 获取最新未读帧，存在跳帧。说明流可按新鲜度消费，但不能证明该帧满足某个请求的采集边界。 |
| REF-06 | [ROS 2 AprilTag](https://github.com/christianrauch/apriltag_ros/blob/d668bb5031b746738f8540d023fcb6b694a75c39/src/AprilTagNode.cpp#L259-L316) · [MIT](https://github.com/christianrauch/apriltag_ros/blob/d668bb5031b746738f8540d023fcb6b694a75c39/LICENSE) | S02 | 检测后以输入图像头创建数组，循环内仅追加合格检测，循环结束后发布。若检测为零或全部被过滤，正常路径仍发布空数组。没有承诺固定发送周期。 |
| REF-07 | [darknet_ros](https://github.com/leggedrobotics/darknet_ros/blob/1027a2806712918eea967da02f12c3d8c95af9db/darknet_ros/src/YoloObjectDetector.cpp#L546-L594) · [BSD-3-Clause](https://github.com/leggedrobotics/darknet_ros/blob/1027a2806712918eea967da02f12c3d8c95af9db/LICENSE) | S02 | 目标数量为零时发布 count=0，框数组只在有效正数分支发布。该实现还把超过 100 的情况归入零值分支，不能照搬作成功判据。 |
| REF-08 | [AI4ROS YOLO 检测插件](https://github.com/AI4ROS/yolo_ros/blob/4a4d8470de180e3b85880fa1f508fa46b46f7732/yolo_ros/src/plugins/detection_plugin.cpp#L355-L394) · [MIT](https://github.com/AI4ROS/yolo_ros/blob/4a4d8470de180e3b85880fa1f508fa46b46f7732/LICENSE) | S02 | detect_and_filter 正常无检测与部分异常路径都能返回空数组。说明仅凭空数组可能混淆错误。IBCS 的应用协议应明确区分推理失败与成功无目标。 |
| REF-09 | [cppzmq v4.10.0](https://github.com/zeromq/cppzmq/blob/v4.10.0/zmq.hpp#L1967-L1984) · [MIT](https://github.com/zeromq/cppzmq/blob/v4.10.0/LICENSE) | S04 | send(const_buffer) 把地址与字节数传给 zmq_send。此绑定不要求应用自定义长度头。 |
| REF-10 | [cppzmq v4.10.0 单测](https://github.com/zeromq/cppzmq/blob/v4.10.0/tests/socket.cpp#L482-L503) · [MIT](https://github.com/zeromq/cppzmq/blob/v4.10.0/LICENSE) | S04 / V-22 | 对两字节缓冲做收发并核验长度与截断状态。该测试为进程内 PAIR，不覆盖本项目的 TCP、REQ/REP 或 PUSH/PULL。 |
| REF-11 | [libzmq v4.3.5 编码器](https://github.com/zeromq/libzmq/blob/v4.3.5/src/v2_encoder.cpp#L23-L62) · [MPL-2.0](https://github.com/zeromq/libzmq/blob/v4.3.5/LICENSE) | S04 | v2_encoder 编码帧标志和长度。应用层额外添加长度字段需要单独的业务理由。 |
| REF-12 | [libzmq v4.3.5 REQ](https://github.com/zeromq/libzmq/blob/v4.3.5/src/req.cpp#L13-L70) · [MPL-2.0](https://github.com/zeromq/libzmq/blob/v4.3.5/LICENSE) | S06 | 默认严格收发，关联 ID 帧默认关闭。显式启用关联时才能依靠该内部帧。库仍要处理超时后状态复位。 |
| REF-13 | [libzmq v4.3.5 关联测试](https://github.com/zeromq/libzmq/blob/v4.3.5/tests/test_req_correlate.cpp#L8-L81) · [MPL-2.0](https://github.com/zeromq/libzmq/blob/v4.3.5/LICENSE) | S06 | 测试显式启用 ZMQ_REQ_CORRELATE 并注入错误和正确 ID 的回复。此选项无法撤销已提交任务。 |
| REF-14 | [NNG v1.8.0](https://github.com/nanomsg/nng/blob/v1.8.0/src/sp/protocol/reqrep0/req.c#L722-L731) · [MIT](https://github.com/nanomsg/nng/blob/v1.8.0/LICENSE.txt) | Q12 对照 | REQ 协议实现为请求分配 ID 并写入协议头，用于自身请求匹配。能说明有明确协议职责时才需要头字段，不引入此依赖。 |

## 结论与可反驳条件

**Q3 · R-07、R-30 / V-04、V-23。** REF-01 至 REF-05 表明调用方式和观测来源可以分开。到位定位需要业务任务归属，选 JOB RPC。卡端优先使用符合触发条件的连续管线观测，缺少证据就等下一次有效采集或明确失败。跟踪选 RESULT。机械臂到位前的图即使最新也可能无效。若只需实时跟踪且不要求每次任务独立确认，直接消费流即可。

**Q5 · R-19 / V-14。** REF-06 至 REF-08 分别验证空数组、零计数及空数组歧义。支持用户选 A，成功无目标应有新的观测标识和显式成功状态。失败独立编码，静默只表示未获得消息。上游行为不构成本项目的周期承诺。

**Q12 · R-29 / V-22。** REF-09 至 REF-14 表明帧长度、协议关联和业务身份分属不同层。首版不加 IBCS 私有头。若以后必须跨通道复用单连接、引入额外协议协商或端到端完整性约束，先提供现有机制不足的用例、兼容性和成本，再单独评审。传输关联 ID 无法保证业务幂等、取消或跨重启追溯。
