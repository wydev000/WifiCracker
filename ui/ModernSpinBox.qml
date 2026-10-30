import QtQuick
import QtQuick.Controls

/**
 * ModernSpinBox — 无边框现代数字微调框
 * 与输入框/下拉框同款圆角半透明填充，右侧上下双箭头，无描边。
 * 直接可键入，用于替代"档位下拉框"这种既难穷举、又会随机器变化的选项集合。
 *
 * ⚠️ 踩坑：SpinBox **没有** color / selectionColor / selectedTextColor / indicator
 * （那是 TextField / ComboBox 的属性，赋到不存在的属性是**硬编译错误**，整个类型
 * 会变成 "Type ModernSpinBox unavailable"，一挂就 20 个测试全红）。
 * Qt 6.11 也没有 TextField.onTextColor 这类 attached property（实测 DLL 里没有）。
 * 唯一能给数字上色的办法是**自己覆写 contentItem**（模板里它就是 TextInput），
 * 下面照抄 QtQuick/Controls/Basic/SpinBox.qml 的结构，只把 palette.* 换成主题色。
 * 箭头则分别覆写 up.indicator / down.indicator。
 */
SpinBox {
    id: control
    required property var themeManager

    implicitHeight: 26
    leftPadding: 10
    rightPadding: 26
    font.pixelSize: control.themeManager.fontSize(13)
    editable: true

    contentItem: TextInput {
        z: 2
        text: control.displayText
        clip: width < implicitWidth

        font: control.font
        color: control.enabled ? control.themeManager.textPrimary
                               : control.themeManager.textDisabled
        selectionColor: control.themeManager.accent
        selectedTextColor: "#FFFFFF"
        horizontalAlignment: Qt.AlignLeft
        verticalAlignment: Qt.AlignVCenter

        readOnly: !control.editable
        validator: control.validator
        inputMethodHints: Qt.ImhDigitsOnly

        onTextEdited: {
            let val = control.valueFromText(text, control.locale)
            if (!isNaN(val) && val >= control.from && val <= control.to) {
                control.value = val
                control.valueModified()
            }
        }
        onEditingFinished: {
            let val = control.valueFromText(text, control.locale)
            if (!isNaN(val)) {
                control.value = Math.max(control.from, Math.min(control.to, val))
                control.valueModified()
            }
            text = control.displayText
        }
    }

    background: Rectangle {
        radius: control.themeManager.radiusSmall
        color: {
            if (!control.enabled) return "transparent"
            if (control.activeFocus)
                return Qt.rgba(control.themeManager.accent.r, control.themeManager.accent.g,
                               control.themeManager.accent.b,
                               control.themeManager.isDark ? 0.22 : 0.10)
            return control.hovered ? control.themeManager.fieldHover
                                   : control.themeManager.fieldFill
        }
    }

    /// 上下箭头：与 ModernCombo 的 chevron 同一套几何（两根**短**条 0.62w，
    /// 第二根横向错开 0.38w，两条的**端点**相交成一个顶点）。
    /// ⚠️ 别写成"两根整宽条各旋转 ±45°"——那样两条会在中心交叉成 ✕ 而不是箭头。
    /// 上箭头直接用 rotation: 180 翻转向下的版本，比分别算两套坐标可靠。
    /// y: 2.2 是把图形（实际绘制范围约 −1.7…3.3）挪到 6 高的框里居中。
    component Chevron: Item {
        property color glyphColor: control.themeManager.textSecondary
        property bool pointingUp: true
        implicitWidth: 8
        implicitHeight: 6
        rotation: pointingUp ? 180 : 0

        Rectangle {
            width: parent.width * 0.62
            height: 1.6
            x: 0
            y: 2.2
            radius: 0.8
            transformOrigin: Item.Center
            rotation: 45
            color: parent.glyphColor
        }
        Rectangle {
            width: parent.width * 0.62
            height: 1.6
            x: parent.width * 0.38
            y: 2.2
            radius: 0.8
            transformOrigin: Item.Center
            rotation: -45
            color: parent.glyphColor
        }
    }

    up.indicator: Item {
        x: control.width - width - 6
        y: control.topPadding + 1
        width: 12
        height: (control.availableHeight - 2) / 2
        opacity: control.enabled ? 0.75 : 0.3

        Chevron {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            pointingUp: true
        }
    }

    down.indicator: Item {
        x: control.width - width - 6
        y: control.height - height - control.bottomPadding - 1
        width: 12
        height: (control.availableHeight - 2) / 2
        opacity: control.enabled ? 0.75 : 0.3

        Chevron {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            pointingUp: false
        }
    }
}
