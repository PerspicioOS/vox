// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "notifier.h"

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QVariantMap>

namespace {
const QString kPath = QStringLiteral("/org/freedesktop/Notifications");
const QString kInterface = QStringLiteral("org.freedesktop.Notifications");
}

Notifier::Notifier(QObject *parent)
    : Notifier(QDBusConnection::sessionBus(), defaultService(), parent)
{
}

Notifier::Notifier(const QDBusConnection &connection, const QString &service, QObject *parent)
    : QObject(parent)
    , m_bus(connection)
    , m_service(service)
{
    connectSignals();
}

void Notifier::connectSignals()
{
    if (!m_bus.isConnected())
        return;
    m_bus.connect(m_service, kPath, kInterface, QStringLiteral("ActionInvoked"),
                  this, SLOT(onActionInvoked(uint, QString)));
    m_bus.connect(m_service, kPath, kInterface, QStringLiteral("ActivationToken"),
                  this, SLOT(onActivationToken(uint, QString)));
    m_bus.connect(m_service, kPath, kInterface, QStringLiteral("NotificationClosed"),
                  this, SLOT(onClosed(uint, uint)));
}

bool Notifier::available() const
{
    if (!m_bus.isConnected() || !m_bus.interface())
        return false;
    // Serviço já rodando ou que o barramento sabe iniciar
    if (m_bus.interface()->isServiceRegistered(m_service))
        return true;
    const QStringList activatable = m_bus.interface()->activatableServiceNames().value();
    return activatable.contains(m_service);
}

bool Notifier::notify(const QString &summary, const QString &body, QObject *context)
{
    if (!available())
        return false;
    QDBusMessage msg = QDBusMessage::createMethodCall(m_service, kPath, kInterface, QStringLiteral("Notify"));
    QVariantMap hints;
    hints.insert(QStringLiteral("desktop-entry"), QStringLiteral("vox"));   // ícone e nome do .desktop
    hints.insert(QStringLiteral("category"), QStringLiteral("x-vox.command"));
    msg << QStringLiteral("Vox")                                   // app_name
        << uint(0)                                                 // replaces_id
        << QStringLiteral("vox")                                   // app_icon
        << summary
        << body
        << QStringList{QStringLiteral("default"), tr("Mostrar a aba")}
        << hints
        << int(-1);                                                // tempo padrão do desktop
    QPointer<QObject> ctx(context);
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, ctx](QDBusPendingCallWatcher *w) {
        const QDBusPendingReply<uint> reply = *w;
        if (!reply.isError() && ctx)
            m_pending.insert(reply.value(), ctx);
        w->deleteLater();
    });
    return true;
}

void Notifier::onActivationToken(uint id, const QString &token)
{
    if (m_pending.contains(id))
        m_tokens.insert(id, token);
}

void Notifier::onActionInvoked(uint id, const QString &action)
{
    const auto it = m_pending.constFind(id);
    if (it == m_pending.constEnd())
        return;                                 // aviso de outro programa
    QObject *ctx = it.value();
    const QString token = m_tokens.take(id);
    m_pending.remove(id);
    if (action == QLatin1String("default") && ctx)
        emit activated(ctx, token);
}

void Notifier::onClosed(uint id, uint)
{
    m_pending.remove(id);
    m_tokens.remove(id);
}
