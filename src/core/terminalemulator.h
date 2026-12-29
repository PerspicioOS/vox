// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <deque>
#include <vector>

struct VTerm;
struct VTermState;

namespace Vox {

// Cor de uma célula, guardada sem resolver: assim a troca de tema ou de esquema de cores recolore
// também o que já está no histórico.
//   bits 24..31: tipo (0 = padrão, 1 = paleta 0..255, 2 = RGB)
namespace CellColor {
constexpr quint32 Default = 0;
constexpr quint32 IndexedTag = 1u << 24;
constexpr quint32 RgbTag = 2u << 24;
inline quint32 indexed(int i) { return IndexedTag | quint32(i & 0xff); }
inline quint32 rgb(int r, int g, int b) { return RgbTag | quint32(r) << 16 | quint32(g) << 8 | quint32(b); }
inline quint32 kind(quint32 c) { return c & 0xff000000u; }
}

namespace CellAttr {
constexpr quint16 Bold = 1 << 0;
constexpr quint16 Italic = 1 << 1;
constexpr quint16 Underline = 1 << 2;
constexpr quint16 DoubleUnderline = 1 << 3;
constexpr quint16 CurlyUnderline = 1 << 4;
constexpr quint16 Blink = 1 << 5;
constexpr quint16 Reverse = 1 << 6;
constexpr quint16 Conceal = 1 << 7;
constexpr quint16 Strike = 1 << 8;
constexpr quint16 Protected = 1 << 9;      // DECSCA: não é apagado por DECSED/DECSEL
constexpr quint16 WrapPad = 1 << 10;       // sobra na borda: um caractere largo não coube e pulou para a linha de baixo
}

// Uma célula da grade (16 bytes). width 0 = continuação de um caractere largo (CJK, emoji).
struct Cell {
    char32_t ch = 0;            // 0 = vazio
    quint32 fg = CellColor::Default;
    quint32 bg = CellColor::Default;
    quint16 attrs = 0;
    quint8 width = 1;
    quint8 combining = 0;       // 1-based em Line::combining (acentos combinados), 0 = nenhum
};

struct Line {
    QVector<Cell> cells;
    QStringList combining;      // caracteres combinados raros (só existe quando usado)
    bool continuation = false;  // esta linha continua a anterior (quebra automática)
    int extent = 0;             // (tela) colunas [extent, fim) estão vazias com fundo padrão
    // Links criados pelo programa (OSC 8): número do link de cada célula (0 = nenhum). Só existe
    // nas linhas que têm algum link, para não gastar memória nas outras.
    QVector<quint16> links;
};

// Acesso sem cópia a uma linha (para o desenho). Válido até a próxima alteração do emulador.
struct LineView {
    const Cell *cells = nullptr;
    int count = 0;
    const QStringList *combining = nullptr;
    const quint16 *links = nullptr;     // nulo = nenhum link nesta linha; senão, 'count' números
    bool continuation = false;
};

struct SearchMatch {
    qint64 line = -1;           // linha global
    int column = 0;
    int length = 0;             // em colunas
    bool valid() const { return line >= 0; }
};

// Estado do terminal: interpreta a saída do programa (sequências ANSI/VT, UTF-8) com a libvterm
// e guarda a tela atual e o histórico. Não desenha nada (veja TerminalView).
//
// Da libvterm usamos o interpretador e o estado (VTermState: cursor, modos, margens, tabulações,
// conjuntos de caracteres). A grade de células é do Vox (desde a 0.1.1): a camada de tela da
// libvterm (VTermScreen) copiava a tela inteira a cada quebra de linha, e isso era 87% do tempo
// com saídas longas. Aqui as linhas ficam num anel: rolar é girar índices, sem copiar células.
//
// Linhas globais: 0 é a linha mais antiga que já existiu. O histórico guarda as linhas
// [firstLine(), firstLine() + scrollbackCount()), e a tela vem logo depois. Linhas descartadas
// do histórico continuam contando, por isso seleção e busca não "pulam" quando ele enche.
class TerminalEmulator : public QObject
{
    Q_OBJECT

public:
    explicit TerminalEmulator(int rows, int columns, QObject *parent = nullptr);
    ~TerminalEmulator() override;

    // Entrada vinda do programa
    void feed(const QByteArray &data);

    void resize(int rows, int columns);
    int rows() const { return m_rows; }
    int columns() const { return m_cols; }

    // Teclado e mouse (o resultado sai em outputReady)
    void sendKey(int vtermKey, int modifiers);
    void sendChar(char32_t ch, int modifiers);
    void sendPaste(const QString &text);         // usa "bracketed paste" se o programa pediu
    void sendMouseMove(int row, int col, int modifiers);
    void sendMouseButton(int button, bool pressed, int modifiers);
    void focusChanged(bool focused);

    // Histórico
    void setScrollbackLimit(int lines);
    int scrollbackLimit() const { return m_limit; }
    int scrollbackCount() const { return int(m_scrollback.size()); }
    qint64 firstLine() const { return m_dropped; }
    qint64 screenTopLine() const { return m_dropped + qint64(m_scrollback.size()); }
    qint64 lineCount() const { return screenTopLine() + m_rows; }
    void clearScrollback();
    void clearScreen();                          // apaga a tela visível (não envia nada ao programa)

