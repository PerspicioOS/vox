// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
//
// voxbench: medições de desempenho do Vox, reproduzíveis em qualquer máquina.
//
//   voxbench                 todas as medições, 27 x 115 (janela padrão)
//   voxbench 40 160          outro tamanho de tela (linhas colunas)
//   voxbench 27 115 seq      só uma medição (seq, longo, cores, telas, unicode, desenho)
//   voxbench snap PASTA      salva quadros de referência em PNG (comparação visual entre versões)
//
// 1) Emulação: o mesmo fluxo de bytes que o programa escreveria no PTY, entregue ao emulador em
//    blocos de 64 KiB (sem processo, sem tela): mede só o motor (libvterm + células + histórico).
// 2) Desenho: tempo médio para desenhar um quadro da área do terminal (QPainter num QImage do
//    tamanho da área), com conteúdos diferentes.
#include "core/terminalemulator.h"
#include "core/terminalsession.h"
#include "ui/terminalview.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QTextStream>

#include <cstdio>
#include <functional>

using Vox::TerminalEmulator;

namespace {

int g_rows = 27;
int g_cols = 115;

QByteArray seqOutput(int n)
{
    QByteArray b;
    b.reserve(n * 9);
    for (int i = 1; i <= n; ++i) {
        b += QByteArray::number(i);
        b += "\r\n";
    }
    return b;
}

QByteArray longLines(int n)
{
    QByteArray b;
    static const char alpha[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < n; ++i) {
        for (int c = 0; c < 76; ++c)
            b += alpha[(i * 7 + c * 13) % 64];
        b += "\r\n";
    }
    return b;
}

QByteArray coloredLines(int n)
{
    // Parecido com "ls --color -l" e com saída de compiladores: cor a cada palavra
    QByteArray b;
    for (int i = 0; i < n; ++i) {
        b += "\x1b[0m-rw-r--r-- 1 ana ana ";
        b += "\x1b[1;34m" + QByteArray::number(i * 37 % 100000) + "\x1b[0m ";
        b += "dez 19 16:05 ";
        b += "\x1b[38;5;" + QByteArray::number(16 + i % 216) + "marquivo_" + QByteArray::number(i) + ".txt";
        b += "\x1b[0m \x1b[48;2;20;40;60m destaque \x1b[0m\r\n";
    }
    return b;
}

QByteArray fullScreenRedraws(int frames)
{
    // Como htop/top/vim: tela alternativa, cursor posicionado, linhas reescritas
    QByteArray b = "\x1b[?1049h";
    for (int f = 0; f < frames; ++f) {
        b += "\x1b[H";
        for (int r = 1; r <= g_rows; ++r) {
            b += "\x1b[" + QByteArray::number(r) + ";1H";
            b += (r % 3 == 0) ? "\x1b[7m" : "\x1b[32m";
            QByteArray line = "Linha " + QByteArray::number(r) + " quadro " + QByteArray::number(f) + " ";
            while (line.size() < g_cols - 1)
                line += '.';
            b += line + "\x1b[0m\x1b[K";
        }
    }
    b += "\x1b[?1049l";
    return b;
}

QByteArray unicodeLines(int n)
{
    const QByteArray l = QStringLiteral("Ação, coração, João — 日本語 中文 한국어 — ═╬═ ┌─┐ █▓▒░ é ñ ü ß\r\n").toUtf8();
    QByteArray b;
    for (int i = 0; i < n; ++i)
        b += l;
    return b;
}

struct Result {
    double ms;
    double mbps;
    double linesPerSec;
};

Result emulate(const QByteArray &data, int lines, int scrollback)
{
    TerminalEmulator e(g_rows, g_cols);
    e.setScrollbackLimit(scrollback);
    QElapsedTimer t;
    t.start();
    for (qsizetype off = 0; off < data.size(); off += 65536)
        e.feed(QByteArray::fromRawData(data.constData() + off, qMin<qsizetype>(65536, data.size() - off)));
    const double ms = t.nsecsElapsed() / 1e6;
    return {ms, data.size() / 1048576.0 / (ms / 1000.0), lines / (ms / 1000.0)};
}

void line(const char *name, const Result &r, int lines)
{
    std::printf("  %-34s %9.1f ms %8.1f MB/s %12.0f linhas/s\n", name, r.ms, r.mbps,
                lines > 0 ? r.linesPerSec : 0.0);
}

double paintFrame(const QByteArray &content, bool dark, int frames)
{
    TerminalEmulator e(g_rows, g_cols);
    e.setScrollbackLimit(10000);
    e.feed(content);
    TerminalView view;
    view.setEmulatorForTesting(&e);
    view.setDarkTheme(dark);
    // Tamanho da área para g_rows x g_cols com a fonte atual
    const int w = int(g_cols * view.cellWidth() + 2 * view.horizontalPadding()) + 1;
    const int h = int(g_rows * view.cellHeight() + 2 * view.verticalPadding()) + 1;
    view.setSize(QSizeF(w, h));
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    // aquecimento (caches de fonte)
    for (int i = 0; i < 5; ++i) {
        img.fill(Qt::transparent);
        QPainter p(&img);
        view.paint(&p);
    }
    QElapsedTimer t;
    t.start();
    for (int i = 0; i < frames; ++i) {
        img.fill(Qt::transparent);
        QPainter p(&img);
        view.paint(&p);
    }
    return t.nsecsElapsed() / 1e6 / frames;
}

QByteArray attributeSample()
{
    QByteArray b;
    b += "\x1b[1mnegrito\x1b[0m \x1b[3mitalico\x1b[0m \x1b[4msublinhado\x1b[0m \x1b[9mriscado\x1b[0m "
         "\x1b[7mreverso\x1b[0m \x1b[1;3mnegrito-italico\x1b[0m \x1b[21mduplo\x1b[0m\r\n";
    for (int i = 0; i < 16; ++i)
        b += "\x1b[48;5;" + QByteArray::number(i) + "m  ";
    b += "\x1b[0m\r\n";
    for (int i = 0; i < 16; ++i)
        b += "\x1b[38;5;" + QByteArray::number(i) + "mAb";
    b += "\x1b[0m\r\n";
    for (int i = 0; i < 64; ++i)
        b += "\x1b[48;2;" + QByteArray::number(i * 4) + ";40;" + QByteArray::number(255 - i * 4) + "m ";
    b += "\x1b[0m\r\n";
    b += QStringLiteral("Ação ção ü ß ñ é (e\u0301) — 日本語 中文 한국어 😀 ✓ → ★\r\n").toUtf8();
    b += QStringLiteral("╭──╮ ┌┬┐ ╔═╦═╗ ━┃━ ├─┼─┤ ░▒▓█ ▀▄▌▐ ▖▗▘▝\r\n").toUtf8();
    b += "\x1b[31mvermelho \x1b[32mverde \x1b[33mamarelo \x1b[34mazul \x1b[35mmagenta \x1b[36mciano\x1b[0m\r\n";
    b += "ana@pc:~$ ls -la\r\n";
    b += "\x1b[1;34mPasta\x1b[0m  arquivo.txt  \x1b[1;32mscript.sh\x1b[0m\r\n";
    b += "ana@pc:~$ ";
    return b;
}

void snapshot(const QString &dir)
{
    struct Case { const char *name; QByteArray content; bool dark; QString scheme; };
    const QList<Case> cases = {
        {"atributos-escuro", attributeSample(), true, QStringLiteral("perspicio")},
        {"atributos-claro", attributeSample(), false, QStringLiteral("perspicio")},
        {"atributos-solarized", attributeSample(), true, QStringLiteral("solarized-dark")},
        {"seq", seqOutput(500), true, QStringLiteral("perspicio")},
        {"coloridas", coloredLines(60), true, QStringLiteral("tango")},
        {"unicode", unicodeLines(40), false, QStringLiteral("perspicio")},
        {"htop", fullScreenRedraws(1).left(fullScreenRedraws(1).size() - 8), true, QStringLiteral("perspicio")},
    };
    for (const Case &k : cases) {
        TerminalEmulator e(g_rows, g_cols);
        e.feed(k.content);
        TerminalView view;
        view.setEmulatorForTesting(&e);
        view.setDarkTheme(k.dark);
        view.setColorScheme(k.scheme);
        view.setCursorBlink(false);
        const int w = int(g_cols * view.cellWidth() + 2 * view.horizontalPadding()) + 1;
        const int h = int(g_rows * view.cellHeight() + 2 * view.verticalPadding()) + 1;
        view.setSize(QSizeF(w, h));
        QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
        img.fill(k.dark ? QColor(23, 25, 31) : QColor(247, 247, 250));
        QPainter p(&img);
        view.paint(&p);
        p.end();
        img.save(dir + QLatin1Char('/') + QLatin1String(k.name) + QStringLiteral(".png"));
    }
    std::printf("%lld quadros salvos em %s\n", (long long)cases.size(), qPrintable(dir));
}

}   // namespace

