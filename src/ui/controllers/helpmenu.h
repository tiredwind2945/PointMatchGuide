#pragma once
#include <QMenu>
#include <functional>

// Product-level actions, independent of MainWindow and generated UI types.
class HelpMenu final : public QMenu
{
    Q_OBJECT
public:
    explicit HelpMenu(std::function<QString()> projectDirectory, QWidget *parent = nullptr);
};
