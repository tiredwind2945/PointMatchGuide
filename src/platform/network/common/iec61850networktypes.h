#pragma once

#include <QString>

/// IED A/B 网服务地址行，网络配置控件、设置弹窗与请求构建共享的领域值类型。
struct Iec61850IedAddressRow
{
    QString name;
    QString ipA;
    QString ipB;
    bool selected = true;
};