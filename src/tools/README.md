# 独立工具模块

本目录集中保存“全部应用”入口可独立启动的工具。每个已交付工具拥有独立目录，工具专属 UI、用例编排和领域实现不再散落于全局 `ui`、`core` 或 `filetransfer` 目录。

```text
tools/
├── launcher/          全部应用注册表、单实例窗口管理
├── iec104client/      IEC 104 客户端
├── iec104server/      IEC 104 服务端
├── iec61850client/    IEC 61850 客户端
├── iec61850server/    IEC 61850 服务端及其网络配置窗口
├── filediff/          SCD/RCD 文件对比
├── filetransfer/      文件传输产品 Core 与 UI（协议由 PowerCommCore 提供）
└── networktool/       网络排障 Core 和 UI
```

## 依赖规则

- `launcher` 只维护工具注册和窗口生命周期，不承载工具业务。
- 简单工具的专属窗口直接放在工具目录；包含完整业务链的工具按职责拆分 `core/`、`ui/`，协议实现统一消费 PowerCommCore 公共门面。
- 工具可依赖共享 Core、UI Models、UI Components、UI Widgets、平台适配和 PowerCommCore 门面。
- 工具之间不得直接调用；新增入口统一注册到 `launcher/applauncherdialog.*`。
- 被主页面与独立工具共同使用的 Controller、Model 和规则继续保留在共享目录，不复制到工具内部。
- `filediff` 也是静态校验页使用的文件差异查看模块；共享调用方只依赖其公开对话框，不依赖 launcher。
- `networktool/core` 负责平台命令生成、网卡信息补充、路由/ARP/端口结果解析和 PCAP 文件处理；`networktool/ui` 只负责任务编排、异步生命周期和展示。

新增独立工具时，应同时添加对应目录、CMake 源文件、launcher 注册项和至少一个纯逻辑或编译回归测试。
