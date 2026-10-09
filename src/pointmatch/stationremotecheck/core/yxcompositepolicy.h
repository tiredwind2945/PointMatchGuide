#pragma once
#include <QVariantMap>

// 对公共解析门面已提取的公式做布尔验收规则求值，不读取或解析工程文件。
class YxCompositePolicy final
{
public:
    // 返回完整真值组合及最后全零输入；不支持的公式返回 error，不生成部分计划。
    static QVariantList stages(const QVariantMap& definition, QString* error);
};
