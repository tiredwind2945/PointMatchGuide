#include "store/facade/dbmanager.h"
#include "ui/helpers/operationauthorizationfilter.h"

#include <QApplication>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <cstdio>

int main(int argc, char **argv)
{
    QApplication application(argc, argv);
    QTemporaryDir directory;
    auto &database = DBManager::instance();
    int failures = 0;
    const auto check = [&](bool condition, const char *description) {
        if (!condition) {
            std::fprintf(stderr, "FAIL: %s\n", description);
            ++failures;
        }
    };
    if (!directory.isValid() || !database.initConfig(directory.filePath("config.db")))
        return 1;
    {
        QWidget window;
        QPushButton button(&window);
        button.setObjectName("btn_operation");
        button.setToolTip("original");
        OperationAuthorizationFilter filter(&window);
        filter.protect(nullptr, "CONTROL", "operation");
        filter.protect(&button, "CONTROL", "operation");
        int clicks = 0;
        QObject::connect(&button, &QPushButton::clicked, [&] { ++clicks; });
        int prompts = 0;
        QString password;
        bool cancel = false;
        // 自动应答真实模态框；日常模式若意外弹框也不会挂住，而会被 prompts 断言捕获。
        QTimer responder;
        QObject::connect(&responder, &QTimer::timeout, [&] {
            if (auto *input = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
                ++prompts;
                input->setTextValue(password);
                if (cancel)
                    input->reject();
                else
                    input->accept();
            } else if (auto *message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                ++prompts;
                message->accept();
            }
        });
        responder.start(1);
        QTest::mouseClick(&button, Qt::LeftButton);
#if POINTMATCH_ENABLE_TEST_SECURITY
        check(clicks == 0 && prompts == 1, "unauthenticated operation is blocked");
        check(database.login("admin", "admin123"), "administrator login");
        password = "wrong";
        QTest::mouseClick(&button, Qt::LeftButton);
        check(clicks == 0 && prompts == 3, "wrong password blocks operation");
        cancel = true;
        QTest::mouseClick(&button, Qt::LeftButton);
        check(clicks == 0 && prompts == 4, "cancel blocks operation");
        cancel = false;
        password = "admin123";
        QTest::mouseClick(&button, Qt::LeftButton);
        check(clicks == 1 && prompts == 5, "correct password permits operation");
#else
        check(clicks == 1 && prompts == 0, "daily operation works without login or password dialog");
        check(button.toolTip() == "original", "daily tooltip does not request password");
        QTest::mouseClick(&button, Qt::LeftButton);
        check(clicks == 2 && prompts == 0, "repeated daily operation remains password-free");
#endif
    }
    database.closeConfig();
    std::printf("operation authorization: %d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
