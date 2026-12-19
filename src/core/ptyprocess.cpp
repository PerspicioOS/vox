// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "ptyprocess.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QThread>
#include <QTimer>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>
#include <vector>

namespace {

// ---------- Recolhimento de processos encerrados ----------
// Depois de SIGHUP, o shell costuma sair em milissegundos. Quem não sair em 3 s recebe SIGKILL.
struct Pending {
    pid_t pid;
    QDeadlineTimer deadline;
    bool killed;
};

QList<Pending> &pendingList()
{
    static QList<Pending> list;
    return list;
}

QTimer *reaperTimer()
{
    static QTimer *timer = nullptr;
    if (!timer && QCoreApplication::instance()) {
        timer = new QTimer(QCoreApplication::instance());
        timer->setInterval(200);
        QObject::connect(timer, &QTimer::timeout, [] {
            auto &list = pendingList();
            for (int i = list.size() - 1; i >= 0; --i) {
                Pending &p = list[i];
                const pid_t r = ::waitpid(p.pid, nullptr, WNOHANG);
                if (r == p.pid || (r < 0 && errno == ECHILD)) {
                    list.removeAt(i);
                    continue;
                }
                if (!p.killed && p.deadline.hasExpired()) {
                    ::kill(-p.pid, SIGKILL);     // o grupo do shell
                    ::kill(p.pid, SIGKILL);
                    p.killed = true;
                }
            }
            if (list.isEmpty())
                reaperTimer()->stop();
        });
    }
    return timer;
}

void scheduleReap(pid_t pid)
{
    pendingList().append({pid, QDeadlineTimer(3000), false});
    if (QTimer *t = reaperTimer())
        t->start();
}

int pidfdOpen(pid_t pid)
{
#ifdef SYS_pidfd_open
    return int(::syscall(SYS_pidfd_open, pid, 0));
#else
    Q_UNUSED(pid);
    errno = ENOSYS;
    return -1;
#endif
}

void closeFrom(int lowfd)
{
#ifdef SYS_close_range
    if (::syscall(SYS_close_range, lowfd, ~0U, 0) == 0)
        return;
#endif
    const long max = ::sysconf(_SC_OPEN_MAX);
    for (long fd = lowfd; fd < (max > 0 ? max : 1024); ++fd)
        ::close(int(fd));
}

}   // namespace

PtyProcess::PtyProcess(QObject *parent)
    : QObject(parent)
{
}

PtyProcess::~PtyProcess()
{
    hangup();
}

