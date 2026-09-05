#pragma once

#include <QDialog>
#include <memory>

#include "projectdata/import/masterpointtablepreview.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MasterOffsetDialog; }
QT_END_NAMESPACE

class QLabel;

/// 点表导入点号偏移量设置对话框
///
/// 主站点表使用遥信、遥测、遥控三类；RCD 模式额外启用遥调。
/// 偏移后的点号与 IOA 将直接写入数据库并用于界面显示与后续比对。
class MasterOffsetDialog : public QDialog
{
    Q_OBJECT
public:
    explicit MasterOffsetDialog(QWidget *parent = nullptr);
    ~MasterOffsetDialog() override;

    /// 获取遥信点号偏移量
    int yxOffset() const;
    /// 获取遥测点号偏移量
    int ycOffset() const;
    /// 获取遥控点号偏移量
    int ykOffset() const;
    /// 获取遥调点号偏移量（仅 RCD 模式使用）。
    int ytOffset() const;
    /// 切换为 RCD 导入模式并显示遥调设置。
    void setRcdMode();
    /// 回填当前工程上一次成功导入同类文件时使用的偏移参数。
    void setOffsets(int yxOffset, int ycOffset, int ykOffset, int ytOffset = 0);
    /// 显示当前所选点表的原始最小点号与点数。
    void setPointSummaries(const MasterPointTypeSummary &yx,
                           const MasterPointTypeSummary &yc,
                           const MasterPointTypeSummary &yk,
                           const MasterPointTypeSummary &yt = {});
    /// 展示主站 Excel 解析器实际选择的工作表、表头列和跳过行统计。
    void setImportDetails(const QString &details);

private slots:
    void onAllOffsetChanged(int value);
    void updatePointPreview();

private:
    /// 刷新单类点的原始起始号、导入后起始号和点数。
    void updateTypePreview(const MasterPointTypeSummary &summary,
                           int offset, QLabel *originalLabel,
                           QLabel *adjustedLabel, QLabel *countLabel);

    std::unique_ptr<Ui::MasterOffsetDialog> ui;
    MasterPointTypeSummary m_yxSummary;
    MasterPointTypeSummary m_ycSummary;
    MasterPointTypeSummary m_ykSummary;
    MasterPointTypeSummary m_ytSummary;
    bool m_rcdMode = false;
};
