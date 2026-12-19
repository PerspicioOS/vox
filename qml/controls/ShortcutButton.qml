// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
import QtQuick
import Vox
import Perspicio.UI

// Mostra o atalho de uma ação; clicar grava um novo (Esc cancela).
PillButton {
    id: button

    property string action
    property bool recording: false
    signal failed(string message)

    text: recording ? qsTr("Pressione as teclas…")
                    : (Settings.shortcutsRevision >= 0 ? Settings.shortcutText(Settings.shortcut(action)) : "")
    primary: recording
    Accessible.description: qsTr("Clique e pressione a nova combinação")

    onClicked: {
        recording = !recording
        if (recording) forceActiveFocus()
    }
    onActiveFocusChanged: if (!activeFocus) recording = false

    Keys.priority: Keys.BeforeItem
    Keys.onPressed: event => {
        if (!recording)
            return
        event.accepted = true
        const modifierKeys = [Qt.Key_Shift, Qt.Key_Control, Qt.Key_Alt, Qt.Key_Meta, Qt.Key_AltGr,
                              Qt.Key_Super_L, Qt.Key_Super_R]
        if (modifierKeys.includes(event.key))
            return
        if (event.key === Qt.Key_Escape && event.modifiers === Qt.NoModifier) {
            recording = false
            return
        }
        const seq = Settings.sequenceFor(event.key, event.modifiers)
        const error = Settings.setShortcut(action, seq)
        recording = false
        if (error !== "")
            failed(error)
    }
}
