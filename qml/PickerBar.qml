import QtQuick
import Kansio

// The bottom of a picker window: file name (save), file type filter, the app's extra
// choices, Cancel and the main button.
Item {
    id: root

    property string kind: "open"          // open | save | saveFiles
    property string summary               // open: what's picked so far
    property string acceptText: "Open"
    property bool acceptEnabled: true
    property var filters: []
    property int filterIndex: -1
    property var choices: []              // [{ id, label, options: [{ id, label }], value }]
    property var choiceValues: ({})       // id -> value
    readonly property alias nameText: nameInput.text
    readonly property bool nameFocused: nameInput.activeFocus

    signal accepted
    signal cancelled
    signal filterMenuRequested(real x, real y)
    signal choiceMenuRequested(int index, real x, real y)
    signal choiceToggled(int index)

    function setName(n, selectBase) {
        nameInput.text = n
        if (!selectBase) return
        nameInput.forceActiveFocus()
        const dot = n.lastIndexOf(".")
        nameInput.select(0, dot > 0 ? dot : n.length)
    }
    function focusName() { nameInput.forceActiveFocus() }

    implicitHeight: chipFlow.height > 0 && chipFlow.height > 44 ? chipFlow.height + 28 : 72

    Rectangle {
        anchors.fill: parent
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        anchors.bottomMargin: 10
        radius: Theme.radiusXl
        color: Theme.surfaceContainer

        // ---- left: name field or what's picked
        Rectangle {
            id: nameBox
            visible: root.kind === "save"
            anchors.left: parent.left
            anchors.leftMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(360, parent.width * 0.4)
            height: 44
            radius: 22
            color: Theme.surfaceContainerHigh
            border.width: nameInput.activeFocus ? 2 : 0
            border.color: Theme.primary
            Text {
                id: nameLabel
                x: 18
                anchors.verticalCenter: parent.verticalCenter
                text: "Name"
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: Theme.textVariant
            }
            TextInput {
                id: nameInput
                anchors.left: nameLabel.right
                anchors.leftMargin: 12
                anchors.right: parent.right
                anchors.rightMargin: 18
                anchors.verticalCenter: parent.verticalCenter
                clip: true
                font.family: Theme.font
                font.pixelSize: Theme.textMd + 1
                color: Theme.textColor
                selectionColor: Theme.alpha(Theme.primary, 0.35)
                selectedTextColor: Theme.textColor
                selectByMouse: true
                Keys.onReturnPressed: root.accepted()
                Keys.onEnterPressed: root.accepted()
                Keys.onEscapePressed: root.cancelled()
            }
        }
        Text {
            id: summaryText
            visible: root.kind !== "save"
            anchors.left: parent.left
            anchors.leftMargin: 22
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, parent.width * 0.35)
            elide: Text.ElideMiddle
            text: root.summary
            font.family: Theme.font
            font.pixelSize: Theme.textMd
            color: Theme.textVariant
        }

        // ---- middle: filter and choices
        Flow {
            id: chipFlow
            anchors.left: nameBox.visible ? nameBox.right : summaryText.right
            anchors.leftMargin: 12
            anchors.right: buttons.left
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6

            Chip {
                visible: root.filters.length > 0
                icon: Icons.filter
                label: root.filterIndex >= 0 && root.filters[root.filterIndex] ? root.filters[root.filterIndex].name : "All files"
                menu: root.filters.length > 1
                onClicked: (x, y) => root.filterMenuRequested(x, y)
            }
            Repeater {
                model: root.choices
                delegate: Chip {
                    required property var modelData
                    required property int index
                    readonly property bool isToggle: !modelData.options || modelData.options.length === 0
                    readonly property string value: root.choiceValues[modelData.id] ?? ""
                    icon: isToggle ? (value === "true" ? Icons.check : "") : ""
                    on: isToggle && value === "true"
                    menu: !isToggle
                    label: {
                        if (isToggle) return modelData.label
                        const o = modelData.options.find(x => x.id === value)
                        return modelData.label + ": " + (o ? o.label : value)
                    }
                    onClicked: (x, y) => isToggle ? root.choiceToggled(index) : root.choiceMenuRequested(index, x, y)
                }
            }
        }

        // ---- right: Cancel / accept
        Row {
            id: buttons
            anchors.right: parent.right
            anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            M3Button {
                style: "text"
                text: "Cancel"
                onClicked: root.cancelled()
            }
            M3Button {
                text: root.acceptText
                enabled: root.acceptEnabled
                opacity: enabled ? 1 : 0.45
                onClicked: root.accepted()
            }
        }
    }

    component Chip: Rectangle {
        id: chip
        property string icon
        property string label
        property bool menu: false
        property bool on: false
        signal clicked(real x, real y)
        width: chipRow.implicitWidth + 24
        height: 34
        radius: on ? 17 : Theme.radiusSm
        color: on ? Theme.secondaryContainer : chipMouse.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh
        Behavior on radius { NumberAnimation { duration: Theme.durFastSpatial; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.curveFastSpatial } }
        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: 6
            Text {
                visible: chip.icon.length > 0
                anchors.verticalCenter: parent.verticalCenter
                text: chip.icon
                font.family: Theme.iconFont
                font.pixelSize: 14
                color: chip.on ? Theme.secondaryContainerText : Theme.primary
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: chip.label
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: chip.on ? Theme.secondaryContainerText : Theme.textColor
            }
            Text {
                visible: chip.menu
                anchors.verticalCenter: parent.verticalCenter
                text: Icons.chevronDown
                font.family: Theme.iconFont
                font.pixelSize: 12
                color: Theme.textVariant
            }
        }
        MouseArea {
            id: chipMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                const p = chip.mapToItem(null, 0, chip.height + 4)
                chip.clicked(p.x, p.y)
            }
        }
    }
}
