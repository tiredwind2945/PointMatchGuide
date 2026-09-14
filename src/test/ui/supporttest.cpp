#include <QtTest>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>
#include <QListWidget>
#include <QDateEdit>
#include <QMessageBox>
#include <private/qzipreader_p.h>
#include <powercomm/qrtransfer/QrTransferSender.h>
#include <powercomm/qrtransfer/QrTransferReceiver.h>
#include <ReadBarcode.h>
#include "logging/logarchive.h"
#include "ui/components/qrtransfer/qrframeimage.h"
#include "ui/controllers/helpmenu.h"
#include "ui/dialogs/logexportdialog.h"
#include "ui/dialogs/qrsenddialog.h"

class SupportTest : public QObject
{
    Q_OBJECT
private:
    static bool write(const QString &root, const QString &name, const QByteArray &data)
    {
        const QString path = QDir(root).filePath(name);
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    }
private slots:
    void archiveRoundtrip()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QByteArray binary = QByteArray::fromHex("00ff807c0a");
        QVERIFY(write(temp.path(), "system/20260905.log", binary));
        QVERIFY(write(temp.path(), "communication/20260905_104.log.1", "packet"));
        QVERIFY(write(temp.path(), "performance/20260904.log", "older"));
        QVERIFY(write(temp.path(), "system/secret.txt", "not a log"));
        const auto files = LogArchive::listFiles(temp.path(), {}, QDate(2026,9,5), QDate(2026,9,5));
        QCOMPARE(files.size(), 2);
        auto result = LogArchive::create(files);
        QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
        QBuffer buffer(&result.data);
        QVERIFY(buffer.open(QIODevice::ReadOnly));
        QZipReader zip(&buffer);
        QCOMPARE(zip.fileInfoList().size(), 2);
        QCOMPARE(zip.fileData("global/system/20260905.log"), binary);
        QCOMPARE(zip.fileData("global/communication/20260905_104.log.1"), QByteArray("packet"));
        QString error;
        QVERIFY(LogArchive::save(result.data, temp.path() + "/out.zip", &error));
        QVERIFY(error.isEmpty());
        QVERIFY(!LogArchive::save(result.data, temp.path() + "/absent/out.zip", &error));
        QVERIFY(!error.isEmpty());
    }
    void archiveBoundaries()
    {
        QTemporaryDir temp;
        QVERIFY(write(temp.path(), "system/20260905.log", {}));
        auto files = LogArchive::listFiles(temp.path(), {}, QDate(2026,9,5), QDate(2026,9,5));
        QCOMPARE(files.size(), 1);
        QVERIFY(LogArchive::create(files).error.isEmpty()); // Empty log is valid; empty selection isn't.
        QVERIFY(!LogArchive::create({}).error.isEmpty());
        QVERIFY(!LogArchive::create(QVector<LogArchive::File>(513, files[0])).error.isEmpty());
        QVERIFY(LogArchive::listFiles(temp.path(), {}, QDate(2026,9,6), QDate(2026,9,5)).isEmpty());
        QVERIFY(LogArchive::listFiles(temp.path(), {}, QDate(), QDate()).isEmpty());
        auto invalid = files;
        invalid[0].bytes = LogArchive::MaxSourceBytes + 1;
        QVERIFY(!LogArchive::create(invalid).error.isEmpty());
        invalid[0].bytes = -1;
        QVERIFY(!LogArchive::create(invalid).error.isEmpty());
        invalid = files;
        invalid[0].archivePath = "../escape.log";
        QVERIFY(!LogArchive::create(invalid).error.isEmpty());
        invalid = files;
        invalid[0].relativePath = "../outside.log";
        QVERIFY(!LogArchive::create(invalid).error.isEmpty());
        invalid = files;
        invalid.append(files[0]);
        QVERIFY(!LogArchive::create(invalid).error.isEmpty());
        invalid = files;
        invalid[0].bytes = 1; // Removed/truncated source cannot be silently exported.
        QVERIFY(!LogArchive::create(invalid).error.isEmpty());
        QVERIFY(QFile::remove(temp.path() + "/system/20260905.log"));
        QVERIFY(!LogArchive::create(files).error.isEmpty());
    }
    void projectScopeAndSnapshot()
    {
        QTemporaryDir temp;
        const auto global = temp.path() + "/global";
        const auto project = temp.path() + "/project";
        QVERIFY(write(global, "system/20260905.log", "global"));
        QVERIFY(write(project, "system/20260905.log", "project"));
        const auto files = LogArchive::listFiles(global, project, QDate(2026,9,5), QDate(2026,9,5));
        QCOMPARE(files.size(), 2);
        QFile append(global + "/system/20260905.log");
        QVERIFY(append.open(QIODevice::Append));
        QCOMPARE(append.write("new"), qint64(3));
        append.close();
        auto result = LogArchive::create(files);
        QVERIFY(result.error.isEmpty());
        QBuffer buffer(&result.data);
        buffer.open(QIODevice::ReadOnly);
        QZipReader zip(&buffer);
        QCOMPARE(zip.fileData("global/system/20260905.log"), QByteArray("global"));
        QCOMPARE(zip.fileData("project/system/20260905.log"), QByteArray("project"));
    }
    void binaryQrRoundtrip()
    {
        using namespace powercomm::qrtransfer;
        QByteArray data(1024, '\0');
        for (int i = 0; i < data.size(); ++i)
            data[i] = char(i & 255);
        SenderOptions senderOptions;
        senderOptions.chunkBytes = 256;
        senderOptions.sessionInterval = 4;
        QrTransferSender sender(senderOptions);
        ReceiverOptions options;
        options.allowedApplicationTags = QStringList{QStringLiteral("LOG")};
        QrTransferReceiver receiver(options);
        QVERIFY(sender.openData(data, "logs.zip", "LOG"));
        // Discard the first DATA image: the next full round must recover it without feedback.
        bool dropped = false;
        int sessionFrames = 0;
        int displayedFrames = 0;
        for (int i = 0; i < 100 && !receiver.isComplete(); ++i) {
            ++displayedFrames;
            const auto frame = sender.nextFrame();
            const auto encoded = QrFrameImage::encode(frame.frame);
            QVERIFY2(encoded.error.isEmpty(), qPrintable(encoded.error));
            const auto &image = encoded.image;
            const auto decoded = ZXing::ReadBarcode(ZXing::ImageView(image.constBits(), image.width(),
                image.height(), ZXing::ImageFormat::Lum, image.bytesPerLine()),
                ZXing::ReaderOptions().setFormats(ZXing::BarcodeFormat::QRCode));
            QVERIFY(decoded.isValid());
            const auto &bytes = decoded.bytes();
            const QByteArray raw(reinterpret_cast<const char *>(bytes.data()), int(bytes.size()));
            QVERIFY(raw.startsWith("PCQR1:"));
            const QByteArray decodedFrame = QByteArray::fromBase64(raw.mid(6));
            QCOMPARE(decodedFrame, frame.frame);
            if (quint8(decodedFrame[5]) == 1) {
                ++sessionFrames;
                QCOMPARE(encoded.frameLabel, QStringLiteral("SESSION 起始帧"));
            }
            if (quint8(decodedFrame[5]) == 2)
                QVERIFY(encoded.frameLabel.startsWith(QStringLiteral("DATA #")));
            if (!dropped && quint8(decodedFrame[5]) == 2) { dropped = true; continue; }
            QVERIFY(receiver.pushFrame(decodedFrame) != ReceiveResult::Rejected);
        }
        QVERIFY(dropped);
        QCOMPARE(sessionFrames, 2);
        QCOMPARE(displayedFrames, 8); // First round has 6 symbols; the second SESSION + missing DATA completes it.
        QVERIFY(receiver.isComplete());
        QCOMPARE(receiver.receivedData(), data);
        QVERIFY(!QrFrameImage::encode({}).error.isEmpty());
        QVERIFY(!QrFrameImage::encode(QByteArray(2049, 'x')).error.isEmpty());
    }
    void exportSelectionAndDateValidation()
    {
        QTemporaryDir temp;
        const QString today = QDate::currentDate().toString("yyyyMMdd");
        QVERIFY(write(temp.path(), "logs/system/" + today + ".log", "system"));
        QVERIFY(write(temp.path(), "logs/communication/" + today + ".log", "packet"));
        LogExportDialog dialog(temp.path());
        auto *list = dialog.findChild<QListWidget *>("lsw_files");
        QVERIFY(list);
        bool system = false, packet = false;
        for (int i = 0; i < list->count(); ++i) {
            const auto *item = list->item(i);
            if (item->text().startsWith("project/system/")) {
                system = true;
                QCOMPARE(item->checkState(), Qt::Checked);
            }
            if (item->text().startsWith("project/communication/")) {
                packet = true;
                QCOMPARE(item->checkState(), Qt::Unchecked);
            }
        }
        QVERIFY(system && packet);
        dialog.findChild<QDateEdit *>("date_from")->setDate(QDate::currentDate().addDays(1));
        QCOMPARE(list->count(), 0);
        dialog.findChild<QPushButton *>("btn_qr")->click();
        QVERIFY(dialog.findChild<QLabel *>("lbl_status")->text().contains(QStringLiteral("请选择")));
    }
    void playbackPauseAndClose()
    {
        QrSendDialog dialog("test", "logs.zip");
        auto *status = dialog.findChild<QLabel *>("lbl_status");
        auto *pause = dialog.findChild<QPushButton *>("btn_pause");
        QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("已播放")), 10000);
        pause->click();
        QTest::qWait(100);
        const QString paused = status->text();
        QTest::qWait(500);
        QCOMPARE(status->text(), paused);
        pause->click();
        QTRY_VERIFY_WITH_TIMEOUT(status->text().contains(QStringLiteral("循环播放中")), 5000);
        QSignalSpy finished(&dialog, &QDialog::finished);
        dialog.reject();
        QCOMPARE(finished.count(), 1);
        const QString closed = status->text();
        QTest::qWait(500);
        QCOMPARE(status->text(), closed);
        QrSendDialog closing("in flight", "logs.zip");
        closing.reject(); // Destruction during encoding must safely join the outstanding work.
    }
    void oversizedQrRejected()
    {
        QrSendDialog dialog(QByteArray(int(LogArchive::MaxQrBytes + 1), 'x'), "logs.zip");
        auto *pause = dialog.findChild<QPushButton *>("btn_pause");
        QTRY_VERIFY_WITH_TIMEOUT(!pause->isEnabled(), 5000);
        QVERIFY(dialog.findChild<QLabel *>("lbl_status")->text().contains(QStringLiteral("8 MiB")));
    }
    void helpActions()
    {
        HelpMenu menu([] { return QString(); });
        QVERIFY(menu.findChild<QAction *>("action_export_logs"));
        QVERIFY(menu.findChild<QAction *>("action_about"));
        auto *update = menu.findChild<QAction *>("action_software_update");
        QVERIFY(update);
        QVERIFY(update->text().contains(QStringLiteral("暂不可用")));
        QString explanation;
        QTimer::singleShot(0, [&] {
            for (auto *widget : QApplication::topLevelWidgets())
                if (auto *box = qobject_cast<QMessageBox *>(widget)) {
                    explanation = box->text();
                    box->accept();
                }
        });
        update->trigger();
        QVERIFY(explanation.contains(QStringLiteral("尚不支持")));
    }
};
QTEST_MAIN(SupportTest)
#include "supporttest.moc"
