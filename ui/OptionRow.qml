import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// 悬停说明的载体：全部去重选项统一走它，保证「每个选项鼠标放上去都有说明」
// 是结构性保证而不是逐处自觉。内部 HoverHandler 铺满整行，行内任一子项都触发。
Item {
    id: root
    property string help: ""
    property string label: ""
    default property alias content: holder.data

    implicitHeight: Math.max(28, holder.implicitHeight)
    implicitWidth: holder.implicitWidth

    HoverHandler {
        id: hover
        enabled: root.help !== ""
    }

    ToolTip {
        text: root.help
        visible: hover.hovered && root.help !== ""
        delay: 600
    }

    RowLayout {
        id: holder
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
    }
}
