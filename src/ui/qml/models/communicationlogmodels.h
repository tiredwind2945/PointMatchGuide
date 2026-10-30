#pragma once

#include "logging/communication/communicationlogrecords.h"

#include <QAbstractListModel>
#include <QSet>

class CommunicationEventModel final : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY totalCountChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(quint64 discardedCount READ discardedCount NOTIFY discardedCountChanged)

public:
    enum Role {
        SequenceRole = Qt::UserRole + 1,
        TimestampTextRole,
        MonotonicOffsetRole,
        ProtocolRole,
        ChannelIdRole,
        SessionIdRole,
        LocalEndpointRole,
        RemoteEndpointRole,
        SeverityRole,
        CategoryKeyRole,
        CategoryLabelRole,
        SummaryRole,
        DetailRole,
        SourceTextRole,
        CorrelationIdRole,
        HasRelatedFramesRole,
        SelectedRole
    };
    Q_ENUM(Role)

    enum SelectionMode {
        ReplaceSelection,
        ToggleSelection,
        RangeSelection
    };
    Q_ENUM(SelectionMode)

    explicit CommunicationEventModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int totalCount() const { return m_records.size(); }
    int selectedCount() const { return m_selectedSequences.size(); }
    quint64 discardedCount() const { return m_discardedCount; }

    void appendBatch(QVector<CommunicationEventRecord> records);
    void clear();
    void setCapacity(int maximumRows, int trimmedRows);
    void setScopeFilter(const QString &channelId, const QString &sessionId, const QString &groupId = {});
    void setAssociationScope(const QString &protocol, const QString &channel, const QString &session);
    void setSearchText(const QString &text);
    void setSeverityFilter(const QString &severity);
    void setAnomaliesOnly(bool enabled);
    void setConnectionChangesOnly(bool enabled);
    void setIncludeServiceEvents(bool enabled);
    void setCategoryFilter(const QString &categoryKey);
    void setCorrelationFilter(const QString &correlationId);

    Q_INVOKABLE void selectRow(int visibleRow, SelectionMode mode = ReplaceSelection);
    Q_INVOKABLE void clearSelection();

    const CommunicationEventRecord *recordAt(int visibleRow) const;
    const CommunicationEventRecord *recordBySequence(quint64 sequence) const;
    const QVector<CommunicationEventRecord> &retainedRecords() const { return m_records; }
    QVector<CommunicationEventRecord> visibleRecords() const;
    QVector<CommunicationEventRecord> selectedRecords() const;
    QStringList channelOptions() const;
    QStringList sessionOptions(const QString &channelId = {}, const QString &groupId = {}) const;
    QStringList severityOptions() const;
    QStringList categoryOptions() const;
    QVariantMap categoryLabels() const;
    QVariantMap sessionLabels(const QString &channelId = {}, const QString &groupId = {}) const;
    QVariantMap filterState() const;

signals:
    void countChanged();
    void totalCountChanged();
    void selectionChanged();
    void discardedCountChanged();
    void optionsChanged();

private:
    bool matches(const CommunicationEventRecord &record) const;
    void rebuildVisible();
    void notifySelectionChanged();
    // 收录生成筛选项和显示标签用到的键值；返回 true 表示出现新键值，需要通知 QML 重建选项。
    bool noteOptionKeys(const CommunicationEventRecord &record);

    QVector<CommunicationEventRecord> m_records;
    QVector<int> m_visibleRows;
    QSet<quint64> m_selectedSequences;
    int m_selectionAnchor = -1;
    int m_maximumRows = 1000;
    int m_trimmedRows = 900;
    quint64 m_discardedCount = 0;
    QString m_channelFilter;
    QString m_sessionFilter;
    QString m_sessionGroupFilter;
    QString m_associationProtocol;
    QString m_associationChannel;
    QString m_associationSession;
    QString m_searchText;
    QString m_severityFilter;
    bool m_anomaliesOnly = false;
    bool m_connectionChangesOnly = false;
    bool m_includeServiceEvents = false;
    QString m_categoryFilter;
    QString m_correlationFilter;
    QSet<QString> m_optionKeys;
};

class ProtocolFrameModel final : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY totalCountChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(quint64 discardedCount READ discardedCount NOTIFY discardedCountChanged)
    Q_PROPERTY(int previewByteLimit READ previewByteLimit WRITE setPreviewByteLimit NOTIFY previewByteLimitChanged)

