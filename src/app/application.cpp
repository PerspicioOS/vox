// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "application.h"

#include "notifier.h"

#include "core/colorscheme.h"
#include "core/links.h"
#include "core/terminalsession.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QSysInfo>
#include <QUrl>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQuickWindow>
#include <QSet>

namespace {
VoxApp *g_instance = nullptr;
}

VoxApp::VoxApp(QObject *parent)
    : QObject(parent)
{
    g_instance = this;
}

VoxApp *VoxApp::instance()
{
    return g_instance;
}

VoxApp *VoxApp::create(QQmlEngine *, QJSEngine *)
{
    // Um só objeto, criado no main(); o QML não deve apagá-lo
    QJSEngine::setObjectOwnership(g_instance, QJSEngine::CppOwnership);
    return g_instance;
}

QString VoxApp::version() const
{
    return QCoreApplication::applicationVersion();
}

QString VoxApp::homePath() const
{
    return QDir::homePath();
}

bool VoxApp::openWindow(const LaunchOptions &options)
{
    if (!m_engine)
        return false;
    QQmlComponent component(m_engine, QStringLiteral("Vox"), QStringLiteral("Main"));
    if (component.isError()) {
        qWarning().noquote() << component.errorString();
        return false;
    }
    QVariantMap props;
    props.insert(QStringLiteral("initialDirectory"), options.workingDirectory);
    props.insert(QStringLiteral("initialCommand"), options.command);
    props.insert(QStringLiteral("initialTitle"), options.title);
    props.insert(QStringLiteral("holdOnExit"), options.hold);
    QObject *obj = component.createWithInitialProperties(props);
    auto *window = qobject_cast<QQuickWindow *>(obj);
    if (!window) {
        qWarning().noquote() << component.errorString();
        delete obj;
        return false;
    }
    QJSEngine::setObjectOwnership(window, QJSEngine::CppOwnership);
    m_windows.append(window);
    emit windowCountChanged();
    window->show();
    window->requestActivate();
    return true;
}

void VoxApp::destroyAllWindows()
{
    const auto windows = m_windows;
    m_windows.clear();
    for (const QPointer<QQuickWindow> &w : windows)
        delete w.data();
    delete m_settingsWindow.data();
}

void VoxApp::newWindow(const QString &workingDirectory)
{
    LaunchOptions o;
    o.workingDirectory = workingDirectory;
    openWindow(o);
}

void VoxApp::releaseWindow(QObject *window)
{
    for (int i = m_windows.size() - 1; i >= 0; --i)
        if (!m_windows[i] || m_windows[i] == window)
            m_windows.removeAt(i);
    emit windowCountChanged();
    // As sessões da janela são destruídas com ela (os processos recebem SIGHUP)
    if (window)
        window->deleteLater();
    if (m_windows.isEmpty()) {
        if (m_settingsWindow)
            m_settingsWindow->close();
        QCoreApplication::quit();
    }
}

void VoxApp::openSettings()
{
    if (m_settingsWindow) {
        m_settingsWindow->show();
        m_settingsWindow->raise();
        m_settingsWindow->requestActivate();
        return;
    }
    if (!m_engine)
        return;
    QQmlComponent component(m_engine, QStringLiteral("Vox"), QStringLiteral("SettingsWindow"));
    auto *window = qobject_cast<QQuickWindow *>(component.create());
    if (!window) {
        qWarning().noquote() << component.errorString();
        return;
    }
    QJSEngine::setObjectOwnership(window, QJSEngine::CppOwnership);
    m_settingsWindow = window;
    // Fechar a janela de configurações libera a memória dela
    connect(window, &QQuickWindow::visibleChanged, window, [window] {
        if (!window->isVisible())
            window->deleteLater();
    });
    window->show();
    window->requestActivate();
}

void VoxApp::closeAllWindows()
{
    const auto windows = m_windows;
    for (const QPointer<QQuickWindow> &w : windows)
        if (w)
            w->close();      // cada janela pergunta se tiver programas rodando
}

QString VoxApp::startDirectory(const QString &mode, const QString &custom) const
{
    if (mode == QLatin1String("custom") && isDirectory(custom))
        return QDir::cleanPath(custom);
    if (mode == QLatin1String("home"))
        return QDir::homePath();
    // inherit: a pasta de onde o Vox foi aberto (pelo menu, é a pasta pessoal)
    if (isDirectory(m_inheritedDir))
        return m_inheritedDir;
    return QDir::homePath();
}

bool VoxApp::isDirectory(const QString &path) const
{
    if (path.isEmpty())
        return false;
    const QFileInfo fi(path);
    return fi.isAbsolute() && fi.isDir() && fi.isExecutable();
}

QString VoxApp::displayPath(const QString &path) const
{
    const QString home = QDir::homePath();
    if (path == home)
        return QStringLiteral("~");
    if (path.startsWith(home + QLatin1Char('/')))
        return QStringLiteral("~/") + path.mid(home.size() + 1);
    return path;
}

QString VoxApp::userShell() const
{
    return TerminalSession::resolveShell(QString());
}

