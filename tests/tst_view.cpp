// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// A área do terminal de verdade, numa janela fora da tela, ligada a um programa num PTY (cat):
// Ctrl+C/Ctrl+V como no Windows, Ctrl+clique em links e arrastar arquivos (0.1.3).
#include "core/terminalemulator.h"
#include "core/terminalsession.h"
#include "ui/terminalview.h"

#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QMimeData>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Vox;

class TestView : public QObject
{
    Q_OBJECT

    QQuickWindow *m_window = nullptr;
    TerminalView *m_view = nullptr;
    TerminalSession *m_session = nullptr;
    QTemporaryDir m_dir;

    TerminalEmulator *emu() const { return m_session->emulator(); }

    QString screenText() const
    {
        return emu()->text(emu()->screenTopLine(), 0, emu()->lineCount() - 1, emu()->columns() - 1);
    }

    void key(int k, Qt::KeyboardModifiers mods, const QString &text = QString())
    {
        QKeyEvent press(QEvent::KeyPress, k, mods, text);
        QCoreApplication::sendEvent(m_view, &press);
        QKeyEvent release(QEvent::KeyRelease, k, mods, text);
        QCoreApplication::sendEvent(m_view, &release);
    }

    // Centro da célula (linha da tela, coluna)
    QPointF cellCenter(int row, int col) const
    {
        return QPointF(m_view->horizontalPadding() + (col + 0.5) * m_view->cellWidth(),
                       m_view->verticalPadding() + (row + 0.5) * m_view->cellHeight());
    }

    void click(const QPointF &p, Qt::KeyboardModifiers mods)
    {
        QMouseEvent press(QEvent::MouseButtonPress, p, m_view->mapToScene(p), m_view->mapToGlobal(p),
                          Qt::LeftButton, Qt::LeftButton, mods);
        QCoreApplication::sendEvent(m_view, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, p, m_view->mapToScene(p), m_view->mapToGlobal(p),
                            Qt::LeftButton, Qt::NoButton, mods);
        QCoreApplication::sendEvent(m_view, &release);
    }

    // Escreve na tela como se fosse saída do programa e devolve a linha da tela onde ficou
    int show(const QByteArray &output)
    {
        emu()->feed("\r\n");
        const int row = emu()->cursorRow();
        emu()->feed(output);
        return row;
    }

    void startSession()
    {
        delete m_session;
        m_session = new TerminalSession;
        m_session->setCommand({QStringLiteral("/bin/cat")});
        m_session->setInitialDirectory(m_dir.path());
        m_view->setSession(m_session);
        m_view->setSize(QSizeF(800, 420));
        m_view->setSize(QSizeF(801, 420));          // garante o aviso de tamanho (inicia o processo)
        QTRY_VERIFY_WITH_TIMEOUT(m_session->running(), 5000);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_window = new QQuickWindow;
        m_window->resize(820, 440);
        m_view = new TerminalView(m_window->contentItem());
        m_view->setPosition(QPointF(0, 0));
        startSession();
    }

    void cleanupTestCase()
    {
        m_view->setSession(nullptr);
        delete m_session;
        delete m_window;
    }

    // ---------- 1) Ctrl+C e Ctrl+V ----------
    void ctrlCCopiesSelection()
    {
        show("texto para copiar");
        m_view->selectAll();
        QVERIFY(m_view->hasSelection());
        QGuiApplication::clipboard()->clear();
        key(Qt::Key_C, Qt::ControlModifier, QStringLiteral("\x03"));
        QVERIFY(QGuiApplication::clipboard()->text().contains(QStringLiteral("texto para copiar")));
        QVERIFY(!m_view->hasSelection());               // copiou e tirou a seleção
        QTest::qWait(300);
        QVERIFY(m_session->running());                  // o programa não foi interrompido
    }

