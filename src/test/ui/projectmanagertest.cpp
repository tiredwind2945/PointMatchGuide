#include "ui/dialogs/projectmanagerdialog.h"
#include "store/facade/dbmanager.h"

#include <QApplication>
#include <QFile>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

class ProjectManagerTest : public QObject
{
    Q_OBJECT
private slots:
    void init()
    {
        QVERIFY(m_dir.isValid());
        QVERIFY(DBManager::instance().initConfig(m_dir.filePath("config.db")));
        for (const auto &project : DBManager::instance().getRecentProjects())
            DBManager::instance().removeRecentProject(project.path);
    }

    void cleanup()
    {
        DBManager::instance().closeProject();
        DBManager::instance().closeConfig();
    }

    void emptyListAndTools()
    {
        ProjectManagerDialog dialog;
        QVERIFY(!dialog.findChild<QPushButton *>("btn_mainpage"));
        QVERIFY(!dialog.findChild<QPushButton *>("btn_openproject")->isEnabled());
        QSignalSpy apps(&dialog, &ProjectManagerDialog::allAppsRequested);
        QSignalSpy accepted(&dialog, &QDialog::accepted);
        dialog.findChild<QPushButton *>("btn_all_apps")->click();
        QCOMPARE(apps.count(), 1);
        QCOMPARE(accepted.count(), 0);
        QVERIFY(!DBManager::instance().isProjectOpen());
    }

    void cancel_data()
    {
        QTest::addColumn<bool>("escape");
        QTest::newRow("escape") << true;
        QTest::newRow("window-close") << false;
    }

    void cancel()
    {
        QFETCH(bool, escape);
        ProjectManagerDialog dialog;
        QTimer::singleShot(0, &dialog, [&]() {
            if (escape)
                QTest::keyClick(&dialog, Qt::Key_Escape);
            else
                dialog.close();
        });
        QVERIFY(dialog.exec() != QDialog::Accepted);
        QVERIFY(dialog.selectedProjectPath().isEmpty());
        QVERIFY(!DBManager::instance().isProjectOpen());
    }

    void openAndRetry_data()
    {
        QTest::addColumn<int>("failure");
        QTest::newRow("valid") << 0;
        QTest::newRow("database-removed-after-listing") << 1;
        QTest::newRow("corrupt-database") << 2;
    }

    void openAndRetry()
    {
        QFETCH(int, failure);
        QTemporaryDir project;
        QVERIFY(project.isValid());
        const QString database = project.filePath("project.db");
        QFile file(database);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        DBManager::instance().addRecentProject("test", project.path(), "station");
        ProjectManagerDialog dialog;
        QSignalSpy accepted(&dialog, &QDialog::accepted);
        dialog.show();
        auto *open = dialog.findChild<QPushButton *>("btn_openproject");
        QVERIFY(open->isEnabled());

        if (failure) {
            QVERIFY(QFile::remove(database));
            if (failure == 2) {
                QVERIFY(file.open(QIODevice::WriteOnly));
                file.write("this is not a SQLite database");
                file.close();
            }
            // 只关闭预期错误提示，观察原对话框是否继续等待选择。
            bool errorShown = false;
            QTimer::singleShot(0, &dialog, [&]() {
                for (QWidget *widget : QApplication::topLevelWidgets()) {
                    if (auto *message = qobject_cast<QMessageBox *>(widget)) {
                        errorShown = true;
                        message->accept();
                    }
                }
            });
            open->click();
            QVERIFY(errorShown);
            QCOMPARE(accepted.count(), 0);
            QVERIFY(dialog.isVisible());
            QVERIFY(dialog.selectedProjectPath().isEmpty());
            QVERIFY(!DBManager::instance().isProjectOpen());
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.close();
        }

        QTimer::singleShot(0, open, &QPushButton::click);
        QCOMPARE(dialog.exec(), int(QDialog::Accepted));
        QCOMPARE(accepted.count(), 1);
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QCOMPARE(dialog.selectedProjectPath(), project.path());
        QVERIFY(DBManager::instance().isProjectOpen());
        QVERIFY(DBManager::instance().currentProjectId() > 0);
        DBManager::instance().closeProject();
    }

private:
    QTemporaryDir m_dir;
};

QTEST_MAIN(ProjectManagerTest)
#include "projectmanagertest.moc"
