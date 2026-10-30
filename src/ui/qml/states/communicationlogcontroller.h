#pragma once

#include "logging/communication/communicationlogcopytext.h"
#include "logging/communication/communicationlogexportcoordinator.h"
#include "ui/qml/models/communicationlogmodels.h"
#include "logging/communication/communicationlogrecorder.h"

#include <QQueue>
#include <QTimer>
#include <QUrl>
#include <optional>

class CommunicationLogController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QAbstractItemModel *eventModel READ eventModel CONSTANT)
    Q_PROPERTY(QAbstractItemModel *frameModel READ frameModel CONSTANT)
    Q_PROPERTY(QAbstractItemModel *fieldModel READ fieldModel CONSTANT)
    Q_PROPERTY(QString protocolDisplayName READ protocolDisplayName WRITE setProtocolDisplayName NOTIFY protocolDisplayNameChanged)
    Q_PROPERTY(QStringList channelOptions READ channelOptions NOTIFY optionsChanged)
    Q_PROPERTY(QStringList sessionOptions READ sessionOptions NOTIFY optionsChanged)
    Q_PROPERTY(QStringList sessionGroupOptions READ sessionGroupOptions NOTIFY optionsChanged)
    Q_PROPERTY(QVariantMap sessionGroupLabels READ sessionGroupLabels NOTIFY optionsChanged)
    Q_PROPERTY(QString sessionGroupFilter READ sessionGroupFilter WRITE setSessionGroupFilter NOTIFY scopeFilterChanged)
    Q_PROPERTY(QStringList eventSeverityOptions READ eventSeverityOptions NOTIFY optionsChanged)
    Q_PROPERTY(QStringList eventCategoryOptions READ eventCategoryOptions NOTIFY optionsChanged)
    Q_PROPERTY(QStringList frameLayerOptions READ frameLayerOptions NOTIFY optionsChanged)
    Q_PROPERTY(QStringList frameFunctionOptions READ frameFunctionOptions NOTIFY optionsChanged)
    Q_PROPERTY(QVariantMap eventCategoryLabels READ eventCategoryLabels NOTIFY optionsChanged)
    Q_PROPERTY(QVariantMap frameLayerLabels READ frameLayerLabels NOTIFY optionsChanged)
    Q_PROPERTY(QVariantMap frameFunctionLabels READ frameFunctionLabels NOTIFY optionsChanged)
    Q_PROPERTY(QVariantMap sessionLabels READ sessionLabels NOTIFY optionsChanged)
    Q_PROPERTY(QString channelFilter READ channelFilter WRITE setChannelFilter NOTIFY scopeFilterChanged)
    Q_PROPERTY(QString sessionFilter READ sessionFilter WRITE setSessionFilter NOTIFY scopeFilterChanged)
    Q_PROPERTY(QString eventSearchText READ eventSearchText WRITE setEventSearchText NOTIFY eventFilterChanged)
    Q_PROPERTY(QString eventSeverityFilter READ eventSeverityFilter WRITE setEventSeverityFilter NOTIFY eventFilterChanged)
    Q_PROPERTY(bool eventAnomaliesOnly READ eventAnomaliesOnly WRITE setEventAnomaliesOnly NOTIFY eventFilterChanged)
    Q_PROPERTY(bool eventConnectionChangesOnly READ eventConnectionChangesOnly WRITE setEventConnectionChangesOnly NOTIFY eventFilterChanged)
    Q_PROPERTY(bool includeServiceEvents READ includeServiceEvents WRITE setIncludeServiceEvents NOTIFY eventFilterChanged)
    Q_PROPERTY(QString eventCategoryFilter READ eventCategoryFilter WRITE setEventCategoryFilter NOTIFY eventFilterChanged)
    Q_PROPERTY(QString frameSearchText READ frameSearchText WRITE setFrameSearchText NOTIFY frameFilterChanged)
    Q_PROPERTY(QString frameDirectionFilter READ frameDirectionFilter WRITE setFrameDirectionFilter NOTIFY frameFilterChanged)
    Q_PROPERTY(QString frameLayerFilter READ frameLayerFilter WRITE setFrameLayerFilter NOTIFY frameFilterChanged)
    Q_PROPERTY(QString frameFunctionFilter READ frameFunctionFilter WRITE setFrameFunctionFilter NOTIFY frameFilterChanged)
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)
    Q_PROPERTY(bool followSelectedEvent READ followSelectedEvent WRITE setFollowSelectedEvent NOTIFY followSelectedEventChanged)
    Q_PROPERTY(QString frameViewScope READ frameViewScope WRITE setFrameViewScope NOTIFY frameFilterChanged)
    Q_PROPERTY(QVariantMap selectedEventEvidence READ selectedEventEvidence NOTIFY evidenceChanged)
    Q_PROPERTY(bool relatedEventsOnly READ relatedEventsOnly NOTIFY eventFilterChanged)
    Q_PROPERTY(int previewByteLimit READ previewByteLimit WRITE setPreviewByteLimit NOTIFY previewByteLimitChanged)
    Q_PROPERTY(int eventCount READ eventCount NOTIFY countsChanged)
    Q_PROPERTY(int eventTotalCount READ eventTotalCount NOTIFY countsChanged)
    Q_PROPERTY(QString retainedEventTimeRange READ retainedEventTimeRange NOTIFY countsChanged)
    Q_PROPERTY(int frameCount READ frameCount NOTIFY countsChanged)
    Q_PROPERTY(int frameTotalCount READ frameTotalCount NOTIFY countsChanged)
    // 当前可见报文是否具备抓包导出条件；界面据此决定是否提供 PCAP/PCAPNG 选项。
    Q_PROPERTY(bool frameCaptureExportAvailable READ frameCaptureExportAvailable NOTIFY countsChanged)
    Q_PROPERTY(bool framePcapExportAvailable READ framePcapExportAvailable NOTIFY countsChanged)
    Q_PROPERTY(int selectedEventCount READ selectedEventCount NOTIFY selectionChanged)
    Q_PROPERTY(int selectedFrameCount READ selectedFrameCount NOTIFY selectionChanged)
    Q_PROPERTY(quint64 newEventCount READ newEventCount NOTIFY pendingStateChanged)
    Q_PROPERTY(quint64 newFrameCount READ newFrameCount NOTIFY pendingStateChanged)
    Q_PROPERTY(quint64 omittedEventCount READ omittedEventCount NOTIFY pendingStateChanged)
    Q_PROPERTY(quint64 omittedFrameCount READ omittedFrameCount NOTIFY pendingStateChanged)
    Q_PROPERTY(quint64 queueOmittedCount READ queueOmittedCount NOTIFY pendingStateChanged)
    Q_PROPERTY(quint64 cacheEvictedCount READ cacheEvictedCount NOTIFY pendingStateChanged)
    Q_PROPERTY(int pendingEventCount READ pendingEventCount NOTIFY pendingStateChanged)
    Q_PROPERTY(int pendingFrameCount READ pendingFrameCount NOTIFY pendingStateChanged)
    Q_PROPERTY(QString selectedEventSummary READ selectedEventSummary NOTIFY selectedEventChanged)
    Q_PROPERTY(QString selectedEventDetail READ selectedEventDetail NOTIFY selectedEventChanged)
    Q_PROPERTY(QString selectedEventContext READ selectedEventContext NOTIFY selectedEventChanged)
    Q_PROPERTY(QVariantMap selectedEventData READ selectedEventData NOTIFY selectedEventChanged)
    Q_PROPERTY(QVariantMap selectedFrameData READ selectedFrameData NOTIFY selectedFrameChanged)
    Q_PROPERTY(QString selectedEventCorrelationId READ selectedEventCorrelationId NOTIFY selectedEventChanged)
    Q_PROPERTY(bool selectedEventHasRelatedFrames READ selectedEventHasRelatedFrames NOTIFY selectedEventChanged)
    Q_PROPERTY(QString selectedFrameSummary READ selectedFrameSummary NOTIFY selectedFrameChanged)
    Q_PROPERTY(QString selectedFrameHex READ selectedFrameHex NOTIFY selectedFrameChanged)
    Q_PROPERTY(QString selectedFrameAscii READ selectedFrameAscii NOTIFY selectedFrameChanged)
    Q_PROPERTY(QString selectedFrameContext READ selectedFrameContext NOTIFY selectedFrameChanged)
    Q_PROPERTY(QString selectedFrameCorrelationId READ selectedFrameCorrelationId NOTIFY selectedFrameChanged)
    Q_PROPERTY(QString selectedFrameParseState READ selectedFrameParseState NOTIFY selectedFrameChanged)
    Q_PROPERTY(QString selectedFrameParseError READ selectedFrameParseError NOTIFY selectedFrameChanged)
    Q_PROPERTY(int selectedFrameByteCount READ selectedFrameByteCount NOTIFY selectedFrameChanged)
    // 已捕获字节数与完整性：原始内容被截断时界面必须明确提示，不能当作完整报文展示。
    Q_PROPERTY(int selectedFrameCapturedBytes READ selectedFrameCapturedBytes NOTIFY selectedFrameChanged)
    Q_PROPERTY(bool selectedFrameFullDataAvailable READ selectedFrameFullDataAvailable NOTIFY selectedFrameChanged)
    // 与上一条可见报文的单调时间差（微秒，-1 表示不可用）。
    Q_PROPERTY(qint64 selectedFrameIntervalUs READ selectedFrameIntervalUs NOTIFY selectedFrameIntervalChanged)
    Q_PROPERTY(QString selectedFrameIntervalSource READ selectedFrameIntervalSource NOTIFY selectedFrameIntervalChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged)
    // 导出在后台线程写盘；界面据此禁用重复导出并显示进行中状态。
    Q_PROPERTY(bool exporting READ exporting NOTIFY exportingChanged)
    Q_PROPERTY(bool snapshotAvailable READ snapshotAvailable NOTIFY snapshotChanged)
    Q_PROPERTY(bool preparedExportAvailable READ preparedExportAvailable NOTIFY preparedExportChanged)
    Q_PROPERTY(QString preparedExportKind READ preparedExportKind NOTIFY preparedExportChanged)
    Q_PROPERTY(bool preparedExportPcapExportAvailable READ preparedExportPcapExportAvailable NOTIFY preparedExportChanged)
    Q_PROPERTY(bool preparedExportCaptureExportAvailable READ preparedExportCaptureExportAvailable NOTIFY preparedExportChanged)
    Q_PROPERTY(QString snapshotSummary READ snapshotSummary NOTIFY snapshotChanged)
    // 保留条数属于用户偏好：影响长期运行时内存占用与被裁剪记录数量，设置后立即生效。
    Q_PROPERTY(int retainedEventLimit READ retainedEventLimit WRITE setRetainedEventLimit NOTIFY retainedLimitsChanged)
    Q_PROPERTY(int retainedFrameLimit READ retainedFrameLimit WRITE setRetainedFrameLimit NOTIFY retainedLimitsChanged)
    // 导出/快照文件对话框的起始目录；为空时由系统决定。
    Q_PROPERTY(QUrl exportDirectory READ exportDirectory NOTIFY exportDirectoryChanged)
    // 同一起始目录的本地路径文本：QML 的 url 值类型没有 toLocalFile()，展示文本由控制器给出。
    Q_PROPERTY(QString exportDirectoryText READ exportDirectoryText NOTIFY exportDirectoryChanged)
    // 连续录制：把已受理事件和报文持续写入滚动文件，不受保留上限与暂停影响。
    Q_PROPERTY(bool recording READ recording NOTIFY recordingChanged)
    Q_PROPERTY(bool offline READ offline NOTIFY offlineChanged)
    Q_PROPERTY(bool recordingFailed READ recordingFailed NOTIFY recordingChanged)
    Q_PROPERTY(QString recordingError READ recordingError NOTIFY recordingChanged)
    Q_PROPERTY(QString recordingDirectory READ recordingDirectory NOTIFY recordingChanged)
    Q_PROPERTY(QString recordingSummary READ recordingSummary NOTIFY recordingChanged)
    Q_PROPERTY(int recordingLineCount READ recordingLineCount NOTIFY recordingProgress)
    Q_PROPERTY(int recordingDroppedCount READ recordingDroppedCount NOTIFY recordingProgress)

