#pragma once
#include <QDialog>
#include <QFutureWatcher>
#include <memory>
#include "logging/logarchive.h"

namespace Ui { class LogExportDialog; }
class LogExportDialog final : public QDialog
{
    Q_OBJECT
public:
    explicit LogExportDialog(const QString &projectDir, QWidget *parent = nullptr);
    ~LogExportDialog() override;
protected:
    void done(int result) override;
private:
    void refresh();
    void build(bool qr);
    void setBusy(bool busy);
    std::unique_ptr<Ui::LogExportDialog> m_ui;
    QString m_projectRoot;
    QVector<LogArchive::File> m_files;
    QFutureWatcher<LogArchive::Result> m_watcher;
    bool m_qr = false;
    QString m_savePath;
    bool m_closed = false;
};
