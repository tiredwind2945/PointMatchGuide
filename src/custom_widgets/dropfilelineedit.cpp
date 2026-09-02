#include "custom_widgets/dropfilelineedit.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>

DropFileLineEdit::DropFileLineEdit(QWidget *parent)
    : QLineEdit(parent)
{
    setAcceptDrops(true);
    setReadOnly(true);
    // 只读路径框无需中文输入，禁用输入法避免中文输入法在窗口销毁时崩溃
    setAttribute(Qt::WA_InputMethodEnabled, false);
}

void DropFileLineEdit::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void DropFileLineEdit::dropEvent(QDropEvent *event)
{
    const auto urls = event->mimeData()->urls();
    if (!urls.isEmpty()) {
        const QString path = urls.first().toLocalFile();
        if (!path.isEmpty())
            setText(path);
        event->acceptProposedAction();
    }
}
