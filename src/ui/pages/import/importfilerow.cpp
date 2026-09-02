#include "importfilerow.h"
#include "ui_importfilerow.h"

#include <QFile>
#include <QPainter>
#include <QResizeEvent>
#include <QStyle>
#include <QSvgRenderer>
#include <QToolTip>
#include <QTimer>

namespace {
// 使用随程序发布的 Fluent / Lucide 图标；只调整配色，不手绘图形。
QPixmap iconPixmap(const QString &name, const QString &color, int size, qreal density)
{
    QFile file(":/import/" + name + ".svg");
    if (!file.open(QIODevice::ReadOnly)) return {};
    QByteArray svg = file.readAll();
    svg.replace("currentColor", color.toUtf8()).replace("#212121", color.toUtf8());
    if (name == QLatin1String("document") && color != QLatin1String("#1677ff")) {
        const QColor base(color);
        svg.replace("#4894FE", base.name().toUtf8());
        svg.replace("#6CE0FF", base.lighter(170).name().toUtf8());
        svg.replace("#4A43CB", base.darker(150).name().toUtf8());
        svg.replace("#9FF0F9", base.lighter(185).name().toUtf8());
        svg.replace("#B3E0FF", base.lighter(190).name().toUtf8());
        svg.replace("#9DEAFF", base.lighter(175).name().toUtf8());
    }
    QSvgRenderer renderer(svg);
    QPixmap pixmap(qRound(size * density), qRound(size * density));
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    renderer.render(&painter);
    painter.end();
    pixmap.setDevicePixelRatio(density);
    return pixmap;
}

QIcon actionIcon(const QString &name, QAbstractButton *button, int size, qreal density)
{
    // 保留原 SVG 的造型，只让线条配色跟随现有 QSS 的文字/禁用态颜色。
    button->ensurePolished();
    const auto palette = button->palette();
    QIcon icon;
    icon.addPixmap(iconPixmap(name, palette.color(QPalette::Active, QPalette::ButtonText).name(), size, density), QIcon::Normal);
    icon.addPixmap(iconPixmap(name, palette.color(QPalette::Disabled, QPalette::ButtonText).name(), size, density), QIcon::Disabled);
    return icon;
}

void repolish(QWidget *widget)
{
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}
}

ImportFileRow::ImportFileRow(QWidget *parent)
    : QWidget(parent), m_ui(std::make_unique<Ui::ImportFileRow>())
{
    m_ui->setupUi(this);
    setAttribute(Qt::WA_StyledBackground);
    for (auto *cell : {m_ui->w_type_column, m_ui->w_count_column,
                      m_ui->w_status_column, m_ui->w_action_column})
        m_ui->hl_row->setAlignment(cell, Qt::AlignVCenter);
    m_ui->hl_type->setAlignment(m_ui->w_file_text, Qt::AlignVCenter);
    m_ui->lbl_status->setProperty("state", "pending");
    m_ui->btn_import->setProperty("primary", true);
    connect(m_ui->btn_info, &QToolButton::clicked, this, [this]() {
        QToolTip::showText(m_ui->btn_info->mapToGlobal(QPoint(0, m_ui->btn_info->height())),
                          m_ui->btn_info->toolTip(), m_ui->btn_info);
    });
    m_initialized = true;
}

ImportFileRow::~ImportFileRow() = default;

void ImportFileRow::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (!m_initialized || m_iconsPending ||
        (event->type() != QEvent::StyleChange && event->type() != QEvent::PaletteChange))
        return;
    // QSS 重新 polish 会重置按钮 min-size；恢复自适应尺寸并刷新 SVG 配色。
    m_iconsPending = true;
    QTimer::singleShot(0, this, [this]() {
        if (!m_columns.isEmpty()) setMetrics(m_scale, m_columns);
        else updateIcons();
        m_iconsPending = false;
    });
}

void ImportFileRow::configure(const QString &name, const QString &description,
                              const QString &help, const QString &accent, bool location)
{
    m_accent = accent;
    m_location = location;
    m_ui->lbl_name->setText(name);
    m_ui->lbl_description->setText(description);
    m_ui->btn_info->setToolTip(help);
    m_ui->btn_info->setAccessibleName(name + tr("文件格式说明"));
    m_ui->btn_view->setAccessibleName(tr("查看 %1").arg(name));
    m_ui->btn_import->setAccessibleName(tr("导入 %1").arg(name));
    m_ui->lbl_file_tag->setText(name.toUpper());
    m_ui->lbl_file_tag->setVisible(!location);
    const QColor base(accent);
    m_ui->frm_file_icon->setStyleSheet(QStringLiteral(
        "QFrame#frm_file_icon { background: rgba(%1,%2,%3,18); border-radius: 16px; }"
        "QLabel#lbl_file_tag { background: %4; color: white; border: 1px solid white;"
        "border-radius: 5px; padding: 1px 4px; font-weight: 600; }")
        .arg(base.red()).arg(base.green()).arg(base.blue()).arg(accent));
    updateIcons();
}

