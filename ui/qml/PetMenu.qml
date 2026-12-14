import QtQuick 2.15
import QtQuick.Controls 2.15

// 宠物右键菜单（需求单 3.1/3.2；T-213 精简）。
// 菜单项只调用 petEngine / conversation 的 Q_INVOKABLE 方法，具体行为在 C++ 实现。
//
// T-213 变更（用户 2026-12-10）：
//   - 去掉"切换大小"：设置页已有尺寸选项，右键菜单不必重复
//   - 新增"打开对话"：单击宠物不再弹对话卡片（太容易误触），改由右键菜单打开
Menu {
    id: petMenu
    objectName: "petMenu"


    MenuItem {
        objectName: "menuOpenChat"
        text: "打开对话"
        onTriggered: if (conversation) conversation.openPanel()
    }
    // T-277 / REQ-277 / D-58：功能手册的入口。
    // 用户原话："支持查询什么你可以在右键菜单中增加一个查看功能的入口"。
    // 放在"打开设置"之前是刻意的：手册是"这软件能干什么"，设置是"怎么调我喜欢的"，
    // 新用户先看到的应该是前者。
    MenuItem {
        objectName: "menuOpenFeatures"
        text: "查看功能"
        onTriggered: if (petEngine) petEngine.openFeatures()
    }
    MenuItem {
        objectName: "menuOpenSettings"
        text: "打开设置"
        onTriggered: if (petEngine) petEngine.openSettings()
    }
    MenuSeparator {}
    MenuItem {
        objectName: "menuQuit"
        text: "退出灵宠"
        onTriggered: if (petEngine) petEngine.requestQuit()
    }
}