public:
    enum Role {
        SequenceRole = Qt::UserRole + 1,
        TimestampTextRole,
        MonotonicOffsetRole,
        ProtocolRole,
        ChannelIdRole,
        SessionIdRole,
        LocalEndpointRole,
        RemoteEndpointRole,
        DirectionRole,
        LayerKeyRole,
        LayerLabelRole,
        FunctionKeyRole,
        FunctionLabelRole,
        SummaryRole,
        OriginalByteCountRole,
        PreviewHexRole,
        PreviewTruncatedRole,
        FullDataAvailableRole,
        CorrelationIdRole,
        ParseStateRole,
        ParseErrorRole,
        SelectedRole
    };
    Q_ENUM(Role)

    enum SelectionMode {
        ReplaceSelection,
        ToggleSelection,
        RangeSelection
    };
    Q_ENUM(SelectionMode)

    explicit ProtocolFrameModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int totalCount() const { return m_records.size(); }
    int selectedCount() const { return m_selectedSequences.size(); }
    quint64 discardedCount() const { return m_discardedCount; }
    int previewByteLimit() const { return m_previewByteLimit; }
    // 抓包导出只在导出前能拿到链路类型：当前可见报文全部携带完整原始帧和有效链路类型时才可用。
    bool captureExportAvailable() const;
    bool pcapExportAvailable() const;

    void appendBatch(QVector<ProtocolFrameRecord> records);
    void clear();
    void setCapacity(int maximumRows, int trimmedRows);
    void setPreviewByteLimit(int bytes);
    void setScopeFilter(const QString &channelId, const QString &sessionId, const QString &groupId = {});
    void setAssociationScope(const QString &protocol, const QString &channel, const QString &session);
    const QVector<ProtocolFrameRecord> &retainedRecords() const { return m_records; }
    void setSearchText(const QString &text);
    void setDirectionFilter(const QString &direction);
    void setLayerFilter(const QString &layerKey);
    void setFunctionFilter(const QString &functionKey);
    void setCorrelationFilter(const QString &correlationId);
    void setSequenceFilter(const QSet<quint64> &sequences);

    Q_INVOKABLE void selectRow(int visibleRow, SelectionMode mode = ReplaceSelection);
    Q_INVOKABLE void clearSelection();

    const ProtocolFrameRecord *recordAt(int visibleRow) const;
    const ProtocolFrameRecord *recordBySequence(quint64 sequence) const;
    // 相对上一条可见报文的单调时间差（微秒）；任一侧偏移无效时返回 -1。
    qint64 intervalToPreviousVisible(quint64 sequence) const;
    QVector<ProtocolFrameRecord> visibleRecords() const;
    QVector<ProtocolFrameRecord> selectedRecords() const;
    /// 按原始字节从后往前查找接收帧并覆盖其关联号（命令帧先入队、后知情，
    /// 旧关联可能是上一命令捕获窗口的残留）。未找到匹配帧时返回 false。
    bool attachCorrelationToFrame(const QString &correlationId,
                                  const QByteArray &frameBytes, const QString &protocol,
                                  const QString &channelId, const QString &sessionId);
    QStringList channelOptions() const;
    QStringList sessionOptions(const QString &channelId = {}, const QString &groupId = {}) const;
    QStringList directionOptions() const;
    QStringList layerOptions() const;
    QStringList functionOptions() const;
    QVariantMap layerLabels() const;
    QVariantMap functionLabels() const;
    QVariantMap sessionLabels(const QString &channelId = {}, const QString &groupId = {}) const;
    QVariantMap filterState() const;

signals:
    void countChanged();
    void totalCountChanged();
    void selectionChanged();
    void discardedCountChanged();
    void previewByteLimitChanged();
    void optionsChanged();

private:
    enum LinkTypeState {
        NoLinkType = -1,
        MixedLinkType = -2
    };

    bool matches(const ProtocolFrameRecord &record) const;
    void rebuildVisible();
    void notifySelectionChanged();
    // 统计可见报文的抓包能力；NoLinkType 表示尚未遇到可见链路类型。
    void noteVisibleCapture(const ProtocolFrameRecord &record);
    bool noteOptionKeys(const ProtocolFrameRecord &record);
    QString previewHex(const ProtocolFrameRecord &record) const;

    QVector<ProtocolFrameRecord> m_records;
    QVector<int> m_visibleRows;
    QSet<quint64> m_selectedSequences;
    int m_selectionAnchor = -1;
    int m_maximumRows = 500;
    int m_trimmedRows = 450;
    int m_previewByteLimit = 0;
    int m_visibleCaptureCapable = 0;
    int m_visibleLinkType = NoLinkType;
    quint64 m_discardedCount = 0;
    QString m_channelFilter;
    QString m_sessionFilter;
    QString m_sessionGroupFilter;
    QString m_associationProtocol;
    QString m_associationChannel;
    QString m_associationSession;
    QString m_searchText;
    QString m_directionFilter;
    QString m_layerFilter;
    QString m_functionFilter;
    QString m_correlationFilter;
    QSet<quint64> m_sequenceFilter;
    QSet<QString> m_optionKeys;
};

class ProtocolFieldModel final : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Role {
        NameRole = Qt::UserRole + 1,
        ValueRole,
        DescriptionRole,
        DepthRole,
        ByteOffsetRole,
        ByteLengthRole,
        ValidRole
    };
    Q_ENUM(Role)

    explicit ProtocolFieldModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void setFields(QVector<ProtocolFieldRecord> fields);
    void clear();

signals:
    void countChanged();

private:
    QVector<ProtocolFieldRecord> m_fields;
};