QPushButton *ImportFileRow::importButton() const { return m_ui->btn_import; }
QPushButton *ImportFileRow::viewButton() const { return m_ui->btn_view; }

void ImportFileRow::setStatus(const ImportFileStatus &status, bool projectOpen, bool busy)
{
    m_status = status;
    const bool imported = !status.filePath.isEmpty();
    const bool failed = !status.lastError.isEmpty();
    m_ui->stk_counts->setCurrentWidget(imported ? m_ui->page_counts : m_ui->page_empty);
    const QList<QLabel *> counts{m_ui->lbl_count_yx, m_ui->lbl_count_yc,
                                 m_ui->lbl_count_yk, m_ui->lbl_count_yt};
    const QStringList types{tr("遥信"), tr("遥测"), tr("遥控"), tr("遥调")};
    for (int i = 0; i < counts.size(); ++i) {
        counts[i]->setText(QString::number(status.pointCounts.value(types[i])));
        counts[i]->setToolTip(types[i] + " " + counts[i]->text());
    }
    // 统计摘要的 tooltip 同时保留非四遥类别；不将其硬塞进四遥数量。
    m_ui->frm_counts->setToolTip(imported ? status.detailsText() : tr("导入成功后显示分类点数"));
    QString state = imported ? "success" : "pending";
    QString title = imported ? tr("已导入") : tr("待导入");
    m_feedback = imported ? tr("导入成功") : QString();
    if (status.importing) {
        state = "loading";
        title = tr("导入中…");
        m_feedback = imported ? tr("正在解析，显示原文件数据") : tr("正在解析文件，请稍候");
    } else if (failed) {
        state = imported ? "retained" : "error";
        title = imported ? tr("已导入") : tr("导入失败");
        m_feedback = imported ? tr("本次失败，保留原文件") : status.lastError;
    }
    m_ui->lbl_status->setText(title);
    m_ui->lbl_status->setProperty("state", state);
    m_ui->lbl_status->setToolTip(status.statusText() + "\n" + status.lastError);
    m_ui->lbl_feedback->setProperty("failed", failed);
    m_ui->lbl_feedback->setToolTip(status.lastError.isEmpty() ? m_feedback : status.lastError);
    m_ui->lbl_feedback->setVisible(!m_feedback.isEmpty());
    m_ui->lbl_import_time->setText(imported
        ? (status.importTime.isEmpty() ? tr("导入时间未知") : status.importTime)
        : (status.importing || failed ? tr("尚无成功导入的文件") : tr("尚未选择文件")));
    m_ui->lbl_import_time->setToolTip(m_ui->lbl_import_time->text());
    m_ui->lbl_filename->setVisible(imported);
    m_ui->lbl_filename->setToolTip(status.filePath);
    m_ui->btn_import->setText(imported ? tr("  重新导入") : tr("  导入"));
    m_ui->btn_import->setProperty("primary", !imported);
    m_ui->btn_import->setEnabled(projectOpen && !busy);
    m_ui->btn_view->setEnabled(projectOpen && imported && !busy);
    m_ui->btn_import->setToolTip(!projectOpen ? tr("请先新建或打开工程")
        : busy ? tr("请等待当前导入完成") : m_ui->btn_info->toolTip());
    m_ui->btn_view->setToolTip(!imported ? tr("导入成功后可查看文件内容")
        : busy ? tr("请等待当前导入完成") : status.filePath);
    m_ui->frm_counts->setFixedHeight(qRound((imported ? 166 : 130) * m_scale));
    setMinimumHeight(qRound((imported ? 190 : 154) * m_scale));
    repolish(m_ui->lbl_status);
    repolish(m_ui->lbl_feedback);
    repolish(m_ui->btn_import);
    // QSS 重新 polish 会重置 min-width；状态变化后恢复尺寸，避免忙态按钮收缩。
    m_ui->btn_import->setFixedSize(qRound(176 * m_scale), qRound(60 * m_scale));
    updateIcons();
    updateElidedText();
}

