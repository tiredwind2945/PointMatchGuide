# PointMatchTool 日志系统设计说明

## 一、目标

日志系统用于记录软件运行过程中的关键操作、异常信息及通信过程，用于开发调试、现场问题定位和工程验收留痕。

设计原则（与 AGENTS.md 对齐）：

* 所有模块共用一套日志框架，统一通过 Qt 日志机制输出，禁止业务模块直接写文件。
* 日志按模块（QLoggingCategory）分类，支持等级过滤与运行期调整。
* 日志支持文件持久化，按天 + 按大小轮转。
* 通信报文与系统日志分离存储，互不干扰。
* **不使用全局单例**：日志处理器（MessageHandler）作为 QObject 由主窗口持有，业务层只依赖 Qt 消息机制。
* **业务层/协议层不得依赖 UI**：日志核心只负责格式化、落盘与发信号，日志窗口是 UI 层订阅信号的消费者。

---

## 二、日志分类

整个系统分为两类日志，边界如下：

| 类别 | 记录内容 | 存储位置 |
| ---- | -------- | -------- |
| 系统日志 | 事件与状态（启动/工程/导入/校验/配置变更/连接事件/异常） | 全局日志目录 + 工程日志目录 |
| 通信日志 | **原始报文**（hex/完整数据） | 工程日志目录，按协议分文件 |

判定规则（一事件只归一处）：

* 连接、断开、超时、重连、Socket 错误、发送/接收的**摘要**（如 "发送 IOA 1201 Value=1"）→ 系统日志（log.comm）；
* 完整报文（每帧 hex/长度/方向）→ 通信日志（log.comm.packet.*），不进入系统日志文件，也不进普通日志窗口。

---

## 三、日志等级

```cpp
enum class LogLevel
{
    Debug,   // QtDebugMsg
    Info,    // QtInfoMsg
    Warning, // QtWarningMsg
    Error    // QtCriticalMsg / QtFatalMsg
};
```

与 Qt 消息类型一一对应，业务代码直接使用 `qCDebug/qCInfo/qCWarning/qCCritical(分类, ...)`。

| 等级 | 用途 | 默认 |
| ---- | ---- | ---- |
| Debug | 解析过程、匹配过程、SQL、报文细节 | 关闭（Release），Debug 构建开启 |
| Info | 启动、打开工程、导入完成、校验完成、建立连接 | 显示 |
| Warning | 可继续运行但存在风险（名称相似度低、未匹配点、描述为空） | 显示 |
| Error | 影响功能（解析失败、文件不存在、数据库打不开、Socket 异常） | 显示 |

等级过滤通过 QLoggingCategory 规则配置（运行期可改）：

* 环境变量 `QT_LOGGING_RULES`（Qt 原生）；
* 应用配置 `logging.ini` 的 `[rules]` 段，启动时加载，如：

```ini
[rules]
log.debug=false
log.comm.packet.104.debug=true
```

---

## 四、日志模块分类

使用 QLoggingCategory 字符串分类（非 enum），新增模块无需修改核心：

| 分类 | 含义 | 归属边界 |
| ---- | ---- | -------- |
| `log.app` | 软件启动/关闭、全局配置 | 主窗口/入口 |
| `log.project` | 工程管理（新建/打开/关闭/删除/导入/导出） | ProjectManager 等 |
| `log.db` | SQLite 打开/关闭/SQL 异常/升级 | 各 Store 与 DBManager |
| `log.import` | SCD/RCD/主站点表/CIME 导入与解析 | 导入控制器/解析器 |
| `log.validate` | 文件校验、一致性校验、门槛结论 | ValidationController/Validators |
| `log.comm` | 通信事件（连接/断开/超时/重连/摘要） | 协议层与网络控制器 |
| `log.comm.packet.104` | 104 原始报文 | 仅 iec104client 内部 |
| `log.comm.packet.mms` | 61850 MMS 原始报文 | 仅移植协议栈内部（ported61850server） |
| `log.sim` | 模拟器业务层（104/61850 模拟页逻辑） | Simu104/61850Controller |
| `log.ptm` | 自动对点执行（取点/发值/判定/写回） | PointMatchEngine |
| `log.file` | 文件读写（拷贝、校验、导出） | 导入/导出相关 |
| `log.user` | 用户登录/退出 | 登录/用户管理 |

归属规则：

* **一事件只归一个模块**：协议链路内部行为归 `log.comm`/`log.comm.packet.*`，模拟器业务逻辑归 `log.sim`，控制器只是转发不重复记。
* 协议层（iec104/iec61850 目录）不得依赖 Qt Widget，只允许使用 `log.comm` / `log.comm.packet.*` 分类。

---

