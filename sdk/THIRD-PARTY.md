# IBCS 私有 SDK 第三方组件

| 组件 | 使用方式 | 上游源码及固定提交 | 许可 |
|---|---|---|---|
| libzmq 4.3.5 | 运行库 libzmq.so.5 | [zeromq/libzmq](https://github.com/zeromq/libzmq/tree/622fc6dde99ee172ebaa9c8628d85a7a1995a21d) | [MPL-2.0](libzmq.LICENSE) |
| cppzmq 4.10.0 | 编译期头文件 | [zeromq/cppzmq](https://github.com/zeromq/cppzmq/tree/c94c20743ed7d4aa37835a5c46567ab0790d4acc) | [MIT](cppzmq.LICENSE) |

先查看包根目录 manifest.txt 的 DEPENDENCY_SOURCE、版本和动态库 SHA-256。上表的提交号只适用于 bundled-archives，对应源码可从内部 IBCS 源码交付物的 third_party 目录离线取得。链接仅标识上游来源。

external-prefix 表示由集成方提供依赖。上表仅列上游参考版本和许可，外部构建的实际源码、补丁、许可与来源记录由该前缀的提供方随交付物一并提供。
