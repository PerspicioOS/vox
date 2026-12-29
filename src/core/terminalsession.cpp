// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "terminalsession.h"

#include "ptyprocess.h"
#include "terminalemulator.h"

#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include <pwd.h>
#include <unistd.h>

using Vox::TerminalEmulator;

TerminalSession::TerminalSession(QObject *parent)
    : QObject(parent)
    , m_emulator(new TerminalEmulator(24, 80, this))
{
    connect(m_emulator, &TerminalEmulator::outputReady, this, &TerminalSession::writeToProgram);
    connect(m_emulator, &TerminalEmulator::contentChanged, this, &TerminalSession::contentChanged);
    connect(m_emulator, &TerminalEmulator::scrolledIntoHistory, this, &TerminalSession::scrolledIntoHistory);
    connect(m_emulator, &TerminalEmulator::modesChanged, this, &TerminalSession::modesChanged);
    connect(m_emulator, &TerminalEmulator::bell, this, &TerminalSession::bell);
    connect(m_emulator, &TerminalEmulator::titleChanged, this, &TerminalSession::titleChanged);
    connect(m_emulator, &TerminalEmulator::clipboardWriteRequested, this, &TerminalSession::clipboardWriteRequested);
    connect(m_emulator, &TerminalEmulator::directoryReported, this, [this] {
        emit currentDirectoryChanged();
        emit titleChanged();
    });

    // Programa em primeiro plano e pasta atual (para o título da aba e novas abas)
    m_pollTimer.setInterval(1000);
    m_clock.start();
    connect(&m_pollTimer, &QTimer::timeout, this, &TerminalSession::poll);
}

TerminalSession::~TerminalSession()
{
    // O PtyProcess desliga o terminal (SIGHUP) e recolhe os processos ao ser destruído
    delete m_pty;
    m_pty = nullptr;
}

void TerminalSession::setShell(const QString &shell)
{
    if (m_shell == shell) return;
    m_shell = shell;
    emit configChanged();
}

void TerminalSession::setCommand(const QStringList &command)
{
    if (m_command == command) return;
    m_command = command;
    emit configChanged();
}

void TerminalSession::setInitialDirectory(const QString &dir)
{
    if (m_initialDir == dir) return;
    m_initialDir = dir;
    emit configChanged();
}

void TerminalSession::setHold(bool hold)
{
    if (m_hold == hold) return;
    m_hold = hold;
    emit configChanged();
}

int TerminalSession::scrollbackLimit() const
{
    return m_emulator->scrollbackLimit();
}

void TerminalSession::setScrollbackLimit(int lines)
{
    if (lines == m_emulator->scrollbackLimit()) return;
    m_emulator->setScrollbackLimit(lines);
    emit scrollbackLimitChanged();
    emit contentChanged();
}

QString TerminalSession::programTitle() const
{
    return m_emulator->title();
}

QString TerminalSession::currentDirectory() const
{
    QString dir;
    if (m_pty && m_pty->isRunning())
        dir = m_pty->currentDirectory();           // pasta real do shell (/proc)
    if (dir.isEmpty())
        dir = m_emulator->reportedDirectory();     // OSC 7, quando o shell informa
    if (dir.isEmpty())
        dir = m_lastDir.isEmpty() ? m_initialDir : m_lastDir;
    return dir;
}

QString TerminalSession::title() const
{
    if (!m_customTitle.isEmpty())
        return m_customTitle;
    // Um programa em primeiro plano (htop, nano…) aparece no título, a menos que ele mesmo tenha
    // mudado o título (ssh com o shell remoto, vim com 'title' ligado)
    if (!m_foreground.isEmpty() && m_emulator->title() == m_titleWhenForegroundStarted)
        return m_foreground;
    if (!m_emulator->title().isEmpty())
        return m_emulator->title();
    const QString dir = currentDirectory();
    if (dir.isEmpty())
        return tr("Terminal");
    const QString home = QDir::homePath();
    if (dir == home)
        return QStringLiteral("~");
    if (dir.startsWith(home + QLatin1Char('/')))
        return QStringLiteral("~/") + dir.mid(home.size() + 1);
    return dir;
}

void TerminalSession::setCustomTitle(const QString &title)
{
    const QString t = title.trimmed().left(256);
    if (t == m_customTitle) return;
    m_customTitle = t;
    emit titleChanged();
}

bool TerminalSession::running() const
{
    return m_pty && m_pty->isRunning();
}

bool TerminalSession::hasActiveProcess()
{
    poll();
    return m_pty && m_pty->hasForegroundProgram();
}

void TerminalSession::terminate()
{
    if (m_pty)
        m_pty->hangup();
    m_pollTimer.stop();
}

void TerminalSession::setSize(int rows, int columns, int pixelWidth, int pixelHeight)
{
    m_pixelW = pixelWidth;
    m_pixelH = pixelHeight;
    m_emulator->resize(rows, columns);
    if (m_pty)
        m_pty->resize(rows, columns, pixelWidth, pixelHeight);
    if (!m_started)
        startProcess();
}

void TerminalSession::writeToProgram(const QByteArray &data)
{
    if (m_pty && m_pty->isRunning())
        m_pty->write(data);
}

void TerminalSession::paste(const QString &text)
{
    if (!text.isEmpty())
        m_emulator->sendPaste(text);
}

void TerminalSession::sendText(const QString &text)
{
    writeToProgram(text.toUtf8());
}