## 五、日志格式

### 文件格式（一行一条，便于 grep 与脚本处理）

```
2026-07-15 09:20:01.123 INFO  log.project 打开工程：220kV江南变
2026-07-15 09:21:20.456 INFO  log.import  开始导入SCD 文件=220kV.scd
2026-07-15 09:21:25.789 INFO  log.import  SCD解析完成 IED=36 Point=15362 耗时=2.36s
2026-07-15 09:22:10.012 WARN  log.validate  主站点10021名称相似度=72%
2026-07-15 09:22:50.345 ERROR log.comm     Socket连接失败 目标=192.168.1.100:2404 原因=Connection refused
```

字段：`时间(带毫秒) 等级 分类 内容`，内容中的多值用 `键=值` 空格分隔。

### 通信报文格式

```
2026-07-15 09:20:01.123 TX 104 1201 01 02 03 ...（hex）
2026-07-15 09:20:01.456 RX 104 02 03 04 ...（hex）
```

字段：`时间 方向(TX/RX) 协议 报文hex`，单帧一行。

### 窗口格式

窗口表格四列：时间（当日显示 `HH:mm:ss.zzz`，跨日自动带日期）、等级、模块、内容。
内容列单行显示，完整内容放 tooltip；不使用多行单元格。

---

## 六、各模块日志需求

### 工程管理

* 新建工程、打开工程、关闭工程、删除工程、导入工程、导出工程
* 示例：`打开工程：220kV江南变 路径=D:\projects\jn220`

### 文件导入

* 开始导入、导入完成、解析耗时、文件路径、点数量、IED 数量、异常
* 示例：`SCD解析完成 IED=36 Point=15362 耗时=2.36s`

### 文件校验 / 一致性校验

* 开始校验、结束校验、错误数、警告数、门槛结论
* 示例：`文件校验完成 错误=2 警告=5` / `一致性校验完成 主站点=15362 匹配=15320 未匹配=42 异常=7`

### 通信配置

* 配置修改（含 A/B 网切换、网卡选择、IP 变更前后值、测试连接结果）
* 示例：`修改104本机IP eth0 192.168.1.10 -> 192.168.1.20`

### 通信模拟

* 连接、断开、超时、重连、发送/接收摘要、异常
* 示例：`104客户端连接成功 目标=192.168.1.100:2404`、`发送 IOA=1201 Value=1`

### 自动对点

* 任务开始/停止/暂停、当前点进度、判定结果、写回结果
* 示例：`对点完成 总=500 通过=493 失败=7 耗时=312s`

### 数据库

* 数据库打开、关闭、SQL 异常、升级
* 示例：`SQLite打开成功 路径=...`、`SQL执行失败 duplicate key 表=point_mapping`

### 用户

* 登录成功/失败、退出
* 示例：`用户登录成功 username=admin`

---

## 七、架构与分层

```
业务层 / 协议层
  qCDebug/qCInfo/qCWarning/qCCritical(log.xxx, ...)
        │  Qt 消息机制（QLoggingCategory 按 [rules] 过滤）
        ▼
全局 MessageHandler（Logger 核心，QObject，无 UI 依赖，由 MainWindow 持有）
  ├─ 格式化（时间|等级|分类|内容，一行一条）
  ├─ 系统日志 sink：全局文件 + 工程文件（按分类分流）
  ├─ 通信报文 sink：log.comm.packet.* 单独写协议文件
  ├─ 轮转（按天 + 按大小）
  └─ 发信号 logMessage(level, category, text)
        │
        ▼
日志窗口 / 通信日志窗口（UI 层，订阅信号展示）
```

约束：

* **无单例**：MessageHandler 对象由 `MainWindow` 创建持有（QObject），不需要 `Logger::instance()`。
* **业务层不得依赖 UI**：业务代码只调 Qt 日志宏；窗口展示完全在 UI 层。
* **协议层不得依赖 Qt Widget**：`iec104client` / 61850 移植协议栈内部只调 `qCDebug(log.comm.packet.*)`，日志机制本身在 QtCore，不引入 Widget。
* 通信报文量巨大：不转发到普通日志窗口，只写文件；通信日志窗口按需读取文件或订阅过滤后的摘要。

---

## 八、日志界面（系统日志窗口）

独立窗口，表格字段：

| 列 | 说明 |
| -- | ---- |
| 时间 | 当日 `HH:mm:ss.zzz`，跨日自动带日期 |
| 等级 | Debug/Info/Warning/Error |
| 模块 | log.import 等分类 |
| 内容 | 单行摘要，完整内容放 tooltip |

支持：

