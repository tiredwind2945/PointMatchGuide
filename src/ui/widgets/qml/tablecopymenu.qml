import QtQuick
import QtQuick.Controls
import PointMatch.Clipboard 1.0
import "." as Ui

Ui.Menu {
    id: menu
    objectName: "menu_table_copy"
    property string cellText: ""
    property var rowTexts: []
    property bool cellCopyable: true
    TableClipboard { id: clipboard }

    function modelRowTexts(model, row, excludedColumns) {
        return clipboard.rowTexts(model, row, excludedColumns || [])
    }
    function openCell(owner, position, text, cells, copyable) {
        cellText = text === undefined || text === null ? "" : String(text)
        // Freeze values before a reset, sort, or delegate reuse can change the target.
        rowTexts = Array.from(cells, value => value === undefined || value === null ? "" : String(value))
        cellCopyable = copyable === undefined ? true : copyable
        const popupPosition = owner.mapToItem(menu.parent, position.x, position.y)
        popup(menu.parent, popupPosition.x, popupPosition.y)
    }
    function openModelCell(owner, position, model, row, column, excludedColumns) {
        const cells = modelRowTexts(model, row, excludedColumns)
        if (!cells.length || column < 0 || column >= model.columnCount()) return
        openCell(owner, position, model.data(model.index(row, column), Qt.DisplayRole), cells,
                 !excludedColumns || excludedColumns.indexOf(column) < 0)
    }
    Ui.MenuItem {
        colors: menu.colors
        objectName: "menu_table_copy_cell"
        text: "复制单元格"
        enabled: menu.cellCopyable
        onTriggered: clipboard.copyCell(menu.cellText)
    }
    Ui.MenuItem {
        colors: menu.colors
        objectName: "menu_table_copy_row"
        text: "复制整行"
        enabled: menu.rowTexts.length > 0
        onTriggered: clipboard.copyRow(menu.rowTexts)
    }
}
