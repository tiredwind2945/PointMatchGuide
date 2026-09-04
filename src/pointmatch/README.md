# 对点模式模块

本目录集中保存四种对点模式、共享契约和跨模式报告聚合。目录采用功能优先组织，同时在每个模式内部按需保留 `core`、`store`、`report`、`ui` 的依赖边界。

```text
pointmatch/
├── common/                    模式标识、公共规则、通信抽象与 UI 适配
├── report/                    读取各模式公开结果的跨模式报告聚合入口
├── stationremotecheck/        站内远动校核与后台核对
├── masterstationsimulation/   主站模拟预验收工作台编排
├── masterstationpointmatch/   主厂站自动对点及其专属报告构建
└── sequenceforwarding/        顺序转发及其专属报告构建与导出
```

依赖规则：

- 模式 `core` 只依赖 `pointmatch/common/core`、共享 Core 和明确的领域接口。
- 模式 `store` 保存本模式运行数据，不访问 Widget 或页面状态。
- 模式 `report` 只聚合本模式公开值对象，不主动查询 Store，也不访问文件或 Widget。
- 模式 `ui` 负责用例编排，可以调用本模式 Core/Store 和共享 UI 组件。
- `common` 是各模式可依赖的底层共享能力，不得反向依赖任一具体模式。
- `common/ui/pointmatchstatus.*` 只负责三种主界面内嵌模式的共享操作反馈投影和当前来源隔离；模式专属原因仍由各自 Controller 组织，连接与统计状态仍留在模式页面。
- 模式之间不得直接包含彼此的 UI 或 Store；底层复用能力应提升到 `common` 或现有共享模块，确需读取多个模式公开结果的报告聚合放在顶层 `pointmatch/report`。
- IEC 104/IEC 61850 通用模拟器、共享报告值对象/Writer 和 `DBManager` 不归入某一个模式。

`masterstationsimulation/ui/masterstationsimulationcontroller.*` 只管理独立主站模拟工作台的生命周期；IEC 104 客户端窗口由 `src/tools/iec104client` 提供，当前不接入主界面共享操作反馈栏。
