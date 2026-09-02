#pragma once

#include <QLineEdit>

/// 支持拖入文件的路径输入框：把文件拖到输入框上即可自动填入路径。
/// 抽成独立控件是为了在 .ui 中作为「提升的类」直接使用
/// （见 tools/filediff/filediffdialog.ui 的 customwidgets 声明）。
class DropFileLineEdit : public QLineEdit
{
    Q_OBJECT
public:
    explicit DropFileLineEdit(QWidget *parent = nullptr);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
};
