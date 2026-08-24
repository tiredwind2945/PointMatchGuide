#pragma once

#include <QStringList>

namespace WISCOM::VAR
{
    inline const QStringList LS_STEPBAR_TITLE = QStringList() << "数据导入" << "静态校验" << "通道建立" << "数据模拟" << "查看报告";

    inline const QStringList LBL_TABLEHEADERS_SIMU104 = QStringList() << "" << "点号" << "通信名称" << "质量" << "数值" << "接收时间";
        // << "发送状态" << "发送时间"
        // << "模拟值" << "模拟";

    inline const QStringList LBL_TABLEHEADERS_SIMU61850 = QStringList()
        << "点名称" << "IED" << "LN" << "FC"
        << "Reference" << "类型" << "当前值"
        << "模拟值" << "品质" << "更新时间";

    inline const QStringList LBL_TABLEHEADERS_61850 = LBL_TABLEHEADERS_SIMU61850;

    inline const QStringList LBL_TABLEHEADERS_DATAVERIFY = QStringList()
        << "Reference" << "IOA" << "点号" << "主站点名" << "类型" << "状态";

    inline const QStringList LBL_TABLEHEADERS_COHERENCE = QStringList()
          << "RCD点号" << "RCD点名" << "类型" << "RCD Reference"
          << "SCD Reference" << "IED名称" << "主站点号" << "主站点名称"
          << "IOA" << "校验结果";
}
