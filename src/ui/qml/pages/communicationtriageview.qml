// Ported from PowerCommTools Iec104TriageView.qml; bindings adapted to this project.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "controls/powercomm"

// 问题排查内容：把当前会话收敛成"卡在哪一步、为什么、怎么办"。
// 判定全部来自 Iec104Triage（C++）；这里只做编排与呈现，不推断协议状态。
// 自动判定与手动查看严格区分：手动切换后不得再显示"自动判定"，且结论按所选场景重算。
// 原排查内容直接嵌入通信日志窗口下半区；不再创建独立排查窗口。
// 证据入口直接定位底部日志中的关联帧，不切换视图。
Item {
    id: root
    objectName: "pnl_104_triage"

    property var controller: null
    /// 当前结论需要的自然高度，含本项自身的上下内边距。
    /// 取外层内容列的 implicitHeight：只算滚动区会漏掉选择器、小场景和手动提示，
    /// 窗口就会矮一截。滚动区的 fillHeight 不影响列的自然高度。
    /// 内容列是本项的子对象：外层窗口会在本项构造过程中就读取该高度，
    /// 此时子对象尚未创建，直接绑定会报 “contentColumn is not defined”，
    /// 因此先给内边距兜底，创建完成后再取真实高度并跟随其变化。
    property real contentHeight: contentMargin * 2
    readonly property int contentMargin: 14

    // 场景分组只影响选择器的组织方式；判定与文案仍由 C++ 提供。
    // 留空时用客户端五步，服务端页面传入服务端五步覆盖。
    property var groups: []
    readonly property var defaultGroups: [
        // 主动断开与"从来没连过"是两种状态，必须分开归类，不能混进失败类别。
        { label: qsTr("未连接 / 已断开"), keys: ["idle", "manual-disconnect"] },
        { label: qsTr("连不上"), keys: ["connection-failed", "tcp-refused", "tcp-timeout"] },
        // 进行中也是自动判定会给出的结论：必须归组，否则选择器找不到当前键。
        { label: qsTr("进行中"), keys: ["connecting", "gi-running"] },
        { label: qsTr("连上了但没通"), keys: ["startdt", "gi-none", "gi-aborted",
                                             "heartbeat", "master-kicked"] },
        { label: qsTr("断开 / 不稳定"), keys: ["link-lost", "drop-loop"] },
        { label: qsTr("有数据但不对"), keys: ["gi-partial", "all-invalid",
                                             "stale-data", "no-spontaneous"] },
        { label: qsTr("命令执行"), keys: ["command-failed"] },
        { label: qsTr("未发现异常"), keys: ["healthy"] }
    ]
    readonly property var activeGroups: (groups.length > 0 ? groups : defaultGroups)
        .map(group => ({label: group.label, keys: group.keys.filter(key => sceneTitles[key] !== undefined)}))
        .filter(group => group.keys.length > 0)

    property string manualKey: ""
    property var manualVerdict: ({})

    readonly property string autoKey: controller ? controller.triage.sceneKey : ""
    readonly property string currentKey: manualKey.length > 0 ? manualKey : autoKey
    readonly property bool manualMode: manualKey.length > 0
    readonly property var verdict: manualMode ? manualVerdict
                                              : (controller ? controller.triage : ({}))

    // 结论字段一律经由取值函数访问：QVariantMap 缺键时直接绑定会打印
    // "Unable to assign [undefined] to QString"，页面加载用例会因此失败。
    function field(key) {
        const value = root.verdict ? root.verdict[key] : undefined
        return value === undefined || value === null ? "" : value
    }
    function listField(key) {
        const value = root.verdict ? root.verdict[key] : undefined
        return value === undefined || value === null ? [] : value
    }
    function titleOf(key) {
        const title = root.sceneTitles[key]
        return title === undefined || title === null ? key : title
    }
    function groupIndexOf(key) {
        for (let index = 0; index < root.activeGroups.length; ++index) {
            if (root.activeGroups[index].keys.indexOf(key) >= 0)
                return index
        }
        return 0
    }

    readonly property var sceneTitles: {
        const map = ({})
        if (!controller)
            return map
        const scenes = controller.scenes
        for (let index = 0; index < scenes.length; ++index)
            map[scenes[index].key] = scenes[index].title
        return map
    }

    readonly property int groupIndex: groupIndexOf(currentKey)
    readonly property var groupKeys: {
        if (root.activeGroups.length === 0)
            return []
        const index = Math.max(0, Math.min(root.groupIndex, root.activeGroups.length - 1))
        return root.activeGroups[index].keys
    }

    readonly property string severity: String(root.field("severity"))
    readonly property string applicability: String(root.field("applicability"))
    /// 手动查看一个"不成立"的场景时，该场景的核对数据与总召证据都不属于本次会话，
    /// 必须收起，避免把假设当成现场证据。
    readonly property bool conclusionApplies: applicability !== "doesNotHold"
    readonly property bool verdictCaution: severity === "warning" || applicability === "insufficient"
    readonly property color verdictFill: severity === "critical" ? Theme.dangerSoft
        : verdictCaution ? Theme.warningSoft : Theme.successSoft
    readonly property color verdictStroke: severity === "critical" ? Theme.dangerBorder
        : verdictCaution ? Theme.warningBorder : Theme.successBorder
    readonly property color verdictInk: severity === "critical" ? Theme.danger
        : verdictCaution ? Theme.warningText : Theme.successText
    // 结论卡背靠的核对数据（总召点数对比 / 缺失清单 / 质量位分布）。
    readonly property var details: verdict
    readonly property int definedCount: details && details.defined !== undefined
        ? Number(details.defined) : 0
    readonly property int receivedCount: details && details.received !== undefined
        ? Number(details.received) : 0
    readonly property int missingCount: details && details.missing !== undefined
        ? Number(details.missing) : 0
    readonly property int qualityValid: details && details.qualityZero !== undefined
        ? Number(details.qualityZero) : 0
    readonly property int qualityInvalid: details && details.qualityNonzero !== undefined
        ? Number(details.qualityNonzero) : 0
    readonly property var missingList: details && details.missingExamples !== undefined
        ? details.missingExamples : []
    /// 结论对应的证据入口；点开后切到原始日志并定位到关联帧。
    // 控制器当前只提供最近一次总召的关联证据，不能用于命令或连接等其他场景。
    readonly property bool showGiEvidence: conclusionApplies
        && ["gi-running", "gi-none", "gi-aborted", "gi-partial", "all-invalid"].indexOf(currentKey) >= 0
    readonly property bool showCommandEvidence: conclusionApplies && currentKey === "command-failed"
    readonly property var evidenceList: !controller ? []
        : showGiEvidence ? root.listField("evidence")
        : showCommandEvidence ? root.listField("evidence") : []
    property string copyHint: ""
    property string evidenceHint: ""

    readonly property string manualHint: !manualMode ? ""
        : applicability === "holds" ? qsTr("手动选择的场景在本次会话成立")
        : applicability === "doesNotHold" ? qsTr("本次会话不满足该场景，详见下方判定")
        : qsTr("证据不足，无法判定该场景")

    function refreshManual() {
        if (!controller || manualKey.length === 0)
            return
        manualVerdict = controller.evaluateScene(manualKey)
    }

    function updateContentHeight() {
        root.contentHeight = contentColumn.implicitHeight + root.contentMargin * 2
    }

    Component.onCompleted: root.updateContentHeight()

    onManualKeyChanged: refreshManual()
    Connections {
        target: root.controller
        function onChanged() {
            if (!root.sceneTitles[root.manualKey]) root.manualKey = ""
            root.refreshManual()
        }
        function onProjectReset() { root.manualKey = ""; root.copyHint = ""; root.evidenceHint = "" }
    }

    // 选择器若被内部赋值打断绑定，这里补一次同步，避免显示与内容不一致。
    Connections {
        target: root
        function onCurrentKeyChanged() {
            groupField.currentIndex = root.groupIndex
            root.evidenceHint = ""
            root.copyHint = ""
        }
    }

    // Repeater 的委托根一旦声明 required 属性，就不再注入 index/modelData 上下文属性；
    // 因此把 modelData 声明成 required，由 Repeater 直接绑定，而不是在外面引用 modelData。
    component SceneChip: Rectangle {
        id: chip
        required property string modelData
        readonly property bool selected: modelData === root.currentKey
        implicitWidth: chipText.implicitWidth + 18
        implicitHeight: 26
        radius: 4
        color: selected ? Theme.accentSoft : Theme.surface
        border.width: chip.activeFocus ? 2 : 1
        border.color: selected || chip.activeFocus ? Theme.accent : Theme.controlBorder
        // 胶囊本身就是选择入口：必须能 Tab 到，并用回车/空格激活，
        // 否则只有鼠标能用，键盘和读屏都无法切换场景。
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: root.titleOf(chip.modelData)
        Accessible.onPressAction: root.manualKey = chip.modelData
        Keys.onReturnPressed: root.manualKey = chip.modelData
        Keys.onSpacePressed: root.manualKey = chip.modelData
        Keys.onEnterPressed: root.manualKey = chip.modelData
        Label {
            id: chipText
            anchors.centerIn: parent
            text: root.titleOf(chip.modelData)
            color: chip.selected ? Theme.accentDark : Theme.secondaryText
            font.pixelSize: Theme.fontSmall
            font.weight: chip.selected ? Font.DemiBold : Font.Normal
        }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                chip.forceActiveFocus()
                root.manualKey = chip.modelData
            }
        }
    }

    ColumnLayout {
        id: contentColumn
        anchors.fill: parent
        anchors.margins: root.contentMargin
        spacing: 12
        onImplicitHeightChanged: root.updateContentHeight()

        // ---- 选择器：自动/手动 + 大场景 + 回到自动判定 ----
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Rectangle {
                Layout.preferredWidth: badge.implicitWidth + 16
                Layout.preferredHeight: 22
                radius: 4
                color: root.manualMode ? Theme.surfaceMuted : Theme.successSoft
                border.color: root.manualMode ? Theme.border : Theme.successBorder
                Label {
                    id: badge
                    objectName: "lbl_104_triage_mode"
                    anchors.centerIn: parent
                    text: root.manualMode ? qsTr("手动查看") : qsTr("自动判定")
                    color: root.manualMode ? Theme.secondaryText : Theme.successText
                    font.pixelSize: Theme.fontSmall
                    font.weight: Font.DemiBold
                }
            }

            AppComboBox {
                id: groupField
                objectName: "cmb_104_triage_group"
                Layout.preferredWidth: 168
                Accessible.name: qsTr("场景类别")
                model: root.activeGroups.map(function (group) { return group.label })
                currentIndex: root.groupIndex
                onActivated: {
                    const keys = root.activeGroups[currentIndex].keys
                    if (keys.length > 0)
                        root.manualKey = keys[0]
                }
            }

            Item { Layout.fillWidth: true }

            AppButton {
                objectName: "btn_104_triage_auto"
                visible: root.manualMode
                subtle: true
                compact: true
                text: qsTr("回到自动判定")
                onClicked: root.manualKey = ""
                ToolTip.visible: hovered
                ToolTip.delay: 400
                ToolTip.text: qsTr("恢复显示本次会话的自动判定结论（%1）")
                                  .arg(root.titleOf(root.autoKey))
            }
        }

        // ---- 当前类别的小场景：单独成行并折返，窄窗口下不横向溢出 ----
        Flow {
            Layout.fillWidth: true
            Layout.preferredHeight: implicitHeight
            spacing: 6
            Repeater {
                model: root.groupKeys
                delegate: SceneChip { }
            }
        }

        // 手动模式必须说明"这不是自动判定结果"，否则结论会被当成系统判定。
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: manualNotice.implicitHeight + 12
            visible: root.manualMode
            radius: 4
            color: root.applicability === "holds" ? Theme.successSoft : Theme.warningSoft
            border.color: root.applicability === "holds" ? Theme.successBorder : Theme.warningBorder
            Label {
                id: manualNotice
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.margins: 6
                text: root.manualHint + qsTr("（自动判定：%1）").arg(root.titleOf(root.autoKey))
                color: root.applicability === "holds" ? Theme.successText : Theme.warningText
                font.pixelSize: Theme.fontSmall
                wrapMode: Text.WordWrap
            }
        }

        ScrollView {
            id: triageScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            contentWidth: availableWidth

            ColumnLayout {
                id: bodyColumn
                width: triageScroll.availableWidth
                spacing: 12

                // ---- 结论 ----
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: verdictColumn.implicitHeight + 24
                    radius: Theme.radiusSmall
                    color: root.verdictFill
                    border.color: root.verdictStroke

                    ColumnLayout {
                        id: verdictColumn
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 8

                        Label {
                            objectName: "lbl_104_triage_where"
                            Layout.fillWidth: true
                            text: String(root.field("where"))
                            color: root.verdictInk
                            font.pixelSize: Theme.fontSmall
                            font.weight: Font.DemiBold
                        }
                        Label {
                            objectName: "lbl_104_triage_headline"
                            Layout.fillWidth: true
                            text: String(root.field("headline"))
                            color: Theme.primaryText
                            font.pixelSize: Theme.fontSection
                            font.weight: Font.DemiBold
                            wrapMode: Text.WordWrap
                        }
                        Label {
                            Layout.fillWidth: true
                            text: String(root.field("reason"))
                            color: Theme.bodyText
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                            lineHeight: 1.35
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 2
                            spacing: 3
                            visible: root.listField("actions").length > 0
                            Label {
                                text: qsTr("建议按顺序做")
                                color: Theme.mutedText
                                font.pixelSize: Theme.fontSmall
                            }
                            Repeater {
                                model: root.listField("actions")
                                delegate: Label {
                                    required property int index
                                    required property string modelData
                                    Layout.fillWidth: true
                                    text: (index + 1) + ". " + modelData
                                    color: Theme.bodyText
                                    font.pixelSize: Theme.fontSmall
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }

                        // 证据入口：只有能明确定位到关联报文的场景才给出，
                        // 避免出现"点了没反应"的链接。
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.topMargin: 2
                            spacing: 3
                            visible: root.evidenceList.length > 0 && root.conclusionApplies
                            Label {
                                text: qsTr("证据")
                                color: Theme.mutedText
                                font.pixelSize: Theme.fontSmall
                            }
                            Repeater {
                                model: root.evidenceList
                                delegate: RowLayout {
                                    id: evidenceRow
                                    required property int index
                                    required property var modelData
                                    Layout.fillWidth: true
                                    spacing: 8
                                    Label {
                                        Layout.fillWidth: true
                                        text: modelData.summary
                                        color: Theme.bodyText
                                        font.pixelSize: Theme.fontSmall
                                        elide: Text.ElideRight
                                        ToolTip.visible: evidenceHover.hovered
                                        ToolTip.delay: 400
                                        ToolTip.text: modelData.detail !== undefined
                                                      ? String(modelData.detail) : ""
                                        HoverHandler { id: evidenceHover }
                                    }
                                    Label {
                                        objectName: "btn_104_triage_evidence"
                                        text: qsTr("查看报文")
                                        color: evidenceHover.hovered || activeFocus
                                               ? Theme.accent : Theme.accentDark
                                        font.pixelSize: Theme.fontSmall
                                        font.underline: true
                                        activeFocusOnTab: true
                                        Accessible.role: Accessible.Button
                                        Accessible.name: qsTr("查看关联报文")
                                        Accessible.onPressAction: locate()
                                        Keys.onReturnPressed: locate()
                                        Keys.onSpacePressed: locate()
                                        Keys.onEnterPressed: locate()
                                        function locate() {
                                            // 浮层与日志同屏：定位后日志直接滚动并选中关联帧，
                                            // 浮层保持打开，便于对照结论继续核对。
                                            const found = root.controller && root.controller.locateEvidence(root.manualKey)
                                            root.evidenceHint = found ? ""
                                                : qsTr("无法定位关联报文，记录可能已不在当前日志中。请查看通信日志。")
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            anchors.margins: -4
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                parent.forceActiveFocus()
                                                locate()
                                            }
                                        }
                                    }
                                }
                            }
                            Label {
                                objectName: "lbl_104_triage_evidence_hint"
                                Layout.fillWidth: true
                                visible: root.evidenceHint.length > 0
                                text: root.evidenceHint
                                color: Theme.warningText
                                font.pixelSize: Theme.fontSmall
                                wrapMode: Text.WordWrap
                            }
                        }
                    }
                }

                // ---- 总召点数与质量位：把"缺哪几个点"从一句话里拿出来 ----
                Rectangle {
                    Layout.fillWidth: true
                    visible: root.conclusionApplies
                             && (root.currentKey === "gi-partial"
                                 || root.currentKey === "all-invalid")
                    implicitHeight: detailColumn.implicitHeight + 20
                    radius: Theme.radiusSmall
                    color: Theme.surface
                    border.color: Theme.border

                    ColumnLayout {
                        id: detailColumn
                        anchors.fill: parent
                        anchors.margins: 10
                        spacing: 4

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Label {
                                objectName: "lbl_104_triage_detail_count"
                                Layout.fillWidth: true
                                text: root.currentKey === "gi-partial"
                                    ? qsTr("点表 %1 点 · 收到 %2 点 · 缺 %3 点")
                                          .arg(root.definedCount)
                                          .arg(root.receivedCount)
                                          .arg(root.missingCount)
                                    : qsTr("质量位为零 %1 条 · 非零 %2 条")
                                          .arg(root.qualityValid)
                                          .arg(root.qualityInvalid)
                                color: Theme.primaryText
                                font.pixelSize: Theme.fontSmall
                                font.weight: Font.DemiBold
                            }
                            Label {
                                visible: root.copyHint.length > 0
                                text: root.copyHint
                                color: Theme.successText
                                font.pixelSize: Theme.fontSmall
                            }
                            AppButton {
                                objectName: "btn_104_triage_copy_missing"
                                visible: root.currentKey === "gi-partial"
                                         && root.missingList.length > 0
                                subtle: true
                                compact: true
                                text: qsTr("复制清单")
                                onClicked: {
                                    if (root.controller.copyMissingPoints(root.manualKey)) {
                                        root.copyHint = qsTr("已复制")
                                        copyHintTimer.restart()
                                    }
                                }
                            }
                        }

                        Repeater {
                            model: root.missingList.slice(0, 8)
                            delegate: Label {
                                required property string modelData
                                Layout.fillWidth: true
                                text: "· " + modelData
                                color: Theme.secondaryText
                                font.pixelSize: Theme.fontSmall
                                elide: Text.ElideRight
                            }
                        }

                        Label {
                            visible: root.currentKey === "gi-partial"
                                     && root.missingCount > root.missingList.length
                            text: qsTr("共 %1 个缺失点；复制清单可拿到前 %2 个")
                                      .arg(root.missingCount)
                                      .arg(root.missingList.length)
                            color: Theme.mutedText
                            font.pixelSize: Theme.fontSmall
                        }
                    }
                }

                // 服务端提供当前会话的只读证据；客户端没有此字段时自然隐藏。
                ColumnLayout {
                    objectName: "pnl_104_triage_session_evidence"
                    Layout.fillWidth: true
                    visible: root.listField("sessionEvidence").length > 0
                    spacing: 4
                    Label {
                        text: qsTr("当前主站会话")
                        color: Theme.mutedText
                        font.pixelSize: Theme.fontSmall
                    }
                    Repeater {
                        model: root.listField("sessionEvidence")
                        delegate: Label {
                            required property var modelData
                            objectName: "lbl_104_triage_session_" + modelData.sessionId
                            Layout.fillWidth: true
                            text: (modelData.endpoint || qsTr("未知端点")) + " · "
                                + (modelData.active ? qsTr("数据传输中") : qsTr("等待数据传输"))
                                + " · " + (modelData.businessDataObserved
                                    ? qsTr("已观察到本端发送业务数据")
                                    : qsTr("业务数据发送情况未知"))
                            color: Theme.secondaryText
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                // ---- 检查结果（可能包含异常项）----
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6
                    visible: root.listField("excluded").length > 0
                    Label {
                        text: qsTr("检查结果")
                        color: Theme.mutedText
                        font.pixelSize: Theme.fontSmall
                    }
                    Repeater {
                        model: root.listField("excluded")
                        delegate: Rectangle {
                            required property var modelData
                            implicitWidth: excludedText.implicitWidth + 14
                            implicitHeight: 22
                            radius: 4
                            color: modelData.passed ? Theme.successSoft : Theme.dangerSoft
                            border.color: modelData.passed ? Theme.successBorder : Theme.dangerBorder
                            Label {
                                id: excludedText
                                anchors.centerIn: parent
                                text: modelData.text
                                color: modelData.passed ? Theme.successText : Theme.danger
                                font.pixelSize: Theme.fontSmall
                            }
                        }
                    }
                    Item { Layout.fillWidth: true }
                }

                // ---- 五步：一行放满时等分，窗口变窄时折行，避免末尾步骤被裁掉 ----
                Flow {
                    id: stepsFlow
                    Layout.fillWidth: true
                    Layout.preferredHeight: implicitHeight
                    spacing: 8
                    Repeater {
                        model: root.listField("steps")
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            readonly property string stepState: String(modelData.state)
                            width: Math.max(120, (stepsFlow.width - 4 * stepsFlow.spacing) / 5)
                            height: Math.max(64, stepColumn.implicitHeight + 22)
                            radius: 8
                            color: stepState === "failed" ? Theme.dangerSoft
                                : stepState === "done" ? Theme.successSoft
                                : stepState === "running" ? Theme.accentSoft : Theme.surface
                            border.width: stepState === "failed" ? 2 : 1
                            border.color: stepState === "failed" ? Theme.danger
                                : stepState === "done" ? Theme.successBorder
                                : stepState === "running" ? Theme.accent : Theme.border

                            ColumnLayout {
                                id: stepColumn
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 4
                                Label {
                                    text: (index + 1) + " · " + modelData.label
                                    color: Theme.mutedText
                                    font.pixelSize: Theme.fontSmall
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: modelData.text.length > 0 ? modelData.text : "—"
                                    color: stepState === "failed" ? Theme.danger
                                        : stepState === "done" ? Theme.successText
                                        : Theme.secondaryText
                                    font.pixelSize: Theme.fontSmall
                                    font.weight: stepState === "failed" ? Font.DemiBold : Font.Normal
                                    wrapMode: Text.WordWrap
                                }
                            }
                        }
                    }
                }

                // ---- 证据边界 ----
                Label {
                    Layout.fillWidth: true
                    visible: String(root.field("boundary")).length > 0
                    text: qsTr("证据边界：") + String(root.field("boundary"))
                        + (root.controller && root.controller.pointTableStatus ? "\n" + root.controller.pointTableStatus : "")
                    color: Theme.mutedText
                    font.pixelSize: Theme.fontSmall
                    wrapMode: Text.WordWrap
                }
            }
        }
    }

    // 复制反馈就地显示，不借页面级轻提示，避免排查视图依赖外层页面。
    Timer {
        id: copyHintTimer
        interval: 2000
        onTriggered: root.copyHint = ""
    }
}