    void ctrlVPastes()
    {
        QGuiApplication::clipboard()->setText(QStringLiteral("colado123"));
        key(Qt::Key_V, Qt::ControlModifier, QStringLiteral("\x16"));
        QTRY_VERIFY(screenText().contains(QStringLiteral("colado123")));   // eco do terminal
    }

    void ctrlVInFullScreenProgramGoesToProgram()
    {
        QGuiApplication::clipboard()->setText(QStringLiteral("naodevecolar"));
        emu()->feed("\x1b[?1049h");                     // tela alternativa, como o vim faz
        QVERIFY(emu()->altScreen());
        key(Qt::Key_V, Qt::ControlModifier, QStringLiteral("\x16"));
        QTest::qWait(400);
        QVERIFY(!screenText().contains(QStringLiteral("naodevecolar")));
        emu()->feed("\x1b[?1049l");
    }

    void optionOffKeepsClassicBehavior()
    {
        m_view->setWindowsClipboardKeys(false);
        QGuiApplication::clipboard()->setText(QStringLiteral("tambemnao"));
        key(Qt::Key_V, Qt::ControlModifier, QStringLiteral("\x16"));
        QTest::qWait(400);
        QVERIFY(!screenText().contains(QStringLiteral("tambemnao")));
        m_view->setWindowsClipboardKeys(true);
    }

