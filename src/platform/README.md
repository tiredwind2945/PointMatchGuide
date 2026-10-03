# 平台适配模块

本目录收敛网络和系统能力的纯规则与平台实现，不承载页面业务，也不依赖 Qt Widgets。

- `diagnostics/`：进程 CPU、驻留内存等只读采样，不解释工程或任务状态。
- `network/common/`：跨平台网络值对象、查询契约、配置请求、校验、方案、健康判定和受控事务。
- `network/linux/`：Linux 网卡查询、静态配置、接收方网络和直连路由执行器。
- `network/windows/`：Windows 网卡查询、静态配置、网络资源执行器、状态回读与提权 Broker。
- `privilege/`：管理员权限检测、提权启动参数及 Unix 提权进程间的监听句柄传递。
- `timesync/`：IEC 61850 系统对时服务和持续 SNTP Runner。

命名使用 `Service`、`Runner`、`Query`、`Executor` 表达职责。网络查询只返回值快照；系统修改必须经对应平台 Executor，页面不得直接运行网络配置命令。
