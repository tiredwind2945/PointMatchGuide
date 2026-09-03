#pragma once

#include "ui/pages/import/importfilestatus.h"
#include <QWidget>
#include <memory>

class QPushButton;
namespace Ui { class ImportFileRow; }

/// 导入页的一行展示；只接受快照，不访问数据库或执行文件导入。
class ImportFileRow : public QWidget
{
    Q_OBJECT
public:
    explicit ImportFileRow(QWidget *parent = nullptr);
    ~ImportFileRow() override;
    void configure(const QString &name, const QString &description,
                   const QString &help, const QString &accent, bool location = false);
    void setStatus(const ImportFileStatus &status, bool projectOpen, bool busy);
    void setMetrics(qreal scale, const QList<int> &columns);
    QPushButton *importButton() const;
    QPushButton *viewButton() const;
protected:
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
private:
    void updateElidedText();
    void updateIcons();
    std::unique_ptr<Ui::ImportFileRow> m_ui;
    ImportFileStatus m_status;
    QString m_accent;
    QString m_feedback;
    bool m_location = false;
    bool m_initialized = false;
    bool m_iconsPending = false;
    qreal m_scale = 1.0;
    QList<int> m_columns;
};
