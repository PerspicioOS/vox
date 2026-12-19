// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QColor>
#include <QRectF>

class QPainter;

namespace Vox {

// Linhas de caixa (U+2500–U+257F) e blocos (U+2580–U+259F) desenhados à mão, ocupando a célula
// inteira. Com a fonte, as linhas de tmux, htop e mc ficariam com falhas entre as linhas.
bool isBoxDrawing(char32_t c);
void drawBoxGlyph(QPainter *p, char32_t c, const QRectF &cell, const QColor &color);

}   // namespace Vox
