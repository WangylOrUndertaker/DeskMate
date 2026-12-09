import QtQuick 2.15
import QtQuick.Controls 2.15

// 宠物右键菜单（需求单 3.1/3.2）。
// 菜单项只调用 petEngine 的 Q_INVOKABLE 方法，具体行为在 C++ 实现。
Menu {
    id: petMenu


    MenuItem {
        text: "打开设置"
        onTriggered: if (petEngine) petEngine.openSettings()
    }
    MenuItem {
        text: "切换大小"
        onTriggered: if (petEngine) petEngine.cyclePetSize()
    }
    MenuItem {
        text: "勿扰模式（鼠标穿透）"
        checkable: true
        onTriggered: if (petEngine) petEngine.setClickThrough(checked)
    }
    MenuSeparator {}
    MenuItem {
        text: "退出灵宠"
        onTriggered: if (petEngine) petEngine.requestQuit()
    }
}
