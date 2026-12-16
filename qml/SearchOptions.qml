import QtQuick
import Kansio

// Filter chips under the toolbar while searching.
Item {
    id: root

    property string scope: "folder"   // "folder" | "tree"
    property bool contents: false
    property string kind: ""
    property double minSize: 0
    property int days: 0
    signal sizeMenuRequested(real x, real y)
    signal dateMenuRequested(real x, real y)

    readonly property var kinds: [
        { id: "folder", label: "Folders", icon: Icons.folder },
        { id: "image", label: "Images", icon: Icons.fileImage },
        { id: "audio", label: "Audio", icon: Icons.fileMusic },
        { id: "video", label: "Video", icon: Icons.fileVideo },
        { id: "document", label: "Documents", icon: Icons.fileText },
        { id: "archive", label: "Archives", icon: Icons.fileArchive },
        { id: "code", label: "Code", icon: Icons.fileCode }
    ]
    function sizeLabel() {
        return minSize >= 1e9 ? "Over 1 GB" : minSize >= 1e8 ? "Over 100 MB" : minSize >= 1e7 ? "Over 10 MB"
             : minSize >= 1e6 ? "Over 1 MB" : "Any size"
    }
    function dateLabel() {
        return days === 1 ? "Today" : days === 7 ? "Past week" : days === 30 ? "Past month"
             : days === 365 ? "Past year" : "Any time"
    }

    // M3 filter chip: outlined at rest; selected fills in and rounds out.
    component Chip: Item {
        id: chip
        property string label
        property string icon
        property bool selected: false
        property bool menu: false
        signal clicked(real x, real y)
        implicitWidth: chipRow.implicitWidth + 24
        implicitHeight: 32

        Rectangle {
            anchors.fill: parent
            radius: chip.selected ? height / 2 : Theme.radiusSm
            color: chip.selected ? Theme.secondaryContainer
                 : m.containsMouse ? Theme.alpha(Theme.fg, Theme.hoverOpacity) : "transparent"
            border.width: chip.selected ? 0 : 1
            border.color: Theme.outlineVariant
            Behavior on radius {
                NumberAnimation {
                    duration: Theme.durFastSpatial
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.curveFastSpatial
                }
            }
            Behavior on color { ColorAnimation { duration: Theme.durEffects } }
        }
        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: 6
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: chip.selected || chip.icon.length > 0
                text: chip.selected && !chip.menu ? Icons.check : chip.icon
                font.family: Theme.iconFont
                font.pixelSize: 14
                color: chip.selected ? Theme.secondaryContainerText : Theme.textVariant
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: chip.label
                font.family: Theme.font
                font.pixelSize: Theme.textSm
                color: chip.selected ? Theme.secondaryContainerText : Theme.textColor
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: chip.menu
                text: Icons.downArrow
                font.family: Theme.iconFont
                font.pixelSize: 12
                color: chip.selected ? Theme.secondaryContainerText : Theme.textVariant
            }
        }
        MouseArea {
            id: m
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: {
                const p = mapToItem(null, 0, height + 4)
                chip.clicked(p.x, p.y)
            }
        }
    }

    Flickable {
        anchors.fill: parent
        contentWidth: row.implicitWidth
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        Row {
            id: row
            height: parent.height
            spacing: 6

            // Scope: connected button group
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: scopeRow.implicitWidth + 6
                height: 36
                radius: 18
                color: Theme.surfaceContainerHigh
                Row {
                    id: scopeRow
                    anchors.centerIn: parent
                    spacing: 2
                    Repeater {
                        model: [{ id: "folder", label: "This folder" }, { id: "tree", label: "Subfolders" }]
                        delegate: Rectangle {
                            required property var modelData
                            readonly property bool on: root.scope === modelData.id
                            width: segText.implicitWidth + 24
                            height: 30
                            radius: on ? 15 : 8
                            color: on ? Theme.primaryContainer : sm.containsMouse ? Theme.alpha(Theme.fg, Theme.hoverOpacity) : "transparent"
                            Behavior on radius {
                                NumberAnimation {
                                    duration: Theme.durFastSpatial
                                    easing.type: Easing.BezierSpline
                                    easing.bezierCurve: Theme.curveFastSpatial
                                }
                            }
                            Text {
                                id: segText
                                anchors.centerIn: parent
                                text: modelData.label
                                font.family: Theme.font
                                font.pixelSize: Theme.textSm
                                font.weight: parent.on ? Font.DemiBold : Font.Normal
                                color: parent.on ? Theme.primaryContainerText : Theme.textVariant
                            }
                            MouseArea {
                                id: sm
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.scope = modelData.id
                            }
                        }
                    }
                }
            }

            Chip {
                anchors.verticalCenter: parent.verticalCenter
                label: "File contents"
                icon: Icons.fileText
                selected: root.contents
                onClicked: root.contents = !root.contents
            }

            Rectangle { width: 1; height: 20; anchors.verticalCenter: parent.verticalCenter; color: Theme.outlineVariant }

            Repeater {
                model: root.kinds
                delegate: Chip {
                    required property var modelData
                    anchors.verticalCenter: parent.verticalCenter
                    label: modelData.label
                    icon: modelData.icon
                    selected: root.kind === modelData.id
                    onClicked: root.kind = selected ? "" : modelData.id
                }
            }

            Rectangle { width: 1; height: 20; anchors.verticalCenter: parent.verticalCenter; color: Theme.outlineVariant }

            Chip {
                anchors.verticalCenter: parent.verticalCenter
                label: root.sizeLabel()
                menu: true
                selected: root.minSize > 0
                onClicked: (x, y) => root.sizeMenuRequested(x, y)
            }
            Chip {
                anchors.verticalCenter: parent.verticalCenter
                label: root.dateLabel()
                menu: true
                selected: root.days > 0
                onClicked: (x, y) => root.dateMenuRequested(x, y)
            }
        }
    }
}
