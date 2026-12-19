// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "boxdrawing.h"

#include <QPainter>
#include <QPainterPath>
#include <QtMath>

namespace Vox {

namespace {

// Peso de cada braço da linha: 0 nenhum, 1 fino, 2 grosso, 3 duplo
struct Arms {
    quint8 up, right, down, left;
};

bool armsFor(char32_t c, Arms &a)
{
    a = {0, 0, 0, 0};
    // Fino e grosso
    switch (c) {
    case 0x2500: case 0x2504: case 0x2508: case 0x254C: a = {0, 1, 0, 1}; return true;
    case 0x2501: case 0x2505: case 0x2509: case 0x254D: a = {0, 2, 0, 2}; return true;
    case 0x2502: case 0x2506: case 0x250A: case 0x254E: a = {1, 0, 1, 0}; return true;
    case 0x2503: case 0x2507: case 0x250B: case 0x254F: a = {2, 0, 2, 0}; return true;
    case 0x250C: a = {0, 1, 1, 0}; return true;
    case 0x250D: a = {0, 2, 1, 0}; return true;
    case 0x250E: a = {0, 1, 2, 0}; return true;
    case 0x250F: a = {0, 2, 2, 0}; return true;
    case 0x2510: a = {0, 0, 1, 1}; return true;
    case 0x2511: a = {0, 0, 1, 2}; return true;
    case 0x2512: a = {0, 0, 2, 1}; return true;
    case 0x2513: a = {0, 0, 2, 2}; return true;
    case 0x2514: a = {1, 1, 0, 0}; return true;
    case 0x2515: a = {1, 2, 0, 0}; return true;
    case 0x2516: a = {2, 1, 0, 0}; return true;
    case 0x2517: a = {2, 2, 0, 0}; return true;
    case 0x2518: a = {1, 0, 0, 1}; return true;
    case 0x2519: a = {1, 0, 0, 2}; return true;
    case 0x251A: a = {2, 0, 0, 1}; return true;
    case 0x251B: a = {2, 0, 0, 2}; return true;
    case 0x2574: a = {0, 0, 0, 1}; return true;
    case 0x2575: a = {1, 0, 0, 0}; return true;
    case 0x2576: a = {0, 1, 0, 0}; return true;
    case 0x2577: a = {0, 0, 1, 0}; return true;
    case 0x2578: a = {0, 0, 0, 2}; return true;
    case 0x2579: a = {2, 0, 0, 0}; return true;
    case 0x257A: a = {0, 2, 0, 0}; return true;
    case 0x257B: a = {0, 0, 2, 0}; return true;
    case 0x257C: a = {0, 2, 0, 1}; return true;
    case 0x257D: a = {1, 0, 2, 0}; return true;
    case 0x257E: a = {0, 1, 0, 2}; return true;
    case 0x257F: a = {2, 0, 1, 0}; return true;
    default: break;
    }
    // Junções (├ ┤ ┬ ┴ ┼): o primeiro de cada grupo é fino, o último é todo grosso; as
    // variações mistas são desenhadas finas
    auto group = [&](char32_t first, char32_t last, Arms base) {
        if (c < first || c > last)
            return false;
        a = base;
        if (c == last) {
            a.up *= 2; a.right *= 2; a.down *= 2; a.left *= 2;
        }
        return true;
    };
    if (group(0x251C, 0x2523, {1, 1, 1, 0})) return true;
    if (group(0x2524, 0x252B, {1, 0, 1, 1})) return true;
    if (group(0x252C, 0x2533, {0, 1, 1, 1})) return true;
    if (group(0x2534, 0x253B, {1, 1, 0, 1})) return true;
    if (group(0x253C, 0x254B, {1, 1, 1, 1})) return true;

    // Duplas
    switch (c) {
    case 0x2550: a = {0, 3, 0, 3}; return true;
    case 0x2551: a = {3, 0, 3, 0}; return true;
    case 0x2552: a = {0, 3, 1, 0}; return true;
    case 0x2553: a = {0, 1, 3, 0}; return true;
    case 0x2554: a = {0, 3, 3, 0}; return true;
    case 0x2555: a = {0, 0, 1, 3}; return true;
    case 0x2556: a = {0, 0, 3, 1}; return true;
    case 0x2557: a = {0, 0, 3, 3}; return true;
    case 0x2558: a = {1, 3, 0, 0}; return true;
    case 0x2559: a = {3, 1, 0, 0}; return true;
    case 0x255A: a = {3, 3, 0, 0}; return true;
    case 0x255B: a = {1, 0, 0, 3}; return true;
    case 0x255C: a = {3, 0, 0, 1}; return true;
    case 0x255D: a = {3, 0, 0, 3}; return true;
    case 0x255E: a = {1, 3, 1, 0}; return true;
    case 0x255F: a = {3, 1, 3, 0}; return true;
    case 0x2560: a = {3, 3, 3, 0}; return true;
    case 0x2561: a = {1, 0, 1, 3}; return true;
    case 0x2562: a = {3, 0, 3, 1}; return true;
    case 0x2563: a = {3, 0, 3, 3}; return true;
    case 0x2564: a = {0, 3, 1, 3}; return true;
    case 0x2565: a = {0, 1, 3, 1}; return true;
    case 0x2566: a = {0, 3, 3, 3}; return true;
    case 0x2567: a = {1, 3, 0, 3}; return true;
    case 0x2568: a = {3, 1, 0, 1}; return true;
    case 0x2569: a = {3, 3, 0, 3}; return true;
    case 0x256A: a = {1, 3, 1, 3}; return true;
    case 0x256B: a = {3, 1, 3, 1}; return true;
    case 0x256C: a = {3, 3, 3, 3}; return true;
    default: break;
    }
    return false;
}

void drawArms(QPainter *p, const QRectF &r, const Arms &a, const QColor &color)
{
    const qreal t = qMax<qreal>(1.0, qFloor(r.width() / 8.0));   // espessura da linha fina
    const qreal cx = qFloor(r.center().x());
    const qreal cy = qFloor(r.center().y());
    auto width = [&](quint8 w) { return w == 2 ? t * 2 : t; };

    auto hArm = [&](quint8 w, bool right) {
        if (!w) return;
        const qreal x0 = right ? cx : r.left();
        const qreal x1 = right ? r.right() : cx + t;
        if (w == 3) {
            p->fillRect(QRectF(x0, cy - t * 1.5, x1 - x0, t), color);
            p->fillRect(QRectF(x0, cy + t * 0.5 + 1, x1 - x0, t), color);
        } else {
            const qreal tw = width(w);
            p->fillRect(QRectF(x0, cy - qFloor(tw / 2), x1 - x0, tw), color);
        }
    };
    auto vArm = [&](quint8 w, bool down) {
        if (!w) return;
        const qreal y0 = down ? cy : r.top();
        const qreal y1 = down ? r.bottom() : cy + t;
        if (w == 3) {
            p->fillRect(QRectF(cx - t * 1.5, y0, t, y1 - y0), color);
            p->fillRect(QRectF(cx + t * 0.5 + 1, y0, t, y1 - y0), color);
        } else {
            const qreal tw = width(w);
            p->fillRect(QRectF(cx - qFloor(tw / 2), y0, tw, y1 - y0), color);
        }
    };
    hArm(a.left, false);
    hArm(a.right, true);
    vArm(a.up, false);
    vArm(a.down, true);
}

void drawRounded(QPainter *p, const QRectF &r, char32_t c, const QColor &color)
{
    const qreal t = qMax<qreal>(1.0, qFloor(r.width() / 8.0));
    const qreal cx = qFloor(r.center().x()) + t / 2;
    const qreal cy = qFloor(r.center().y()) + t / 2;
    const qreal rad = qMin(r.width(), r.height()) / 2;
    QPainterPath path;
    switch (c) {
    case 0x256D:        // ╭  baixo e direita
        path.moveTo(cx, r.bottom());
        path.lineTo(cx, cy + rad);
        path.quadTo(cx, cy, cx + rad, cy);
        path.lineTo(r.right(), cy);
        break;
    case 0x256E:        // ╮  baixo e esquerda
        path.moveTo(cx, r.bottom());
        path.lineTo(cx, cy + rad);
        path.quadTo(cx, cy, cx - rad, cy);
        path.lineTo(r.left(), cy);
        break;
    case 0x256F:        // ╯  cima e esquerda
        path.moveTo(cx, r.top());
        path.lineTo(cx, cy - rad);
        path.quadTo(cx, cy, cx - rad, cy);
        path.lineTo(r.left(), cy);
        break;
    default:            // ╰  cima e direita
        path.moveTo(cx, r.top());
        path.lineTo(cx, cy - rad);
        path.quadTo(cx, cy, cx + rad, cy);
        path.lineTo(r.right(), cy);
        break;
    }
    p->save();
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(QPen(color, t, Qt::SolidLine, Qt::FlatCap));
    p->setBrush(Qt::NoBrush);
    p->drawPath(path);
    p->restore();
}

void drawBlock(QPainter *p, const QRectF &r, char32_t c, const QColor &color)
{
    const qreal w = r.width();
    const qreal h = r.height();
    auto fill = [&](qreal x, qreal y, qreal fw, qreal fh) { p->fillRect(QRectF(r.left() + x, r.top() + y, fw, fh), color); };
    if (c == 0x2580) { fill(0, 0, w, h / 2); return; }                          // ▀
    if (c >= 0x2581 && c <= 0x2588) {                                           // ▁..█
        const qreal frac = (c - 0x2580) / 8.0;
        fill(0, h * (1 - frac), w, h * frac);
        return;
    }
    if (c >= 0x2589 && c <= 0x258F) {                                           // ▉..▏
        const qreal frac = (0x2590 - c) / 8.0;
        fill(0, 0, w * frac, h);
        return;
    }
    if (c == 0x2590) { fill(w / 2, 0, w / 2, h); return; }                      // ▐
    if (c >= 0x2591 && c <= 0x2593) {                                           // ░ ▒ ▓
        QColor shade = color;
        shade.setAlphaF(color.alphaF() * ((c - 0x2590) * 0.25f));
        p->fillRect(r, shade);
        return;
    }
    if (c == 0x2594) { fill(0, 0, w, h / 8); return; }                          // ▔
    if (c == 0x2595) { fill(w * 7 / 8, 0, w / 8, h); return; }                  // ▕
    // Quadrantes ▖▗▘▙▚▛▜▝▞▟: bits = cima-esq, cima-dir, baixo-esq, baixo-dir
    static const quint8 quads[10] = {0b0010, 0b0001, 0b1000, 0b1011, 0b1001, 0b1110, 0b1101, 0b0100, 0b0110, 0b0111};
    if (c >= 0x2596 && c <= 0x259F) {
        const quint8 q = quads[c - 0x2596];
        if (q & 0b1000) fill(0, 0, w / 2, h / 2);
        if (q & 0b0100) fill(w / 2, 0, w / 2, h / 2);
        if (q & 0b0010) fill(0, h / 2, w / 2, h / 2);
        if (q & 0b0001) fill(w / 2, h / 2, w / 2, h / 2);
    }
}

}   // namespace

bool isBoxDrawing(char32_t c)
{
    return c >= 0x2500 && c <= 0x259F;
}

void drawBoxGlyph(QPainter *p, char32_t c, const QRectF &cell, const QColor &color)
{
    if (c >= 0x2580) {
        drawBlock(p, cell, c, color);
        return;
    }
    if (c >= 0x256D && c <= 0x2570) {
        drawRounded(p, cell, c, color);
        return;
    }
    Arms a;
    if (armsFor(c, a)) {
        drawArms(p, cell, a, color);
        return;
    }
    // Diagonais (╱ ╲ ╳) e os poucos que faltarem: a própria fonte
    p->drawText(cell, Qt::AlignCenter, QString::fromUcs4(&c, 1));
}

}   // namespace Vox
