// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QPointer>
#include <QHash>
#include <QQuickPaintedItem>
#include <QRawFont>
#include <QTimer>

#include <array>

#include "core/colorscheme.h"
#include "core/terminalemulator.h"

class TerminalSession;

// A área do terminal: desenha a grade de caracteres e cuida de teclado, mouse, seleção, rolagem
// do histórico e pesquisa. O fundo padrão é transparente: o vidro da janela aparece por trás.
class TerminalView : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(TerminalSession *session READ session WRITE setSession NOTIFY sessionChanged)

    // Aparência
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY fontChanged)
    Q_PROPERTY(qreal fontPointSize READ fontPointSize WRITE setFontPointSize NOTIFY fontChanged)
    Q_PROPERTY(QString colorScheme READ colorScheme WRITE setColorScheme NOTIFY appearanceChanged)
    Q_PROPERTY(bool darkTheme READ darkTheme WRITE setDarkTheme NOTIFY appearanceChanged)
    Q_PROPERTY(int cursorStyle READ cursorStyle WRITE setCursorStyle NOTIFY appearanceChanged)   // 0 bloco, 1 sublinhado, 2 barra
    Q_PROPERTY(bool cursorBlink READ cursorBlink WRITE setCursorBlink NOTIFY appearanceChanged)
    Q_PROPERTY(QColor selectionColor READ selectionColor WRITE setSelectionColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor highlightColor READ highlightColor WRITE setHighlightColor NOTIFY appearanceChanged)
    Q_PROPERTY(bool confirmPaste READ confirmPaste WRITE setConfirmPaste NOTIFY appearanceChanged)
    Q_PROPERTY(qreal horizontalPadding READ horizontalPadding WRITE setHorizontalPadding NOTIFY layoutChanged)
    Q_PROPERTY(qreal verticalPadding READ verticalPadding WRITE setVerticalPadding NOTIFY layoutChanged)

    // Estado (leitura)
    Q_PROPERTY(int rows READ rows NOTIFY layoutChanged)
    Q_PROPERTY(int columns READ columns NOTIFY layoutChanged)
    Q_PROPERTY(qreal cellWidth READ cellWidth NOTIFY layoutChanged)
    Q_PROPERTY(qreal cellHeight READ cellHeight NOTIFY layoutChanged)
    Q_PROPERTY(int scrollOffset READ scrollOffset WRITE setScrollOffset NOTIFY scrollChanged)
    Q_PROPERTY(int maxScrollOffset READ maxScrollOffset NOTIFY scrollChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(bool mouseTracking READ mouseTracking NOTIFY modesChanged)
    Q_PROPERTY(QColor backgroundColor READ backgroundColor NOTIFY appearanceChanged)   // inválida = vidro
    Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY searchChanged)
    Q_PROPERTY(bool searchFound READ searchFound NOTIFY searchChanged)

public:
    explicit TerminalView(QQuickItem *parent = nullptr);
    ~TerminalView() override;

    TerminalSession *session() const { return m_session; }
    void setSession(TerminalSession *session);
    // Só para testes e medições (voxbench): mostra um emulador sem sessão nem processo
    void setEmulatorForTesting(Vox::TerminalEmulator *emulator);

    QString fontFamily() const { return m_font.family(); }
    void setFontFamily(const QString &family);
    qreal fontPointSize() const { return m_font.pointSizeF(); }
    void setFontPointSize(qreal size);
    QString colorScheme() const { return m_schemeId; }
    void setColorScheme(const QString &id);
    bool darkTheme() const { return m_dark; }
    void setDarkTheme(bool dark);
    int cursorStyle() const { return m_cursorStyle; }
    void setCursorStyle(int style);
    bool cursorBlink() const { return m_cursorBlinkPref; }
    void setCursorBlink(bool blink);
    QColor selectionColor() const { return m_selectionColor; }
    void setSelectionColor(const QColor &c);
    QColor highlightColor() const { return m_highlightColor; }
    void setHighlightColor(const QColor &c);
    bool confirmPaste() const { return m_confirmPaste; }
    void setConfirmPaste(bool on);
    qreal horizontalPadding() const { return m_padX; }
    void setHorizontalPadding(qreal p);
    qreal verticalPadding() const { return m_padY; }
    void setVerticalPadding(qreal p);

    int rows() const { return m_rows; }
    int columns() const { return m_cols; }
    qreal cellWidth() const { return m_cellW; }
    qreal cellHeight() const { return m_cellH; }
    int scrollOffset() const { return m_scrollOffset; }
    void setScrollOffset(int offset);
    int maxScrollOffset() const;
    bool hasSelection() const { return m_selActive; }
    bool mouseTracking() const;
    QColor backgroundColor() const { return m_palette.background; }
    QString searchText() const { return m_searchText; }
    void setSearchText(const QString &text);
    bool searchFound() const { return m_match.valid(); }

    Q_INVOKABLE QString selectedText() const;
    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    // Cola da área de transferência (ou da seleção do mouse). Se o texto tiver várias linhas ou
    // caracteres de controle e confirm for verdadeiro, emite pasteNeedsConfirmation.
    Q_INVOKABLE void paste(bool fromPrimarySelection, bool confirm);
    Q_INVOKABLE void pasteConfirmed(const QString &text);
    Q_INVOKABLE bool findNext(bool backward);
    Q_INVOKABLE void scrollToBottom();
    Q_INVOKABLE void scrollLines(int lines);

    void paint(QPainter *painter) override;