bool PtyProcess::start(const QString &program, const QStringList &arguments, const QString &argv0,
                       const QStringList &environment, const QString &workingDirectory,
                       int rows, int columns)
{
    if (m_pid > 0) {
        m_error = QStringLiteral("already running");
        return false;
    }

    // ---------- PTY ----------
    const int master = ::posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (master < 0 || ::grantpt(master) != 0 || ::unlockpt(master) != 0) {
        m_error = QString::fromLocal8Bit(std::strerror(errno));
        if (master >= 0)
            ::close(master);
        return false;
    }
    char slaveName[128];
    if (::ptsname_r(master, slaveName, sizeof slaveName) != 0) {
        m_error = QString::fromLocal8Bit(std::strerror(errno));
        ::close(master);
        return false;
    }

    // Tudo o que o filho precisa é preparado antes do fork (depois dele, só chamadas seguras)
    const QByteArray programBytes = QFile::encodeName(program);
    const QByteArray dirBytes = QFile::encodeName(workingDirectory);
    std::vector<QByteArray> argStore;
    argStore.push_back(QFile::encodeName(argv0.isEmpty() ? program : argv0));
    for (const QString &a : arguments)
        argStore.push_back(a.toLocal8Bit());
    std::vector<char *> argv;
    for (QByteArray &a : argStore)
        argv.push_back(a.data());
    argv.push_back(nullptr);

    std::vector<QByteArray> envStore;
    for (const QString &e : environment)
        envStore.push_back(e.toLocal8Bit());
    std::vector<char *> envp;
    for (QByteArray &e : envStore)
        envp.push_back(e.data());
    envp.push_back(nullptr);

    struct winsize ws {};
    ws.ws_row = static_cast<unsigned short>(qMax(rows, 1));
    ws.ws_col = static_cast<unsigned short>(qMax(columns, 1));

    // Pipe para saber se o exec falhou (fecha sozinho no exec graças ao O_CLOEXEC)
    int errPipe[2];
    if (::pipe2(errPipe, O_CLOEXEC) != 0) {
        m_error = QString::fromLocal8Bit(std::strerror(errno));
        ::close(master);
        return false;
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        m_error = QString::fromLocal8Bit(std::strerror(errno));
        ::close(master);
        ::close(errPipe[0]);
        ::close(errPipe[1]);
        return false;
    }

    if (pid == 0) {
        // ---------- Processo filho ----------
        ::setsid();
        const int slave = ::open(slaveName, O_RDWR);
        if (slave < 0)
            ::_exit(127);
        ::ioctl(slave, TIOCSCTTY, 0);
        ::ioctl(slave, TIOCSWINSZ, &ws);

        // UTF-8 no modo canônico: o Backspace apaga um caractere inteiro (ç, ã, emoji)
        struct termios tio;
        if (::tcgetattr(slave, &tio) == 0) {
            tio.c_iflag |= IUTF8;
            tio.c_cc[VERASE] = 0x7f;
            ::tcsetattr(slave, TCSANOW, &tio);
        }

        ::dup2(slave, 0);
        ::dup2(slave, 1);
        ::dup2(slave, 2);
        const int errFd = errPipe[1];
        // Nenhum outro descritor do Vox vaza para o shell (exceto o pipe de erro, fechado no exec)
        if (errFd != 3) {
            ::dup2(errFd, 3);
            ::fcntl(3, F_SETFD, FD_CLOEXEC);
        }
        closeFrom(4);

        // Sinais no estado padrão (o Qt pode ter mudado alguns)
        for (int s = 1; s < NSIG; ++s)
            ::signal(s, SIG_DFL);
        sigset_t none;
        sigemptyset(&none);
        ::sigprocmask(SIG_SETMASK, &none, nullptr);

        if (!dirBytes.isEmpty() && ::chdir(dirBytes.constData()) != 0)
            (void)::chdir("/");

        environ = envp.data();
        ::execvp(programBytes.constData(), argv.data());

        const int err = errno;
        (void)!::write(3, &err, sizeof err);
        ::_exit(127);
    }

    // ---------- Processo do Vox ----------
    ::close(errPipe[1]);
    int childErr = 0;
    ssize_t n;
    do {
        n = ::read(errPipe[0], &childErr, sizeof childErr);
    } while (n < 0 && errno == EINTR);
    ::close(errPipe[0]);
    if (n == sizeof childErr) {
        m_error = QString::fromLocal8Bit(std::strerror(childErr));
        ::waitpid(pid, nullptr, 0);
        ::close(master);
        return false;
    }

    ::fcntl(master, F_SETFL, ::fcntl(master, F_GETFL) | O_NONBLOCK);
    m_master = master;
    m_pid = pid;
    m_exited = false;

    m_readNotifier = new QSocketNotifier(m_master, QSocketNotifier::Read, this);
    connect(m_readNotifier, &QSocketNotifier::activated, this, &PtyProcess::onReadable);
    m_writeNotifier = new QSocketNotifier(m_master, QSocketNotifier::Write, this);
    m_writeNotifier->setEnabled(false);
    connect(m_writeNotifier, &QSocketNotifier::activated, this, &PtyProcess::onWritable);

    // Fim do processo: pidfd (Linux 5.3+) avisa na hora; sem ele, consulta periódica
    const int pidfd = pidfdOpen(pid);
    if (pidfd >= 0) {
        auto *exitNotifier = new QSocketNotifier(pidfd, QSocketNotifier::Read, this);
        connect(exitNotifier, &QSocketNotifier::activated, this, [this, exitNotifier, pidfd] {
            exitNotifier->setEnabled(false);
            ::close(pidfd);
            // Lê o que o processo ainda deixou no PTY antes de anunciar o fim
            onReadable();
            checkExited();
        });
    } else {
        auto *poll = new QTimer(this);
        poll->setInterval(250);
        connect(poll, &QTimer::timeout, this, [this, poll] {
            checkExited();
            if (m_exited)
                poll->stop();
        });
        poll->start();
    }
    return true;
}

