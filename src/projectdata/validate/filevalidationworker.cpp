#include "projectdata/validate/filevalidationworker.h"

#include <QFileInfo>

#include "integration/powercomm/dataparsers.h"
static_assert(RCD_PARSER_ABI_VERSION == 4, "RcdParser ABI mismatch");
#include "projectdata/validate/validatormanager.h"

FileValidationWorker::FileValidationWorker(const QStringList &categories,
                                           const QString &scdFile,
                                           const QString &rcdFile,
                                           const QString &cimeFile,
                                           const QString &excelFile,
                                           const QVector<IEDInfo> &ieds)
    : m_categories(categories)
    , m_scdFile(scdFile)
    , m_rcdFile(rcdFile)
    , m_cimeFile(cimeFile)
    , m_excelFile(excelFile)
    , m_ieds(ieds)
{
}

void FileValidationWorker::process()
{
    ValidateResult result;
    ValidatorManager vm;
    const int total = m_categories.size();
    int done = 0;

    // SCD 校验（工程未打开 / 未解析出 IED 的明确错误由主线程前置判断，
    // 此处仅处理存在 IED 数据的正常校验）
    if (m_categories.contains("SCD") && !m_ieds.isEmpty()) {
        emit progressText("SCD 校验中...");
        vm.validateScd(m_ieds, result);
        emit progress(++done, total);
    }

    // RCD 校验（解析失败必须给出明确错误，避免"选了 RCD 却没有任何结果"）
    if (m_categories.contains("RCD")) {
        emit progressText("RCD 校验中...");
        RcdParser rcdParser;
        if (rcdParser.parse(m_rcdFile)) {
            vm.validateRcd(rcdParser, result);

            // 如果同时选了 SCD，还做一致性校核
            if (m_categories.contains("SCD") && !m_ieds.isEmpty())
                vm.validateMapping(m_ieds, rcdParser, result);
        } else {
            result.addError(
                "RCD", "RCD000", "RCD文件解析失败",
                "文件格式不正确或内容为空，请检查RCD文件后重试。",
                QFileInfo(m_rcdFile).fileName());
        }
        emit progress(++done, total);
    }

    // CIME 校验
    if (m_categories.contains("CIME")) {
        emit progressText("CIME 校验中...");
        CIMEParser cimeParser;
        const PowerComm::Status status = cimeParser.parseFile(m_cimeFile);
        if (status) {
            vm.validateCime(cimeParser, result);
        } else {
            result.addError(
                "CIME", "CIME000", "CIME文件解析失败",
                status.error().message.isEmpty()
                    ? "文件格式不正确或内容为空，请检查CIME文件后重试。"
                    : status.error().message,
                QFileInfo(m_cimeFile).fileName());
        }
        emit progress(++done, total);
    }

    // 主站点表校验
    if (m_categories.contains("PointTable")) {
        emit progressText("主站点表校验中...");
        vm.validatePointTable(m_excelFile, result);
        emit progress(++done, total);
    }

    emit progressText("校验完成");
    emit finished(result);
}
