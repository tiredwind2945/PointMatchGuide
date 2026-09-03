#pragma once

#include <QDialog>
#include <memory>

#include "projectdata/import/masterpointtablepreview.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MasterOffsetDialog; }
QT_END_NAMESPACE

class QLabel;

/// 主站点表导入点号偏移量设置对话框
///
/// 允许用户在导入主站点表文件时为遥信、遥测、遥控指定点号偏移增量。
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
    /// 回填当前工程上一次成功导入主站点表时使用的偏移参数。
    void setOffsets(int yxOffset, int ycOffset, int ykOffset);
    /// 显示当前所选主站点表的原始点号范围与点数。
    void setPointSummaries(const MasterPointTypeSummary &yx,
                           const MasterPointTypeSummary &yc,
                           const MasterPointTypeSummary &yk);

private slots:
    void onAllOffsetChanged(int value);
    void updatePointPreview();

private:
    /// 刷新三类点的原始起始号、导入后起始号和点数。
    void updateTypePreview(const MasterPointTypeSummary &summary,
                           int offset, QLabel *originalLabel,
                           QLabel *adjustedLabel, QLabel *countLabel);

    std::unique_ptr<Ui::MasterOffsetDialog> ui;
    MasterPointTypeSummary m_yxSummary;
    MasterPointTypeSummary m_ycSummary;
    MasterPointTypeSummary m_ykSummary;
};
