// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QColor>
#include <QList>
#include <QString>

namespace Vox {

// Cores do terminal (16 cores ANSI + texto e fundo). O fundo inválido significa "o vidro da
// janela" (Theme.windowBg), que é o padrão do Perspicio.
struct Palette {
    QColor ansi[16];
    QColor foreground;
    QColor background;          // inválida = fundo de vidro do Perspicio UI
    QColor cursor;              // inválida = cor do texto

    // Resolve uma cor de célula (CellColor) para a cor final
    QColor resolve(quint32 cellColor, bool isForeground) const;
};

struct SchemeInfo {
    QString id;
    QString name;               // nome mostrado (português)
};

class ColorSchemes
{
public:
    static QList<SchemeInfo> available();
    // dark: tema escuro ativo. Esquemas "automáticos" (Perspicio, Tango) acompanham o tema.
    static Palette palette(const QString &id, bool dark);
    static QColor xterm256(int index);   // cores 16..255 (cubo 6x6x6 e tons de cinza)
};

}   // namespace Vox
