# 对点模式模块

本目录集中保存四种对点模式及其共享契约。目录采用功能优先组织，同时在每个模式内部保留 `core`、`store`、`ui` 的依赖边界。

```text
pointmatch/
├── common/                    模式标识、公共规则、通信抽象与 UI 适配
├── stationremotecheck/        站内远动校核与后台核对
├── masterstationsimulation/   主站模拟预验收工作台编排
├── masterstationpointmatch/   主厂站自动对点
└── sequenceforwarding/        顺序转发
```

依赖规则：

- 模式 `core` 只依赖 `pointmatch/common/core`、共享 Core 和明确的领域接口。
- 模式 `store` 保存本模式运行数据，不访问 Widget 或页面状态。
- 模式 `ui` 负责用例编排，可以调用本模式 Core/Store 和共享 UI 组件。
- 模式之间不得直接包含彼此的 UI 或 Store；复用能力应提升到 `common` 或现有共享模块。
- IEC 104/IEC 61850 通用模拟器、共享报告 Writer 和 `DBManager` 不归入某一个模式。

`masterstationsimulation/ui/masterstationsimulationcontroller.*` 只管理独立主站模拟工作台的生命周期；IEC 104 客户端窗口由 `src/tools/iec104client` 提供。
