import QtQuick 2.0

/* SensusICCOA - the centre screen of the ICCOA CarLink receiver.
 *
 * This is the first screen: what the app knows so far. The picture of the phone comes
 * later, drawn over the whole window (see the host's paint), so this page is only the
 * panel that is shown while there is no phone and while it is being asked. Nothing here
 * is private: no name, no address. */
Item {
    id: root
    width: 768; height: 1024

    // what the host tells this page (read-only)
    property string version: "0.1.0"
    property string state: "Starting"
    property string detail: ""
    property string phoneName: ""
    property int step: 0
    property int steps: 8
    property int pictures: 0
    property int soundKind: 0
    property int run: 1
    property int full: 0

    // the host listens to this
    signal wantsFullScreen()

    Rectangle {
        id: page
        anchors.fill: parent
        color: "#0f1420"

        // the tile look: a rounded panel in the middle
        Rectangle {
            id: card
            width: parent.width - 96
            height: 420
            radius: 28
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            color: "#161a2e"
            border.width: 2
            border.color: "#2a3350"

            Rectangle {
                id: badge
                width: 96; height: 96; radius: 26
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                anchors.topMargin: 36
                color: "#27e0b4"
                Text {
                    anchors.centerIn: parent
                    text: "ICCOA"
                    color: "#0f1420"
                    font.pixelSize: 24
                    font.bold: true
                }
            }

            Text {
                id: title
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: badge.bottom
                anchors.topMargin: 28
                text: "SensusICCOA"
                color: "#e8f4ff"
                font.pixelSize: 46
                font.bold: true
            }
            Text {
                id: ver
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: title.bottom
                anchors.topMargin: 4
                text: "ICCOA CarLink receiver for Volvo Sensus IHU 3.2  ·  v" + root.version
                color: "#7d8aa8"
                font.pixelSize: 20
            }

            Rectangle {
                id: divider
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: ver.bottom
                anchors.topMargin: 26
                width: parent.width - 120
                height: 1
                color: "#2a3350"
            }

            Text {
                id: stateText
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: divider.bottom
                anchors.topMargin: 28
                text: root.state
                color: "#e8f4ff"
                font.pixelSize: 32
                font.bold: true
            }
            Text {
                id: detailText
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: stateText.bottom
                anchors.topMargin: 12
                width: parent.width - 80
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: root.detail
                color: "#7d8aa8"
                font.pixelSize: 22
            }

            // how far along the connection is
            Row {
                id: dots
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: detailText.bottom
                anchors.topMargin: 26
                spacing: 10
                Repeater {
                    model: root.steps
                    Rectangle {
                        width: 12; height: 12; radius: 6
                        color: index < root.step ? "#27e0b4" : "#2a3350"
                    }
                }
            }
        }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 34
            text: root.phoneName !== "" ? root.phoneName : "No phone yet"
            color: "#5b6a8c"
            font.pixelSize: 22
        }
    }
}
