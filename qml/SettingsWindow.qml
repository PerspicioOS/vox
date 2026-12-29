// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Vox
import Perspicio.UI

// Configurações do Vox: Aparência, Comportamento e Atalhos. Tudo é salvo na hora
// (~/.config/Perspicio/Vox.conf) e vale para todas as janelas abertas.
GlassWindow {
    id: settingsWindow

    property string page: "appearance"

    width: 780
    height: 580
    minimumWidth: 640
    minimumHeight: 440
    title: qsTr("Configurações do Vox")

    Shortcut { sequence: "Escape"; onActivated: settingsWindow.close() }

    component Heading: Text {
        Layout.fillWidth: true
        Layout.topMargin: 14
        Layout.bottomMargin: 2
        color: Theme.subtext
        font.pixelSize: Theme.fontCaption
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    component Line: Separator { Layout.fillWidth: true }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Sidebar {
            title: qsTr("Configurações")
            cornerRadius: settingsWindow.innerCornerRadius
            Layout.preferredWidth: Theme.sidebarWidth
            Layout.fillHeight: true

            SidebarItem {
                text: qsTr("Aparência")
                iconSource: "image://icon/preferences-desktop-theme"
                current: settingsWindow.page === "appearance"
                onClicked: settingsWindow.page = "appearance"
            }
            SidebarItem {
                text: qsTr("Comportamento")
                iconSource: "image://icon/utilities-terminal"
                current: settingsWindow.page === "behavior"
                onClicked: settingsWindow.page = "behavior"
            }
            SidebarItem {
                text: qsTr("Atalhos")
                iconSource: "image://icon/preferences-desktop-keyboard-shortcuts"
                current: settingsWindow.page === "shortcuts"
                onClicked: settingsWindow.page = "shortcuts"
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            TitleBar {
                leftMargin: 18
                Text {
                    Layout.fillWidth: true
                    text: settingsWindow.page === "appearance" ? qsTr("Aparência")
                        : settingsWindow.page === "behavior" ? qsTr("Comportamento") : qsTr("Atalhos")
                    color: Theme.text
                    font.pixelSize: Theme.fontTitle
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
            }

            Flickable {
                id: flick
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentHeight: pages.implicitHeight + 28
                boundsBehavior: Flickable.StopAtBounds
                ScrollIndicator.vertical: ScrollIndicator {}

                Item {
                    id: pages
                    width: flick.width
                    implicitHeight: appearancePage.visible ? appearancePage.implicitHeight
                                  : behaviorPage.visible ? behaviorPage.implicitHeight
                                                         : shortcutsPage.implicitHeight

                    // ---------- Aparência ----------
                    ColumnLayout {
                        id: appearancePage
                        visible: settingsWindow.page === "appearance"
                        x: 22
                        width: parent.width - 44
                        spacing: 0

                        readonly property bool schemeHasBg: VoxApp.schemeBackground(Settings.colorScheme, Theme.dark).a > 0

                        Heading { text: qsTr("JANELA") }
                        SettingRow {
                            text: qsTr("Tema")
                            description: appearancePage.schemeHasBg
                                ? qsTr("O esquema de cores escolhido tem fundo próprio e define o tema.")
                                : qsTr("Claro, escuro ou igual ao sistema.")
                            OptionSelector {
                                enabled: !appearancePage.schemeHasBg
                                opacity: enabled ? 1 : Theme.opacityDisabledButton
                                options: [
                                    { value: "system", text: qsTr("Igual ao sistema") },
                                    { value: "light", text: qsTr("Claro") },
                                    { value: "dark", text: qsTr("Escuro") }
                                ]
                                value: Settings.theme
                                onActivated: v => Settings.theme = v
                            }
                        }
                        Line {}
                        SettingRow {
                            text: qsTr("Opacidade do fundo")
                            description: qsTr("Quanto do que está atrás da janela aparece. Mínimo de 74%.")
                            Row {
                                spacing: 10
                                GlassSlider {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 160
                                    from: 74
                                    to: 100
                                    stepSize: 1
                                    value: Settings.opacity
                                    onMoved: Settings.opacity = Math.round(value)
                                    Accessible.name: qsTr("Opacidade do fundo")
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 44
                                    text: Settings.opacity + "%"
                                    color: Theme.text
                                    font.pixelSize: Theme.fontBody
                                }
                            }
                        }
                        Line {}
                        SettingRow {
                            text: qsTr("Desfoque do fundo")
                            description: qsTr("Feito pelo KDE Plasma. Desligado, o fundo fica mais firme (95%).")
                            SettingSwitch {
                                checked: Settings.blur
                                Accessible.name: qsTr("Desfoque do fundo")
                                onToggled: c => Settings.blur = c
                            }
                        }

                        Heading { text: qsTr("TEXTO") }
                        SettingRow {
                            text: qsTr("Fonte")
                            description: qsTr("Só fontes de largura fixa (monoespaçadas).")
                            OptionSelector {
                                options: {
                                    const list = [{ value: "", text: qsTr("Padrão do sistema (%1)").arg(VoxApp.systemMonospaceFamily()) }]
                                    const fams = VoxApp.monospaceFamilies()
                                    for (const f of fams) list.push({ value: f, text: f })
                                    return list
                                }
                                value: Settings.fontFamily
                                onActivated: v => Settings.fontFamily = v
                            }
                        }
                        Line {}
                        SettingRow {
                            text: qsTr("Tamanho da fonte")
                            description: qsTr("Ctrl + e Ctrl − mudam só a janela atual, por um tempo.")
                            NumberStepper {
                                value: Settings.fontSize
                                from: 6
                                to: 48
                                stepSize: 1
                                decimals: Settings.fontSize % 1 === 0 ? 0 : 1
                                suffix: " pt"
                                accessibleName: qsTr("Tamanho da fonte")
                                onEdited: v => Settings.fontSize = v
                            }
                        }
                        Line {}
                        SettingRow {
                            text: qsTr("Esquema de cores")
                            OptionSelector {
                                options: {
                                    const list = []
                                    const schemes = VoxApp.colorSchemes()
                                    for (const s of schemes) list.push({ value: s.id, text: s.name })
                                    return list
                                }
                                value: Settings.colorScheme
                                onActivated: v => Settings.colorScheme = v
                            }
                        }
                        // Amostra das 16 cores
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.bottomMargin: 8
                            implicitHeight: 40
                            radius: Theme.itemRadius
                            readonly property color bg: VoxApp.schemeBackground(Settings.colorScheme, Theme.dark)
                            color: bg.a > 0 ? bg : Theme.fieldBg
                            border.color: Theme.border
                            Row {
                                anchors.centerIn: parent
                                spacing: 4
                                Repeater {
                                    model: VoxApp.schemeColors(Settings.colorScheme, Theme.dark)
                                    delegate: Rectangle {
                                        id: swatch
                                        required property var modelData
                                        width: 18; height: 18; radius: 5
                                        color: swatch.modelData
                                        border.color: Theme.border
                                    }
                                }
                            }
                        }

                        Heading { text: qsTr("CURSOR") }
                        SettingRow {
                            text: qsTr("Formato do cursor")
                            description: qsTr("Programas como o vim podem trocar enquanto estão abertos.")
                            OptionSelector {
                                options: [
                                    { value: 0, text: qsTr("Bloco") },
                                    { value: 1, text: qsTr("Sublinhado") },
                                    { value: 2, text: qsTr("Barra") }
                                ]
                                value: Settings.cursorShape
                                onActivated: v => Settings.cursorShape = v
                            }
                        }
                        Line {}
                        SettingRow {
                            text: qsTr("Cursor piscante")
                            description: Theme.reduceMotion ? qsTr("Desligado porque as animações do sistema estão reduzidas.") : ""
                            SettingSwitch {
                                checked: Settings.cursorBlink
                                Accessible.name: qsTr("Cursor piscante")
                                onToggled: c => Settings.cursorBlink = c
                            }
                        }
                    }

                    // ---------- Comportamento ----------
                    ColumnLayout {
                        id: behaviorPage
                        visible: settingsWindow.page === "behavior"
                        x: 22
                        width: parent.width - 44
                        spacing: 0

                        Heading { text: qsTr("NOVAS ABAS E JANELAS") }
                        SettingRow {
                            text: qsTr("Shell")
                            description: qsTr("Vale para as próximas abas.")
                            OptionSelector {
                                options: {
                                    const user = VoxApp.userShell()
                                    const list = [{ value: "", text: qsTr("Shell do usuário (%1)").arg(user.split("/").pop()) }]
                                    const shells = VoxApp.availableShells()
                                    for (const s of shells) list.push({ value: s.path, text: s.name + "  ·  " + s.path })
                                    return list
                                }
                                value: Settings.shell
                                onActivated: v => Settings.shell = v
                            }
                        }
                        Line {}
                        SettingRow {
                            text: qsTr("Pasta inicial")
                            description: Settings.startDirectory === "inherit"
                                ? qsTr("Aberto pelo menu, é a pasta pessoal. Aberto pelo Fine, é a pasta escolhida.")
                                : ""
                            OptionSelector {
                                options: [
                                    { value: "inherit", text: qsTr("De onde o Vox foi aberto") },
                                    { value: "home", text: qsTr("Pasta pessoal") },
                                    { value: "custom", text: qsTr("Outra pasta") }
                                ]
                                value: Settings.startDirectory
                                onActivated: v => Settings.startDirectory = v
                            }
                        }
                        ColumnLayout {
                            visible: Settings.startDirectory === "custom"
                            Layout.fillWidth: true
                            Layout.bottomMargin: 10
                            spacing: 4
                            GlassTextField {
                                id: customDir
                                Layout.fillWidth: true
                                placeholderText: qsTr("Caminho da pasta, por exemplo ~/Projetos")
                                text: Settings.customDirectory
                                onEditingFinished: {
                                    let t = text.trim()
                                    if (t === "~") t = VoxApp.homePath
                                    else if (t.startsWith("~/")) t = VoxApp.homePath + t.substring(1)
                                    Settings.customDirectory = t
                                }
                            }
                            Text {
                                visible: Settings.customDirectory !== "" && !VoxApp.isDirectory(Settings.customDirectory)
                                text: qsTr("Pasta não encontrada. Enquanto isso, o Vox abre na pasta pessoal.")
                                color: Theme.danger
                                font.pixelSize: Theme.fontSmall
                            }
                        }
                        Line {}
                        SettingRow {
                            text: qsTr("Novas abas abrem em")
                            OptionSelector {
                                options: [
                                    { value: "current", text: qsTr("Mesma pasta da aba atual") },
                                    { value: "home", text: qsTr("Pasta pessoal") },
                                    { value: "start", text: qsTr("Pasta inicial") }
                                ]
                                value: Settings.newTabDirectory
                                onActivated: v => Settings.newTabDirectory = v
                            }
                        }

                        Heading { text: qsTr("TECLADO E MOUSE") }
                        SettingRow {
                            text: qsTr("Ctrl+C e Ctrl+V como no Windows")
                            description: qsTr("Com texto selecionado, Ctrl+C copia; sem seleção, interrompe o programa. Ctrl+V cola, exceto no vim, no nano e em outros programas de tela cheia.")
                            SettingSwitch {
                                checked: Settings.windowsClipboardKeys
                                Accessible.name: qsTr("Ctrl+C e Ctrl+V como no Windows")
                                onToggled: c => Settings.windowsClipboardKeys = c
                            }
                        }
                        Line {}
                        SettingRow {
                            text: qsTr("Abrir links com Ctrl+clique")
                            description: qsTr("Endereços da web, pastas e arquivos que aparecem no terminal. Programas nunca são executados: o Vox abre a pasta onde eles estão.")
                            SettingSwitch {
                                checked: Settings.openLinks
                                Accessible.name: qsTr("Abrir links com Ctrl+clique")
                                onToggled: c => Settings.openLinks = c
                            }
                        }

                        Heading { text: qsTr("AVISOS") }
                        SettingRow {
                            text: qsTr("Avisar quando um comando demorado terminar")
                            description: qsTr("Só quando a aba não está à vista. O aviso mostra o nome do programa e o tempo, nunca o comando inteiro.")
                            OptionSelector {
                                options: [
                                    { value: 0, text: qsTr("Nunca") },
                                    { value: 10, text: qsTr("Depois de 10 segundos") },
                                    { value: 30, text: qsTr("Depois de 30 segundos") },
                                    { value: 60, text: qsTr("Depois de 1 minuto") },
                                    { value: 300, text: qsTr("Depois de 5 minutos") }
                                ]
                                value: Settings.notifyAfterSeconds
                                onActivated: v => Settings.notifyAfterSeconds = v
                            }
                        }

                        Heading { text: qsTr("HISTÓRICO") }
                        SettingRow {
                            text: qsTr("Linhas guardadas")
                            description: qsTr("Quanto da saída anterior dá para rolar para cima. Fica só na memória, nunca em disco.")
                            NumberStepper {
                                value: Settings.scrollbackLines
                                from: 0
                                to: 100000
                                stepSize: Settings.scrollbackLines >= 10000 ? 5000 : 1000
                                accessibleName: qsTr("Linhas do histórico")
                                onEdited: v => Settings.scrollbackLines = v
                            }
                        }

                        Heading { text: qsTr("SEGURANÇA") }
                        SettingRow {
                            text: qsTr("Perguntar antes de fechar")
                            description: qsTr("Quando um programa (vim, htop, ssh…) ainda está em execução.")
                            SettingSwitch {
                                checked: Settings.confirmClose
                                Accessible.name: qsTr("Perguntar antes de fechar")
                                onToggled: c => Settings.confirmClose = c
                            }
                        }
                        Line {}
                        SettingRow {
                            text: qsTr("Perguntar antes de colar várias linhas")
                            description: qsTr("Um texto com quebra de linha pode executar comandos na hora.")
                            SettingSwitch {
                                checked: Settings.confirmPaste
                                Accessible.name: qsTr("Perguntar antes de colar várias linhas")
                                onToggled: c => Settings.confirmPaste = c
                            }
                        }
                        Line {}
                        SettingRow {
                            text: qsTr("Programas copiando para a área de transferência")
                            description: qsTr("Alguns programas (como o tmux e o vim) podem pedir para copiar texto. Ler a área de transferência nunca é permitido.")
                            OptionSelector {
                                options: [
                                    { value: "ask", text: qsTr("Perguntar") },
                                    { value: "deny", text: qsTr("Bloquear sempre") }
                                ]
                                value: Settings.clipboardAccess
                                onActivated: v => Settings.clipboardAccess = v
                            }
                        }
                    }

                    // ---------- Atalhos ----------
                    ColumnLayout {
                        id: shortcutsPage
                        visible: settingsWindow.page === "shortcuts"
                        x: 22
                        width: parent.width - 44
                        spacing: 0

                        Text {
                            Layout.fillWidth: true
                            Layout.topMargin: 14
                            Layout.bottomMargin: 6
                            text: qsTr("Clique num atalho e pressione a nova combinação. Ctrl+D, Ctrl+Z, Ctrl+L e Ctrl+R são sempre do terminal; Ctrl+C e Ctrl+V seguem a opção em Comportamento.")
                            color: Theme.subtext
                            font.pixelSize: Theme.fontSmall
                            wrapMode: Text.Wrap
                        }
                        Repeater {
                            model: Settings.shortcutActions
                            delegate: ColumnLayout {
                                id: shortcutRow
                                required property var modelData
                                required property int index
                                Layout.fillWidth: true
                                spacing: 0
                                Line { visible: shortcutRow.index > 0 }
                                SettingRow {
                                    text: shortcutRow.modelData.name
                                    ShortcutButton {
                                        action: shortcutRow.modelData.action
                                        onFailed: message => toast.show(message)
                                    }
                                }
                            }
                        }
                        PillButton {
                            Layout.topMargin: 16
                            text: qsTr("Restaurar atalhos padrão")
                            onClicked: Settings.resetShortcuts()
                        }
                    }
                }
            }
        }
    }

    Toast {
        id: toast
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.horizontalCenterOffset: Theme.sidebarWidth / 2
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 19
        maxWidth: parent.width - Theme.sidebarWidth - 40
    }
}