public:
    explicit CommunicationLogController(QObject *parent = nullptr);

    QAbstractItemModel *eventModel() { return &m_eventModel; }
    QAbstractItemModel *frameModel() { return &m_frameModel; }
    QAbstractItemModel *fieldModel() { return &m_fieldModel; }
    CommunicationEventModel *eventModelObject() { return &m_eventModel; }
    ProtocolFrameModel *frameModelObject() { return &m_frameModel; }

    QString protocolDisplayName() const { return m_protocolDisplayName; }
    void setProtocolDisplayName(const QString &name);
    QStringList channelOptions() const;
    QStringList sessionOptions() const;
    QStringList sessionGroupOptions() const;
    QVariantMap sessionGroupLabels() const;
    QString sessionGroupFilter() const { return m_sessionGroupFilter; }
    void setSessionGroupFilter(const QString &groupId);
    QStringList eventSeverityOptions() const { return m_eventModel.severityOptions(); }
    QStringList eventCategoryOptions() const { return m_eventModel.categoryOptions(); }
    QStringList frameLayerOptions() const { return m_frameModel.layerOptions(); }
    QStringList frameFunctionOptions() const { return m_frameModel.functionOptions(); }
    QVariantMap eventCategoryLabels() const { return m_eventModel.categoryLabels(); }
    QVariantMap frameLayerLabels() const { return m_frameModel.layerLabels(); }
    QVariantMap frameFunctionLabels() const { return m_frameModel.functionLabels(); }
    QVariantMap sessionLabels() const;

    QString channelFilter() const { return m_channelFilter; }
    void setChannelFilter(const QString &channelId);
    QString sessionFilter() const { return m_sessionFilter; }
    void setSessionFilter(const QString &sessionId);
    QString eventSearchText() const { return m_eventSearchText; }
    void setEventSearchText(const QString &text);
    QString eventSeverityFilter() const { return m_eventSeverityFilter; }
    void setEventSeverityFilter(const QString &severity);
    bool eventAnomaliesOnly() const { return m_eventAnomaliesOnly; }
    void setEventAnomaliesOnly(bool enabled);
    bool eventConnectionChangesOnly() const { return m_eventConnectionChangesOnly; }
    void setEventConnectionChangesOnly(bool enabled);
    bool includeServiceEvents() const { return m_includeServiceEvents; }
    void setIncludeServiceEvents(bool enabled);
    QString eventCategoryFilter() const { return m_eventCategoryFilter; }
    void setEventCategoryFilter(const QString &categoryKey);
    QString frameSearchText() const { return m_frameSearchText; }
    void setFrameSearchText(const QString &text);
    QString frameDirectionFilter() const { return m_frameDirectionFilter; }
    void setFrameDirectionFilter(const QString &direction);
    QString frameLayerFilter() const { return m_frameLayerFilter; }
    void setFrameLayerFilter(const QString &layerKey);
    QString frameFunctionFilter() const { return m_frameFunctionFilter; }
    void setFrameFunctionFilter(const QString &functionKey);

    bool paused() const { return m_paused; }
    bool followSelectedEvent() const { return m_followSelectedEvent; }
    QString frameViewScope() const { return m_frameViewScope; }
    void setFrameViewScope(const QString &scope);
    QVariantMap selectedEventEvidence() const;
    bool relatedEventsOnly() const { return !m_eventCorrelationFilter.isEmpty(); }
    void setFollowSelectedEvent(bool enabled);
    void setPaused(bool paused);
    int previewByteLimit() const { return m_frameModel.previewByteLimit(); }
    void setPreviewByteLimit(int bytes);

    int eventCount() const { return m_eventModel.rowCount(); }
    int eventTotalCount() const { return m_eventModel.totalCount(); }
    QString retainedEventTimeRange() const;
    int frameCount() const { return m_frameModel.rowCount(); }
    int frameTotalCount() const { return m_frameModel.totalCount(); }
    bool frameCaptureExportAvailable() const { return m_frameModel.captureExportAvailable(); }
    bool framePcapExportAvailable() const { return m_frameModel.pcapExportAvailable(); }
    int selectedEventCount() const { return m_eventModel.selectedCount(); }
    int selectedFrameCount() const { return m_frameModel.selectedCount(); }
    quint64 newEventCount() const { return m_newEventCount; }
    quint64 newFrameCount() const { return m_newFrameCount; }
    quint64 omittedEventCount() const;
    quint64 omittedFrameCount() const;
    quint64 queueOmittedCount() const { return m_queueOmittedEvents + m_queueOmittedFrames; }
    quint64 cacheEvictedCount() const { return m_eventModel.discardedCount() + m_frameModel.discardedCount(); }
    int pendingEventCount() const { return m_pendingEvents.size(); }
    int pendingFrameCount() const { return m_pendingFrames.size(); }

    QString selectedEventSummary() const;
    QString selectedEventDetail() const;
    QString selectedEventContext() const;
    QVariantMap selectedEventData() const;
    QVariantMap selectedFrameData() const;
    QString selectedEventCorrelationId() const;
    bool selectedEventHasRelatedFrames() const;
    QString selectedFrameSummary() const;
    QString selectedFrameHex() const;
    QString selectedFrameAscii() const;
    QString selectedFrameContext() const;
    QString selectedFrameCorrelationId() const;
    QString selectedFrameParseState() const;
    QString selectedFrameParseError() const;
    int selectedFrameByteCount() const;
    int selectedFrameCapturedBytes() const;
    bool selectedFrameFullDataAvailable() const;
    qint64 selectedFrameIntervalUs() const;
    QString selectedFrameIntervalSource() const;
    QString statusMessage() const { return m_statusMessage; }
    QString errorMessage() const { return m_errorMessage; }
    bool exporting() const { return m_exportCoordinator.exporting(); }
    bool snapshotAvailable() const { return m_snapshot.has_value(); }
    bool preparedExportAvailable() const { return m_preparedExport.has_value(); }
    QString preparedExportKind() const { return m_preparedExport ? m_preparedExport->kind : QString(); }
    bool preparedExportPcapExportAvailable() const;
    bool preparedExportCaptureExportAvailable() const;
    QString snapshotSummary() const;
    int retainedEventLimit() const { return m_retainedEventLimit; }
    int retainedFrameLimit() const { return m_retainedFrameLimit; }
    void setRetainedEventLimit(int limit);
    void setRetainedFrameLimit(int limit);
    QUrl exportDirectory() const { return m_exportDirectory; }
    QString exportDirectoryText() const { return m_exportDirectory.toLocalFile(); }
    bool recording() const { return m_recorder.active(); }
    bool recordingFailed() const { return m_recorder.failedState(); }
    QString recordingError() const { return m_recorder.errorString(); }
    QByteArray recordingSessionMetadata() const { return m_recorder.sessionMetadata(); }
    QString recordingDirectory() const { return m_recorder.directory(); }
    QString recordingSummary() const { return m_recorder.summary(); }
    int recordingLineCount() const { return int(m_recorder.lineCount()); }
    int recordingDroppedCount() const { return int(m_recorder.droppedCount()); }

    bool offline() const { return m_offline; }
    /// 返回独立值快照，不改变筛选、暂停、用户已冻结的导出或在线连接。
    CommunicationLogSnapshot diagnosticSnapshot() const;

    void resetProjectHistory();
    bool enqueueEvent(CommunicationEventRecord record);
    bool enqueueFrame(ProtocolFrameRecord record);
    /// 结构化事件回填先前入队的 RX：要求协议、通道、会话、原始字节均匹配。
    /// 作用于待刷新队列及保留模型；缺失身份或无匹配时返回 false，不跨会话猜测。
    bool attachCorrelationToLastFrame(const QString &correlationId,
                                      const QByteArray &frameBytes, const QString &protocol,
                                      const QString &channelId, const QString &sessionId);
    void setBufferingLimits(int pendingLimit, int batchSize, int refreshIntervalMs);

    Q_INVOKABLE void selectEventRow(int visibleRow, int selectionMode = 0);
    Q_INVOKABLE void selectFrameRow(int visibleRow, int selectionMode = 0);
    Q_INVOKABLE void clearEventSelection();
    Q_INVOKABLE void clearFrameSelection();
    Q_INVOKABLE bool copySelectedEvents();
    Q_INVOKABLE bool copySelectedEventDetails();
    Q_INVOKABLE bool copySelectedFrames();
    Q_INVOKABLE void clearEvents();
    Q_INVOKABLE void clearFrames();
    Q_INVOKABLE void resetFilters();
    Q_INVOKABLE void resetEventFilters();
    Q_INVOKABLE void resetFrameFilters();
    Q_INVOKABLE void showRelatedFrames();
    Q_INVOKABLE void showSessionFrames();
    /// 从业务操作定位明确关联的事件与报文；身份不完整或记录已淘汰时不改变当前筛选。
    Q_INVOKABLE bool navigateToRelatedFrames(const QString &protocol, const QString &channelId,
                                             const QString &sessionId, const QString &correlationId);
    Q_INVOKABLE void showRelatedEvents();
    Q_INVOKABLE void clearCorrelationFilter();
    Q_INVOKABLE void acknowledgePendingCounts(bool events = true, bool frames = true);
    Q_INVOKABLE void dismissErrorMessage();
    // 定位上一条/下一条 warning 或 error 事件；返回是否命中（面板据此滚动到该行）。
    Q_INVOKABLE bool selectAdjacentAnomaly(bool forward);
    /// 定位当前通道/会话已显示缓存中的最近异常；成功时清除事件侧浏览条件。
    Q_INVOKABLE bool selectLatestAnomaly();
    /// 按明确会话及类别定位已显示缓存中的最近事件；不会按时间猜测会话。
    Q_INVOKABLE bool navigateToSessionEvent(const QString &sessionId, const QString &categoryKey,
                                            const QString &statisticsSegment = {});
    Q_INVOKABLE bool navigateToMmsRejection(const QString &ied, const QString &leg);
    Q_INVOKABLE bool exportCurrent(const QString &recordKind, const QUrl &fileUrl,
                                   const QString &formatName);
    Q_INVOKABLE bool prepareExport(const QString &recordKind);
    Q_INVOKABLE bool exportPrepared(const QUrl &fileUrl, const QString &formatName);
    Q_INVOKABLE void discardPreparedExport();
    Q_INVOKABLE bool captureSnapshot();
    Q_INVOKABLE bool exportSnapshot(const QUrl &fileUrl);
    Q_INVOKABLE void discardSnapshot();
    /// 设置导出/快照的起始目录；传入空 URL 表示交回系统默认。
    Q_INVOKABLE void setExportDirectory(const QUrl &directory);
    /// 开始连续录制：写入导出默认目录（未设置时用应用数据目录下的 recordings）。
    /// 返回空串表示成功，否则返回可直接展示的原因。
    Q_INVOKABLE QString startRecording();
    Q_INVOKABLE void stopRecording();

