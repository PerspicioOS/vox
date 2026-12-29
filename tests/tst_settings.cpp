// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// Preferências: valores padrão, limites, persistência e validação de atalhos.
#include "app/settings.h"

#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

class TestSettings : public QObject
{
    Q_OBJECT

private slots:
    void defaults()
    {
        QTemporaryDir d;
        Settings s(d.filePath(QStringLiteral("Vox.conf")));
        QCOMPARE(s.theme(), QStringLiteral("system"));
        QCOMPARE(s.opacity(), 74);
        QVERIFY(s.blur());
        QCOMPARE(s.colorScheme(), QStringLiteral("perspicio"));
        QCOMPARE(s.startDirectory(), QStringLiteral("inherit"));
        QCOMPARE(s.newTabDirectory(), QStringLiteral("current"));
        QCOMPARE(s.scrollbackLines(), 10000);
        QVERIFY(s.confirmClose());
        QVERIFY(s.confirmPaste());
        QCOMPARE(s.clipboardAccess(), QStringLiteral("ask"));
        QCOMPARE(s.shortcut(QStringLiteral("copy")), QStringLiteral("Ctrl+Shift+C"));
    }

    void persistenceAndLimits()
    {
        QTemporaryDir d;
        const QString file = d.filePath(QStringLiteral("Vox.conf"));
        {
            Settings s(file);
            QSignalSpy changed(&s, &Settings::changed);
            s.setOpacity(10);                      // abaixo do mínimo do PHIG
            s.setScrollbackLines(5000000);
            s.setTheme(QStringLiteral("dark"));
            s.setColorScheme(QStringLiteral("inventado"));
            s.setFontSize(12.3);
            s.setShell(QStringLiteral("/usr/bin/zsh"));
            QVERIFY(changed.count() >= 4);
        }
        Settings s(file);
        QCOMPARE(s.opacity(), 74);
        QCOMPARE(s.scrollbackLines(), Settings::kMaxScrollback);
        QCOMPARE(s.theme(), QStringLiteral("dark"));
        QCOMPARE(s.colorScheme(), QStringLiteral("perspicio"));
        QCOMPARE(s.fontSize(), 12.5);
        QCOMPARE(s.shell(), QStringLiteral("/usr/bin/zsh"));
    }

    void shortcutValidation_data()
    {
        QTest::addColumn<QString>("sequence");
        QTest::addColumn<bool>("accepted");
        QTest::newRow("Ctrl+C é do shell") << QStringLiteral("Ctrl+C") << false;
        QTest::newRow("Ctrl+R é do shell") << QStringLiteral("Ctrl+R") << false;
        QTest::newRow("letra sozinha") << QStringLiteral("T") << false;
        QTest::newRow("Alt+B é do shell") << QStringLiteral("Alt+B") << false;
        QTest::newRow("Ctrl+Shift+Y") << QStringLiteral("Ctrl+Shift+Y") << true;
        QTest::newRow("Ctrl+Alt+T") << QStringLiteral("Ctrl+Alt+T") << true;
        QTest::newRow("F12") << QStringLiteral("F12") << true;
        QTest::newRow("já usado por Copiar") << QStringLiteral("Ctrl+Shift+C") << false;
    }
    void shortcutValidation()
    {
        QFETCH(QString, sequence);
        QFETCH(bool, accepted);
        QTemporaryDir d;
        Settings s(d.filePath(QStringLiteral("Vox.conf")));
        QCOMPARE(s.validateShortcut(QStringLiteral("newTab"), sequence).isEmpty(), accepted);
    }

    void shortcutChangeAndReset()
    {
        QTemporaryDir d;
        Settings s(d.filePath(QStringLiteral("Vox.conf")));
        QSignalSpy spy(&s, &Settings::shortcutsChanged);
        QCOMPARE(s.setShortcut(QStringLiteral("newTab"), QStringLiteral("Ctrl+Alt+T")), QString());
        QCOMPARE(s.shortcut(QStringLiteral("newTab")), QStringLiteral("Ctrl+Alt+T"));
        QVERIFY(!s.setShortcut(QStringLiteral("newTab"), QStringLiteral("Ctrl+Z")).isEmpty());
        QCOMPARE(s.shortcut(QStringLiteral("newTab")), QStringLiteral("Ctrl+Alt+T"));
        s.resetShortcuts();
        QCOMPARE(s.shortcut(QStringLiteral("newTab")), QStringLiteral("Ctrl+Shift+T"));
        QCOMPARE(spy.count(), 2);
        QCOMPARE(s.sequenceFor(Qt::Key_T, int(Qt::ControlModifier | Qt::ShiftModifier)), QStringLiteral("Ctrl+Shift+T"));
    }

    void noShortcutStealsShellKeys()
    {
        // Nenhum atalho padrão pode ser Ctrl+letra sem Shift
        QTemporaryDir d;
        Settings s(d.filePath(QStringLiteral("Vox.conf")));
        for (const QVariant &v : s.shortcutActions()) {
            const QString action = v.toMap().value(QStringLiteral("action")).toString();
            const QString seq = s.defaultShortcut(action);
            QVERIFY2(s.validateShortcut(action, seq).isEmpty(), qPrintable(action + ": " + seq));
        }
    }

    // 0.1.3: Ctrl+C/V como no Windows, links e aviso de comando demorado
    void newBehaviorOptions()
    {
        QTemporaryDir d;
        const QString file = d.filePath(QStringLiteral("Vox.conf"));
        {
            Settings s(file);
            QVERIFY(s.windowsClipboardKeys());      // ligado por padrão (quem vem do Windows)
            QVERIFY(s.openLinks());
            QCOMPARE(s.notifyAfterSeconds(), 10);
            s.setWindowsClipboardKeys(false);
            s.setOpenLinks(false);
            s.setNotifyAfterSeconds(60);
        }
        Settings s(file);
        QVERIFY(!s.windowsClipboardKeys());
        QVERIFY(!s.openLinks());
        QCOMPARE(s.notifyAfterSeconds(), 60);
        s.setNotifyAfterSeconds(0);
        QCOMPARE(s.notifyAfterSeconds(), 0);        // desligado
        s.setNotifyAfterSeconds(7);                 // fora da lista: volta ao padrão
        QCOMPARE(s.notifyAfterSeconds(), 10);
        s.setNotifyAfterSeconds(-5);
        QCOMPARE(s.notifyAfterSeconds(), 10);
    }
};

QTEST_GUILESS_MAIN(TestSettings)
#include "tst_settings.moc"
