#pragma once

#include "core/formalpointmatchengine.h"

#include <QHash>
#include <QObject>

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow;
class QTimer;

/// 主厂站自动对点页面控制器，只负责编排界面和业务引擎。
class FormalPointMatchController final : public QObject
{
    Q_OBJECT
public:
    FormalPointMatchController(Ui::MainWindow *ui, MainWindow *window,
                               FormalPointMatchEngine *engine);

    void init();
    void reset();
    void reloadMappings();
    void handleAllChannelsDisconnected();

private:
    void onStart();
    void onPause();
    void onStop();
    void onClear();
    void onPointProcessed(const FormalPointMatchResult &result);
    void refreshStatus();
    void updateSummary();
    void populatePointTable(const QVector<FormalPointRecord> &points);
    void updateResultRow(int row, const FormalPointMatchResult &result);
    bool matchesFilter(const FormalPointMatchResult &result) const;
    static QString pointTypeText(int pointType);
    static QString statusText(const QString &status);

    Ui::MainWindow *ui = nullptr;
    MainWindow *m_window = nullptr;
    FormalPointMatchEngine *m_engine = nullptr;
    QTimer *m_statusTimer = nullptr;
    int m_receivedCount = 0;
    int m_updatedCount = 0;
    int m_failedCount = 0;
    int m_pointCount = 0;
    QHash<int, int> m_rowByMappingId;
};