    // ---------- 2) Links ----------
    void ctrlClickOpensUrl()
    {
        QSignalSpy spy(m_view, &TerminalView::linkActivated);
        const int row = show("visite https://perspicioos.github.io/vox agora");
        click(cellCenter(row, 3), Qt::NoModifier);      // sem Ctrl: seleção normal
        QCOMPARE(spy.count(), 0);
        click(cellCenter(row, 12), Qt::ControlModifier);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("https://perspicioos.github.io/vox"));
        QCOMPARE(spy.at(0).at(2).toBool(), false);
        click(cellCenter(row, 2), Qt::ControlModifier); // em "visite": não é link
        QCOMPARE(spy.count(), 1);
    }

    void ctrlClickOnWrappedUrl()
    {
        QSignalSpy spy(m_view, &TerminalView::linkActivated);
        const int cols = emu()->columns();
        const QByteArray url = "https://exemplo.org/" + QByteArray(cols, 'a');
        const int row = show(url);
        click(cellCenter(row + 1, 5), Qt::ControlModifier);   // na segunda linha do endereço
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toString(), QString::fromLatin1(url));
    }

    void ctrlClickOnExistingFile()
    {
        QFile f(m_dir.filePath(QStringLiteral("notas.txt")));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QSignalSpy spy(m_view, &TerminalView::linkActivated);
        QTRY_COMPARE(m_session->currentDirectory(), m_dir.path());
        const int row = show("Documentos  notas.txt  inexistente.txt");
        click(cellCenter(row, 14), Qt::ControlModifier);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toString(), m_dir.filePath(QStringLiteral("notas.txt")));
        click(cellCenter(row, 26), Qt::ControlModifier); // não existe: não é link
        QCOMPARE(spy.count(), 1);
        // O menu de contexto pergunta a mesma coisa
        const QVariantMap m = m_view->linkAt(cellCenter(row, 14).x(), cellCenter(row, 14).y());
        QCOMPARE(m.value(QStringLiteral("target")).toString(), m_dir.filePath(QStringLiteral("notas.txt")));
        QVERIFY(m_view->linkAt(cellCenter(row, 26).x(), cellCenter(row, 26).y()).isEmpty());
    }

    void ctrlClickOnProgramLink()
    {
        QSignalSpy spy(m_view, &TerminalView::linkActivated);
        const int row = show("\x1b]8;;https://exemplo.org/real\x1b\\clique aqui\x1b]8;;\x1b\\");
        click(cellCenter(row, 4), Qt::ControlModifier);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("https://exemplo.org/real"));
        QCOMPARE(spy.at(0).at(1).toString(), QStringLiteral("clique aqui"));
        QCOMPARE(spy.at(0).at(2).toBool(), true);       // a janela mostra o endereço e pergunta
    }

    void linksOffDoesNothing()
    {
        m_view->setOpenLinks(false);
        QSignalSpy spy(m_view, &TerminalView::linkActivated);
        const int row = show("https://exemplo.org");
        click(cellCenter(row, 3), Qt::ControlModifier);
        QCOMPARE(spy.count(), 0);
        m_view->setOpenLinks(true);
    }

    // ---------- 3) Arrastar e soltar ----------
    void dropFilesPastesQuotedPaths()
    {
        emu()->feed("\r\n");
        m_view->dropUrls({QUrl::fromLocalFile(QStringLiteral("/tmp/Meus Documentos")).toString(),
                          QUrl::fromLocalFile(QStringLiteral("/tmp/foto.png")).toString()});
        QTRY_VERIFY(screenText().contains(QStringLiteral("'/tmp/Meus Documentos' /tmp/foto.png")));
    }

    void dropEventFromFileManager()
    {
        auto *md = new QMimeData;
        md->setUrls({QUrl::fromLocalFile(QStringLiteral("/tmp/arrastado.txt"))});
        const QPointF p = cellCenter(2, 2);
        QDragEnterEvent enter(p.toPoint(), Qt::CopyAction | Qt::MoveAction, md, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(m_view, &enter);
        QVERIFY(enter.isAccepted());
        QCOMPARE(enter.dropAction(), Qt::CopyAction);    // nunca "mover": o original fica onde está
        QDropEvent drop(p, Qt::CopyAction | Qt::MoveAction, md, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(m_view, &drop);
        QVERIFY(drop.isAccepted());
        QCOMPARE(drop.dropAction(), Qt::CopyAction);
        QTRY_VERIFY(screenText().contains(QStringLiteral("/tmp/arrastado.txt")));
        delete md;
    }

    void moveOnlyDragIsRefused()
    {
        auto *md = new QMimeData;
        md->setUrls({QUrl::fromLocalFile(QStringLiteral("/tmp/so-mover.txt"))});
        const QPointF p = cellCenter(2, 2);
        QDragEnterEvent enter(p.toPoint(), Qt::MoveAction, md, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(m_view, &enter);
        QVERIFY(!enter.isAccepted());
        QDropEvent drop(p, Qt::MoveAction, md, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(m_view, &drop);
        QVERIFY(!drop.isAccepted());
        QTest::qWait(300);
        QVERIFY(!screenText().contains(QStringLiteral("so-mover")));
        delete md;
    }

    void unsafeNameIsRejected()
    {
        QSignalSpy rejected(m_view, &TerminalView::dropRejected);
        m_view->dropUrls({QStringLiteral("file:///tmp/a%0Arm%20-rf")});
        QCOMPARE(rejected.count(), 1);
        QTest::qWait(300);
        QVERIFY(!screenText().contains(QStringLiteral("rm -rf")));
    }

    void droppedTextWithNewlineAsksFirst()
    {
        QSignalSpy ask(m_view, &TerminalView::pasteNeedsConfirmation);
        auto *md = new QMimeData;
        md->setText(QStringLiteral("echo um\necho dois\n"));
        QDropEvent drop(cellCenter(2, 2), Qt::CopyAction, md, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(m_view, &drop);
        QCOMPARE(ask.count(), 1);
        delete md;
    }

    // Por último: Ctrl+C sem seleção interrompe o programa (como sempre)
    void ctrlCWithoutSelectionInterrupts()
    {
        m_view->clearSelection();
        key(Qt::Key_C, Qt::ControlModifier, QStringLiteral("\x03"));
        QTRY_VERIFY_WITH_TIMEOUT(!m_session->running(), 5000);
    }
};

QTEST_MAIN(TestView)
#include "tst_view.moc"
