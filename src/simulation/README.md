# 模拟功能模块

本目录保留 QML 工作流使用的 IEC 104/IEC 61850 模拟共享规则：

- `core/simu104commandpolicy.h`：104 命令规则，不依赖 Qt Widgets。
- `core/mmsreferenceindex.*`：仅用 IED 名和工程引用快照建立 MMS 回写索引，不访问数据库或协议栈，不保存点值或继承 Qt Model。

页面编排位于 `ui/qml`，协议统一通过 PowerCommCore 公共门面调用。旧 Widgets 模拟 Controller、发送对话框和独立协议工具已退役。
