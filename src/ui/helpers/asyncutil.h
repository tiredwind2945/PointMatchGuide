#pragma once

#include <QObject>
#include <QProgressDialog>
#include <QThread>
#include <QWidget>
#include <utility>

// ====================================================================
// 工作线程公共样板（消除各 startXxx / onXxxFinished 的重复代码）
// ====================================================================
// 约定：Worker 必须是 QObject 子类，且具备以下成员：
//   - 槽  process()
//   - 信号 progressText(const QString &)   —— 阶段文本
//   - 信号 progress(int done, int total)   —— 进度（total<=0 为不定长阶段）
//   - 信号 finished(...)                   —— 结束（签名随 Worker 而异）
// 本工具统一负责：模态忙态进度框创建、QThread 创建与 moveToThread、
// 公共信号接线、线程/Worker 的 deleteLater 自动释放。调用方只需在
// thread->start() 之前补充 finished 的接线即可。
// ====================================================================

namespace AsyncUtil {

/// 创建模态忙态进度框（0~0 无百分比、禁关闭按钮、无取消按钮）并立即显示
inline QProgressDialog *createBusyDialog(const QString &label, QWidget *parent)
{
    auto *progress = new QProgressDialog(label, QString(), 0, 0, parent);
    // 全程模态：禁止操作主窗口其他部分，进度框不可关闭
    progress->setWindowFlags(progress->windowFlags() & ~Qt::WindowCloseButtonHint);
    progress->setWindowModality(Qt::ApplicationModal);
    progress->setCancelButton(nullptr);
    progress->setMinimumDuration(0);
    progress->show();
    return progress;
}

/// 工作线程句柄（进度框/线程/Worker 均由 AsyncUtil 管理并自动释放）
template <typename Worker>
struct WorkerHandle
{
    QProgressDialog *progress = nullptr;
    QThread *thread = nullptr;
    Worker *worker = nullptr;
};

/// 创建 Worker 并移入新线程，完成公共信号接线与自动释放。
/// 注意：不启动线程；调用方补充 finished 接线后调用 handle.thread->start()。
template <typename Worker, typename... Args>
WorkerHandle<Worker> spawnWorker(QWidget *parent, const QString &busyLabel, Args&&... args)
{
    WorkerHandle<Worker> h;
    h.progress = createBusyDialog(busyLabel, parent);
    h.thread   = new QThread(parent);
    h.worker   = new Worker(std::forward<Args>(args)...);
    h.worker->moveToThread(h.thread);

    // 使用 QObject::connect 显式限定：connect 为 Qt 命名空间的自由函数，
    // 模板内依赖 ADL 查找在 MSVC 下不可靠（deleteLater 连线无 Qt 类型实参）
    QObject::connect(h.thread, &QThread::started, h.worker, &Worker::process);
    QObject::connect(h.worker, &Worker::progressText, h.progress, &QProgressDialog::setLabelText);
    QObject::connect(h.worker, &Worker::progress, h.progress, [p = h.progress](int done, int total) {
        if (total > 0) p->setMaximum(total);
        p->setValue(done);
    });

    // 自动释放：Worker 随 finished 释放，线程随其结束释放
    QObject::connect(h.worker, &Worker::finished, h.worker, &QObject::deleteLater);
    QObject::connect(h.thread, &QThread::finished, h.thread, &QObject::deleteLater);

    return h;
}

/// 创建不带任何进度窗口的 Worker。用于打开已有工程时在后台
/// 重建页面数据；线程与 Worker 的生命周期仍与普通模式一致。
template <typename Worker, typename... Args>
WorkerHandle<Worker> spawnSilentWorker(QWidget *parent, Args&&... args)
{
    WorkerHandle<Worker> h;
    h.thread = new QThread(parent);
    h.worker = new Worker(std::forward<Args>(args)...);
    h.worker->moveToThread(h.thread);

    QObject::connect(h.thread, &QThread::started, h.worker, &Worker::process);
    QObject::connect(h.worker, &Worker::finished, h.worker, &QObject::deleteLater);
    QObject::connect(h.thread, &QThread::finished, h.thread, &QObject::deleteLater);
    return h;
}

/// 收尾公共逻辑：关闭进度框并请求线程退出（线程对象由 deleteLater 释放）
inline void finishWorker(QProgressDialog *progress, QThread *thread)
{
    if (progress)
        progress->close();
    if (thread)
        thread->quit();
}

} // namespace AsyncUtil
