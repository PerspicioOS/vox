// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Vox
import Perspicio.UI

// Janela do Vox: barra superior compacta (título ou abas, nova aba, menu, botões de janela) e a
// área do terminal ocupando o resto. Sem barras laterais, sem mensagens de boas-vindas.
GlassWindow {
    id: win

    // Definidas por quem cria a janela (linha de comando ou "Nova janela")
    property string initialDirectory: ""
    property var initialCommand: []
    property string initialTitle: ""
    property bool holdOnExit: false

    property var tabs: []
    property int currentIndex: 0
    readonly property var currentTab: tabs.length > 0 ? tabs[Math.min(currentIndex, tabs.length - 1)] : null
    property bool forceClose: false
    property real zoom: 0
    readonly property bool modalOpen: confirmDialog.opened || nameDialog.opened || aboutDialog.opened
                                      || pasteDialog.opened || clipboardDialog.opened || linkDialog.opened

    // Esquemas com fundo próprio (Solarized) decidem se a janela é clara ou escura
    readonly property color schemeBg: VoxApp.schemeBackground(Settings.colorScheme, Theme.dark)
    readonly property bool schemeHasBg: schemeBg.a > 0
    readonly property real glassAlpha: Theme.blur && Settings.blur
                                       ? Settings.opacity / 100 : Math.max(0.95, Settings.opacity / 100)

    visible: true
    width: 860
    height: 540
    minimumWidth: 440
    minimumHeight: 260
    title: currentTab ? currentTab.title : "Vox"
    frameColor: schemeHasBg ? Qt.rgba(schemeBg.r, schemeBg.g, schemeBg.b, glassAlpha)
                            : Qt.rgba(Theme.windowBg.r, Theme.windowBg.g, Theme.windowBg.b, glassAlpha)

    // Tema (claro/escuro/sistema) e desfoque valem para todas as janelas
    Binding {
        target: Theme
        property: "scheme"
        value: win.schemeHasBg ? (win.schemeBg.hslLightness < 0.5 ? "dark" : "light") : Settings.theme
    }
    Binding { target: Theme; property: "reduceTransparency"; value: !Settings.blur }

    Component.onCompleted: {
        const dir = initialDirectory !== "" ? initialDirectory
                  : VoxApp.startDirectory(Settings.startDirectory, Settings.customDirectory)
        newTab(dir, initialCommand, initialTitle, holdOnExit)
    }

    // ---------- Abas ----------
    Component { id: tabComponent; TerminalTab {} }

    function newTab(dir, command, title, hold) {
        const tab = tabComponent.createObject(terminalArea, {
            "visible": false,
            "zoom": Qt.binding(() => win.zoom)
        })
        // Configura a sessão antes de dar tamanho à aba: o processo começa quando ela ganha tamanho
        tab.session.initialDirectory = dir || VoxApp.homePath
        if (command && command.length > 0) tab.session.command = command
        if (title) tab.session.customTitle = title
        tab.session.hold = hold === true
        tab.anchors.fill = terminalArea
        tab.session.sessionFinished.connect(() => win.sessionEnded(tab))
        tab.session.bell.connect(() => VoxApp.alertWindow(win))
        tab.session.clipboardWriteRequested.connect(text => win.askClipboard(text))
        tab.contextMenuRequested.connect((x, y) => {
            contextMenu.link = tab.view.linkAt(x, y)
            contextMenu.popup(tab.view, x, y)
        })
        tab.pasteNeedsConfirmation.connect((text, lines, ctrl) => win.askPaste(tab, text, lines, ctrl))
        tab.linkActivated.connect((target, text, fromProgram) => win.openLink(target, text, fromProgram))
        tab.dropRejected.connect(count => toast.show(count === 1
            ? qsTr("Um item não foi colado: o nome tem caracteres de controle.")
            : qsTr("%1 itens não foram colados: os nomes têm caracteres de controle.").arg(count)))
        // Comando demorado terminou com a aba fora de vista (outra aba ou outra janela na frente)
        tab.session.commandFinished.connect((program, seconds, durationText) => {
            if (!(win.active && tab === win.currentTab))
                VoxApp.notifyCommandFinished(win, tab, program, durationText)
        })
        const list = tabs.slice()
        list.push(tab)
        tabs = list
        setCurrent(list.length - 1)
        return tab
    }

    function directoryForNewTab() {
        switch (Settings.newTabDirectory) {
        case "home": return VoxApp.homePath
        case "start": return VoxApp.startDirectory(Settings.startDirectory, Settings.customDirectory)
        default: {
            const d = currentTab ? currentTab.session.currentDirectory : ""
            return VoxApp.isDirectory(d) ? d : VoxApp.homePath
        }
        }
    }

    function setCurrent(index) {
        if (tabs.length === 0) return
        currentIndex = Math.max(0, Math.min(index, tabs.length - 1))
        for (let i = 0; i < tabs.length; ++i)
            tabs[i].visible = i === currentIndex
        focusTerminal()
    }

    function focusTerminal() {
        // Adiado; e nunca rouba o foco de uma janelinha aberta (renomear, confirmar…)
        Qt.callLater(() => { if (currentTab && !win.modalOpen) currentTab.view.forceActiveFocus() })
    }

    function removeTab(tab) {
        const i = tabs.indexOf(tab)
        if (i < 0) return
        const list = tabs.slice()
        list.splice(i, 1)
        tabs = list
        tab.destroy()                       // encerra o processo desta aba
        if (list.length === 0) {
            forceClose = true
            win.close()
            return
        }
        setCurrent(i < currentIndex || currentIndex >= list.length ? currentIndex - 1 : currentIndex)
    }

    function sessionEnded(tab) {
        if (!tab.session.hold)
            removeTab(tab)
    }

    function requestCloseTab(tab) {
        if (!tab) return
        if (Settings.confirmClose && tab.session.hasActiveProcess()) {
            const name = tab.session.foregroundProgram || qsTr("Um programa")
            confirmDialog.mode = "tab"
            confirmDialog.tab = tab
            confirmDialog.openWith(qsTr("Fechar a aba?"),
                qsTr("«%1» ainda está em execução nesta aba. Se fechar, ele será encerrado.").arg(name),
                qsTr("Fechar aba"))
            return
        }
        removeTab(tab)
    }

    function moveTab(from, to) {
        const list = tabs.slice()
        const current = currentTab
        const [t] = list.splice(from, 1)
        list.splice(to, 0, t)
        tabs = list
        setCurrent(list.indexOf(current))
    }

    function startRename(tab) {
        nameDialog.tab = tab
        nameDialog.openWith(qsTr("Renomear aba"), tab.session.title, qsTr("Renomear"), true)
    }

    // ---------- Ações ----------
    function zoomBy(steps) { zoom = Math.max(6 - Settings.fontSize, Math.min(48 - Settings.fontSize, zoom + steps)) }
    function toggleFullScreen() { if (fullScreen) showNormal(); else showFullScreen() }
    function openSearch() { searchBar.open() }
    function copy() { if (currentTab) currentTab.view.copySelection() }
    function paste() { if (currentTab) currentTab.view.paste(false, Settings.confirmPaste) }

    function askPaste(tab, text, lines, hadControlChars) {
        pasteDialog.tab = tab
        pasteDialog.pending = text
        let msg = lines > 1
            ? qsTr("O texto tem %1 linhas. Ao colar, os comandos podem ser executados na hora.").arg(lines)
            : qsTr("O texto termina com uma quebra de linha. Ao colar, o comando pode ser executado na hora.")
        if (hadControlChars)
            msg += "\n" + qsTr("Caracteres de controle ocultos foram encontrados e serão removidos.")
        if (!text.includes("\r"))
            msg = qsTr("O texto tinha caracteres de controle ocultos. Eles serão removidos antes de colar.")
        pasteDialog.openWith(qsTr("Colar no terminal?"), msg, qsTr("Colar"))
    }

    // Ctrl+clique num link. Links criados por um programa podem mostrar um texto e apontar para
    // outro endereço: aí o Vox mostra o endereço real e pergunta.
    function openLink(target, text, fromProgram) {
        if (fromProgram && VoxApp.linkNeedsConfirmation(text, target)) {
            linkDialog.pending = target
            // O texto vem do programa: "<" seguido de um espaço invisível não vira formatação (HTML),
            // que poderia esconder o endereço real
            const shown = (text.length > 60 ? text.substring(0, 60) + "…" : text).trim().replace(/</g, "<\u200b")
            linkDialog.openWith(qsTr("Abrir este endereço?"),
                // Numa passada só: o texto pode conter "%1" ou "%2"
                qsTr("O texto «%1» leva para:\n%2").replace(/%[12]/g,
                    m => m === "%1" ? shown : VoxApp.displayLink(target)),
                qsTr("Abrir"))
            return
        }
        const msg = VoxApp.openLink(target)
        if (msg !== "") toast.show(msg)
    }

    function askClipboard(text) {
        if (Settings.clipboardAccess === "deny") {
            toast.show(qsTr("Um programa tentou copiar para a área de transferência. Bloqueado."))
            return
        }
        clipboardDialog.pending = text
        const preview = text.length > 80 ? text.substring(0, 80) + "…" : text
        clipboardDialog.openWith(qsTr("Permitir que o programa copie?"),
            qsTr("Um programa neste terminal quer colocar este texto na área de transferência:\n«%1»")
                .arg(preview.replace(/\s+/g, " ")),
            qsTr("Permitir"))
    }

    // Fechar a janela: pergunta se houver programas rodando em alguma aba
    onClosing: close => {
        if (!forceClose && Settings.confirmClose) {
            const busy = []
            for (const t of tabs)
                if (t.session.hasActiveProcess())
                    busy.push(t.session.foregroundProgram || "?")
            if (busy.length > 0) {
                close.accepted = false
                confirmDialog.mode = "window"
                confirmDialog.openWith(qsTr("Fechar a janela?"),
                    busy.length === 1
                        ? qsTr("«%1» ainda está em execução. Se fechar, ele será encerrado.").arg(busy[0])
                        : qsTr("Há programas em execução em %1 abas (%2). Se fechar, eles serão encerrados.")
                              .arg(busy.length).arg(busy.join(", ")),
                    qsTr("Fechar janela"))
                return
            }
        }
        Qt.callLater(() => VoxApp.releaseWindow(win))
    }

    onActiveChanged: if (active && !modalOpen) focusTerminal()

    // Clicaram no aviso de "comando concluído": mostra a aba
    Connections {
        target: VoxApp
        function onNotificationActivated(tab) {
            const i = win.tabs.indexOf(tab)
            if (i < 0) return
            win.setCurrent(i)
            win.raise()
            win.requestActivate()
        }
    }

    // ---------- Atalhos ----------
    // Só Ctrl+Shift, Ctrl+(+ − 0 PgUp PgDn) e F11: Ctrl+C, Ctrl+D, Ctrl+Z, Ctrl+L, Ctrl+R… ficam com o shell.
    component ActionShortcut: Shortcut {
        property string action
        sequence: Settings.shortcutsRevision >= 0 ? Settings.shortcut(action) : ""
        enabled: !win.modalOpen
        context: Qt.WindowShortcut
    }
    ActionShortcut { action: "newTab"; onActivated: win.newTab(win.directoryForNewTab()) }
    ActionShortcut { action: "newWindow"; onActivated: VoxApp.newWindow(win.directoryForNewTab()) }
    ActionShortcut { action: "closeTab"; onActivated: win.requestCloseTab(win.currentTab) }
    ActionShortcut { action: "copy"; onActivated: win.copy() }
    ActionShortcut { action: "paste"; onActivated: win.paste() }
    ActionShortcut { action: "find"; onActivated: win.openSearch() }
    ActionShortcut { action: "zoomIn"; onActivated: win.zoomBy(1) }
    ActionShortcut { action: "zoomOut"; onActivated: win.zoomBy(-1) }
    ActionShortcut { action: "zoomReset"; onActivated: win.zoom = 0 }
    ActionShortcut { action: "nextTab"; onActivated: win.setCurrent((win.currentIndex + 1) % win.tabs.length) }
    ActionShortcut { action: "prevTab"; onActivated: win.setCurrent((win.currentIndex - 1 + win.tabs.length) % win.tabs.length) }
    ActionShortcut { action: "fullScreen"; onActivated: win.toggleFullScreen() }
    // Teclados em que o "+" precisa de Shift
    Shortcut {
        sequences: ["Ctrl+=", "Ctrl+Shift++"]
        enabled: !win.modalOpen && Settings.shortcutsRevision >= 0
                 && Settings.shortcut("zoomIn") === Settings.defaultShortcut("zoomIn")
        onActivated: win.zoomBy(1)
    }

    // ---------- Menus ----------
    GlassMenu {
        id: contextMenu
        property var link: ({})
        readonly property bool hasLink: link !== null && link.target !== undefined
        onClosed: win.focusTerminal()
        GlassMenuItem { text: VoxApp.isDirectory(contextMenu.link.target || "") ? qsTr("Abrir pasta") : qsTr("Abrir link")
                        visible: contextMenu.hasLink
                        onTriggered: win.openLink(contextMenu.link.target, contextMenu.link.text, contextMenu.link.fromProgram) }
        GlassMenuItem { text: qsTr("Copiar endereço do link"); visible: contextMenu.hasLink
                        onTriggered: VoxApp.copyToClipboard(contextMenu.link.target) }
        GlassMenuSeparator { visible: contextMenu.hasLink }
        GlassMenuItem { text: qsTr("Copiar"); enabled: win.currentTab && win.currentTab.view.hasSelection
                        onTriggered: win.copy() }
        GlassMenuItem { text: qsTr("Colar"); onTriggered: win.paste() }
        GlassMenuItem { text: qsTr("Selecionar tudo"); onTriggered: win.currentTab.view.selectAll() }
        GlassMenuSeparator {}
        GlassMenuItem { text: qsTr("Localizar…"); onTriggered: win.openSearch() }
        GlassMenuItem { text: qsTr("Limpar tela"); onTriggered: win.currentTab.session.clear() }
        GlassMenuSeparator {}
        GlassMenuItem { text: qsTr("Nova aba"); onTriggered: win.newTab(win.directoryForNewTab()) }
        GlassMenuItem { text: qsTr("Abrir nova janela"); onTriggered: VoxApp.newWindow(win.directoryForNewTab()) }
        GlassMenuSeparator { visible: win.fullScreen }
        GlassMenuItem { text: qsTr("Sair da tela cheia"); visible: win.fullScreen; onTriggered: win.showNormal() }
    }

    GlassMenu {
        id: mainMenu
        onClosed: win.focusTerminal()
        GlassMenuItem { text: qsTr("Nova janela"); onTriggered: VoxApp.newWindow(win.directoryForNewTab()) }
        GlassMenuItem { text: qsTr("Nova aba"); onTriggered: win.newTab(win.directoryForNewTab()) }
        GlassMenuSeparator {}
        GlassMenuItem { text: qsTr("Localizar…"); onTriggered: win.openSearch() }
        GlassMenuSeparator {}
        GlassMenuItem { text: qsTr("Aumentar fonte"); onTriggered: win.zoomBy(1) }
        GlassMenuItem { text: qsTr("Diminuir fonte"); onTriggered: win.zoomBy(-1) }
        GlassMenuItem { text: qsTr("Restaurar fonte"); enabled: win.zoom !== 0; onTriggered: win.zoom = 0 }
        GlassMenuSeparator {}
        GlassMenuItem { text: win.fullScreen ? qsTr("Sair da tela cheia") : qsTr("Tela cheia")
                        onTriggered: win.toggleFullScreen() }
        GlassMenuSeparator {}
        GlassMenuItem { text: qsTr("Configurações…"); onTriggered: VoxApp.openSettings() }
        GlassMenuItem { text: qsTr("Sobre o Vox"); onTriggered: aboutDialog.open() }
        GlassMenuSeparator {}
        GlassMenuItem { text: qsTr("Sair"); onTriggered: VoxApp.closeAllWindows() }
    }

    GlassMenu {
        id: tabMenu
        property var tab: null
        onClosed: win.focusTerminal()
        GlassMenuItem { text: qsTr("Renomear…"); onTriggered: win.startRename(tabMenu.tab) }
        GlassMenuItem { text: qsTr("Usar nome automático")
                        visible: tabMenu.tab !== null && tabMenu.tab.session.customTitle !== ""
                        onTriggered: tabMenu.tab.session.customTitle = "" }
        GlassMenuSeparator {}
        GlassMenuItem { text: qsTr("Fechar aba"); onTriggered: win.requestCloseTab(tabMenu.tab) }
    }

    // ---------- Janelinhas ----------
    ConfirmDialog {
        id: confirmDialog
        property string mode            // "tab" ou "window"
        property var tab: null
        onConfirmed: {
            if (mode === "tab") {
                win.removeTab(tab)
            } else {
                win.forceClose = true
                win.close()
            }
            tab = null
        }
        onClosed: win.focusTerminal()
    }

    ConfirmDialog {
        id: pasteDialog
        property var tab: null
        property string pending
        danger: false
        // Atenção: o ConfirmDialog fecha (closed) antes de emitir confirmed; o texto só é
        // apagado depois de usado
        onConfirmed: { if (tab) tab.view.pasteConfirmed(pending); pending = "" }
        onCanceled: pending = ""
        onClosed: win.focusTerminal()
    }

    ConfirmDialog {
        id: clipboardDialog
        property string pending
        danger: false
        cancelText: qsTr("Bloquear")
        onConfirmed: { VoxApp.copyToClipboard(pending); pending = "" }
        onCanceled: pending = ""
        onClosed: win.focusTerminal()
    }

    ConfirmDialog {
        id: linkDialog
        property string pending
        danger: false
        onConfirmed: { const msg = VoxApp.openLink(pending); pending = ""; if (msg !== "") toast.show(msg) }
        onCanceled: pending = ""
        onClosed: win.focusTerminal()
    }

    TextInputDialog {
        id: nameDialog
        property var tab: null
        onSubmitted: value => { if (tab) tab.session.customTitle = value }
        onClosed: win.focusTerminal()
    }

    AboutDialog {
        id: aboutDialog
        appName: "Vox"
        version: VoxApp.version
        iconSource: "qrc:/vox/icons/vox.svg"
        description: qsTr("Terminal do Perspicio OS")
        details: qsTr("Software livre · Licença MIT\nSem anúncios, sem rastreamento, funciona sem internet.")
        onClosed: win.focusTerminal()
    }

    // ---------- Janela ----------
    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        TitleBar {
            id: titleBar
            leftMargin: win.tabs.length > 1 ? 14 : 18

            Text {
                visible: win.tabs.length <= 1
                Layout.fillWidth: true
                text: win.title
                color: Theme.text
                font.pixelSize: Theme.fontTitle
                font.weight: Font.DemiBold
                elide: Text.ElideMiddle
                Accessible.role: Accessible.Heading
            }

            TabStrip {
                id: tabStrip
                visible: win.tabs.length > 1
                Layout.fillWidth: true
                tabs: win.tabs
                currentIndex: win.currentIndex
                onActivated: index => win.setCurrent(index)
                onCloseRequested: index => win.requestCloseTab(win.tabs[index])
                onMoved: (from, to) => win.moveTab(from, to)
                onMenuRequested: (index, x, y) => {
                    if (x < 0) { win.startRename(win.tabs[index]); return }
                    tabMenu.tab = win.tabs[index]
                    tabMenu.popup(tabStrip, x, y)
                }
            }

            ToolbarButton {
                glyph: "+"
                accessibleName: qsTr("Nova aba")
                onClicked: win.newTab(win.directoryForNewTab())
            }
            ToolbarButton {
                id: menuButton
                glyph: "⋯"
                accessibleName: qsTr("Menu")
                onClicked: mainMenu.popup(menuButton, menuButton.width - Theme.menuWidth, menuButton.height + 4)
            }
        }

        Item {
            id: terminalArea
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }

    SearchBar {
        id: searchBar
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: Theme.toolbarHeight + 7
        anchors.rightMargin: 19
        view: win.currentTab ? win.currentTab.view : null
        onClosed: win.focusTerminal()
    }

    Toast {
        id: toast
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 19
    }
}
