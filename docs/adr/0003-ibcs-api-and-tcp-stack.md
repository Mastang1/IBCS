# ADR-0003　固定首版公开通信函数与跨板技术栈

> B08 更新　[ADR-0007](0007-api-v2.md) 已替代下文旧版公开名称、签名和打开入口约定。其余决策保留。

2026-12-22 · 已确认 · [U07，IN-29、IN-30](../requirements/01-input.md) · [R-23、R-24](../requirements/02-spec.md)

应用只通过 `ibcsOpenChannel()`、`ibcsCloseChannel()`、`ibcsCallChannel()`、`ibcsSendMessage()`、`ibcsRecvMessage()` 完成首版通信。两端实现采用 `IBCS → cppzmq（zmq.hpp）→ libzmq → TCP`，经 PCIe 虚拟网卡点对点互通。所有业务路径遵守同一约束。

## 取舍

沿用 [ADR-0001](0001-communication-boundary.md) 的分层和 [ADR-0002](0002-point-to-point-channels.md) 的部署。五个函数覆盖通道生命周期、完整请求和独立收发。复用 cppzmq 的 C++ 类型和资源管理，应用不需直接操作底层 socket。代价是两端构建都要具备兼容的 C++ 工具链和 libzmq 链接环境。

直接用 libzmq C API 替代 cppzmq、改用其他绑定或绕过 TCP 的跨板路径都不满足本次确认。cppzmq 通过头文件接入，验收不要求存在独立的 cppzmq 动态库。仅包含头文件而实际通信绕过 cppzmq 也不合格。

## 边界与验证

固定的是公开通信函数集合及实现链。C ABI、函数签名、错误码、端口、具体 Socket 模式、版本、线程与 QoS 策略仍按各自评审状态处理。后续变更这两项硬性要求须先记录新的用户依据。对应 [V-17、V-18](../requirements/03-verification.md)，均需产品实证。
