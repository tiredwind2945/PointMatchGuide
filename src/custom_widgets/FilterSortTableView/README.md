# FilterSortTableView

适用于 Qt 5 / Qt 6 的自定义 QTableView。

功能：

- 点击表头：升序 / 降序排序
- 每一列表头下方都有过滤输入框
- 多列过滤可同时生效
- 过滤方式：不区分大小写的“包含匹配”
- 右键表头：隐藏列 / 显示所有列 / 隐藏或显示过滤框 / 复制列名
- 至少保留一列可见，避免所有列隐藏后无法恢复

## 使用

把下面两个文件加入工程：

- `filtersorttableview.h`
- `filtersorttableview.cpp`

qmake 项目：

```pro
HEADERS += filtersorttableview.h
SOURCES += filtersorttableview.cpp
```

然后原来：

```cpp
QTableView *view = new QTableView(this);
view->setModel(model);
```

改成：

```cpp
FilterSortTableView *view = new FilterSortTableView(this);
view->setModel(model);
```

即可。

如果你的 `.ui` 文件里已经放了 `QTableView`，可以在 Qt Designer 中把它 Promote 为 `FilterSortTableView`。
