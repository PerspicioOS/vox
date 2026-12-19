// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
import QtQuick
import Perspicio.UI

// Número com botões − e + (tamanho da fonte, linhas do histórico). Feito com ToolbarButton e o Theme.
Row {
    id: stepper

    property real value: 0
    property real from: 0
    property real to: 100
    property real stepSize: 1
    property string suffix
    property int decimals: 0
    property string accessibleName
    signal edited(real value)

    function change(delta) {
        const v = Math.max(from, Math.min(to, value + delta))
        if (v !== value) edited(v)
    }

    spacing: 4
    Accessible.role: Accessible.SpinBox
    Accessible.name: accessibleName
    Accessible.description: label.text

    ToolbarButton {
        glyph: "−"
        accessibleName: qsTr("Diminuir")
        enabled: stepper.value > stepper.from
        onClicked: stepper.change(-stepper.stepSize)
    }
    Text {
        id: label
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(72, implicitWidth)
        horizontalAlignment: Text.AlignHCenter
        text: Number(stepper.value).toLocaleString(Qt.locale(), "f", stepper.decimals) + stepper.suffix
        color: Theme.text
        font.pixelSize: Theme.fontBody
    }
    ToolbarButton {
        glyph: "+"
        accessibleName: qsTr("Aumentar")
        enabled: stepper.value < stepper.to
        onClicked: stepper.change(stepper.stepSize)
    }
}
