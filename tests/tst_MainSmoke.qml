import QtQuick
import QtTest
import WifiTools

Item {
    id: root
    width: 1024
    height: 700

    function findByName(obj, name) {
        if (!obj) return null
        if (obj.objectName === name) return obj
        let kids = obj.data !== undefined ? obj.data : obj.children
        if (kids) {
            for (let i = 0; i < kids.length; i++) {
                let found = findByName(kids[i], name)
                if (found) return found
            }
        }
        return null
    }

    // 在菜单栏里找 objectName 为 name 的菜单动作。
    // 两个 Qt 侧的事实决定了只能这么找（都实测踩过）：
    //   1. MenuBar.data 里**没有**那些 Menu 子项 —— 只有 menuBar.menus 才列得全；
    //      通用 findByName 的 data 递归到菜单栏就断了。
    //   2. Menu 的默认属性是 contentData（不是 data，也不是 children），
    //      而 QObject.actions() 在 QML 里不可见（写了会 Type error）。
    // 另外 Menu 也可能把声明的 Action 包成 MenuItem，只经 .action 暴露，两种都认。
    function findAction(obj, name) {
        if (!obj) return null
        if (obj.objectName === name) return obj
        if (obj.action && obj.action.objectName === name) return obj.action
        const kids = obj.contentData !== undefined ? obj.contentData
                    : (obj.data !== undefined ? obj.data : obj.children)
        if (kids) {
            for (let i = 0; i < kids.length; i++) {
                const found = findAction(kids[i], name)
                if (found) return found
            }
        }
        return null
    }

    function findChangelogAction(menuBar) {
        for (let i = 0; i < menuBar.menus.length; i++) {
            const found = findAction(menuBar.menus[i], "changelogMenuAction")
            if (found) return found
        }
        return null
    }

    TestCase {
        name: "MainSmokeTests"
        when: windowShown

        function test_mainWindowLoadsWithTabBar() {
            let comp = Qt.createComponent("qrc:/qt/qml/WifiTools/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")

            let bar = null
            for (let i = 0; i < win.contentItem.data.length; i++) {
                bar = findByName(win.contentItem.data[i], "leftTabBar")
                if (bar) break
            }
            verify(!!bar, "TabBar exists")
            verify(bar.count === 5, "TabBar has 5 tabs")
            verify(bar.implicitHeight <= 34, "TabBar low height (implicitHeight=" + bar.implicitHeight + ")")
            verify(bar.topPadding === 1 && bar.bottomPadding === 1,
                   "Tab buttons have 1px gap top/bottom (topPadding=" + bar.topPadding + ", bottomPadding=" + bar.bottomPadding + ")")
            verify(bar.contentData.length >= 5, "Tab buttons created")
            let btn = bar.contentData[0]
            verify(!!btn, "First tab exists")
            verify(btn.checked, "First tab selected initially")
            verify(!!btn.contentItem, "Tab has custom contentItem (modern style)")
            win.destroy()
        }

        function test_ranApCardButtonsNarrow() {
            let comp = Qt.createComponent("qrc:/qt/qml/WifiTools/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")
            const names = [
                "ranListCardRefresh", "ranListCardClear",
                "crackedListCardRefresh", "crackedListCardClear"
            ]
            for (const n of names) {
                let b = null
                for (let i = 0; i < win.contentItem.data.length; i++) {
                    b = findByName(win.contentItem.data[i], n)
                    if (b) break
                }
                verify(!!b, "Button " + n + " exists")
                verify(b.implicitWidth <= 52, "Button " + n + " is narrow (implicitWidth=" + b.implicitWidth + ")")
            }
            win.destroy()
        }

        function test_windowTitleEndsWithVersion() {
            let comp = Qt.createComponent("qrc:/qt/qml/WifiTools/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")
            // 版本号来自 CMake 的 project(VERSION)（tests/main.cpp 同样注入），
            // 正则只校验"以 vX.Y.Z 结尾"，不写死完整标题文案
            verify(/\sv\d+\.\d+\.\d+$/.test(win.title),
                   "窗口标题以版本号结尾（title=" + win.title + "）")
            verify(win.title.indexOf(Qt.application.version) >= 0,
                   "窗口标题包含 Qt.application.version（" + Qt.application.version + "）")
            win.destroy()
        }

        function test_helpMenuOpensChangelogDialog() {
            let comp = Qt.createComponent("qrc:/qt/qml/WifiTools/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")

            const dlg = findByName(win, "changelogDialog")
            verify(!!dlg, "更新日志对话框存在")
            verify(dlg.title.indexOf(Qt.application.version) >= 0,
                   "对话框标题含版本号（title=" + dlg.title + "）")

            const action = findChangelogAction(win.menuBar)
            verify(!!action, "帮助菜单含「更新日志」菜单项")
            action.trigger()
            tryVerify(function() { return dlg.opened }, 3000, "点击「更新日志」后对话框打开")
            dlg.close()
            win.destroy()
        }

        function test_changelogRendersBundledMarkdown() {
            let comp = Qt.createComponent("qrc:/qt/qml/WifiTools/Main.qml")
            verify(comp.status === Component.Ready, "Main.qml compiles: " + comp.errorString())
            let win = comp.createObject()
            verify(!!win, "Main window instantiates")
            // Dialog 的 contentItem 是**懒创建**的：未打开时根本不存在，
            // 必须先 open() 再去找正文
            const dlg = findByName(win, "changelogDialog")
            dlg.open()
            let txt = null
            tryVerify(function() {
                return (txt = findByName(win, "changelogText")) != null
            }, 3000, "更新日志正文 Text 存在")
            compare(txt.textFormat, Text.MarkdownText, "按 Markdown 渲染")
            // 资源没打进包时 AppInfo 会给出"无法读取更新日志"提示，必须区分开
            verify(txt.text.indexOf("无法读取更新日志") < 0,
                   "更新日志资源读取成功（:/CHANGELOG.md 已在包内）")
            verify(txt.text.length > 0, "更新日志正文非空")
            verify(txt.text.indexOf(Qt.application.version) >= 0,
                   "更新日志正文含当前版本号")
            // 文档自身的一级标题由对话框头部承担，正文里不该再重复一遍
            verify(!/^# /.test(txt.text.trim()),
                   "正文已裁掉文档的一级标题（开头=" + txt.text.substring(0, 24) + "…）")
            dlg.close()
            win.destroy()
        }
    }
}