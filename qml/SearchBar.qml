// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
import QtQuick
import QtQuick.Layouts
import Perspicio.UI

// Pesquisa no terminal (Ctrl+Shift+F): painel flutuante em pílula no canto da área do terminal.
// Enter procura para cima (linhas mais antigas), Shift+Enter para baixo, Esc fecha.
GlassPanel {
    id: bar

    property var view: null                     // TerminalView da aba atual
    property bool shown: false
    signal closed()

    function open() {
        shown = true
        field.forceActiveFocus()
        field.selectAll()
        if (view && field.text !== "")
            view.searchText = field.text
    }
    function close() {
        shown = false
        if (view)
            view.searchText = ""
        closed()
    }

    implicitWidth: layout.implicitWidth + 16
    implicitHeight: Theme.toolbarButtonSize + 12
    radius: height / 2
    visible: opacity > 0
    opacity: shown ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Theme.durationFade } }

    // Trocar de aba com a pesquisa aberta: procura na nova aba
    onViewChanged: if (shown && view) view.searchText = field.text

    RowLayout {
        id: layout
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.leftMargin: 8
        spacing: Theme.toolbarSpacing

        SearchField {
            id: field
            Layout.preferredWidth: Theme.searchWidth + 40
            placeholderText: qsTr("Localizar no terminal")
            onTextChanged: if (bar.view) bar.view.searchText = text
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Escape) {
                    bar.close()
                    event.accepted = true
                } else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
                    if (bar.view) bar.view.findNext(!(event.modifiers & Qt.ShiftModifier))
                    event.accepted = true
                }
            }
        }
        Text {
            visible: field.text !== "" && bar.view && !bar.view.searchFound
            text: qsTr("Nada encontrado")
            color: Theme.subtext
            font.pixelSize: Theme.fontSmall
        }
        ToolbarButton {
            glyph: "↑"
            accessibleName: qsTr("Ocorrência anterior")
            enabled: field.text !== ""
            onClicked: if (bar.view) bar.view.findNext(true)
        }
        ToolbarButton {
            glyph: "↓"
            accessibleName: qsTr("Próxima ocorrência")
            enabled: field.text !== ""
            onClicked: if (bar.view) bar.view.findNext(false)
        }
        ToolbarButton {
            glyph: "×"
            accessibleName: qsTr("Fechar pesquisa")
            onClicked: bar.close()
        }
    }
}