* 自动滚动（可暂停）
* 清空窗口（不清文件）
* 导出当前过滤结果（.txt/.csv）
* 搜索关键字
* 按等级过滤、按模块过滤
* 按时间排序（默认倒序）

---

## 九、通信日志窗口

单独窗口，字段：

| 时间 | 方向 | 协议 | 内容 |
| ---- | -- | --- | ---- |
| 09:20:21.123 | TX | 104 | 发送遥信 IOA=1201 |
| 09:20:22.456 | RX | 104 | 收到总召 |

支持：

* Hex 显示（完整报文）、ASCII 显示（适用文本协议）
* 自动滚动、清空、导出
* 保存原始报文到文件
* 默认只显示事件摘要；完整报文在 `logs/communication/` 文件中，可勾选"显示完整报文"后按需读取

通信报文默认不写入系统日志文件，也不进入普通日志窗口。

---

## 十、日志文件与轮转

### 目录结构

```
<工程目录>
├── database
│      project.db
├── files
└── logs
       system          ← 工程系统日志（随工程归档、验收留痕）
       │    20260715.log
       │    20260716.log
       communication   ← 通信报文（按协议分文件）
             20260715_104.log
             20260715_mms.log

<系统日志目录>（QStandardPaths::AppLocalDataLocation/logs/system）
       20260715.log    ← 全局系统日志（启动/登录/配置等跨工程事件）
```

分层规则：

* **全局日志**：所有模块的事件都写一份到全局日志目录（跨工程排障用）。
* **工程日志**：仅工程相关模块（log.project/import/validate/comm/sim/ptm/file）追加写入工程 `logs/system/`，随工程目录一起归档，验收留痕。
* **通信日志**：只放工程目录（报文与工程绑定）。

### 轮转与保留

* 按天分文件（`YYYYMMDD.log`）。
* 单文件大小上限 20MB，超出按 `.1`、`.2` 滚动，最多保留 3 份。
* 全局日志保留天数可配置（默认 30 天）；工程日志随工程保留，不自动清理（验收留痕）。
* 工程关闭/切换时刷新工程日志文件句柄。

---

## 十一、统一日志接口

业务代码统一通过 Qt 日志宏输出，**禁止直接写文件**：

```cpp
// 各文件顶部定义分类（头文件或 cpp 中，Q_DECLARE_LOGGING_CATEGORY/Q_LOGGING_CATEGORY）
qCDebug(log.import, "解析开始 文件=%s", qUtf8Printable(path));
qCInfo(log.project, "打开工程：%s", qUtf8Printable(name));
qCWarning(log.validate, "主站点%1名称相似度=%2%", ioa, sim);
qCCritical(log.comm, "Socket连接失败 %1:%2", ip, port);
```

MessageHandler（Logger 核心）负责：

* 格式化与输出到文件；
* 按分类分流（系统/工程/通信报文）；
* 控制等级（QLoggingCategory 规则）；
* 日志轮转；
* 发信号给日志窗口。

注意：QLoggingCategory 用 `Q_DECLARE_LOGGING_CATEGORY` 在头文件声明、`Q_LOGGING_CATEGORY` 在 cpp 定义；分类名即模块名，统一用小写点分式（`log.xxx`）。

---

## 十二、安全边界

* **禁止记录密码与登录凭据**：登录、pkexec 认证、用户密码相关数据一律不入日志；登录失败只记 `username` 与失败原因，不记口令。
* 网卡 IP、远动地址属于本工具业务数据，可记录；临时配置文件内容（JSON）不整段落盘，只记动作摘要。
* 通信报文日志包含业务数据（遥信/遥测值），工程日志随工程归档，注意工程目录的权限与拷贝管控。

---

## 十三、后续扩展

新增模块只需定义新的 QLoggingCategory 分类，无需修改核心：

* IEC61850 GOOSE → `log.comm.packet.goose`
* Sampled Value (SV) → `log.comm.packet.sv`
* UDP/Modbus/OPC UA 模拟 → `log.comm.packet.*`
* 自动测试 / AI 分析 → `log.test` / `log.ai`

---

## 十四、设计原则（汇总）

1. 统一 Qt 日志机制输出，避免各模块重复实现；禁止业务模块直接写文件。
2. 系统日志与通信日志分离（事件 vs 报文），避免海量通信数据淹没普通日志。
3. 日志按模块（QLoggingCategory）、等级分类，支持快速筛选与定位。
4. 日志既用于开发调试，也用于现场工程排障与验收留痕（工程日志随工程归档）。
5. 记录关键业务流程节点，不记录无意义的 UI 点击等噪声。
6. **不使用单例**；日志核心无 UI 依赖，协议层无 Qt Widget 依赖。
7. 日志内容安全：不记录密码/凭据，敏感数据最小化。