signals:
    void protocolDisplayNameChanged();
    void optionsChanged();
    void scopeFilterChanged();
    void eventFilterChanged();
    void frameFilterChanged();
    void pausedChanged();
    void followSelectedEventChanged();
    void previewByteLimitChanged();
    void countsChanged();
    void selectionChanged();
    void pendingStateChanged();
    void selectedEventChanged();
    void evidenceChanged();
    void selectedFrameChanged();
    void selectedFrameIntervalChanged();
    void statusMessageChanged();
    void errorMessageChanged();
    void viewRequested(int tabIndex);
    void eventRowRequested(int visibleRow);
    void frameRowRequested(int visibleRow);
    void exportingChanged();
    void snapshotChanged();
    void preparedExportChanged();
    void retainedLimitsChanged();
    void exportDirectoryChanged();
    void recordingChanged();
    void recordingProgress();
    void offlineChanged();

private:
    friend class CommunicationLogArchiveController;
    void replaceOfflineRecords(CommunicationLogSnapshot snapshot);
    void scheduleFlush();
    void flushPending();
    void updateScopeFilters();
    void updateRelatedFrameFilter();
    void navigateEventFrames(const QString &scope);
    void setStatusMessage(const QString &message);
    void setErrorMessage(const QString &message);
    bool validateEvent(const CommunicationEventRecord &record, QString *error) const;
    bool validateFrame(const ProtocolFrameRecord &record, QString *error) const;
    QVariantMap exportContext(const QString &scope) const;
    bool startExport(const CommunicationLogSnapshot &snapshot, const QUrl &fileUrl,
                     CommunicationLogExporter::Format format);
    void loadLogSettings();
    void applyRetainedLimits();
    void persistLogSettings();
    void rememberExportDirectory(const QString &filePath);
    /// 连续录制的根目录：优先用导出默认目录，否则用应用数据目录下的 recordings。
    QString recordingBaseDirectory() const;

    CommunicationEventModel m_eventModel;
    ProtocolFrameModel m_frameModel;
    ProtocolFieldModel m_fieldModel;
    QQueue<CommunicationEventRecord> m_pendingEvents;
    QQueue<ProtocolFrameRecord> m_pendingFrames;
    QTimer m_flushTimer;
    // 导出的编码与写盘在后台线程执行，结果经 finished 回到 GUI 线程。
    CommunicationLogExportCoordinator m_exportCoordinator;
    // 连续录制：写盘线程由 Recorder 自己管理，这里只持有句柄与进度定时器。
    CommunicationLogRecorder m_recorder;
    QTimer m_recordingTimer;
    qint64 m_recordingPartBytes = 16 * 1024 * 1024;
    int m_pendingLimit = 500;
    int m_batchSize = 64;
    int m_retainedEventLimit = 1000;
    int m_retainedFrameLimit = 500;
    QUrl m_exportDirectory;
    bool m_paused = false;
    bool m_followSelectedEvent = false;
    QString m_frameViewScope = QStringLiteral("all");
    quint64 m_nextEventSequence = 1;
    quint64 m_nextFrameSequence = 1;
    quint64 m_queueOmittedEvents = 0;
    quint64 m_queueOmittedFrames = 0;
    quint64 m_newEventCount = 0;
    quint64 m_newFrameCount = 0;
    quint64 m_clearedEvents = 0;
    quint64 m_clearedFrames = 0;
    quint64 m_previousOmittedEvents = 0;
    quint64 m_previousOmittedFrames = 0;
    std::optional<CommunicationLogSnapshot> m_snapshot;
    std::optional<CommunicationLogSnapshot> m_preparedExport;
    bool m_exportingPrepared = false;
    bool m_exportFailed = false;
    bool m_offline = false;
    QVariantMap m_offlineContext;
    QString m_protocolDisplayName = QStringLiteral("通信监视");
    QString m_channelFilter;
    QString m_sessionFilter;
    QString m_sessionGroupFilter;
    QString m_eventSearchText;
    QString m_eventSeverityFilter;
    bool m_eventAnomaliesOnly = false;
    bool m_eventConnectionChangesOnly = false;
    bool m_includeServiceEvents = false;
    QString m_eventCategoryFilter;
    QString m_frameSearchText;
    QString m_frameDirectionFilter;
    QString m_frameLayerFilter;
    QString m_frameFunctionFilter;
    QString m_eventCorrelationFilter;
    QString m_frameCorrelationFilter;
    quint64 m_selectedEventSequence = 0;
    quint64 m_selectedFrameSequence = 0;
    QString m_statusMessage;
    QString m_errorMessage;
};
