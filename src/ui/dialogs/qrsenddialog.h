#pragma once

#include <QDialog>
#include <QFutureWatcher>
#include <QTimer>
#include <memory>
#include "ui/components/qrtransfer/qrframeimage.h"

namespace Ui { class QrSendDialog; }
namespace powercomm::qrtransfer { class QrTransferSender; }

class QrSendDialog final : public QDialog
{
    Q_OBJECT
public:
    explicit QrSendDialog(const QByteArray &data, const QString &name, QWidget *parent = nullptr);
    ~QrSendDialog() override;
protected:
    void done(int result) override;
private:
    void requestFrame();
    std::unique_ptr<Ui::QrSendDialog> m_ui;
    std::shared_ptr<powercomm::qrtransfer::QrTransferSender> m_sender;
    QFutureWatcher<QrFrameImage::Result> m_watcher;
    QTimer m_timer;
    bool m_paused = false;
    bool m_closed = false;
    quint64 m_frames = 0;
    QString m_currentFrameLabel;
};
