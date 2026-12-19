// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Perspicio.UI

// Abas do Vox, dentro da barra de título (só aparecem com duas abas ou mais).
// Componente do Vox feito só com tokens do Theme: altura de botão de barra (34), raio de item (10),
// atual = Theme.selected, mouse por cima = Theme.hover. Arrastar uma aba muda a ordem.
Item {
    id: strip

    property var tabs: []                       // itens TerminalTab
    property int currentIndex: 0
    signal activated(int index)
    signal closeRequested(int index)
    signal menuRequested(int index, real x, real y)
    signal moved(int from, int to)

    readonly property real tabWidth: tabs.length > 0
        ? Math.max(90, Math.min(220, (width - (tabs.length - 1) * 4) / tabs.length)) : 0

    implicitHeight: Theme.toolbarButtonSize
    clip: true

    Row {
        id: row
        spacing: 4
        height: parent.height

        Repeater {
            model: strip.tabs
            delegate: Rectangle {
                id: tabButton
                required property var modelData
                required property int index
                readonly property bool current: tabButton.index === strip.currentIndex

                width: strip.tabWidth
                height: Theme.toolbarButtonSize
                radius: Theme.itemRadius
                color: current ? Theme.selected
                               : (tabHover.hovered ? Theme.hover : "transparent")
                z: tabMouse.dragging ? 2 : 0

                activeFocusOnTab: true
                Accessible.role: Accessible.PageTab
                Accessible.name: tabButton.modelData ? tabButton.modelData.title : ""
                Accessible.selected: current
                Accessible.onPressAction: strip.activated(tabButton.index)
                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Space || event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                        strip.activated(tabButton.index)
                        event.accepted = true
                    }
                }

                Text {
                    anchors.left: parent.left
                    anchors.right: closeButton.left
                    anchors.leftMargin: 12
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    text: tabButton.modelData ? tabButton.modelData.title : ""
                    color: Theme.text
                    opacity: tabButton.current ? 1.0 : Theme.opacityControlIdle
                    font.pixelSize: Theme.fontSmall
                    elide: Text.ElideMiddle
                }

                // Fechar: visível na aba atual e com o mouse por cima
                Rectangle {
                    id: closeButton
                    anchors.right: parent.right
                    anchors.rightMargin: 6
                    anchors.verticalCenter: parent.verticalCenter
                    width: 22
                    height: 22
                    radius: Theme.menuItemRadius
                    color: closeHover.hovered ? Theme.hover : "transparent"
                    opacity: tabButton.current || tabHover.hovered ? 1 : 0
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Fechar aba")
                    Text {
                        anchors.centerIn: parent
                        text: "×"
                        color: Theme.text
                        font.pixelSize: Theme.fontLarge
                    }
                    HoverHandler { id: closeHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: strip.closeRequested(tabButton.index) }
                }

                HoverHandler { id: tabHover }

                // Clique ativa, clique duplo renomeia, botão do meio fecha, botão direito abre o
                // menu da aba; arrastar na horizontal muda a ordem. Um MouseArea só, que segura o
                // mouse (preventStealing) para a barra de título não mover a janela no lugar.
                MouseArea {
                    id: tabMouse
                    anchors.fill: parent
                    anchors.rightMargin: closeButton.opacity > 0 ? 30 : 0
                    acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
                    preventStealing: true
                    property real pressX: 0
                    property bool dragging: false

                    onPressed: mouse => {
                        pressX = mouse.x
                        dragging = false
                        if (mouse.button === Qt.LeftButton)
                            strip.activated(tabButton.index)
                    }
                    onPositionChanged: mouse => {
                        if (!(mouse.buttons & Qt.LeftButton))
                            return
                        const dx = mouse.x - pressX
                        if (!dragging && Math.abs(dx) > 8)
                            dragging = true
                        if (dragging)
                            tabButton.transform[0].x = dx
                    }
                    onReleased: mouse => {
                        if (dragging) {
                            const step = strip.tabWidth + 4
                            const shift = Math.round(tabButton.transform[0].x / step)
                            const to = Math.max(0, Math.min(strip.tabs.length - 1, tabButton.index + shift))
                            tabButton.transform[0].x = 0
                            dragging = false
                            if (to !== tabButton.index)
                                strip.moved(tabButton.index, to)
                            return
                        }
                        if (mouse.button === Qt.MiddleButton) {
                            strip.closeRequested(tabButton.index)
                        } else if (mouse.button === Qt.RightButton) {
                            const p = tabButton.mapToItem(strip, mouse.x, mouse.y)
                            strip.menuRequested(tabButton.index, p.x, p.y)
                        }
                    }
                    onDoubleClicked: mouse => {
                        if (mouse.button === Qt.LeftButton)
                            strip.menuRequested(tabButton.index, -1, -1)      // renomear
                    }
                }
                transform: [ Translate { x: 0 } ]
            }
        }
    }
}
