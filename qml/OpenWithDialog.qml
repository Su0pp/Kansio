import QtQuick
import QtQuick.Controls
import Kansio

// "Open with…": recommended apps for the file's type, then every other app.
Popup {
    id: root

    property var paths: []
    property var info: ({})
    property var recommended: []
    property var others: []
    property string filter: ""
    property bool makeDefault: false
    property string selectedId: ""

    function show(filePaths) {
        paths = filePaths
        info = Apps.typeInfo(filePaths[0])
        recommended = Apps.appsFor(filePaths[0])
        const rec = {}
        for (const a of recommended) rec[a.id] = true
        others = Apps.allApps().filter(a => !rec[a.id])
        filter = ""
        search.text = ""
        makeDefault = false
        selectedId = recommended.length ? recommended[0].id : ""
        open()
        search.forceActiveFocus()
    }

    function visibleApps() {
        const f = filter.toLowerCase()
        const match = a => !f || a.name.toLowerCase().indexOf(f) >= 0
        const out = []
        const rec = recommended.filter(match)
        const oth = others.filter(match)
        if (rec.length) out.push({ header: "For " + (info.name || "this file") })
        for (const a of rec) out.push(a)
        if (oth.length) out.push({ header: "Other apps" })
        for (const a of oth) out.push(a)
        return out
    }

    function run(id) {
        if (!id) return
        if (makeDefault) Apps.setDefault(paths[0], id)
        Apps.launch(id, paths)
        close()
    }

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(480, parent.width - 48)
    height: Math.min(600, parent.height - 48)
    modal: true
    focus: true
    padding: 20
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    Overlay.modal: Rectangle { color: Theme.alpha(Theme.bgDark, 0.6) }
    background: Rectangle { color: Theme.surfaceContainerHigh; radius: Theme.radiusXl }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durEffects }
            NumberAnimation {
                property: "scale"; from: 0.9; to: 1
                duration: Theme.durSpatial
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.curveSpatial
            }
        }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 120 } }

    contentItem: Item {
        Text {
            id: title
            width: parent.width
            text: root.paths.length === 1 ? "Open “" + Fs.fileName(root.paths[0]) + "” with"
                                          : "Open " + root.paths.length + " items with"
            elide: Text.ElideMiddle
            font.family: Theme.font
            font.pixelSize: Theme.textTitle
            color: Theme.textColor
        }

        // Search
        Rectangle {
            id: searchBox
            anchors.top: title.bottom
            anchors.topMargin: 14
            width: parent.width
            height: 44
            radius: 22
            color: Theme.surfaceContainerHighest
            border.width: search.activeFocus ? 2 : 0
            border.color: Theme.primary
            Text {
                id: sIcon
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                text: Icons.search
                font.family: Theme.iconFont
                font.pixelSize: 18
                color: Theme.outline
            }
            TextInput {
                id: search
                anchors.left: sIcon.right
                anchors.leftMargin: 10
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                font.family: Theme.font
                font.pixelSize: Theme.textMd
                color: Theme.textColor
                selectionColor: Theme.primaryContainer
                clip: true
                onTextChanged: {
                    root.filter = text
                    const l = root.visibleApps().filter(a => !a.header)
                    root.selectedId = l.length ? l[0].id : ""
                }
                Keys.onReturnPressed: root.run(root.selectedId)
                Keys.onEnterPressed: root.run(root.selectedId)
                Keys.onDownPressed: list.step(1)
                Keys.onUpPressed: list.step(-1)
                Text {
                    visible: !search.text.length
                    text: "Search apps"
                    font: search.font
                    color: Theme.outline
                }
            }
        }

        ListView {
            id: list
            anchors.top: searchBox.bottom
            anchors.topMargin: 10
            anchors.bottom: footer.top
            anchors.bottomMargin: 10
            width: parent.width
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.visibleApps()
            ScrollBar.vertical: ScrollBarM3 {}
            WheelScroller { flick: list }

            function step(dir) {
                const apps = model.filter(a => !a.header)
                let i = apps.findIndex(a => a.id === root.selectedId)
                i = Math.max(0, Math.min(apps.length - 1, i + dir))
                if (apps[i]) {
                    root.selectedId = apps[i].id
                    positionViewAtIndex(model.indexOf(apps[i]), ListView.Contain)
                }
            }

            delegate: Item {
                id: entry
                required property var modelData
                readonly property bool isHeader: !!modelData.header
                readonly property bool sel: !isHeader && modelData.id === root.selectedId
                width: list.width
                height: isHeader ? 34 : 52

                Text {
                    visible: entry.isHeader
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 6
                    leftPadding: 6
                    text: entry.modelData.header || ""
                    font.family: Theme.font
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    color: Theme.outline
                }

                Rectangle {
                    visible: !entry.isHeader
                    anchors.fill: parent
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    radius: entry.sel ? Theme.radiusLg : height / 2
                    color: entry.sel ? Theme.secondaryContainer
                         : m.containsMouse ? Theme.alpha(Theme.fg, Theme.hoverOpacity) : "transparent"
                    Behavior on radius {
                        NumberAnimation {
                            duration: Theme.durFastSpatial
                            easing.type: Easing.BezierSpline
                            easing.bezierCurve: Theme.curveFastSpatial
                        }
                    }
                    Behavior on color { ColorAnimation { duration: Theme.durEffects } }

                    Item {
                        id: iconBox
                        x: 10
                        width: 34; height: 34
                        anchors.verticalCenter: parent.verticalCenter
                        Image {
                            id: appIcon
                            anchors.fill: parent
                            sourceSize: Qt.size(68, 68)
                            asynchronous: true
                            source: entry.modelData.icon ? "image://appicon/" + encodeURIComponent(entry.modelData.icon) : ""
                            visible: status === Image.Ready && implicitWidth > 1
                        }
                        Rectangle {
                            visible: !appIcon.visible
                            anchors.fill: parent
                            radius: 12
                            color: Theme.primaryContainer
                            Text {
                                anchors.centerIn: parent
                                text: Icons.fileApp
                                font.family: Theme.iconFont
                                font.pixelSize: 18
                                color: Theme.primaryContainerText
                            }
                        }
                    }
                    Text {
                        anchors.left: iconBox.right
                        anchors.leftMargin: 14
                        anchors.right: badge.left
                        anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: entry.modelData.name || ""
                        elide: Text.ElideRight
                        font.family: Theme.font
                        font.pixelSize: Theme.textMd
                        color: entry.sel ? Theme.secondaryContainerText : Theme.textColor
                    }
                    Rectangle {
                        id: badge
                        visible: !!entry.modelData.isDefault
                        anchors.right: parent.right
                        anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        width: visible ? dl.implicitWidth + 16 : 0
                        height: 22
                        radius: 11
                        color: Theme.tertiaryContainer
                        Text {
                            id: dl
                            anchors.centerIn: parent
                            text: "Default"
                            font.family: Theme.font
                            font.pixelSize: 11
                            color: Theme.cyan
                        }
                    }
                    MouseArea {
                        id: m
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.selectedId = entry.modelData.id
                        onDoubleClicked: root.run(entry.modelData.id)
                    }
                }
            }
        }

        Item {
            id: footer
            anchors.bottom: parent.bottom
            width: parent.width
            height: 40

            Row {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.makeDefault ? Icons.checkOn : Icons.checkOff
                    font.family: Theme.iconFont
                    font.pixelSize: 20
                    color: root.makeDefault ? Theme.primary : Theme.outline
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, footer.width - openBtn.width - cancelBtn.width - 70)
                    elide: Text.ElideRight
                    text: "Always use for " + (root.info.name || "this type")
                    font.family: Theme.font
                    font.pixelSize: Theme.textSm
                    color: Theme.textColor
                }
                MouseArea {
                    width: 1; height: 1 // placeholder so Row spacing stays even
                }
            }
            MouseArea {
                x: 0
                width: footer.width - openBtn.width - cancelBtn.width - 24
                height: parent.height
                cursorShape: Qt.PointingHandCursor
                onClicked: root.makeDefault = !root.makeDefault
            }
            M3Button {
                id: cancelBtn
                anchors.right: openBtn.left
                anchors.rightMargin: 4
                style: "text"
                text: "Cancel"
                onClicked: root.close()
            }
            M3Button {
                id: openBtn
                anchors.right: parent.right
                style: "filled"
                text: "Open"
                enabled: root.selectedId.length > 0
                onClicked: root.run(root.selectedId)
            }
        }
    }
}