QVariantList VoxApp::availableShells() const
{
    // Os shells registrados no sistema (/etc/shells), sem repetir os que são o mesmo arquivo
    QStringList paths;
    QFile f(QStringLiteral("/etc/shells"));
    if (f.open(QIODevice::ReadOnly)) {
        const QStringList lines = QString::fromLocal8Bit(f.readAll()).split(QLatin1Char('\n'));
        for (QString l : lines) {
            l = l.trimmed();
            if (l.isEmpty() || l.startsWith(QLatin1Char('#')))
                continue;
            paths << l;
        }
    }
    QVariantList result;
    QSet<QString> seenNames;
    QSet<QString> seenTargets;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        if (!fi.isFile() || !fi.isExecutable())
            continue;
        const QString name = fi.fileName();
        if (name == QLatin1String("rbash") || name == QLatin1String("nologin") || name == QLatin1String("false"))
            continue;
        const QString target = fi.canonicalFilePath();
        if (seenNames.contains(name) || seenTargets.contains(target))
            continue;
        seenNames.insert(name);
        seenTargets.insert(target);
        QVariantMap m;
        m.insert(QStringLiteral("path"), p);
        m.insert(QStringLiteral("name"), name);
        result.append(m);
    }
    return result;
}

QStringList VoxApp::monospaceFamilies() const
{
    QStringList out;
    const QStringList families = QFontDatabase::families();
    for (const QString &f : families)
        if (QFontDatabase::isFixedPitch(f) && !QFontDatabase::isPrivateFamily(f))
            out << f;
    return out;
}

QString VoxApp::systemMonospaceFamily() const
{
    return QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
}

QVariantList VoxApp::colorSchemes() const
{
    QVariantList list;
    const auto schemes = Vox::ColorSchemes::available();
    for (const Vox::SchemeInfo &s : schemes) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), s.id);
        m.insert(QStringLiteral("name"), s.name);
        list.append(m);
    }
    return list;
}

QColor VoxApp::schemeBackground(const QString &id, bool dark) const
{
    const QColor bg = Vox::ColorSchemes::palette(id, dark).background;
    return bg.isValid() ? bg : QColor(Qt::transparent);
}

QVariantList VoxApp::schemeColors(const QString &id, bool dark) const
{
    const Vox::Palette p = Vox::ColorSchemes::palette(id, dark);
    QVariantList list;
    for (const QColor &c : p.ansi)
        list.append(c);
    return list;
}

void VoxApp::copyToClipboard(const QString &text)
{
    QGuiApplication::clipboard()->setText(text, QClipboard::Clipboard);
}

void VoxApp::alertWindow(QObject *window)
{
    if (auto *w = qobject_cast<QWindow *>(window); w && !w->isActive())
        w->alert(0);
}

// ---------- Links e avisos ----------

QString VoxApp::openLink(const QString &target)
{
    const Vox::LinkAction a = Vox::classifyLink(target, QSysInfo::machineHostName());
    switch (a.kind) {
    case Vox::LinkAction::Refuse:
        return target.startsWith(QLatin1Char('/')) || target.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)
                   ? tr("Esse arquivo não existe neste computador.")
                   : tr("O Vox não abre esse tipo de endereço.");
    case Vox::LinkAction::OpenUrl:
        return QDesktopServices::openUrl(QUrl(a.target, QUrl::StrictMode))
                   ? QString() : tr("Nenhum aplicativo para abrir esse endereço.");
    case Vox::LinkAction::OpenFile:
    case Vox::LinkAction::OpenFolder:
        return QDesktopServices::openUrl(QUrl::fromLocalFile(a.target))
                   ? QString() : tr("Nenhum aplicativo para abrir esse arquivo.");
    case Vox::LinkAction::OpenContainingFolder:
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(a.target)))
            return tr("Nenhum aplicativo para abrir a pasta.");
        return tr("Por segurança, o Vox abriu a pasta do programa em vez de executá-lo.");
    }
    return QString();
}

QString VoxApp::displayLink(const QString &target) const
{
    const QUrl url(target);
    if (url.isLocalFile())
        return url.toLocalFile();
    // Mostra o endereço com letras de verdade, mas sem esconder nada (espaços e controles codificados)
    return url.isValid() ? url.toDisplayString(QUrl::EncodeSpaces | QUrl::EncodeUnicode) : target;
}

Notifier *VoxApp::notifier()
{
    if (!m_notifier) {
        m_notifier = new Notifier(this);
        connect(m_notifier, &Notifier::activated, this, [this](QObject *tab, const QString &token) {
            // Wayland: a permissão do desktop para trazer a janela para frente
            if (!token.isEmpty())
                qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
            emit notificationActivated(tab);
        });
    }
    return m_notifier;
}

void VoxApp::notifyCommandFinished(QObject *window, QObject *tab, const QString &program,
                                   const QString &durationText)
{
    const QString name = program.isEmpty() ? tr("O comando") : QStringLiteral("«%1»").arg(program);
    const bool sent = notifier()->notify(tr("Comando concluído"),
                                         tr("%1 terminou depois de %2.").arg(name, durationText), tab);
    if (!sent)
        alertWindow(window);
    else if (auto *w = qobject_cast<QWindow *>(window); w && !w->isActive())
        w->alert(0);
}

bool VoxApp::linkNeedsConfirmation(const QString &visibleText, const QString &target) const
{
    return Vox::linkTextDiffersFromTarget(visibleText, target);
}
