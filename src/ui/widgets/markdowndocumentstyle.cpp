#include "markdowndocumentstyle.h"

#include <QCoreApplication>
#include <QFontDatabase>
#include <QImageReader>
#include <QQuickTextDocument>
#include <QSet>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <qqml.h>

namespace {
constexpr int codeBlockProperty = QTextFormat::UserProperty + 3;

void registerMarkdownDocumentStyle()
{
    qmlRegisterType<MarkdownDocumentStyle>("PointMatch.Document", 1, 0,
                                            "MarkdownDocumentStyle");
}

QColor mixed(const QColor &base, const QColor &tint, qreal amount)
{
    return QColor::fromRgbF(base.redF() * (1 - amount) + tint.redF() * amount,
                            base.greenF() * (1 - amount) + tint.greenF() * amount,
                            base.blueF() * (1 - amount) + tint.blueF() * amount);
}

bool isCodeBlock(const QTextBlock &block)
{
    const auto format = block.blockFormat();
    return format.hasProperty(QTextFormat::BlockCodeFence)
        || format.hasProperty(QTextFormat::BlockCodeLanguage)
        || format.nonBreakableLines()
        || format.boolProperty(codeBlockProperty);
}

qreal headingSize(int heading, int bodySize)
{
    const qreal sizes[] = {0, 28, 22, 18, 17, 16, 16};
    return sizes[qBound(1, heading, 6)] * bodySize / 16.0;
}

QTextImageFormat fittedImage(QTextDocument *document, QTextImageFormat format,
                            qreal contentWidth)
{
    // Keep intrinsic dimensions in the format so resizing never compounds scaling.
    constexpr int originalWidthProperty = QTextFormat::UserProperty + 1;
    constexpr int originalHeightProperty = QTextFormat::UserProperty + 2;
    qreal originalWidth = format.doubleProperty(originalWidthProperty);
    qreal originalHeight = format.doubleProperty(originalHeightProperty);
    if (originalWidth <= 0 || originalHeight <= 0) {
        const QUrl source = document->baseUrl().resolved(QUrl(format.name()));
        const QString path = source.scheme() == QLatin1String("qrc")
            ? QLatin1Char(':') + source.path() : source.toLocalFile();
        const QSize intrinsicSize = QImageReader(path).size();
        originalWidth = format.width() > 0 ? format.width() : intrinsicSize.width();
        originalHeight = format.height() > 0 ? format.height()
            : (intrinsicSize.width() > 0
                   ? originalWidth * intrinsicSize.height() / intrinsicSize.width() : 0);
        if (originalWidth <= 0 || originalHeight <= 0)
            return format;
        format.setProperty(originalWidthProperty, originalWidth);
        format.setProperty(originalHeightProperty, originalHeight);
    }
    const qreal width = contentWidth > 0 ? qMin(originalWidth, contentWidth) : originalWidth;
    format.setWidth(width);
    format.setHeight(originalHeight * width / originalWidth);
    return format;
}

void styleTables(QTextFrame *frame, const QColor &ink, const QColor &accent,
                 const QColor &surface, const QColor &edge, qreal scale)
{
    for (QTextFrame *child : frame->childFrames()) {
        if (auto *table = qobject_cast<QTextTable *>(child)) {
            // Qt's Markdown importer marks header text bold without necessarily
            // setting TableHeaderRowCount. Recognize that presentation cue while
            // preserving the original table's row/column and header semantics.
            bool boldFirstRow = false;
            bool hasNormalHeaderText = false;
            for (int column = 0; column < table->columns(); ++column) {
                const auto cell = table->cellAt(0, column);
                for (auto block = cell.firstCursorPosition().block(); block.isValid()
                     && block.position() <= cell.lastPosition(); block = block.next()) {
                    for (auto it = block.begin(); !it.atEnd(); ++it) {
                        const auto fragment = it.fragment();
                        if (!fragment.isValid() || fragment.text().trimmed().isEmpty())
                            continue;
                        if (fragment.charFormat().fontWeight() >= QFont::DemiBold)
                            boldFirstRow = true;
                        else
                            hasNormalHeaderText = true;
                    }
                }
            }
            boldFirstRow = boldFirstRow && !hasNormalHeaderText;
            auto format = table->format();
            format.setWidth(QTextLength(QTextLength::PercentageLength, 100));
            format.clearColumnWidthConstraints();
            format.setCellSpacing(0);
            format.setCellPadding(8 * scale);
            format.setBorder(0.65);
            format.setBorderBrush(edge);
            format.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
            format.setBorderCollapse(true);
            format.setTopMargin(10 * scale);
            format.setBottomMargin(16 * scale);
            table->setFormat(format);

            QSet<int> styledCells;
            for (int row = 0; row < table->rows(); ++row) {
                for (int column = 0; column < table->columns(); ++column) {
                    auto cell = table->cellAt(row, column);
                    if (!cell.isValid() || styledCells.contains(cell.firstPosition()))
                        continue;
                    styledCells.insert(cell.firstPosition());
                    const bool header = row < format.headerRowCount()
                        || (row == 0 && boldFirstRow);
                    auto cellFormat = cell.format().toTableCellFormat();
                    cellFormat.setBackground(header ? mixed(surface, accent, 0.1) : surface);
                    cellFormat.setBorder(0.65);
                    cellFormat.setBorderBrush(edge);
                    cellFormat.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
                    cellFormat.setVerticalAlignment(QTextCharFormat::AlignMiddle);
                    cell.setFormat(cellFormat);
                    if (header) {
                        QTextCursor cursor = cell.firstCursorPosition();
                        cursor.setPosition(cell.lastPosition(), QTextCursor::KeepAnchor);
                        QTextCharFormat headerFormat;
                        headerFormat.setFontWeight(QFont::Bold);
                        cursor.mergeCharFormat(headerFormat);
                    }
                }
            }
        }
        styleTables(child, ink, accent, surface, edge, scale);
    }
}
} // namespace

