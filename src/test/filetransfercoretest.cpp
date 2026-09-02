#include <QCoreApplication>
#include <cstdio>

#include "tools/filetransfer/core/fileformatutil.h"
#include "tools/filetransfer/core/filetransferstatemachine.h"
#include "tools/filetransfer/core/remotefileinfo.h"

using namespace FileTransfer;

namespace {

bool check(bool condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "FAIL: %s\n", message);
        return false;
    }
    return true;
}

// ====================================================================
// 状态机测试
// ====================================================================

bool testStateMachine()
{
    FileTransferStateMachine sm;

    // 初始状态：Idle
    if (!check(sm.currentState() == State::Idle, "initial state must be Idle"))
        return false;

    // Idle → Connecting
    if (!check(sm.requestTransition(State::Connecting), "Idle→Connecting must succeed"))
        return false;
    if (!check(sm.currentState() == State::Connecting, "state must be Connecting"))
        return false;

    // Connecting → Connected
    if (!check(sm.requestTransition(State::Connected), "Connecting→Connected must succeed"))
        return false;

    // Connected → Downloading
    if (!check(sm.requestTransition(State::Downloading), "Connected→Downloading must succeed"))
        return false;

    // Downloading → Connected (完成)
    if (!check(sm.requestTransition(State::Connected), "Downloading→Connected must succeed"))
        return false;

    // 取消期间不能直接开放新任务。
    if (!check(sm.requestTransition(State::Downloading), "Connected→Downloading must succeed"))
        return false;
    if (!check(sm.requestTransition(State::Cancelling), "Downloading→Cancelling must succeed"))
        return false;
    if (!check(sm.requestTransition(State::Connected), "Cancelling→Connected must succeed"))
        return false;

    // Connected → Uploading
    if (!check(sm.requestTransition(State::Uploading), "Connected→Uploading must succeed"))
        return false;

    // Uploading → Connected
    if (!check(sm.requestTransition(State::Connected), "Uploading→Connected must succeed"))
        return false;

    // Connected → Listing
    if (!check(sm.requestTransition(State::Listing), "Connected→Listing must succeed"))
        return false;

    // Listing → Connected
    if (!check(sm.requestTransition(State::Connected), "Listing→Connected must succeed"))
        return false;

    // 任意状态 → Error
    if (!check(sm.requestTransition(State::Error), "Connected→Error must succeed"))
        return false;

    // Error → Idle
    if (!check(sm.requestTransition(State::Idle), "Error→Idle must succeed"))
        return false;

    // Error → Connecting 不允许
    sm.requestTransition(State::Error);
    if (!check(!sm.requestTransition(State::Connecting), "Error→Connecting must fail"))
        return false;

    return true;
}

// ====================================================================
// 按钮使能矩阵测试
// ====================================================================

bool testButtonFlags()
{
    {
        const auto f = buttonFlagsForState(State::Idle);
        if (!check(f.canConnect && !f.canDisconnect && !f.canRefresh
                   && !f.canDownload && !f.canUpload && !f.canStop,
                   "Idle flags mismatch"))
            return false;
    }
    {
        const auto f = buttonFlagsForState(State::Connecting);
        if (!check(!f.canConnect && f.canDisconnect && !f.canRefresh
                   && !f.canDownload && !f.canUpload && f.canStop,
                   "Connecting flags mismatch"))
            return false;
    }
    {
        const auto f = buttonFlagsForState(State::Connected);
        if (!check(!f.canConnect && f.canDisconnect && f.canRefresh
                   && f.canDownload && !f.canUpload && !f.canStop,
                   "Connected flags mismatch"))
            return false;
    }
    {
        const auto f = buttonFlagsForState(State::Downloading);
        if (!check(!f.canConnect && f.canDisconnect && !f.canRefresh
                   && !f.canDownload && !f.canUpload && f.canStop,
                   "Downloading flags mismatch"))
            return false;
    }
    {
        const auto f = buttonFlagsForState(State::Uploading);
        if (!check(!f.canConnect && f.canDisconnect && !f.canRefresh
                   && !f.canDownload && !f.canUpload && f.canStop,
                   "Uploading flags mismatch"))
            return false;
    }
    {
        const auto f = buttonFlagsForState(State::Cancelling);
        if (!check(!f.canConnect && f.canDisconnect && !f.canRefresh
                   && !f.canDownload && !f.canUpload && !f.canStop,
                   "Cancelling flags mismatch"))
            return false;
    }
    return true;
}

// ====================================================================
// 文件大小格式化测试
// ====================================================================

