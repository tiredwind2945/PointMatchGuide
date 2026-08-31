#include "importpagewidget.h"
#include "ui_importpagewidget.h"
#include "importfilerow.h"

#include <QEvent>
#include <QFile>
#include <QTimer>

ImportPageWidget::ImportPageWidget(QWidget *parent)
    : QWidget(parent), m_ui(std::make_unique<Ui::ImportPageWidget>())
{
    m_ui->setupUi(this);
    setAttribute(Qt::WA_StyledBackground);
    m_ui->row_scd->configure(tr("scd"), tr("SCD 相关数据文件"),
        tr("变电站配置描述文件，包含 IED、通信配置和站内模型。支持 .scd 文件。"), "#1677ff");
    m_ui->row_rcd->configure(tr("rcd"), tr("RCD 相关数据文件"),
        tr("远动配置文件，包含转发点及合成信号关系。支持 .rcd 文件。"), "#00b982");
    m_ui->row_master->configure(tr("主站点表"), tr("主站点信息数据文件"),
        tr("调度主站点表，请按模板维护列。仅支持 .xlsx，不支持 .xls。"), "#f5a623", true);
    m_ui->row_cime->configure(tr("cime"), tr("CIME 相关数据文件"),
        tr("全站测控点信息文件，用于设备模型与后台点表映射。"), "#7950e8");
    m_ui->row_cime->setProperty("lastRow", true);
    QFile style(":/import/importpage.qss");
    if (style.open(QIODevice::ReadOnly)) m_styleTemplate = QString::fromUtf8(style.readAll());
    // 以滚动区视口适配；小窗口保留最小可读宽度并滚动，不挤掉操作按钮。
    m_ui->sa_import->viewport()->installEventFilter(this);
    updateMetrics();
}

ImportPageWidget::~ImportPageWidget() = default;

ImportFileRow *ImportPageWidget::row(int fileType) const
{
    switch (fileType) {
    case 1: return m_ui->row_scd;
    case 2: return m_ui->row_rcd;
    case 3: return m_ui->row_cime;
    case 4: return m_ui->row_master;
    default: return nullptr;
    }
}

QPushButton *ImportPageWidget::importButton(int fileType) const
{
    return row(fileType) ? row(fileType)->importButton() : nullptr;
}

QPushButton *ImportPageWidget::viewButton(int fileType) const
{
    return row(fileType) ? row(fileType)->viewButton() : nullptr;
}

void ImportPageWidget::setFileStatus(int fileType, const ImportFileStatus &status, bool projectOpen, bool busy)
{
    if (auto *item = row(fileType)) item->setStatus(status, projectOpen, busy);
}

bool ImportPageWidget::eventFilter(QObject *watched, QEvent *event)
{
    // 样式与固定列宽可能触发滚动条重排，必须退出当前 resize 调用栈后再更新。
    if (watched == m_ui->sa_import->viewport() && event->type() == QEvent::Resize && !m_metricsPending) {
        m_metricsPending = true;
        QTimer::singleShot(0, this, [this]() {
            m_metricsPending = false;
            updateMetrics();
        });
    }
    return QWidget::eventFilter(watched, event);
}

void ImportPageWidget::updateMetrics()
{
    const int width = qMax(880, m_ui->sa_import->viewport()->width());
    if (width == m_lastWidth) return;
    m_lastWidth = width;
    const qreal scale = qBound(0.68, width / 1742.0, 1.15);
    const auto px = [scale](int value) { return qRound(value * scale); };
    QString style = m_styleTemplate;
    style.replace("@BODY@", QString::number(px(22)))
         .replace("@TITLE@", QString::number(px(28)))
         .replace("@COUNT@", QString::number(px(24)))
         .replace("@SMALL@", QString::number(px(18)))
         .replace("@RADIUS@", QString::number(px(8)))
         .replace("@PILL@", QString::number(px(20)));
    setStyleSheet(style);
    const int margin = px(38);
    const int available = width - 2 * margin - 2;
    QList<int> columns{qRound(available * .263), qRound(available * .3265),
                       qRound(available * .264), 0};
    columns[3] = available - columns[0] - columns[1] - columns[2];
    for (int type = 1; type <= 4; ++type) row(type)->setMetrics(scale, columns);
    // 不再预留表头高度；最小内容高度只由四个文件行决定。
    m_ui->w_import_table->setMinimumHeight(px(4 * 154));
}
