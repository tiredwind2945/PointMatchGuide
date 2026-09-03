#include "filecontentdialog.h"

#include "projectdata/pointtypes.h"
#include "store/facade/dbmanager.h"
#include <QHeaderView>
#include <QSettings>

QString FileContentDialog::settingsGroup() const
{
    const QString mode = m_mode == FileContentMode::Scd ? QStringLiteral("scd")
                       : m_mode == FileContentMode::Rcd ? QStringLiteral("rcd")
                       : m_mode == FileContentMode::Master ? QStringLiteral("master") : QStringLiteral("cime");
    return QStringLiteral("FileContentDialog/v2/") + mode;
}

void FileContentDialog::restoreViewSettings()
{
    QSettings settings;
    settings.beginGroup(settingsGroup());
    restoreGeometry(settings.value(QStringLiteral("geometry")).toByteArray());
    ui->table->horizontalHeader()->restoreState(settings.value(QStringLiteral("columns")).toByteArray());
    ui->iedTable->horizontalHeader()->restoreState(settings.value(QStringLiteral("iedColumns")).toByteArray());
    ui->splitter->restoreState(settings.value(QStringLiteral("splitter")).toByteArray());
}

void FileContentDialog::saveViewSettings()
{
    // 每种文件表格列不同，分别保存。saveGeometry 自带正常尺寸和最大化状态。
    QSettings settings;
    settings.beginGroup(settingsGroup());
    settings.setValue(QStringLiteral("geometry"), saveGeometry());
    settings.setValue(QStringLiteral("columns"), ui->table->horizontalHeader()->saveState());
    settings.setValue(QStringLiteral("iedColumns"), ui->iedTable->horizontalHeader()->saveState());
    settings.setValue(QStringLiteral("splitter"), ui->splitter->saveState());
}

void FileContentDialog::updateSummary()
{
    if (!DBManager::instance().isProjectOpen()) {
        setSummary(tr("未打开工程"));
        return;
    }
    int shown = 0;
    for (int row = 0; row < ui->table->rowCount(); ++row)
        if (!ui->table->isRowHidden(row)) ++shown;
    if (m_mode == FileContentMode::Scd) {
        setSummary(tr("符合 %1 / 当前 IED %2（全站 %3 点）")
                       .arg(shown).arg(ui->table->rowCount()).arg(m_scdPoints.size()));
        ui->summary->setToolTip(tr("当前 IED：%1；全站共 %2 个 IED").arg(m_currentIed).arg(m_iedRows.size()));
        return;
    }
    const int total = m_mode == FileContentMode::Rcd ? m_rcdPoints.size()
                    : m_mode == FileContentMode::Master ? m_masterPoints.size() : m_cimeRecords.size();
    setSummary(tr("符合 %1 / 总计 %2").arg(shown).arg(total));
}

void FileContentDialog::updateRcdDetails()
{
    if (m_mode != FileContentMode::Rcd) return;
    const auto *item = ui->table->item(ui->table->currentRow(), 0);
    const int index = item ? item->data(Qt::UserRole).toInt() : -1;
    if (index < 0 || index >= m_rcdPoints.size()) {
        ui->txb_rcd_details->clear();
        return;
    }
    const auto &point = m_rcdPoints.at(index);
    QStringList lines {tr("%1  点号 %2  %3").arg(pointTypeName(point.pointType)).arg(point.pointNo).arg(point.name),
                       tr("Reference：%1").arg(point.reference)};
    const QString formula = m_mergedExpressions.value(point.reference.trimmed());
    if (!formula.isEmpty()) lines << tr("计算公式：%1").arg(formula);
    else if (!m_formulaStatus.isEmpty()) lines << tr("计算公式：%1").arg(m_formulaStatus);
    else lines << tr("计算公式：源文件未提供对应的生成量公式。");
    lines << (point.mergedReferences.isEmpty() ? tr("未记录合成子信号。")
                                               : tr("展开后的子信号（按公式顺序，共 %1 个）：").arg(point.mergedReferences.size()));
    for (int member = 0; member < point.mergedReferences.size(); ++member) {
        const QString &reference = point.mergedReferences.at(member);
        lines << QStringLiteral("%1. %2%3").arg(member + 1).arg(reference,
            reference == point.selectedMergedReference ? tr("  [顺序转发当前选择]") : QString());
    }
    // 使用纯文本，文件名/公式中的尖括号不会作为 HTML 执行或隐藏。
    ui->txb_rcd_details->setPlainText(lines.join(QLatin1Char('\n')));
}