bool testFormatFileSize()
{
    if (!check(formatFileSize(0) == QStringLiteral("0 字节"), "0 bytes"))
        return false;
    if (!check(formatFileSize(512) == QStringLiteral("512 字节"), "512 bytes"))
        return false;
    if (!check(formatFileSize(1024).contains(QStringLiteral("1.00 KB")), "1 KB"))
        return false;
    if (!check(formatFileSize(1024 * 1024).contains(QStringLiteral("1.00 MB")), "1 MB"))
        return false;
    if (!check(formatFileSize(1024 * 1024 * 1024).contains(QStringLiteral("1.00 GB")), "1 GB"))
        return false;
    if (!check(formatFileSize(-1) == QStringLiteral("未知"), "negative bytes"))
        return false;
    return true;
}

// ====================================================================
// 耗时格式化测试
// ====================================================================

bool testFormatDuration()
{
    if (!check(formatDuration(0) == QStringLiteral("00:00:00"), "0 ms"))
        return false;
    if (!check(formatDuration(1000) == QStringLiteral("00:00:01"), "1 sec"))
        return false;
    if (!check(formatDuration(61000) == QStringLiteral("00:01:01"), "1 min 1 sec"))
        return false;
    if (!check(formatDuration(3661000) == QStringLiteral("01:01:01"), "1 hr 1 min 1 sec"))
        return false;
    return true;
}

// ====================================================================
// 速度格式化测试
// ====================================================================

bool testFormatSpeed()
{
    if (!check(formatSpeed(0) == QStringLiteral("0 B/s"), "0 B/s"))
        return false;
    if (!check(formatSpeed(500) == QStringLiteral("500 B/s"), "500 B/s"))
        return false;
    if (!check(formatSpeed(1024).contains(QStringLiteral("1.00 KB/s")), "1 KB/s"))
        return false;
    if (!check(formatSpeed(1024 * 1024).contains(QStringLiteral("1.00 MB/s")), "1 MB/s"))
        return false;
    return true;
}

// ====================================================================
// 百分比格式化测试
// ====================================================================

bool testFormatPercent()
{
    if (!check(formatPercent(0, 100) == QStringLiteral("0%"), "0%"))
        return false;
    if (!check(formatPercent(50, 100) == QStringLiteral("50%"), "50%"))
        return false;
    if (!check(formatPercent(100, 100) == QStringLiteral("100%"), "100%"))
        return false;
    if (!check(formatPercent(150, 100) == QStringLiteral("100%"), "clamp to 100%"))
        return false;
    if (!check(formatPercent(0, 0) == QStringLiteral("0%"), "zero total"))
        return false;
    return true;
}

// ====================================================================
// 远端文件信息测试
// ====================================================================

bool testRemoteFileInfo()
{
    RemoteFileInfo info;
    info.name = QStringLiteral("fault001.dat");
    info.fullPath = QStringLiteral("/COMTRADE/fault001.dat");
    info.isDirectory = false;
    info.size = 12 * 1024 * 1024;
    info.modifyTime = QDateTime(QDate(2026, 8, 26), QTime(20, 11, 15));
    info.protocolId = QByteArray::fromHex("3412");

    if (!check(info.name == QStringLiteral("fault001.dat"), "file name"))
        return false;
    if (!check(info.size == 12 * 1024 * 1024, "file size"))
        return false;
    if (!check(!info.isDirectory, "is not directory"))
        return false;
    if (!check(info.protocolId == QByteArray::fromHex("3412"), "protocol id"))
        return false;
    return true;
}

// ====================================================================
// 状态文本测试
// ====================================================================

bool testStateText()
{
    if (!check(stateText(State::Idle) == QStringLiteral("未连接"), "Idle text"))
        return false;
    if (!check(stateText(State::Connected) == QStringLiteral("已连接"), "Connected text"))
        return false;
    if (!check(stateText(State::Downloading) == QStringLiteral("传输中"), "Downloading text"))
        return false;
    return true;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    int failures = 0;

    auto run = [&](const char *name, bool (*fn)()) {
        if (fn()) {
            fprintf(stderr, "  OK  %s\n", name);
        } else {
            fprintf(stderr, "  FAIL %s\n", name);
            failures++;
        }
    };

    fprintf(stderr, "=== FileTransfer Core Unit Tests ===\n");
    run("状态机迁移", &testStateMachine);
    run("按钮使能矩阵", &testButtonFlags);
    run("文件大小格式化", &testFormatFileSize);
    run("耗时格式化", &testFormatDuration);
    run("速度格式化", &testFormatSpeed);
    run("百分比格式化", &testFormatPercent);
    run("远端文件信息", &testRemoteFileInfo);
    run("状态文本", &testStateText);
    fprintf(stderr, "================================\n");
    fprintf(stderr, "Result: %d failures\n", failures);

    return failures > 0 ? 1 : 0;
}