void PtyProcess::onReadable()
{
    if (m_master < 0)
        return;
    // Lê em blocos de 64 KiB num buffer reaproveitado e entrega cada bloco na hora (sem juntar
    // tudo num buffer maior). Continua lendo enquanto houver dados, mas devolve o controle à
    // interface depois de ~8 ms: o desenho, a digitação e o Ctrl+C nunca esperam mais que isso.
    // A ordem dos dados é a do PTY e nada é descartado: o que não foi lido fica no kernel, que
    // segura o programa (controle de fluxo natural do PTY) até a próxima leitura.
    constexpr qsizetype kChunk = 64 * 1024;
    constexpr qint64 kBudgetNs = 8 * 1000 * 1000;
    QElapsedTimer budget;
    budget.start();
    if (m_readBuffer.size() != kChunk)
        m_readBuffer.resize(kChunk);
    for (;;) {
        const ssize_t n = ::read(m_master, m_readBuffer.data(), size_t(kChunk));
        if (n > 0) {
            emit dataReceived(QByteArray::fromRawData(m_readBuffer.constData(), qsizetype(n)));
            if (m_master < 0)
                return;                         // o processo foi encerrado durante a entrega
            if (n < kChunk || budget.nsecsElapsed() > kBudgetNs)
                return;                         // o notificador avisa de novo se houver mais
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        if (n == 0 || (n < 0 && errno == EIO)) {
            // Ninguém mais com o terminal aberto
            if (m_readNotifier)
                m_readNotifier->setEnabled(false);
            QTimer::singleShot(0, this, &PtyProcess::checkExited);
        }
        return;                                 // EAGAIN: acabou por enquanto
    }
}

void PtyProcess::write(const QByteArray &data)
{
    if (m_master < 0 || data.isEmpty())
        return;
    m_pending.append(data);
    onWritable();
}

void PtyProcess::onWritable()
{
    while (!m_pending.isEmpty() && m_master >= 0) {
        const ssize_t n = ::write(m_master, m_pending.constData(), size_t(m_pending.size()));
        if (n > 0) {
            m_pending.remove(0, n);
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && errno == EAGAIN)
            break;
        m_pending.clear();          // erro definitivo: o processo saiu
        break;
    }
    if (m_writeNotifier)
        m_writeNotifier->setEnabled(!m_pending.isEmpty());
}

void PtyProcess::resize(int rows, int columns, int pixelWidth, int pixelHeight)
{
    if (m_master < 0)
        return;
    struct winsize ws {};
    ws.ws_row = static_cast<unsigned short>(qMax(rows, 1));
    ws.ws_col = static_cast<unsigned short>(qMax(columns, 1));
    ws.ws_xpixel = static_cast<unsigned short>(qMax(pixelWidth, 0));
    ws.ws_ypixel = static_cast<unsigned short>(qMax(pixelHeight, 0));
    ::ioctl(m_master, TIOCSWINSZ, &ws);     // o kernel avisa o programa (SIGWINCH)
}

void PtyProcess::checkExited()
{
    if (m_pid <= 0 || m_exited)
        return;
    int status = 0;
    const pid_t r = ::waitpid(m_pid, &status, WNOHANG);
    if (r == 0)
        return;                              // ainda rodando (ex.: fechou a saída mas não saiu)
    m_exited = true;
    if (r == m_pid) {
        if (WIFEXITED(status))
            m_exitCode = WEXITSTATUS(status);
        else if (WIFSIGNALED(status))
            m_exitCode = 128 + WTERMSIG(status);
    }
    // Programas que ficaram em segundo plano recebem SIGHUP ao fechar o PTY
    closeMaster();
    emit finished(m_exitCode);
}

void PtyProcess::closeMaster()
{
    delete m_readNotifier;
    m_readNotifier = nullptr;
    delete m_writeNotifier;
    m_writeNotifier = nullptr;
    m_pending.clear();
    if (m_master >= 0) {
        ::close(m_master);
        m_master = -1;
    }
}

void PtyProcess::hangup()
{
    if (m_pid > 0 && !m_exited) {
        const pid_t fg = foregroundProcessGroup();
        // Igual a fechar a janela de um terminal: SIGHUP para o shell e para o que está em
        // primeiro plano; ao fechar o PTY o kernel avisa o resto da sessão.
        ::kill(-m_pid, SIGHUP);
        ::kill(m_pid, SIGHUP);
        if (fg > 0 && fg != m_pid)
            ::kill(-fg, SIGHUP);
        // Um shell parado (Ctrl+Z num subshell) só recebe o SIGHUP depois de continuar
        ::kill(m_pid, SIGCONT);
        closeMaster();
        m_exited = true;
        scheduleReap(m_pid);
    } else {
        closeMaster();
    }
}

pid_t PtyProcess::foregroundProcessGroup() const
{
    if (m_master < 0)
        return -1;
    return ::tcgetpgrp(m_master);
}

bool PtyProcess::hasForegroundProgram() const
{
    if (!isRunning())
        return false;
    const pid_t fg = foregroundProcessGroup();
    return fg > 0 && fg != m_pid;
}

QString PtyProcess::foregroundProgramName() const
{
    if (!hasForegroundProgram())
        return {};
    QFile comm(QStringLiteral("/proc/%1/comm").arg(foregroundProcessGroup()));
    if (!comm.open(QIODevice::ReadOnly))
        return {};
    return QString::fromLocal8Bit(comm.readAll()).trimmed();
}

QString PtyProcess::currentDirectory() const
{
    if (!isRunning())
        return {};
    return QFileInfo(QStringLiteral("/proc/%1/cwd").arg(m_pid)).symLinkTarget();
}

void PtyProcess::reapAll(int graceMs)
{
    auto &list = pendingList();
    QDeadlineTimer deadline(graceMs);
    while (!list.isEmpty()) {
        for (int i = list.size() - 1; i >= 0; --i) {
            const pid_t r = ::waitpid(list[i].pid, nullptr, WNOHANG);
            if (r == list[i].pid || (r < 0 && errno == ECHILD))
                list.removeAt(i);
        }
        if (list.isEmpty())
            break;
        if (deadline.hasExpired()) {
            for (const Pending &p : list) {
                ::kill(-p.pid, SIGKILL);
                ::kill(p.pid, SIGKILL);
                ::waitpid(p.pid, nullptr, 0);
            }
            list.clear();
            break;
        }
        QThread::msleep(10);
    }
}