void ImportFileRow::setMetrics(qreal scale, const QList<int> &columns)
{
    m_columns = columns;
    m_scale = scale;
    const auto px = [scale](int n) { return qRound(n * scale); };
    m_ui->hl_row->setContentsMargins(px(38), px(12), px(38), px(12));
    const QList<QWidget *> cells{m_ui->w_type_column, m_ui->w_count_column,
                                 m_ui->w_status_column, m_ui->w_action_column};
    for (int i = 0; i < cells.size(); ++i) cells[i]->setFixedWidth(columns[i]);
    m_ui->hl_type->setSpacing(px(40));
    m_ui->frm_file_icon->setFixedSize(px(102), px(102));
    m_ui->vl_type->setSpacing(px(10));
    m_ui->lbl_file_tag->setStyleSheet(QStringLiteral("font-size: %1px;").arg(px(16)));
    m_ui->vl_count_column->setContentsMargins(0, 0, qMax(0, qMin(px(98), columns[1] - 240)), 0);
    m_ui->vl_count_box->setContentsMargins(px(10), px(10), px(10), px(10));
    m_ui->frm_counts->setFixedHeight(px(m_status.filePath.isEmpty() ? 130 : 166));
    m_ui->grid_counts->setHorizontalSpacing(px(10));
    m_ui->grid_counts->setVerticalSpacing(px(4));
    m_ui->vl_actions->setSpacing(px(16));
    m_ui->vl_status->setSpacing(px(16));
    m_ui->vl_status->setContentsMargins(0, 0, px(12), 0);
    m_ui->lbl_status->setFixedHeight(px(42));
    m_ui->lbl_empty_icon->setFixedWidth(px(68));
    m_ui->lbl_empty_icon->setFixedHeight(px(68));
    m_ui->hl_empty->setContentsMargins(px(16), px(12), px(16), px(12));
    m_ui->hl_empty->setSpacing(px(20));
    for (auto *layout : {m_ui->hl_yx, m_ui->hl_yc, m_ui->hl_yk, m_ui->hl_yt}) {
        layout->setContentsMargins(px(12), px(6), px(12), px(6));
        layout->setSpacing(px(16));
    }
    for (auto *button : {m_ui->btn_view, m_ui->btn_import}) button->setFixedSize(px(176), px(60));
    for (auto *dot : {m_ui->lbl_dot_yx, m_ui->lbl_dot_yc, m_ui->lbl_dot_yk, m_ui->lbl_dot_yt})
        dot->setFixedSize(px(24), px(24));
    const QList<QLabel *> dots{m_ui->lbl_dot_yx, m_ui->lbl_dot_yc, m_ui->lbl_dot_yk, m_ui->lbl_dot_yt};
    for (int i = 0; i < dots.size(); ++i)
        dots[i]->setStyleSheet(QStringLiteral("border-width: %1px; border-style: solid; border-radius: %2px;")
            .arg(px(7)).arg(px(24) / 2));
    // 四列在窄屏仍有可读字体及足够的按钮高度，内容区必要时滚动。
    setMinimumHeight(px(m_status.filePath.isEmpty() ? 154 : 190));
    updateIcons();
    updateElidedText();
}

void ImportFileRow::updateIcons()
{
    const qreal density = devicePixelRatioF();
    const int actionSize = qRound(28 * m_scale);
    m_ui->btn_view->setIcon(actionIcon("eye", m_ui->btn_view, actionSize, density));
    m_ui->btn_import->setIcon(actionIcon("upload", m_ui->btn_import, actionSize, density));
    m_ui->btn_view->setIconSize(QSize(actionSize, actionSize));
    m_ui->btn_import->setIconSize(QSize(actionSize, actionSize));
    m_ui->btn_info->setIcon(actionIcon("info", m_ui->btn_info, qRound(24 * m_scale), density));
    m_ui->btn_info->setIconSize(QSize(qRound(24 * m_scale), qRound(24 * m_scale)));
    m_ui->btn_info->setFixedSize(qRound(30 * m_scale), qRound(30 * m_scale));
    m_ui->lbl_empty_icon->setPixmap(iconPixmap("chartcolumn", "#96a3bb", qRound(48 * m_scale), density));
    m_ui->lbl_file_icon->setPixmap(iconPixmap(m_location ? "location" : "document",
        m_accent, qRound(80 * m_scale), density));
}

void ImportFileRow::updateElidedText()
{
    // 长文件名和失败原因不改变列宽；完整内容可悬停查看。
    m_ui->lbl_filename->setText(m_ui->lbl_filename->fontMetrics().elidedText(
        m_status.fileName, Qt::ElideMiddle, m_ui->lbl_filename->width()));
    m_ui->lbl_feedback->setText(m_ui->lbl_feedback->fontMetrics().elidedText(
        m_feedback, Qt::ElideRight, m_ui->lbl_feedback->width()));
}

void ImportFileRow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateElidedText();
}
