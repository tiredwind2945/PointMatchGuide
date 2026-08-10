# AGENTS

## 技术栈

Qt5.15

C++17

CMake

SQLite

Windows + Linux

---

## 项目原则

业务层不得依赖UI。

协议层不得依赖Qt Widget。

所有通信采用事件驱动。

统一使用智能指针。

禁止new/delete。

统一QString。

统一signals/slots。

涉及界面的实现优先使用 .ui 文件。

---

## 数据库约定

任何数据库相关代码（建表、读写、Store 等）一律不考虑历史库迁移问题，按当前新设计的表结构编写。

数据库表结构有改动时，必须同步更新 database/init_database.sql。

---

## 命名规范

类：

PascalCase

成员：

m_xxx

函数：

camelCase

宏：

ALL_CAPS

---

## AI生成代码要求

必须写注释。

必须拆分hpp/cpp。

不得超过2000行。

必须可测试。

必须符合SOLID。

---

## 工作约束

禁止编译/构建项目（包括 cmake、编译器、运行编译产物等）；只改代码，不编译。

唯一例外：冒烟测试（pmg_104_smoke、pmg_61850_smoke）可以编译、运行并验证。