signals:
    void sessionChanged();
    void fontChanged();
    void appearanceChanged();
    void layoutChanged();
    void scrollChanged();
    void selectionChanged();
    void modesChanged();
    void searchChanged();
    void contextMenuRequested(qreal x, qreal y);
    void pasteNeedsConfirmation(const QString &text, int lines, bool hadControlChars);
    void zoomRequested(int steps);

protected:
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void keyPressEvent(QKeyEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void hoverMoveEvent(QHoverEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    bool event(QEvent *event) override;

private:
    struct GridPos {
        qint64 line = 0;        // linha global
        int col = 0;
    };

    void updateFontMetrics();
    void updateGridSize();
    void applyPalette();
    void restartBlink();
    void onContentChanged();
    void onScrolledIntoHistory(int lines);
    GridPos posAt(const QPointF &p, bool clampToGrid = true) const;
    bool screenCellAt(const QPointF &p, int &row, int &col) const;
    bool forwardMouseToProgram(Qt::KeyboardModifiers mods) const;
    void updateSelection(const GridPos &to);
    void expandSelection();
    bool isSelected(qint64 line, int col) const;
    void setPrimarySelection();
    void ensureLineVisible(qint64 line);
    void autoScrollTick();

    QPointer<TerminalSession> m_session;
    Vox::TerminalEmulator *m_emu = nullptr;

    QFont m_font;
    QFont m_boldFont;
    QFont m_italicFont;
    QFont m_boldItalicFont;
    qreal m_cellW = 8;
    qreal m_cellH = 16;
    qreal m_ascent = 12;
    qreal m_padX = 12;
    qreal m_padY = 8;
    int m_rows = 24;
    int m_cols = 80;

    QString m_schemeId = QStringLiteral("perspicio");
    bool m_dark = true;
    Vox::Palette m_palette;
    QColor m_selectionColor = QColor(61, 166, 247, 97);
    QColor m_highlightColor = QColor(61, 166, 247, 160);

    int m_cursorStyle = 0;
    bool m_cursorBlinkPref = true;
    bool m_blinkOn = true;
    QTimer m_blinkTimer;
    bool m_focused = false;

    int m_scrollOffset = 0;

    // Seleção (posições globais, inclusive)
    bool m_selActive = false;
    bool m_selecting = false;
    int m_selMode = 0;              // 0 caractere, 1 palavra, 2 linha
    GridPos m_selAnchor;
    GridPos m_selStart;
    GridPos m_selEnd;
    QPointF m_pressPos;
    QElapsedTimer m_lastClick;
    int m_clickCount = 0;
    QTimer m_autoScroll;
    int m_autoScrollDir = 0;

    bool m_confirmPaste = true;
    int m_wheelAccum = 0;
    int m_lastScrollbackCount = 0;
    int m_mouseButtonsToProgram = 0;   // botões pressionados que foram enviados ao programa

    QString m_preedit;
    QString m_searchText;
    Vox::SearchMatch m_match;

    QTimer m_resizeTimer;

    // Desenho: glifos já convertidos, buffers reaproveitados, linhas a redesenhar
    struct GlyphCache {
        static constexpr quint32 kUnknown = 0xffffffffu;
        QRawFont raw;
        std::array<quint32, 128> ascii{};
        QHash<char32_t, quint32> other;
        quint32 glyph(char32_t c);
        quint32 lookup(char32_t c) const;
    };
    void prepareGlyphCaches(QPainter *p);
    void invalidateGlyphCaches();
    void scheduleUpdate(bool full, int firstRow = 0, int lastRow = -1);
    void updateAll();
    void updateCursorArea();
    void updatePolish() override;

    GlyphCache m_glyphs[4];
    int m_glyphDpi = -1;
    QVector<quint32> m_glyphIndexes;
    QVector<QPointF> m_glyphPositions;
    int m_cursorViewRow = -1;          // linha onde o cursor foi desenhado por último
    bool m_scrollSignalPending = false;
};