void TerminalSession::clear()
{
    m_emulator->clearScrollback();
    m_emulator->clearScreen();
    if (m_pty && m_pty->isRunning() && !m_pty->hasForegroundProgram())
        m_pty->write(QByteArrayLiteral("\x0c"));    // o shell redesenha o prompt
}

QString TerminalSession::resolveShell(const QString &preferred)
{
    auto usable = [](const QString &path) {
        const QFileInfo fi(path);
        return !path.isEmpty() && fi.isAbsolute() && fi.isFile() && fi.isExecutable();
    };
    if (usable(preferred))
        return preferred;
    if (const passwd *pw = ::getpwuid(::getuid()); pw && pw->pw_shell) {
        const QString s = QString::fromLocal8Bit(pw->pw_shell);
        if (usable(s))
            return s;
    }
    const QString env = qEnvironmentVariable("SHELL");
    if (usable(env))
        return env;
    if (usable(QStringLiteral("/bin/bash")))
        return QStringLiteral("/bin/bash");
    return QStringLiteral("/bin/sh");
}

QStringList TerminalSession::childEnvironment(const QString &workingDirectory)
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    // Pertencem ao Vox (ativação da janela) ou ao tamanho antigo: não passam para o shell
    for (const char *name : {"DESKTOP_STARTUP_ID", "XDG_ACTIVATION_TOKEN", "LINES", "COLUMNS",
                             "TERMCAP", "COLORFGBG", "WINDOWID"})
        env.remove(QString::fromLatin1(name));
    env.insert(QStringLiteral("TERM"), QStringLiteral("xterm-256color"));
    env.insert(QStringLiteral("COLORTERM"), QStringLiteral("truecolor"));
    env.insert(QStringLiteral("TERM_PROGRAM"), QStringLiteral("Vox"));
#ifdef VOX_VERSION
    env.insert(QStringLiteral("TERM_PROGRAM_VERSION"), QStringLiteral(VOX_VERSION));
#endif
    if (!workingDirectory.isEmpty())
        env.insert(QStringLiteral("PWD"), workingDirectory);
    return env.toStringList();
}

void TerminalSession::startProcess()
{
    m_started = true;

    QString dir = m_initialDir;
    if (dir.isEmpty() || !QFileInfo(dir).isDir())
        dir = QDir::homePath();
    dir = QDir::cleanPath(dir);
    m_lastDir = dir;

    QString program;
    QStringList args;
    QString argv0;
    if (!m_command.isEmpty()) {
        program = m_command.first();
        args = m_command.mid(1);
        argv0 = program;
    } else {
        program = resolveShell(m_shell);
        argv0 = QFileInfo(program).fileName();      // shell interativo comum (não de login)
    }

    m_pty = new PtyProcess(this);
    connect(m_pty, &PtyProcess::dataReceived, m_emulator, &TerminalEmulator::feed);
    connect(m_pty, &PtyProcess::finished, this, [this](int code) {
        m_lastDir = currentDirectory();
        m_finished = true;
        m_exitCode = code;
        m_pollTimer.stop();
        if (!m_foreground.isEmpty()) {
            m_foreground.clear();
            emit foregroundProgramChanged();
        }
        if (m_hold) {
            const QString msg = tr("[Processo encerrado com o código %1]").arg(code);
            m_emulator->feed("\r\n\x1b[2m" + msg.toUtf8() + "\x1b[0m");
        }
        emit runningChanged();
        emit sessionFinished(code);
    });

    if (!m_pty->start(program, args, argv0, childEnvironment(dir), dir,
                      m_emulator->rows(), m_emulator->columns())) {
        m_error = tr("Não foi possível iniciar «%1»: %2").arg(program, m_pty->errorString());
        // A mensagem aparece dentro da aba, que continua aberta para o usuário ler
        m_emulator->feed("\x1b[31m" + m_error.toUtf8() + "\x1b[0m\r\n");
        m_finished = true;
        m_exitCode = 127;
        emit errorOccurred(m_error);
        emit runningChanged();
        return;
    }
    m_pty->resize(m_emulator->rows(), m_emulator->columns(), m_pixelW, m_pixelH);
    m_pollTimer.start();
    emit runningChanged();
    emit titleChanged();
}

void TerminalSession::setNotifyAfterSeconds(int seconds)
{
    seconds = qMax(0, seconds);
    if (seconds == m_notifyAfter)
        return;
    m_notifyAfter = seconds;
    emit configChanged();
}

void TerminalSession::poll()
{
    if (!m_pty || !m_pty->isRunning())
        return;
    const QString fg = m_pty->foregroundProgramName();
    const Vox::CommandTracker::Finished done = m_tracker.update(fg, m_clock.elapsed());
    if (done.valid() && m_notifyAfter > 0 && done.durationMs >= qint64(m_notifyAfter) * 1000)
        emit commandFinished(done.program, int(done.durationMs / 1000), Vox::formatDuration(done.durationMs));
    if (fg != m_foreground) {
        if (m_foreground.isEmpty())
            m_titleWhenForegroundStarted = m_emulator->title();
        m_foreground = fg;
        emit foregroundProgramChanged();
        emit titleChanged();
    }
    const QString dir = m_pty->currentDirectory();
    if (!dir.isEmpty() && dir != m_lastDir) {
        m_lastDir = dir;
        emit currentDirectoryChanged();
        emit titleChanged();
    }
}
