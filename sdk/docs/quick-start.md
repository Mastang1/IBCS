# IBCS V3 快速接入

这份 SDK 面向 Linux C11 / C++17 应用。先让两个本地进程完成一次二进制回显，再用另一对进程校验三帧有序数据。完整参数和恢复流程见 [API 手册](api-reference.md)。通道选型、底层线程、时序和业务组合见[集成技术手册](integration-manual.md)。

IBCS 供内部离线集成。请提前在本地备齐匹配目标架构的 SDK、工具链和运行库，构建、部署与运行均不依赖外网。缺少依赖时从内部离线交付物补齐。允许本机回环和主控与 TPU 之间的点对点 TCP 通信。

**从源码开始**时，可在 IBCS 源码根目录执行 `./scripts/build.sh --sdk`，然后进入 `build/native/install`。交叉构建用 `./scripts/build.sh --toolchain "${BSP_TOOLCHAIN:?}" --sdk`，默认安装在 `build/target/install`。脚本只随源码交付。使用 Yocto 系统包时，直接使用 `ibcs-examples` 中的 `ibcs_rpc_server` 等四个程序，命令见[系统集成](integration-manual.md#yocto)。

## 1　确认环境

目标平台与工具链版本见包根目录 `manifest.txt`。需要 CMake 3.16 或以上、C11 编译器和构建工具。完整包随附匹配的 libzmq.so.5（4.3.5）。目标系统须提供兼容的 glibc、libstdc++ 等系统运行库。x86_64 主机包不能用于 A53。

从解压后的 `ibcs-sdk` 根目录执行。在 Linux 上解压并保留相对符号链接。libibcs_v3.so 通过 `$ORIGIN` 查找同目录下的 libzmq.so.5。部署应用时将整个 lib 目录原样复制，应用的加载路径须包含此目录。

~~~sh
unset LD_LIBRARY_PATH
cat manifest.txt
file lib/libibcs_v3.so
ldd lib/libibcs_v3.so
cmake -S . -B build
cmake --build build
ldd build/rpc_client
~~~

确认依赖列表没有 `not found`，并检查客户端加载的 `libibcs_v3.so` 与 `libzmq.so.5` 均来自当前 SDK 的 `lib/`。移动 SDK 后请用新的构建目录重新配置。

## 2　验证请求应答

在同一个 Bash 终端粘贴整段。后台进程扮演卡端，前台进程扮演主控。默认使用 `tcp://127.0.0.1:5501`，客户端调用预算和服务端示例等待首个回调通知的时限均为 5000 ms。

~~~sh
./build/rpc_server & server=$!
./build/rpc_client
wait "$server"
~~~

客户端输出 `rpc_client: echo verified (41 00 FF 42)`，说明四字节数据完整往返，包括中间的零字节。服务端输出 `rpc_server: echo submitted`。两行的出现顺序可能变化。

[客户端](../examples/rpc_client.c)在同一次 `ibcsCall` 中发送并等待应答。[服务端](../examples/rpc_server.c)打开通道后，用 `ibcsSetRequestHandler` 注册 `demoEchoRequest`，再用 `ibcsStartServer` 启动后台收答。回调把请求复制到库提供的应答区、设置 `reply->len` 并返回 `IBCS_OK`，由库自动发回应答。接入定位、控制或主控供数任务时，替换回调内的业务逻辑。通信成功后仍要检查业务结果。

示例主线程用 Linux `eventfd` 等待回调通知。通知只表示应答内容已准备好，提交结果要看 `ibcsClose`，实际送达要看客户端。没有请求时示例在 5 秒后关闭并以 3 退出。常驻服务可在启动后继续其他工作，退出时由所属线程关闭，再释放上下文。参见[回调与关闭约定](api-reference.md#server)。

## 3　验证持续回传

~~~sh
./build/stream_tx & sender=$!
./build/stream_rx
wait "$sender"
~~~

默认地址为 `tcp://127.0.0.1:5502`。[发送端](../examples/stream_tx.c)提交三条消息，[接收端](../examples/stream_rx.c)复用同一个输出描述符，依次验证 `00 00 A5`、`01 00 A5`、`02 00 A5`。只有出现 `stream_rx: 3 frames verified (0, 1, 2)` 才证明三帧均已收到。默认模式便于核对顺序，生产系统可以按需选择[丢旧入新](api-reference.md#queue)。

四个程序均可接收一个显式端点。例如端口冲突时，给同一对程序传入相同的新地址。

~~~sh
./build/rpc_server tcp://127.0.0.1:15501 & server=$!
./build/rpc_client tcp://127.0.0.1:15501
wait "$server"
~~~

跨主机运行时改为卡端实际网卡 IPv4 地址。每对通道单独使用一个端口。服务端和发送端在卡端绑定，客户端和接收端从主控连接。回环地址仅供本机演示。

## 4　链接自己的工程

把下列内容放在应用的 `CMakeLists.txt` 中，假定源文件名为 `main.c`。使用绝对路径 `cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/ibcs-sdk` 配置并构建。C++ 工程也使用同一个导入目标。

~~~cmake
cmake_minimum_required(VERSION 3.16)
project(my_app LANGUAGES C)
find_package(IBCS CONFIG REQUIRED)
add_executable(my_app main.c)
target_compile_features(my_app PRIVATE c_std_11)
target_link_libraries(my_app PRIVATE IBCS::ibcs)
~~~

应用只需包含 `"ibcs.h"`。`IBCS::ibcs` 传递头文件目录和库构建时公开的宏。对于采用默认宏的本包，也可以从 SDK 根目录直接编译单个 C 程序。

~~~sh
cc -std=c11 -Iinclude examples/rpc_client.c -Llib -libcs_v3 \
    -Wl,-rpath,'$ORIGIN/../lib' -o build/direct_client
ldd build/direct_client
~~~

从 SDK 根目录重新启动服务端，再运行 `./build/direct_client`。自定义宏版本须同步所有编译定义，优先使用 CMake 目标。

## 5　定位失败

在相应命令之后立即运行 `echo $?`。前台程序和 `wait` 的结果分别代表两个进程。

| 退出码 | 含义 | 下一步 |
|---|---|---|
| 0 | 本端完成 | 同时检查对端输出 |
| 1～8 | IBCS 负状态码的绝对值 | 例如 3 对应 `IBCS_TIMEOUT`。查看[状态表](api-reference.md#errors) |
| 9 | 收到的内容不符合示例约定 | 确认对端程序和端口、消息顺序 |
| 10 | 参数数量有误 | 仅传入一个端点，或使用默认端点 |
| 11 | 成功提示写入失败 | 检查标准输出 |
| 12 | 示例通知、等待或清理失败 | 检查对端是否完成，按应用状态判断 |

服务端在收到回调通知后、发送端在提交成功后，各留出 200 ms 让后台 I/O 运行。这个示例等待不能保证交付。业务需要确认时，应设计应用层应答或使用 RPC。

找不到共享库时先运行 `ldd`。等待超时时先检查两端地址、角色、进程启动时间和端口。每个示例完成一次演示便退出，重复操作需重新启动两端。RPC 超时后不要自动重放有副作用的业务命令。
