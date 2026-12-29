// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QElapsedTimer>
#include <QTimer>

#include "core/commandtracker.h"

class PtyProcess;

namespace Vox {
class TerminalEmulator;
}

// Uma sessão de terminal (uma aba): o processo no PTY + o estado do emulador.
//
// O processo só é iniciado quando a área do terminal informa o tamanho (linhas e colunas), para o
// shell já nascer com a medida certa. Cada sessão é independente: fechar uma não afeta as outras.
class TerminalSession : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    // Configuração (antes de iniciar)
    Q_PROPERTY(QString shell READ shell WRITE setShell NOTIFY configChanged)
    Q_PROPERTY(QStringList command READ command WRITE setCommand NOTIFY configChanged)
    Q_PROPERTY(QString initialDirectory READ initialDirectory WRITE setInitialDirectory NOTIFY configChanged)
    Q_PROPERTY(bool hold READ hold WRITE setHold NOTIFY configChanged)
    Q_PROPERTY(int scrollbackLimit READ scrollbackLimit WRITE setScrollbackLimit NOTIFY scrollbackLimitChanged)
    // Comandos que ficaram pelo menos isso em execução (segundos) geram commandFinished; 0 = nunca
    Q_PROPERTY(int notifyAfterSeconds READ notifyAfterSeconds WRITE setNotifyAfterSeconds NOTIFY configChanged)

    // Estado
    Q_PROPERTY(QString title READ title NOTIFY titleChanged)
    Q_PROPERTY(QString customTitle READ customTitle WRITE setCustomTitle NOTIFY titleChanged)
    Q_PROPERTY(QString programTitle READ programTitle NOTIFY titleChanged)
    Q_PROPERTY(QString currentDirectory READ currentDirectory NOTIFY currentDirectoryChanged)
    Q_PROPERTY(QString foregroundProgram READ foregroundProgram NOTIFY foregroundProgramChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(bool finished READ isFinished NOTIFY runningChanged)
    Q_PROPERTY(int exitCode READ exitCode NOTIFY runningChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY errorOccurred)

public:
    explicit TerminalSession(QObject *parent = nullptr);
    ~TerminalSession() override;

    QString shell() const { return m_shell; }
    void setShell(const QString &shell);
    QStringList command() const { return m_command; }
    void setCommand(const QStringList &command);
    QString initialDirectory() const { return m_initialDir; }
    void setInitialDirectory(const QString &dir);
    bool hold() const { return m_hold; }
    void setHold(bool hold);
    int scrollbackLimit() const;
    void setScrollbackLimit(int lines);
    int notifyAfterSeconds() const { return m_notifyAfter; }
    void setNotifyAfterSeconds(int seconds);

    QString title() const;
    QString customTitle() const { return m_customTitle; }
    void setCustomTitle(const QString &title);
    QString programTitle() const;
    QString currentDirectory() const;
    QString foregroundProgram() const { return m_foreground; }
    bool running() const;
    bool isFinished() const { return m_finished; }
    int exitCode() const { return m_exitCode; }
    QString errorString() const { return m_error; }

    // Há um programa rodando em primeiro plano (vim, top, ssh, sudo…) além do shell?
    Q_INVOKABLE bool hasActiveProcess();
    Q_INVOKABLE void terminate();
    Q_INVOKABLE void paste(const QString &text);      // texto já filtrado (veja PasteFilter)
    Q_INVOKABLE void sendText(const QString &text);   // como se fosse digitado
    // "Limpar tela": apaga histórico e tela; se o shell estiver em primeiro plano, pede que ele
    // redesenhe o prompt (Ctrl+L).
    Q_INVOKABLE void clear();

    // Usado pela área do terminal
    Vox::TerminalEmulator *emulator() const { return m_emulator; }
    void setSize(int rows, int columns, int pixelWidth, int pixelHeight);
    void writeToProgram(const QByteArray &data);

    // Resolve o shell: o escolhido (se existir) ou o do usuário em /etc/passwd, $SHELL, /bin/sh
    static QString resolveShell(const QString &preferred);
    // Ambiente do processo filho (TERM, COLORTERM…), sem variáveis que não devem vazar
    static QStringList childEnvironment(const QString &workingDirectory);

signals:
    void configChanged();
    void scrollbackLimitChanged();
    void titleChanged();
    void currentDirectoryChanged();
    void foregroundProgramChanged();
    void runningChanged();
    void errorOccurred(const QString &message);
    void bell();
    void contentChanged();
    void scrolledIntoHistory(int lines);
    void modesChanged();
    void clipboardWriteRequested(const QString &text);
    void sessionFinished(int exitCode);
    // Um comando demorado terminou e o shell voltou ao prompt. Só o nome do programa, nunca os
    // argumentos. durationText já vem formatado ("2 min 13 s").
    void commandFinished(const QString &program, int seconds, const QString &durationText);

private:
    void startProcess();
    void poll();

    Vox::TerminalEmulator *m_emulator = nullptr;
    PtyProcess *m_pty = nullptr;
    QTimer m_pollTimer;
    Vox::CommandTracker m_tracker;
    QElapsedTimer m_clock;
    int m_notifyAfter = 0;

    QString m_shell;
    QStringList m_command;
    QString m_initialDir;
    bool m_hold = false;
    bool m_started = false;
    bool m_finished = false;
    int m_exitCode = 0;
    QString m_error;

    QString m_customTitle;
    QString m_foreground;
    QString m_titleWhenForegroundStarted;   // título do shell quando o programa começou
    QString m_lastDir;
    int m_pixelW = 0;
    int m_pixelH = 0;
};
