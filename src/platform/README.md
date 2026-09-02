# 平台适配模块

本目录收敛依赖操作系统能力的实现，不承载页面业务，也不依赖 Qt Widgets。

- `network/`：网卡探测、接收方网络执行器、直连路由执行器、Windows 提权 Broker 和网络状态事务。
- `privilege/`：Unix 提权进程间的监听句柄传递等基础设施。
- `timesync/`：IEC 61850 系统对时服务和持续 SNTP Runner。

命名使用 `Service`、`Runner`、`Executor` 表达职责。旧的 `Helper` 命名仅保留迁移期命名空间别名，新代码不得继续使用。`networkhelper.h` 仍是兼容入口，后续按只读探测、配置服务和平台 Backend 继续拆分。
