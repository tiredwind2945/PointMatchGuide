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

文件：

全小写，多词直接连写，不使用下划线/中划线/大写（如 scdparser.cpp、simu104model.h）

UI 控件 objectName：

控件缩写 + 功能描述，多词用下划线分隔、全小写（如 btn_ptm_start、lbl_connstatus_104）

Qt 控件缩写：

| 控件 | 缩写 |
| --- | --- |
| QLabel | lbl |
| QCheckBox | chk |
| QPushButton | btn |
| QSpinBox | spb |
| QToolButton | btn |
| QComboBox | cmb |
| QRadioButton | rdo |
| QLineEdit | le |
| QGroupBox | grp |
| QTabWidget | tab |
| QToolBox | tb |
| QStackedWidget | stk |
| QDialog | dlg |
| QSlider | sld |
| QScrollBar | scb |
| QTextBrowser | txb |
| QListView | lsv |
| QListWidget | lsw |
| QTableView | tbv |
| QTableWidget | tbw |
| QTreeView | tree |
| QTreeWidget | tree |
| QSplitter | sp |
| 图表控件 | plot |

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

唯一例外：测试可以编译、运行并验证。

完成功能后，为核心逻辑编写单元测试；覆盖正常、边界和异常输入；执行冒烟测试验证主流程；修改已有代码时执行回归测试；涉及多个模块时增加集成测试；发现失败测试后先定位原因再修改代码，不允许为了通过测试而删除测试用
