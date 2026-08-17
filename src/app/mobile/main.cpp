#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include "qmlclient.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("PointMatchGuide"));
    app.setOrganizationName(QStringLiteral("PMG"));

    QQmlApplicationEngine engine;

    QmlIec104Client client;
    engine.rootContext()->setContextProperty(QStringLiteral("iec104"), &client);

    engine.load(QUrl(QStringLiteral("qrc:/qml/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return -1;

    return app.exec();
}
