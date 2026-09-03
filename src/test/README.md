# 测试目录

测试源码镜像生产模块组织，避免所有测试长期堆积在单一目录：

- `logging/`：日志基础设施。
- `platform/network/`：跨平台网络规则、事务和平台执行器。
- `pointmatch/`：四种对点模式及模式专属 Store、报告和 UI 集成。
- `projectdata/`：解析适配、导入、校验、匹配和映射重建。
- `simulation/`：104/61850 模拟规则、快照构建和模型辅助。
- `store/`：通用持久化与数据库集成。
- `tools/`：独立工具和协议工具窗口。
- `ui/`：共享 Model、Widget、主题和页面交互。

`tests.cmake` 只负责加载 `cmake/*tests.cmake`。新增测试应放入所属模块，
并在相应模块清单中注册；跨模块统一的超时、标签和运行环境集中在
`cmake/testproperties.cmake`。

遵循仓库约束：可以构建、运行测试目标，但不得借测试流程构建或启动主程序。
