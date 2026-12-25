# IBCS 离线依赖

归档来自下表的上游 Git 提交，未修改源码。每个包保留顶层目录、提交标记和原始 LICENSE，另在 [licenses](licenses) 放置对应原文。归档、许可证和[构建锁定值](CMakeLists.txt)随普通 Git 文件一起交付，不依赖 LFS、子模块、用户缓存或 `refs/`。

| 上游与版本 | 固定提交 | 许可证 | 用途 |
|---|---|---|---|
| [libzmq 4.3.5](https://github.com/zeromq/libzmq/tree/622fc6dde99ee172ebaa9c8628d85a7a1995a21d) | `622fc6dde99ee172ebaa9c8628d85a7a1995a21d` | [MPL-2.0](licenses/libzmq.LICENSE) | 运行时共享库 libzmq.so.5 |
| [cppzmq 4.10.0](https://github.com/zeromq/cppzmq/tree/c94c20743ed7d4aa37835a5c46567ab0790d4acc) | `c94c20743ed7d4aa37835a5c46567ab0790d4acc` | [MIT](licenses/cppzmq.LICENSE) | 编译期头文件 |


## 构建边界

根工程在配置期调用 [OfflineDeps.cmake](../cmake/OfflineDeps.cmake)，先以独立 CMake 工程准备依赖，再从当前构建树的 `_deps/prefix` 导入目标。每次配置先计算归档 SHA-256，解包步骤再由 ExternalProject 的 URL_HASH 复核。日志里的 download step 仅指本地校验和解压。缺包或摘要不符会停止配置。切换工具链或更新依赖请使用新构建目录。

三方工程独立使用 Release 配置。libzmq 只构建共享库，关闭上游测试、文档、草案与本工程未使用的可选传输。cppzmq 只使用该前缀中的 ZeroMQ。产品不依赖 GoogleTest。精简安装另备 libzmq.so.5，完整 SDK 自带匹配的运行库及许可。测试仓库将 GoogleTest 单独放入 tests/third_party。

## 更新与复核

依赖升级仅使用经确认的离线材料。先核对来源、发布标签指向的提交、许可证及所需补丁，再从已确认的本地 Git 对象导出。以下示例在仓库根运行，`UPSTREAM` 指向独立的上游检出目录。不要在日常构建或测试中运行更新命令。

~~~sh
set -euo pipefail
name=libzmq
version=4.3.5
rev=622fc6dde99ee172ebaa9c8628d85a7a1995a21d
test "$(git -C "$UPSTREAM" rev-parse "v$version^{commit}")" = "$rev"
git -C "$UPSTREAM" fsck --no-dangling
git -C "$UPSTREAM" archive --format=tar --prefix="$name-$version/" "$rev" |
  gzip -n -9 > "third_party/$name-$version.tar.gz"
git -C "$UPSTREAM" show "$rev:LICENSE" > "third_party/licenses/$name.LICENSE"
sha256sum "third_party/$name-$version.tar.gz"
~~~

本次归档使用 Git 2.34.1。不同 Git 或 gzip 版本可能改变归档字节。复核源码内容和提交后，再同步版本表、子工程摘要、根工程 EXACT、依赖契约与详细设计。校验值用于识别文件变化，可信来源须在导入时核验。运行 `./scripts/verify.sh --offline` 后复核安装清单、动态库来源和 ABI。

## 方案依据

- [CMake ExternalProject](https://cmake.org/cmake/help/v3.22/module/ExternalProject.html) 支持本地归档和 URL_HASH，适合保留各上游的安装规则与隔离缓存。
- [CMake FetchContent](https://cmake.org/cmake/help/latest/module/FetchContent.html#variable:FETCHCONTENT_FULLY_DISCONNECTED) 说明首次配置不能依赖 FULLY_DISCONNECTED 阻断网络。本工程直接指定本地文件。
- [Chromium 第三方库管理](https://chromium.googlesource.com/chromium/src/+/main/docs/adding_to_third_party.md) 提供来源、版本、许可和用途的管理参考。这里采用压缩源码快照，减少 Windows 检出时的换行转换和小文件开销。