int main(int argc, char **argv)
{
    qputenv("QT_QPA_PLATFORM", qgetenv("QT_QPA_PLATFORM").isEmpty() ? "offscreen" : qgetenv("QT_QPA_PLATFORM"));
    QGuiApplication app(argc, argv);
    if (argc >= 3 && QByteArray(argv[1]) == "snap") {
        snapshot(QString::fromLocal8Bit(argv[2]));
        return 0;
    }
    if (argc >= 3) {
        g_rows = qMax(2, atoi(argv[1]));
        g_cols = qMax(10, atoi(argv[2]));
    }
    const QByteArray only = argc >= 4 ? QByteArray(argv[3]) : QByteArray();
    auto want = [&](const char *name) { return only.isEmpty() || only == name; };
    std::printf("voxbench (Vox %s) - tela %d x %d\n\n", VOX_VERSION, g_rows, g_cols);

    std::printf("Emulação (histórico de 10 000 linhas):\n");
    const int seqN = qEnvironmentVariableIntValue("VOXBENCH_SEQ") > 0 ? qEnvironmentVariableIntValue("VOXBENCH_SEQ") : 2000000;
    if (want("seq"))
        line(QByteArray("seq 1 " + QByteArray::number(seqN)).constData(), emulate(seqOutput(seqN), seqN, 10000), seqN);
    if (want("longo"))
        line("40 MB em linhas de 76 caracteres", emulate(longLines(530000), 530000, 10000), 530000);
    if (want("cores"))
        line("200 mil linhas coloridas", emulate(coloredLines(200000), 200000, 10000), 200000);
    if (want("telas"))
        line("3000 telas redesenhadas (tipo htop)", emulate(fullScreenRedraws(3000), 0, 10000), 0);
    if (want("unicode"))
        line("300 mil linhas Unicode", emulate(unicodeLines(300000), 300000, 10000), 300000);
    if (!want("desenho"))
        return 0;

    std::printf("\nDesenho de um quadro (media de 200):\n");
    const QByteArray seqTail = seqOutput(5000);
    std::printf("  %-34s %9.2f ms\n", "numeros (seq), tema escuro", paintFrame(seqTail, true, 200));
    std::printf("  %-34s %9.2f ms\n", "texto longo, tema claro", paintFrame(longLines(500), false, 200));
    std::printf("  %-34s %9.2f ms\n", "linhas coloridas", paintFrame(coloredLines(500), true, 200));
    std::printf("  %-34s %9.2f ms\n", "Unicode e linhas de caixa", paintFrame(unicodeLines(500), true, 200));
    return 0;
}
