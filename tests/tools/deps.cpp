// T001 主机依赖探针：经 cppzmq 的 PUSH/PULL 在本地 TCP 上传送 41 00 42。
// 供 CTest T001 复用；T012 在同一 ibcs_peer 目标上增加独立对端模式，保留本入口。
#include <array>
#include <chrono>
#include <cstdio>
#include <string>
#include <zmq.hpp>

namespace {

constexpr std::array<unsigned char, 3> kPayload{0x41, 0x00, 0x42};
constexpr auto kTimeout = std::chrono::milliseconds(5000);

}  // namespace

int main() {
    try {
        zmq::context_t context(1);
        zmq::socket_t pull(context, zmq::socket_type::pull);
        zmq::socket_t push(context, zmq::socket_type::push);
        pull.set(zmq::sockopt::linger, 0);
        push.set(zmq::sockopt::linger, 0);

        pull.bind("tcp://127.0.0.1:*");
        const std::string endpoint = pull.get(zmq::sockopt::last_endpoint);
        push.connect(endpoint);

        const auto sent = push.send(zmq::buffer(kPayload), zmq::send_flags::none);
        if (!sent.has_value() || *sent != kPayload.size()) {
            std::fprintf(stderr, "probe failed: send did not complete\n");
            return 1;
        }

        std::array<zmq::pollitem_t, 1> items{{{pull.handle(), 0, ZMQ_POLLIN, 0}}};
        const int ready = zmq::poll(items, kTimeout);
        if (ready == 0) {
            std::fprintf(stderr, "probe failed: timeout waiting for payload\n");
            return 1;
        }

        zmq::message_t received;
        const auto got = pull.recv(received, zmq::recv_flags::none);
        if (!got.has_value() || *got != kPayload.size() || received.size() != kPayload.size()) {
            std::fprintf(stderr, "probe failed: received %zu bytes\n", received.size());
            return 1;
        }
        const unsigned char* bytes = received.data<unsigned char>();
        if (bytes[0] != kPayload[0] || bytes[1] != kPayload[1] || bytes[2] != kPayload[2]) {
            std::fprintf(stderr, "probe failed: payload mismatch\n");
            return 1;
        }
        std::printf("probe ok: 41 00 42 via %s\n", endpoint.c_str());
        return 0;
    } catch (const zmq::error_t& error) {
        std::fprintf(stderr, "probe failed: zmq error %d: %s\n", error.num(), error.what());
        return 1;
    }
}
