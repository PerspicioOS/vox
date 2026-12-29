// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
import QtQuick
import Vox
import Perspicio.UI

// Uma aba: a sessão (processo + estado) e a área do terminal. Criada e destruída pela janela;
// destruir a aba encerra o processo dela, sem afetar as outras.
Item {
    id: tab

    property alias session: session
    property alias view: view
    property real zoom: 0                       // passos de Ctrl+/Ctrl− nesta janela
    readonly property string title: session.title

    signal contextMenuRequested(real x, real y)
    signal pasteNeedsConfirmation(string text, int lines, bool hadControlChars)
    signal linkActivated(string target, string text, bool fromProgram)
    signal dropRejected(int count)

    TerminalSession {
        id: session
        shell: Settings.shell
        scrollbackLimit: Settings.scrollbackLines
        notifyAfterSeconds: Settings.notifyAfterSeconds
    }

    TerminalView {
        id: view
        anchors.fill: parent
        session: session
        horizontalPadding: 14
        verticalPadding: 8
        fontFamily: Settings.fontFamily
        fontPointSize: Math.max(6, Settings.fontSize + tab.zoom)
        colorScheme: Settings.colorScheme
        darkTheme: Theme.dark
        cursorStyle: Settings.cursorShape
        cursorBlink: Settings.cursorBlink && !Theme.reduceMotion
        confirmPaste: Settings.confirmPaste
        windowsClipboardKeys: Settings.windowsClipboardKeys
        openLinks: Settings.openLinks
        selectionColor: Theme.selected
        highlightColor: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.6)

        Accessible.role: Accessible.EditableText
        Accessible.name: qsTr("Terminal")
        Accessible.description: session.title

        onContextMenuRequested: (x, y) => tab.contextMenuRequested(x, y)
        onPasteNeedsConfirmation: (text, lines, ctrl) => tab.pasteNeedsConfirmation(text, lines, ctrl)
        onLinkActivated: (target, text, fromProgram) => tab.linkActivated(target, text, fromProgram)
        onDropRejected: count => tab.dropRejected(count)
    }

    // Indicador de rolagem do histórico: fino e discreto; aparece ao rolar ou com o mouse por perto
    Item {
        id: scrollArea
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.topMargin: 4
        anchors.bottomMargin: 10
        width: 14
        visible: view.maxScrollOffset > 0

        readonly property int total: view.maxScrollOffset + view.rows
        readonly property real thumbHeight: Math.max(28, height * view.rows / Math.max(1, total))
        property bool recentlyScrolled: false

        Connections {
            target: view
            function onScrollChanged() {
                scrollArea.recentlyScrolled = true
                hideTimer.restart()
            }
        }
        Timer { id: hideTimer; interval: 1200; onTriggered: scrollArea.recentlyScrolled = false }

        HoverHandler { id: barHover }

        Rectangle {
            id: thumb
            anchors.right: parent.right
            anchors.rightMargin: 3
            width: barHover.hovered || drag.active ? 8 : 4
            radius: width / 2
            height: scrollArea.thumbHeight
            y: (scrollArea.height - height) * (1 - view.scrollOffset / Math.max(1, view.maxScrollOffset))
            color: Theme.subtext
            opacity: (barHover.hovered || drag.active) ? 0.8
                     : (scrollArea.recentlyScrolled || view.scrollOffset > 0) ? 0.5 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.durationFade } }
            Behavior on width { NumberAnimation { duration: Theme.durationPress } }
        }

        DragHandler {
            id: drag
            target: null
            property real startOffset: 0
            onActiveChanged: if (active) startOffset = view.scrollOffset
            onTranslationChanged: {
                const range = scrollArea.height - scrollArea.thumbHeight
                if (range <= 0) return
                view.scrollOffset = Math.round(startOffset - translation.y / range * view.maxScrollOffset)
            }
        }
    }
}
