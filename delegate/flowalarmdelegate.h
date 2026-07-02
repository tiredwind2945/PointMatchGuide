#include <QStyledItemDelegate>
#include <QPainter>
#include <QLinearGradient>
#include <QTimer>
#include <QSet>
#include <QTableWidget>

class FlowAlarmDelegate : public QStyledItemDelegate
{
public:
    explicit FlowAlarmDelegate(QTableWidget *table)
        : QStyledItemDelegate(table),
          m_table(table),
          m_offset(0)
    {
        m_timer = new QTimer(this);

        connect(m_timer, &QTimer::timeout, this, [=]() {
            if (m_alarmRows.isEmpty())
                return;

            m_offset += 6;
            if (m_offset > 300)
                m_offset = 0;

            // 只刷新视图
            m_table->viewport()->update();
        });

        // timer 初始不启动，有告警行时才启动
        // m_timer->start(40);
    }

    // ===== 添加告警行 =====
    void addAlarmRow(int row)
    {
        bool wasEmpty = m_alarmRows.isEmpty();
        m_alarmRows.insert(row);
        if (wasEmpty)
            m_timer->start(40); // 从无到有，启动动画
    }

    // ===== 取消告警行 =====
    void removeAlarmRow(int row)
    {
        m_alarmRows.remove(row);
        if (m_alarmRows.isEmpty())
            m_timer->stop();
        m_table->viewport()->update();
    }

    // ===== 清空所有告警 =====
    void clearAlarm()
    {
        m_alarmRows.clear();
        m_timer->stop();
        m_table->viewport()->update();
    }

    void paint(QPainter *painter,
               const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        bool isAlarm = m_alarmRows.contains(index.row());

        painter->save();

        if (isAlarm)
        {
            QRect rect = option.rect;

            // ===== 横向流动渐变 =====
            QLinearGradient gradient(
                rect.left() - m_offset,
                rect.top(),
                rect.right() - m_offset,
                rect.top());

            gradient.setColorAt(0.0, QColor(100, 0, 0));
            gradient.setColorAt(0.5, QColor(255, 0, 0));
            gradient.setColorAt(1.0, QColor(100, 0, 0));

            painter->fillRect(rect, gradient);
        }

        // ===== 第5列画红色胶囊 =====
        if (isAlarm && index.column() == 4)
        {
            QRect rect = option.rect;
            QRect pillRect = rect.adjusted(12, 6, -12, -6);

            painter->setRenderHint(QPainter::Antialiasing, true);

            painter->setBrush(QColor(220, 0, 0));
            painter->setPen(Qt::NoPen);

            painter->drawRoundedRect(
                pillRect,
                pillRect.height()/2,
                pillRect.height()/2);

            painter->setPen(Qt::white);
            painter->drawText(rect,
                              Qt::AlignCenter,
                              index.data().toString());

            painter->restore();
            return;
        }

        QStyledItemDelegate::paint(painter, option, index);

        painter->restore();
    }

private:
    QTableWidget *m_table;
    QTimer *m_timer;
    QSet<int> m_alarmRows;
    int m_offset;
};