# B09 RPC Server 回调与 V3 交付计划

2026-12-24 · v1.0 · U15 采纳方案二并要求完整迁移。基线 7949a20。一个原子迁移 T401，七导出、角色限制、场景和安装消费方必须同时切换。只做本地提交。

## Global Constraints

遵守 [conventions §5](../../conventions.md) 及[辰至半导体嵌入式软件编程规范 V0.3](../../coding-standard.md) §10。依据 [ADR-0008](../../adr/0008-rpc-server.md)、R-03、R-13、R-16、R-23、R-26、R-34 至 R-38、V-17、V-26 至 V-28。WSL Ubuntu 22.04 本机回环，无板端放行。

## T401

1. 更新 requirements、规格 01–06 与 ADR。以 tests/contract/server.cpp 编译失败确认旧接口缺失。
2. 修改 include/ibcs.h、src/api.cpp、channel、transport，新增 server.cpp，CMake 和版本脚本导出七符号。测试注册、工作线程、事件唤醒、自动回复、异常、关闭和旧调用拒绝。
3. 同步迁移 tests/contract、integration、scenarios 与 sdk，重新安装到空目录，以 C11/C++17 验证类型及实际装载的 V3 库。
4. 运行 ./scripts/verify.sh 和 --self-test，记录 T401 证据、失败与复跑。独立复核并本地提交。

## Review Focus

关闭与回调竞态、阻塞等待、错误回传、内存与所有权、串行性、单帧和跨通道隔离。禁止旧入口绕过角色约束。
