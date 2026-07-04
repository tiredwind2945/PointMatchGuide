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

禁止单例。

统一使用智能指针。

禁止new/delete。

统一QString。

统一signals/slots。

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

不得超过300行。

一个类只负责一个功能。

必须可测试。

必须符合SOLID。
