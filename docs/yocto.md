# 在 Yocto Scarthgap 的已有 layer 中集成 IBCS V3

[ibcs_3.0.bb](../yocto/ibcs/ibcs_3.0.bb) 交付一个共享库包、一个开发包和一个示例包。沿用现有 layer、机器配置和工具链，不需要创建 layer 或在各个应用中编译 IBCS。Scarthgap 的 `cmake` 类负责构建库并安装头文件、动态库和 CMake 导出。配方用 `${CC}` 直接编译四个示例，补充安装示例和 ZeroMQ 运行库。BSP 的 C++ 编译器须支持 `-fmacro-prefix-map`，用于把三方断言中的构建目录改为相对路径。本工程全程离线，BSP 所需的源码、原生工具与缓存须已在本地备齐。

## 1　准备 recipe 与源码包

对 `LAYERSERIES_COMPAT_test = "scarthgap"` 且扫描 `recipes-*/*/*.bb` 的 `meta-test`，将交付包中的整个 `ibcs/` 放入 `meta-test/recipes-support/`。

~~~text
recipes-support/ibcs/
├── ibcs_3.0.bb
└── files/
    └── ibcs-3.0.tar.gz
~~~

若从 Git 工作区生成，在 IBCS 根目录执行以下命令。`LAYER` 指向已启用的自有 layer。归档取自已提交的 `HEAD`，不包含本地未提交修改。修改源码后请更新归档，并按 BSP 的发布约定管理版本。

~~~sh
dest="${LAYER:?}/recipes-support/ibcs"
install -d "$dest/files"
install -m 0644 yocto/ibcs/ibcs_3.0.bb "$dest/"
git archive --format=tar.gz --prefix=ibcs-3.0/ \
    --output="$dest/files/ibcs-3.0.tar.gz" HEAD \
    CMakeLists.txt cmake include src third_party sdk/examples
~~~

源码包顶层目录与 `${BP}` 同名，包含三方源码归档和许可。`sdk/` 下只需四个示例的 C 源文件，无须 SDK 工程、文档和清单。不要把主机二进制 SDK 作为输入。若现有 layer 的 `BBFILES` 不扫描 `recipes-support/*/*.bb`，可将 `ibcs/` 放在它已扫描的同级目录。

**先确认 ZeroMQ 的提供方。** 当前 recipe 用仓内版本构建 libzmq 4.3.5 和 cppzmq 4.10.0，运行包提供 `libzmq.so.5`。如果镜像或其他构建依赖已经由另一份 recipe 提供同一路径或 SONAME，请先统一提供方，避免覆盖文件或出现多个 shlib 提供方。现有 recipe 不自动切换到 BSP 的 ZeroMQ。若改为复用 BSP 版本，需同时满足版本、CMake 导出、头文件、架构和 SONAME 检查，并取消重复安装。许可和来源见[仓内依赖说明](../third_party/README.md)。

## 2　构建和选择镜像内容

加载 BSP 的构建环境，在已配置的构建目录执行。离线构建在本地配置中设置 `BB_NO_NETWORK = "1"`。

~~~sh
bitbake-layers show-recipes ibcs
bitbake ibcs
oe-pkgdata-util list-pkg-files ibcs ibcs-dev ibcs-examples
~~~

| 包 | 内容 | 使用时机 |
|---|---|---|
| `ibcs` | `libibcs_v3.so`、`libzmq.so.5` 及其实际文件 | 目标应用运行 |
| `ibcs-dev` | `ibcs.h`、`ibcs_config.h`、`cmake/IBCS/` | 开发或生成 SDK |
| `ibcs-examples` | `ibcs_rpc_server`、`ibcs_rpc_client`、`ibcs_stream_tx`、`ibcs_stream_rx` | 可选，链接 `libibcs_v3.so`，由打包流程解析依赖 |

安装路径使用 `${bindir}`、`${includedir}` 和 `${libdir}`，支持 `${prefix}/include` 配合 `${prefix}/lib` 或 `${prefix}/lib64`。运行库的文件名本身以 `.so` 结尾，由 recipe 显式放入主包。开发文件由 sysroot 提供，普通目标镜像无需安装开发包。

在镜像配方或调试用 `local.conf` 中按需添加，随后重建目标镜像。

~~~bitbake
IMAGE_INSTALL:append = " ibcs ibcs-examples"
~~~

只运行正式应用时可省去 `ibcs-examples`。如果需要手动预装共享库，只保留 `ibcs`。

## 3　下游应用复用系统库

每个使用 IBCS 的应用在自己的 recipe 中声明构建依赖。

~~~bitbake
DEPENDS += "ibcs"
~~~

在应用 CMake 工程已定义 `my_app` 后添加以下两行。

~~~cmake
find_package(IBCS CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE IBCS::ibcs)
~~~

应用只需包含 `ibcs.h` 并调用所需 API。正常动态链接产生的 ELF 依赖由打包流程解析。若仅通过 `dlopen` 加载，应用包再显式添加 `RDEPENDS:${PN} += "ibcs"`。多个进程共用磁盘上的库文件，各自维护句柄、回调和队列。

## 4　核对结果

- 在 BSP 上检查 `bitbake ibcs` 的编译、安装、打包和 QA。核对上表列出的包内容、ELF 架构、SONAME 及链接目标，确保库和示例中没有构建机路径。
- 编译一个仅声明上述依赖的真实应用，确认从 recipe sysroot 读取头文件与 CMake 配置，目标镜像能解析两份共享库。
- 在装有示例包的目标机运行下列命令。预期客户端打印 `echo verified (41 00 FF 42)`，接收端打印 `3 frames verified (0, 1, 2)`。

~~~sh
set -e
ibcs_rpc_server & server=$!
ibcs_rpc_client
wait "$server"
ibcs_stream_tx & sender=$!
ibcs_stream_rx
wait "$sender"
~~~

以上为单机回环。跨板业务还需按[验证清单](requirements/03-verification.md)执行。主机可用 `python3 -B tests/contract/delivery.py` 验证脚本和 recipe 的 shell 任务体，此检查不执行 BitBake 元数据解析、分包或镜像 QA。
