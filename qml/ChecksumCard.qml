import QtQuick
import Kansio

// Details pane: a file's checksum, and checking it against one you paste in (or one
// published next to the file, like SHA256SUMS or file.iso.sha256).
Rectangle {
    id: root

    property string path

    width: parent ? parent.width : 0
    height: col.implicitHeight + 24
    radius: Theme.radiusLg
    color: Theme.surfaceContainer

    readonly property string expected: compare.text.replace(/\s+/g, "").toLowerCase()
    readonly property bool hasExpected: /^[0-9a-f]{32,128}$/.test(expected) && ck.algorithmForLength(expected.length) !== ""
    readonly property int verdict: !hasExpected || ck.result === "" ? 0 : (ck.result === expected ? 1 : -1)
    property string publishedFrom: ""

    Checksum { id: ck }

    onPathChanged: {
        ck.path = path   // set here (not bound) so it's in place before a check below starts
        compare.text = ""
        publishedFrom = ""
        const pub = ck.published(path)
        if (pub.hash) {
            publishedFrom = pub.source
            ck.algorithm = pub.algorithm
            compare.text = pub.hash
            compare.cursorPosition = 0   // show the start of the hash, not the end
        }
    }
    // A pasted checksum picks its algorithm by length and starts working it out.
    onExpectedChanged: {
        // Work it out here rather than reading hasExpected, which may not have updated yet.
        const e = expected
        if (!/^[0-9a-f]{32,128}$/.test(e)) return
        const a = ck.algorithmForLength(e.length)
        if (a === "") return
        if (ck.algorithm !== a) ck.algorithm = a
        if (!ck.running && ck.result === "") ck.start()
    }

    Column {
        id: col
        x: 14
        y: 12
        width: parent.width - 28
        spacing: 10

        Text {
            text: "CHECKSUM"
            font.family: Theme.font
            font.pixelSize: 10
            font.weight: Font.DemiBold
            font.letterSpacing: 0.6
            color: Theme.primary
        }

        Flow {
            width: parent.width
            spacing: 4
            Repeater {
                model: ["SHA-256", "SHA-512", "SHA-1", "MD5"]
                delegate: Rectangle {
                    required property string modelData
                    readonly property bool on: ck.algorithm === modelData
                    width: algoText.implicitWidth + 22
                    height: 28
                    radius: on ? 14 : Theme.radiusSm
                    color: on ? Theme.secondaryContainer : algoMouse.containsMouse ? Theme.surfaceContainerHighest : Theme.surfaceContainerHigh
                    Text {
                        id: algoText
                        anchors.centerIn: parent
                        text: modelData
                        font.family: Theme.font
                        font.pixelSize: 11
                        color: parent.on ? Theme.secondaryContainerText : Theme.textColor
                    }
                    MouseArea {
                        id: algoMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: { ck.algorithm = modelData; if (root.hasExpected || ck.result === "") ck.start() }
                    }
                }
            }
        }

        // The result, or how far along it is, or a button to start
        Item {
            width: parent.width
            height: ck.result !== "" ? hashText.implicitHeight + 4 : 32
            Text {
                id: hashText
                visible: ck.result !== ""
                width: parent.width - 36
                wrapMode: Text.WrapAnywhere
                text: ck.result
                font.family: Theme.monoFont
                font.pixelSize: 11
                color: root.verdict === 1 ? Theme.green : root.verdict === -1 ? Theme.red : Theme.textColor
            }
            IconButton {
                visible: ck.result !== ""
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.topMargin: -4
                size: 30
                iconSize: 16
                icon: Icons.copy
                tip: "Copy"
                onClicked: Fs.copyText(ck.result)
            }
            Column {
                visible: ck.running
                width: parent.width
                spacing: 6
                anchors.verticalCenter: parent.verticalCenter
                Rectangle {
                    width: parent.width
                    height: 6
                    radius: 3
                    color: Theme.surfaceContainerHighest
                    Rectangle {
                        width: Math.max(height, parent.width * ck.progress)
                        height: parent.height
                        radius: 3
                        color: Theme.primary
                    }
                }
                Text {
                    text: "Working it out… " + Math.round(ck.progress * 100) + "%"
                    font.family: Theme.font
                    font.pixelSize: 11
                    color: Theme.textVariant
                }
            }
            M3Button {
                visible: !ck.running && ck.result === ""
                style: "tonal"
                height: 32
                text: ck.error ? "Try again" : "Calculate " + ck.algorithm
                onClicked: ck.start()
            }
        }
        Text {
            visible: ck.error !== ""
            width: parent.width
            wrapMode: Text.Wrap
            text: ck.error
            font.family: Theme.font
            font.pixelSize: 11
            color: Theme.red
        }

        // Compare
        Rectangle {
            width: parent.width
            height: 36
            radius: 18
            color: Theme.surfaceContainerHigh
            border.width: compare.activeFocus ? 2 : 0
            border.color: Theme.primary
            TextInput {
                id: compare
                anchors.left: parent.left
                anchors.leftMargin: 14
                anchors.right: parent.right
                anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                clip: true
                font.family: Theme.monoFont
                font.pixelSize: 11
                color: Theme.textColor
                selectByMouse: true
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: !compare.text && !compare.activeFocus
                    text: "Paste a checksum to compare"
                    font.family: Theme.font
                    font.pixelSize: 11
                    color: Theme.outline
                }
            }
        }
        Row {
            visible: root.hasExpected || root.publishedFrom !== ""
            spacing: 6
            Text {
                anchors.verticalCenter: parent.verticalCenter
                visible: root.verdict !== 0
                text: root.verdict === 1 ? Icons.check : Icons.close
                font.family: Theme.iconFont
                font.pixelSize: 14
                color: root.verdict === 1 ? Theme.green : Theme.red
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: root.verdict === 1 ? "Matches" + (root.publishedFrom ? " " + root.publishedFrom : "")
                    : root.verdict === -1 ? "Doesn't match" + (root.publishedFrom ? " " + root.publishedFrom : "") + ": the file may be damaged or different"
                    : root.publishedFrom ? "Checking against " + root.publishedFrom + "…"
                    : "Checking…"
                font.family: Theme.font
                font.pixelSize: 11
                color: root.verdict === 1 ? Theme.green : root.verdict === -1 ? Theme.red : Theme.textVariant
                wrapMode: Text.Wrap
                width: col.width - 24
            }
        }
    }
}
