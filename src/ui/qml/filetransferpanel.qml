import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import "controls" as Ui
ColumnLayout {
    id: panel
    required property QtObject imports
    required property QtObject colors
    readonly property QtObject state: imports.fileTransfer
    spacing: 12
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "使用系统 OpenSSH SFTP，校验 known_hosts，以密钥或 SSH Agent 认证。下载成功后仍须通过数据导入页校验并导入；上传生成独立批次目录和 SHA-256 摘要。"; color: panel.colors.ink }
    GridLayout {
        columns: 2; Layout.fillWidth: true; enabled: !panel.state.busy && !panel.imports.accounts.busy && !panel.imports.accounts.pending
        Label { text: "主机"; color: panel.colors.ink }
        Ui.Field { id: host; objectName: "le_sftp_host"; colors: panel.colors; Layout.fillWidth: true; placeholderText: "SFTP 主机地址"; Accessible.name: "SFTP 主机" }
        Label { text: "端口"; color: panel.colors.ink }
        Ui.SpinBox { id: port; colors: panel.colors; from: 1; to: 65535; value: 22; editable: true }
        Label { text: "用户名"; color: panel.colors.ink }
        Ui.Field { id: user; objectName: "le_sftp_user"; colors: panel.colors; Layout.fillWidth: true; Accessible.name: "SFTP 用户名" }
        Label { text: "身份密钥"; color: panel.colors.ink }
        Ui.Field { id: identity; colors: panel.colors; Layout.fillWidth: true; placeholderText: "可留空，使用系统密钥或 SSH Agent" }
        Label { text: "方向"; color: panel.colors.ink }
        Ui.Combo { id: direction; colors: panel.colors; model: ["下载工程文件", "上传记录/报告"] }
        Label { text: direction.currentIndex ? "远端父目录" : "远端文件"; color: panel.colors.ink }
        Ui.Field { id: remote; objectName: "le_sftp_remote"; colors: panel.colors; Layout.fillWidth: true; placeholderText: "绝对路径"; Accessible.name: direction.currentIndex ? "远端父目录" : "远端文件" }
        Label { text: direction.currentIndex ? "本地源文件" : "本地新文件"; color: panel.colors.ink }
        RowLayout {
            Layout.fillWidth: true
            Ui.Field { id: local; objectName: "le_sftp_local"; colors: panel.colors; Layout.fillWidth: true; placeholderText: "文件完整路径"; Accessible.name: direction.currentIndex ? "本地源文件" : "本地新文件" }
            Ui.Button { colors: panel.colors; text: "浏览"; onClicked: picker.open() }
        }
    }
    RowLayout {
        Ui.Button { objectName: "btn_sftp_transfer"; colors: panel.colors; text: "开始传输"; enabled: panel.state.canTransfer; onClicked: panel.state.transfer(host.text,port.value,user.text,identity.text,remote.text,local.text,direction.currentIndex === 1) }
        Ui.Button { objectName: "btn_sftp_cancel"; colors: panel.colors; text: "取消传输"; enabled: panel.state.busy; onClicked: panel.state.cancel() }
    }
    Label { objectName: "lbl_sftp_unavailable"; Layout.fillWidth: true; visible: text.length > 0; wrapMode: Text.Wrap; text: panel.state.unavailableReason; color: panel.colors.muted }
    Label { objectName: "lbl_sftp_status"; Layout.fillWidth: true; text: panel.state.statusText; color: panel.state.failed ? panel.colors.themeColor("#ff96a6", "#ce334d", "#ff889c") : panel.colors.ink }
    Label { objectName: "lbl_sftp_message"; Layout.fillWidth: true; wrapMode: Text.Wrap; text: panel.state.message; color: panel.colors.ink }
    Label { Layout.fillWidth: true; wrapMode: Text.Wrap; text: "关闭窗口不取消传输；再次打开可查看结果或取消任务。"; color: panel.colors.muted }
    FileDialog { id: picker; fileMode: direction.currentIndex ? FileDialog.OpenFile : FileDialog.SaveFile; onAccepted: local.text=selectedFile.toString() }
}
