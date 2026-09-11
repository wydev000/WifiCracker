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
    }
}