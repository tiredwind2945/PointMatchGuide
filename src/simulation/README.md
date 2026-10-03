# 模拟功能模块

本目录保留 QML 工作流使用的 IEC 104/IEC 61850 模拟值类型与 Model：

- `core/`：稳定模拟值类型和 104 命令规则，不依赖 Qt Widgets。
- `models/simu61850model.*`：MMS 模型点值及引用索引，只接收值快照，不访问数据库或协议栈。

页面编排位于 `ui/qml`，协议统一通过 PowerCommCore 公共门面调用。旧 Widgets 模拟 Controller、发送对话框和独立协议工具已退役。