Q_COREAPP_STARTUP_FUNCTION(registerMarkdownDocumentStyle)

MarkdownDocumentStyle::MarkdownDocumentStyle(QObject *parent) : QObject(parent) {}

void MarkdownDocumentStyle::apply(QQuickTextDocument *quickDocument, QColor ink,
                                   QColor muted, QColor accent, QColor surface,
                                   QColor edge, int fontSize, qreal contentWidth)
{
    applyDocument(quickDocument ? quickDocument->textDocument() : nullptr,
                  ink, muted, accent, surface, edge, fontSize, contentWidth);
    // Restyling a scrolled Markdown document can leave ordinary paragraphs out
    // of Qt's viewport node cache while table cells still draw. Bundled articles
    // are bounded, so render all their blocks to keep topic and style changes safe.
    if (quickDocument) {
        if (auto *textItem = qobject_cast<QQuickItem *>(quickDocument->parent()))
            textItem->setFlag(QQuickItem::ItemObservesViewport, false);
    }
}

void MarkdownDocumentStyle::applyDocument(QTextDocument *document, const QColor &ink,
                                           const QColor &muted, const QColor &accent,
                                           const QColor &surface, const QColor &edge,
                                           int fontSize, qreal contentWidth)
{
    if (!document)
        return;
    fontSize = qBound(14, fontSize, 22);
    const qreal scale = fontSize / 16.0;
    const QFont monospace = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    auto defaultFont = document->defaultFont();
    defaultFont.setPixelSize(fontSize);
    defaultFont.setWeight(QFont::Normal);
    document->setDefaultFont(defaultFont);
    document->setIndentWidth(22 * scale);

    QTextCursor edit(document);
    edit.beginEditBlock();
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        auto blockFormat = block.blockFormat();
        const int heading = blockFormat.headingLevel();
        const bool codeBlock = isCodeBlock(block);
        const bool quote = blockFormat.intProperty(QTextFormat::BlockQuoteLevel) > 0;
        QTextCursor cursor(block);
        const bool tableCell = cursor.currentTable() != nullptr;
        // CJK font metrics can be much taller than their pixelSize; percentage
        // spacing multiplies that excess again. Use predictable reading leading.
        blockFormat.setLineHeight(fontSize * (quote ? 1.55 : codeBlock ? 1.6 : 1.7),
                                    QTextBlockFormat::FixedHeight);
        blockFormat.setTopMargin(0);
        blockFormat.setBottomMargin(tableCell ? 3 * scale : 10 * scale);
        blockFormat.setLeftMargin(0);
        blockFormat.setRightMargin(0);
        if (heading) {
            blockFormat.setTopMargin((heading == 1 ? 4 : 25) * scale);
            blockFormat.setBottomMargin((heading == 1 ? 17 : 11) * scale);
            blockFormat.setLineHeight(headingSize(heading, fontSize) * 1.5,
                                        QTextBlockFormat::FixedHeight);
        } else if (codeBlock) {
            // Keep the code identity when enabling wrapping, including indented
            // code blocks whose only imported clue was nonBreakableLines.
            blockFormat.setProperty(codeBlockProperty, true);
            blockFormat.setNonBreakableLines(false);
            blockFormat.setTopMargin(isCodeBlock(block.previous()) ? 0 : 10 * scale);
            blockFormat.setBottomMargin(isCodeBlock(block.next()) ? 0 : 12 * scale);
            blockFormat.setLeftMargin(12 * scale);
            blockFormat.setRightMargin(12 * scale);
            blockFormat.setBackground(mixed(surface, ink, 0.035));
        } else if (quote) {
            blockFormat.setLeftMargin(14 * scale);
            blockFormat.setRightMargin(10 * scale);
            blockFormat.setTopMargin(5 * scale);
            blockFormat.setBackground(mixed(surface, accent, 0.055));
        } else if (block.textList()) {
            blockFormat.setTopMargin(2 * scale);
            blockFormat.setBottomMargin(6 * scale);
        }
        if (block.text().contains(QChar::ObjectReplacementCharacter))
            blockFormat.setLineHeight(0, QTextBlockFormat::SingleHeight);
        if (block.text().trimmed() == QString(QChar::ObjectReplacementCharacter)) {
            blockFormat.setAlignment(Qt::AlignHCenter);
            blockFormat.setTopMargin(12 * scale);
            blockFormat.setBottomMargin(20 * scale);
        }
        cursor.setBlockFormat(blockFormat);

        struct FragmentStyle { int start; int length; QTextCharFormat format; };
        QList<FragmentStyle> fragments;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            if (fragment.isValid())
                fragments.append({fragment.position(), fragment.length(), fragment.charFormat()});
        }
        for (const auto &fragment : fragments) {
            cursor.setPosition(fragment.start);
            cursor.setPosition(fragment.start + fragment.length, QTextCursor::KeepAnchor);
            auto format = fragment.format;
            if (format.isImageFormat()) {
                cursor.setCharFormat(fittedImage(document, format.toImageFormat(), contentWidth));
                continue;
            }
            const bool code = codeBlock || format.fontFixedPitch();
            format.clearProperty(QTextFormat::FontSizeAdjustment);
            format.clearProperty(QTextFormat::FontPointSize);
            format.setProperty(QTextFormat::FontPixelSize,
                heading ? headingSize(heading, fontSize) : code ? fontSize - 1 : fontSize);
            format.setForeground(format.isAnchor() ? accent : quote ? muted : ink);
            if (heading)
                format.setFontWeight(QFont::DemiBold);
            if (code) {
                format.setFontFamilies(monospace.families());
                format.setFontFixedPitch(true);
                if (!codeBlock)
                    format.setBackground(mixed(surface, ink, 0.05));
            }
            cursor.setCharFormat(format);
        }
    }
    styleTables(document->rootFrame(), ink, accent, surface, edge, scale);
    edit.endEditBlock();
}
