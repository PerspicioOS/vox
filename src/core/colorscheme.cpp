// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "colorscheme.h"

#include "terminalemulator.h"

#include <QCoreApplication>

namespace Vox {

namespace {

void fill(Palette &p, const char *const colors[16])
{
    for (int i = 0; i < 16; ++i)
        p.ansi[i] = QColor(QLatin1String(colors[i]));
}

// Perspicio: cores próprias, afinadas para ler bem sobre o vidro escuro e o claro.
// Azuis do ícone do Fine (#3DA6F7, #7AD0FF), vermelho de perigo (#E5484D) e o texto do Theme.
const char *const kPerspicioDark[16] = {
    "#2A2D34", "#E5484D", "#46C46E", "#F0B429", "#3DA6F7", "#B98AF0", "#3CC8D0", "#C9CDD4",
    "#5C626E", "#FF6B6F", "#6BDC8E", "#FFD166", "#7AD0FF", "#D3A8FF", "#6FE3E8", "#F2F3F5",
};
const char *const kPerspicioLight[16] = {
    "#1C1D21", "#C9282D", "#1E8A44", "#A06A00", "#1F6FC5", "#8E44C4", "#0E8A95", "#8A8F99",
    "#6B6F78", "#E5484D", "#2FA35A", "#C98A00", "#3189DB", "#A55FD6", "#1AA3AD", "#A3A7B0",
};
// Tango (paleta clássica do GNOME, valores públicos)
const char *const kTango[16] = {
    "#2E3436", "#CC0000", "#4E9A06", "#C4A000", "#3465A4", "#75507B", "#06989A", "#D3D7CF",
    "#555753", "#EF2929", "#8AE234", "#FCE94F", "#729FCF", "#AD7FA8", "#34E2E2", "#EEEEEC",
};
// Solarized (Ethan Schoonover, licença MIT)
const char *const kSolarizedDark[16] = {
    "#073642", "#DC322F", "#859900", "#B58900", "#268BD2", "#D33682", "#2AA198", "#EEE8D5",
    "#002B36", "#CB4B16", "#586E75", "#657B83", "#839496", "#6C71C4", "#93A1A1", "#FDF6E3",
};

}   // namespace

QColor Palette::resolve(quint32 cellColor, bool isForeground) const
{
    switch (CellColor::kind(cellColor)) {
    case CellColor::IndexedTag: {
        const int i = int(cellColor & 0xff);
        return i < 16 ? ansi[i] : ColorSchemes::xterm256(i);
    }
    case CellColor::RgbTag:
        return QColor((cellColor >> 16) & 0xff, (cellColor >> 8) & 0xff, cellColor & 0xff);
    default:
        return isForeground ? foreground : background;
    }
}

QList<SchemeInfo> ColorSchemes::available()
{
    return {
        {QStringLiteral("perspicio"), QCoreApplication::translate("Vox", "Perspicio")},
        {QStringLiteral("tango"), QCoreApplication::translate("Vox", "Tango")},
        {QStringLiteral("solarized-dark"), QCoreApplication::translate("Vox", "Solarized escuro")},
        {QStringLiteral("solarized-light"), QCoreApplication::translate("Vox", "Solarized claro")},
    };
}

Palette ColorSchemes::palette(const QString &id, bool dark)
{
    Palette p;
    if (id == QLatin1String("tango")) {
        fill(p, kTango);
        p.foreground = dark ? QColor("#F2F3F5") : QColor("#1C1D21");
    } else if (id == QLatin1String("solarized-dark")) {
        fill(p, kSolarizedDark);
        p.foreground = QColor("#839496");
        p.background = QColor("#002B36");
        p.cursor = QColor("#93A1A1");
    } else if (id == QLatin1String("solarized-light")) {
        fill(p, kSolarizedDark);           // mesmas 16 cores; muda texto e fundo
        p.foreground = QColor("#657B83");
        p.background = QColor("#FDF6E3");
        p.cursor = QColor("#586E75");
    } else {
        fill(p, dark ? kPerspicioDark : kPerspicioLight);
        p.foreground = dark ? QColor("#F2F3F5") : QColor("#1C1D21");   // Theme.text
    }
    return p;
}

QColor ColorSchemes::xterm256(int index)
{
    if (index < 16)
        return palette(QStringLiteral("perspicio"), true).ansi[qMax(index, 0)];
    if (index < 232) {
        static const int levels[6] = {0, 95, 135, 175, 215, 255};
        const int i = index - 16;
        return QColor(levels[(i / 36) % 6], levels[(i / 6) % 6], levels[i % 6]);
    }
    const int gray = 8 + (qMin(index, 255) - 232) * 10;
    return QColor(gray, gray, gray);
}

}   // namespace Vox
