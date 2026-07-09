# PointMatchTool 工程管理模块设计

## 一、总体设计思想

PointMatchTool 采用**工程(Project)** 的概念管理一个变电站。

一个工程包含：

* 一个 SQLite 数据库
* 导入的各种工程文件（SCD、RCD、CIME、主站点表等）
* 自动生成的测试报告
* 日志
* 导出文件

每个工程都是一个独立目录，可以整体复制、备份、压缩、发送给其他电脑，不依赖外部文件。

整个系统遵循以下原则：

> 导入的文件属于工程资产，由软件自行管理，而不是引用用户电脑上的原始文件。

因此，用户导入文件以后，软件必须复制文件到工程目录，而不是直接保存原始路径。

---

# 二、工程目录结构

例如：

```text
PointMatchProjects/
│
├── 南京220kV/
│
│   project.db
│
├── files/
│   ├── scd/
│   │   ├── 1/
│   │   │   station.scd
│   │   ├── 2/
│   │   │   station.scd
│   │   └── ...
│   │
│   ├── rcd/
│   ├── cime/
│   ├── point/
│   └── alarm/
│
├── report/
│
├── export/
│
├── logs/
│
└── temp/
```

说明：

project.db 保存工程所有数据。

files 保存所有导入文件。

report 保存生成的测试报告。

logs 保存运行日志。

export 保存导出的文件。

temp 保存临时文件。

---

# 三、软件配置目录

软件自身配置与工程完全分离。

例如：

Windows：

```
%APPDATA%/PointMatchTool/
```

Linux：

```
~/.config/PointMatchTool/
```

保存内容：

* config.ini
* recent_projects.json
* theme.json
* 用户设置
* 最近打开工程

这里绝不能保存工程数据。

---

# 四、新建工程流程

用户点击：

```
文件
    新建工程
```

流程：

① 用户输入工程名称

例如：

```
南京220kV
```

② 用户选择工程保存目录

例如：

```
D:/PointMatchProjects/
```

程序自动创建：

```
D:/PointMatchProjects/
    南京220kV/
```

随后创建：

```
project.db
```

初始化数据库。

然后创建：

```
files/
report/
logs/
export/
temp/
```

目录。

---

# 五、导入 SCD

用户点击：

```
导入SCD
```

选择：

```
Desktop/station.scd
```

程序执行：

第一步：

复制文件：

```
Desktop/station.scd

↓

工程/files/scd/1/station.scd
```

第二步：

计算 MD5。

第三步：

写入 project_file。

例如：

```
project_id

file_type=SCD

version=1.0

file_path=files/scd/1/station.scd
```

第四步：

解析复制后的 SCD。

不是解析用户桌面的文件。

第五步：

生成业务对象：

Project

IED

Point

CommunicationConfig

第六步：

开启数据库事务。

批量写入：

project

communication_config

ied

point

提交事务。

整个导入完成。

---

# 六、导入 RCD

流程完全一致。

复制：

```
files/rcd/1/
```

然后：

更新：

Point

中的：

IOA

地址

等字段。

---

# 七、导入 CIME

复制：

```
files/cime/1/
```

解析：

更新 Point。

---

# 八、导入主站点表

复制：

```
files/point/1/
```

解析：

更新：

Point

中的：

主站点号

点名称

描述

等字段。

---

# 九、打开工程

用户：

```
打开工程
```

选择：

```
南京220kV/
```

程序：

打开：

```
project.db
```

随后：

读取：

Project

CommunicationConfig

IED

Point

加载到内存。

这里不会重新解析 SCD。

因为数据库已经保存了解析结果。

打开速度应该非常快。

---

# 十、重新导入 SCD

例如：

厂家重新提供：

```
station_v2.scd
```

程序：

复制：

```
files/scd/2/station.scd
```

新增：

project_file

版本：

2.0

然后：

删除：

当前工程：

IED

Point

CommunicationConfig

重新解析：

Version2

重新生成：

IED

Point

CommunicationConfig

数据库始终保存当前版本解析结果。

历史版本仅保存原始文件。

---

# 十一、版本管理

project_file 保存：

所有版本。

例如：

```
SCD

V1

V2

V3
```

用户可以查看历史版本。

可以恢复到任意版本。

恢复流程：

找到对应版本文件。

重新解析。

重新生成数据库。

而不是恢复数据库。

数据库永远只保存当前版本数据。

---

# 十二、数据库职责

数据库保存：

Project

CommunicationConfig

IED

Point

ProjectFile

数据库不保存：

XML 文件内容。

数据库不保存：

SCD 原文。

数据库只保存：

解析后的业务对象。

---

# 十三、文件管理原则

任何导入文件：

SCD

RCD

CIME

主站点表

告警文件

全部：

复制到工程目录。

以后：

程序永远使用：

工程目录里的文件。

绝不依赖：

用户电脑上的原始文件。

用户删除原文件。

不会影响工程。

工程目录就是工程的唯一数据来源。

---

# 十四、系统运行原则

SCD 是工程源文件（Source）。

Point、IED、CommunicationConfig 是解析生成的数据（Derived Data）。

当源文件发生变化：

重新解析。

重新生成数据库。

数据库始终保存当前状态。

工程目录始终保存全部历史版本文件。

整个工程可以独立复制、备份、导出、迁移，不依赖任何外部资源。
