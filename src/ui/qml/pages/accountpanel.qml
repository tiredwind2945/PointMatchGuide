import QtQuick
import "controls" as Ui
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: panel
    objectName: "panel_accounts"
    required property QtObject state
    required property QtObject colors
    function openPassword() { oldPassword.clear(); newPassword.clear(); repeatPassword.clear(); passwordDialog.open() }
    function openManagement() { state.refreshUsers(); management.open() }
    Rectangle {
        anchors.fill: parent
        visible: panel.state.enabled && !panel.state.ready
        color: panel.colors.color
        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(400, parent.width - 48)
            spacing: 16
            Label { textFormat: Text.PlainText; text: panel.state.mustChangePassword ? "修改初始密码" : "登录 PointMatchGuide"; color: panel.colors.ink; font.pixelSize: 24; font.bold: true }
            Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: panel.state.mustChangePassword ? "首次登录需要修改密码后才能进入工作台。" : "使用项目验收账号登录"; color: panel.colors.muted; wrapMode: Text.Wrap }
            Ui.Field { colors: panel.colors; id: loginName; objectName: "le_account_username"; Layout.fillWidth: true; placeholderText: "用户名"; visible: !panel.state.mustChangePassword; enabled: !panel.state.busy }
            Ui.Field { colors: panel.colors; id: loginPassword; objectName: "le_account_password"; Layout.fillWidth: true; placeholderText: "密码"; echoMode: TextInput.Password; visible: !panel.state.mustChangePassword; enabled: !panel.state.busy; onAccepted: loginButton.clicked() }
            Ui.Button { colors: panel.colors;
                id: loginButton; highlighted: true; objectName: "btn_account_login"; text: panel.state.busy ? "正在验证…" : "登录"; Layout.fillWidth: true
                visible: !panel.state.mustChangePassword; enabled: panel.state.initialized && !panel.state.busy && loginName.text.trim().length > 0 && loginPassword.text.length > 0
                onClicked: { panel.state.login(loginName.text, loginPassword.text); loginPassword.clear() }
            }
            Ui.Button { colors: panel.colors; text: "设置新密码"; visible: panel.state.mustChangePassword; enabled: !panel.state.busy; onClicked: panel.openPassword() }
            Ui.Button { colors: panel.colors; text: "返回登录"; visible: panel.state.mustChangePassword; enabled: !panel.state.busy; onClicked: panel.state.logout() }
            Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: panel.state.message; color: "#bf4545"; wrapMode: Text.Wrap }
            Ui.Button { colors: panel.colors; text: "重试初始化"; visible: !panel.state.initialized && !panel.state.busy && panel.state.message.length > 0; onClicked: panel.state.initialize() }
        }
    }
    Ui.ThemedDialog {
        id: passwordDialog; objectName: "dlg_account_password"
        colors: panel.colors
        anchors.centerIn: parent; width: Math.min(440, panel.width - 40); modal: true; title: "修改密码"
        closePolicy: Popup.NoAutoClose
        ColumnLayout {
            width: parent.width; spacing: 12
            Label { textFormat: Text.PlainText; text: "10–128 个字符，同时包含字母和数字。"; color: panel.colors.muted }
            Ui.Field { colors: panel.colors; id: oldPassword; Layout.fillWidth: true; echoMode: TextInput.Password; placeholderText: "当前密码"; enabled: !panel.state.busy }
            Ui.Field { colors: panel.colors; id: newPassword; Layout.fillWidth: true; echoMode: TextInput.Password; placeholderText: "新密码"; enabled: !panel.state.busy }
            Ui.Field { colors: panel.colors; id: repeatPassword; Layout.fillWidth: true; echoMode: TextInput.Password; placeholderText: "再次输入新密码"; enabled: !panel.state.busy }
            Label { textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap; text: repeatPassword.text.length > 0 && repeatPassword.text !== newPassword.text ? "两次输入的密码不一致" : panel.state.message; color: panel.colors.muted }
            RowLayout {
                Item { Layout.fillWidth: true }
                Ui.Button { colors: panel.colors; text: "关闭"; enabled: !panel.state.busy; onClicked: passwordDialog.close() }
                Ui.Button { colors: panel.colors; text: "修改密码"; enabled: !panel.state.busy && oldPassword.text.length > 0 && newPassword.text.length >= 10 && newPassword.text === repeatPassword.text; onClicked: { panel.state.changePassword(oldPassword.text, newPassword.text); oldPassword.clear(); newPassword.clear(); repeatPassword.clear() } }
            }
        }
        onClosed: { oldPassword.clear(); newPassword.clear(); repeatPassword.clear() }
    }
    Ui.ThemedDialog {
        id: authorization; objectName: "dlg_account_authorization"
        colors: panel.colors
        anchors.centerIn: parent; width: Math.min(480, panel.width - 40); modal: true; title: "操作授权"
        closePolicy: Popup.NoAutoClose
        ColumnLayout {
            width: parent.width; spacing: 12
            Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: panel.state.operation; wrapMode: Text.Wrap; color: panel.colors.ink }
            Label { textFormat: Text.PlainText; text: "当前账号：" + panel.state.username; color: panel.colors.muted }
            Ui.Field { colors: panel.colors; id: operationPassword; objectName: "le_operation_password"; Layout.fillWidth: true; placeholderText: "输入当前账号密码"; echoMode: TextInput.Password; enabled: !panel.state.busy; onAccepted: authorizeButton.clicked() }
            Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: panel.state.message; color: "#bf4545"; wrapMode: Text.Wrap }
            RowLayout {
                Item { Layout.fillWidth: true }
                Ui.Button { colors: panel.colors; text: "取消"; enabled: !panel.state.busy; onClicked: panel.state.cancelOperation() }
                Ui.Button { colors: panel.colors; id: authorizeButton; text: panel.state.busy ? "验证中…" : "确认授权"; enabled: !panel.state.busy && operationPassword.text.length > 0; onClicked: { panel.state.confirmOperation(operationPassword.text); operationPassword.clear() } }
            }
        }
        onClosed: operationPassword.clear()
    }
    Connections {
        target: panel.state
        function onChanged() {
            if (panel.state.pending && !authorization.opened) { operationPassword.clear(); authorization.open(); operationPassword.forceActiveFocus() }
            if (!panel.state.pending && authorization.opened) authorization.close()
        }
    }
    Ui.ThemedDialog {
        id: management; objectName: "dlg_account_management"
        colors: panel.colors
        anchors.centerIn: parent; width: Math.min(820, panel.width - 40); height: Math.min(680, panel.height - 40)
        modal: true; title: "账号与安全审计"; closePolicy: Popup.NoAutoClose
        ColumnLayout {
            anchors.fill: parent; spacing: 12
            TabBar {
                id: accountTabs; Layout.fillWidth: true; spacing: 4
                Repeater {
                    model: ["账号", "安全审计"]
                    TabButton {
                        id: accountTab
                        required property string modelData
                        text: modelData
                        background: Rectangle { radius: 5; color: accountTab.checked ? (panel.colors.themeColor("#164b8b", "#eaf2ff", "#1c2b3f")) : panel.colors.surface; border.color: panel.colors.edge }
                        contentItem: Text { text: accountTab.text; color: accountTab.checked ? panel.colors.accent : panel.colors.muted; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; font.bold: accountTab.checked }
                    }
                }
            }
            ScrollView {
                id: accountListScroll
                Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                ColumnLayout {
                    width: accountListScroll.availableWidth; spacing: 8
                    Repeater {
                        model: accountTabs.currentIndex === 0 ? panel.state.users : panel.state.audit
                        delegate: Frame {
                            required property var modelData
                            Layout.fillWidth: true
                            background: Rectangle { color: panel.colors.surface; border.color: panel.colors.edge; radius: 5 }
                            RowLayout {
                                width: parent.width
                                Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: accountTabs.currentIndex === 0 ? modelData.username + " · " + modelData.role + (modelData.current ? "（当前账号）" : "") + (modelData.enabled ? "" : " · 已停用") : modelData.time + " · " + modelData.username + "\n" + modelData.action + " · " + modelData.target + " · " + modelData.result; wrapMode: Text.Wrap; color: panel.colors.ink }
                                Ui.Button { colors: panel.colors; text: "删除"; opacity: enabled ? 1 : 0.35; visible: accountTabs.currentIndex === 0; enabled: !panel.state.busy && !modelData.current; onClicked: { deleteDialog.accountId=modelData.id; deleteDialog.accountName=modelData.username; deleteDialog.open() } }
                            }
                        }
                    }
                }
            }
            RowLayout {
                visible: accountTabs.currentIndex === 0; Layout.fillWidth: true
                Ui.Field { colors: panel.colors; id: newName; Layout.fillWidth: true; placeholderText: "新用户名"; enabled: !panel.state.busy }
                Ui.Field { colors: panel.colors; id: userPassword; Layout.fillWidth: true; placeholderText: "初始密码（至少 10 位）"; echoMode: TextInput.Password; enabled: !panel.state.busy }
                Ui.Combo { colors: panel.colors; id: userRole; model: ["操作员", "只读用户", "管理员"]; enabled: !panel.state.busy }
                Ui.Button { colors: panel.colors; text: "添加"; enabled: !panel.state.busy && newName.text.trim().length > 0 && userPassword.text.length >= 10; onClicked: { panel.state.addUser(newName.text, userPassword.text, userRole.currentText); userPassword.clear() } }
            }
            Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: panel.state.message; wrapMode: Text.Wrap; color: panel.colors.muted }
            RowLayout {
                Label { textFormat: Text.PlainText; text: accountTabs.currentIndex === 1 ? "最近 200 条记录 · 只追加" : "不能删除当前账号和最后一个启用的管理员"; color: panel.colors.muted; Layout.fillWidth: true }
                Ui.Button { colors: panel.colors; text: "刷新"; enabled: !panel.state.busy; onClicked: panel.state.refreshUsers() }
                Ui.Button { colors: panel.colors; text: "关闭"; enabled: !panel.state.busy; onClicked: management.close() }
            }
        }
        onClosed: userPassword.clear()
    }
    Ui.PromptDialog {
        id: deleteDialog; anchors.centerIn: parent; width: Math.min(440, panel.width - 40); modal: true; title: "删除账号"
        colors: panel.colors
        iconText: "!"
        tone: "danger"
        property int accountId: 0
        property string accountName: ""
        message: "确定删除账号“" + deleteDialog.accountName + "”？"
        detail: "已有审计记录将保留。"
        acceptText: "删除账号"
        onAccepted: panel.state.deleteUser(accountId)
    }
}