    // Linha global (histórico ou tela). Devolve false se não existir.
    bool line(qint64 globalLine, Line &out) const;
    bool lineView(qint64 globalLine, LineView &out) const;
    // Texto de uma linha; columnOfChar[i] = coluna do i-ésimo QChar
    QString lineText(qint64 globalLine, QVector<int> *columnOfChar = nullptr) const;
    // Texto entre duas posições (inclusive), sem espaços sobrando no fim das linhas
    QString text(qint64 fromLine, int fromCol, qint64 toLine, int toCol) const;

    SearchMatch find(const QString &query, qint64 fromLine, int fromCol, bool backward) const;

    // Cursor e modos pedidos pelo programa
    int cursorRow() const;
    int cursorColumn() const;
    bool cursorVisible() const { return m_cursorVisible; }
    int cursorShape() const { return m_cursorShape; }        // 0 = do usuário, 1 bloco, 2 sublinhado, 3 barra
    // -1 = segue o usuário; 0/1 = o programa pediu cursor fixo/piscando (DECSCUSR)
    int cursorBlinkOverride() const { return m_cursorBlinkSet ? (m_cursorBlink ? 1 : 0) : -1; }
    bool altScreen() const { return m_altScreen; }
    int mouseMode() const { return m_mouseMode; }            // 0 = nenhum (VTERM_PROP_MOUSE_*)
    bool reverseVideo() const { return m_reverse; }
    QString title() const { return m_title; }

    // Linhas da tela que mudaram desde a última chamada (para redesenhar só o necessário).
    // Devolve false se nada mudou. full = a tela toda (rolagem, troca de tela, redimensionamento).
    bool takeDamage(int &firstRow, int &lastRow, bool &full);
    QString reportedDirectory() const { return m_reportedDir; }   // OSC 7

    // Links criados pelo programa (OSC 8, como em "ls --hyperlink"): endereço do link na
    // posição, ou vazio. 'start'/'length' (opcionais) = colunas do trecho com o mesmo link.
    QString hyperlinkAt(qint64 globalLine, int column, int *start = nullptr, int *length = nullptr) const;
    QString hyperlink(quint16 id) const;
    static constexpr int kMaxHyperlinkLength = 2048;        // endereços maiores são ignorados
    static constexpr int kMaxHyperlinkBytes = 4 * 1024 * 1024;   // memória máxima para endereços

signals:
    void outputReady(const QByteArray &data);    // vai para o programa
    void contentChanged();
    void scrolledIntoHistory(int lines);         // linhas que saíram da tela para o histórico
    void titleChanged();
    void directoryReported();
    void bell();
    void modesChanged();
    void clipboardWriteRequested(const QString &text);   // OSC 52 (o Vox pede autorização)

private:
    friend struct EmulatorCallbacks;     // callbacks da libvterm (no .cpp)

    // Uma tela (principal ou alternativa): linhas físicas + mapa linha visível -> física
    struct Grid {
        std::vector<Line> rows;
        std::vector<int> map;
        Line &row(int r) { return rows[size_t(map[size_t(r)])]; }
        const Line &row(int r) const { return rows[size_t(map[size_t(r)])]; }
    };

    Grid &grid() { return m_altActive ? m_alt : m_primary; }
    const Grid &grid() const { return m_altActive ? m_alt : m_primary; }
    Cell blankCell() const;
    void clearRow(Line &row);
    static void splitWideAt(Cell *cells, int from, int to, int cols);
    void syncContinuation(int fromRow, int toRow);
    void pushToScrollback(const Line &row);
    void copyCell(Line &dst, int dstCol, const Line &src, int srcCol);
    void resizeGrid(Grid &g, bool primary, bool active, int newRows, int newCols, void *fields);
    void trimScrollback();
    void flushOutput();

    VTerm *m_vt = nullptr;
    VTermState *m_state = nullptr;
    int m_rows;
    int m_cols;

    Grid m_primary;
    Grid m_alt;
    bool m_altActive = false;

    // Caneta atual (atributos das próximas letras)
    quint32 m_penFg = CellColor::Default;
    quint32 m_penBg = CellColor::Default;
    quint16 m_penAttrs = 0;

    std::deque<Line> m_scrollback;
    qint64 m_dropped = 0;
    int m_limit = 10000;
    int m_pushedSinceFeed = 0;

    int m_cursorRow = 0;
    int m_cursorCol = 0;
    bool m_cursorVisible = true;
    int m_cursorShape = 0;
    bool m_cursorBlink = false;
    bool m_cursorBlinkSet = false;
    bool m_altScreen = false;
    int m_mouseMode = 0;
    bool m_reverse = false;

    QByteArray m_titleBuffer;
    QString m_title;
    QByteArray m_oscBuffer;
    // OSC 8: endereços já vistos (o número é a posição + 1), caneta atual
    std::vector<QString> m_links;
    QHash<QString, quint16> m_linkIds;
    qint64 m_linkBytes = 0;
    quint16 m_penLink = 0;
    void setHyperlink(const QByteArray &params);
    QString m_reportedDir;
    QByteArray m_selectionBuffer;
    char m_selectionScratch[4096];
    QByteArray m_outputBuffer;
    bool m_inFeed = false;
    bool m_restoreCursorPref = false;

    // Região alterada (linhas da tela)
    int m_damageFirst = -1;
    int m_damageLast = -1;
    bool m_damageFull = true;
    void damageRows(int first, int last)
    {
        if (m_damageFirst < 0 || first < m_damageFirst) m_damageFirst = first;
        if (last > m_damageLast) m_damageLast = last;
    }
};

}   // namespace Vox
