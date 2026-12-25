# IBCS V3 私有通信库

IBCS 供 Linux 主控和 TPU 应用内部使用。产品通过七个 C 函数提供 RPC 和 Stream。构建与使用均可离线完成，业务端点使用本地 TCP 或板间 PCIe 虚拟网卡。

## 选择构建入口

| 目标 | 在源码根目录执行 |
|---|---|
| 本机精简安装 | `./scripts/build.sh`，输出到 `build/native/install` |
| BSP 交叉编译和完整 SDK | `./scripts/build.sh --toolchain "$BSP_TOOLCHAIN" --build-dir build/board --sdk`，输出到 `build/board/install` |
| Yocto 系统集成 | 按[接入步骤](docs/yocto.md)将[独立 recipe](yocto/ibcs/ibcs_3.0.bb)和本地源码包放入已有 layer，执行 `bitbake ibcs` |

[构建脚本](scripts/build.sh)接受命令行参数、环境变量和脚本顶部默认值。用 `./scripts/build.sh --help` 查看参数，工具链与安装内容见[构建指南](docs/build.md)。Yocto 应用在自己的 recipe 中添加 `DEPENDS += "ibcs"` 并链接 `IBCS::ibcs`，多个应用共用系统的动态库。四个可执行示例随 `ibcs-examples` 单独安装。

## 编译库

在 Linux 预置 CMake 3.16+、Ninja、readelf、C11 和 C++17 工具链。产品工程从 third_party 读取固定版本的 libzmq、cppzmq 源码。请使用新的构建目录。

~~~sh
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/release -j4
cmake --install build/release --prefix "$PWD/build/minimal"
~~~

精简安装供已有匹配 ZeroMQ 运行库的内部系统使用。需要完整交付时，向同一个全新前缀依次安装两部分。

~~~sh
cmake --install build/release --prefix "$PWD/build/ibcs-sdk"
cmake --install build/release --prefix "$PWD/build/ibcs-sdk" --component SDK
tar -C build -czf build/ibcs-sdk.tar.gz ibcs-sdk
~~~

完整包内有四个 C 示例、手册、运行库、许可和 manifest.txt。请在 Linux 上解压，保留符号链接。主机和目标板须分别构建。目标板请在首次配置时传入 BSP 的 `-DCMAKE_TOOLCHAIN_FILE=/absolute/path/toolchain.cmake` 与匹配的 sysroot。

## 集成应用

用 `-DCMAKE_PREFIX_PATH=/absolute/path/ibcs-sdk` 配置业务工程。应用只包含 `ibcs.h`，通过下列两行链接已有目标。

~~~cmake
find_package(IBCS CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE IBCS::ibcs)
~~~

安装应用时保留 SDK 的 lib 目录，并为应用设置能定位该目录的加载路径。详见 [SDK 快速接入](sdk/docs/quick-start.md)。内部需要联合调试时也可以用 `add_subdirectory(path/to/ibcs)` 代替 find_package。嵌入模式不向父工程添加安装规则。需要覆盖参数时，可在 add_subdirectory 之前用普通变量设置，例如 `set(IBCS_DEFAULT_TIMEOUT_MS 0)`。显式的 0 会同步传给库与调用目标。

## 维护者回归

下列命令仅用于完整研发仓库。产品源码交付包不需要 tests、scripts 或 GoogleTest。

~~~sh
cmake -S tests -B build/tests -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/tests -j4
(cd build/tests && ctest --output-on-failure)
./scripts/verify.sh --offline
~~~

完整门禁在 WSL2 Ubuntu-22.04 的独立网络命名空间中使用回环通信。交叉构建和双板验收需另备实际硬件与 BSP。
