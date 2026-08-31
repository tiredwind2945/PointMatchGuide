#pragma once

#include <QWidget>
#include <memory>

class ImportFileRow;
class QPushButton;
struct ImportFileStatus;
namespace Ui { class ImportPageWidget; }

/// 数据导入页：布局与窗口适配；导入、查看仍由 ImportController 编排。
class ImportPageWidget : public QWidget
{
    Q_OBJECT
public:
    explicit ImportPageWidget(QWidget *parent = nullptr);
    ~ImportPageWidget() override;
    QPushButton *importButton(int fileType) const;
    QPushButton *viewButton(int fileType) const;
    void setFileStatus(int fileType, const ImportFileStatus &status, bool projectOpen, bool busy);
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    ImportFileRow *row(int fileType) const;
    void updateMetrics();
    std::unique_ptr<Ui::ImportPageWidget> m_ui;
    QString m_styleTemplate;
    int m_lastWidth = -1;
    bool m_metricsPending = false;
};
