import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    visible: true
    width: 800
    height: 600
    title: qsTr("WifiTools")

    ColumnLayout {
        anchors.centerIn: parent

        Label {
            text: qsTr("WifiTools")
            font.pixelSize: 32
            font.bold: true
            Layout.alignment: Qt.AlignHCenter
        }

        Label {
            text: qsTr("Qt 6 + C++23 + QML")
            font.pixelSize: 16
            color: "#888"
            Layout.alignment: Qt.AlignHCenter
        }
    }
}
