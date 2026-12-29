// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QDBusConnection>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>

// Avisos na área de notificações do sistema (padrão freedesktop, o mesmo do KDE Plasma), pela
// conexão D-Bus local da sessão. Nada sai do computador: é uma mensagem para o próprio desktop.
// O aviso não leva o comando digitado, só o que quem chama passar (o Vox passa o nome do
// programa e o tempo).
//
// Clicar no aviso emite activated() com o objeto associado (a aba), para o Vox mostrar a aba.
class Notifier : public QObject
{
    Q_OBJECT

public:
    explicit Notifier(QObject *parent = nullptr);
    // Para testes: outra conexão (barramento particular) e outro serviço
    Notifier(const QDBusConnection &connection, const QString &service, QObject *parent = nullptr);

    // Há um serviço de notificações na sessão?
    bool available() const;

    // Envia o aviso (sem esperar a resposta). Devolve false se não há serviço de notificações.
    bool notify(const QString &summary, const QString &body, QObject *context);

    static QString defaultService() { return QStringLiteral("org.freedesktop.Notifications"); }

signals:
    // O usuário clicou no aviso. activationToken: permissão do desktop para trazer a janela para
    // frente (Wayland; pode vir vazia).
    void activated(QObject *context, const QString &activationToken);

private slots:
    void onActionInvoked(uint id, const QString &action);
    void onActivationToken(uint id, const QString &token);
    void onClosed(uint id, uint reason);

private:
    void connectSignals();

    QDBusConnection m_bus;
    QString m_service;
    QHash<uint, QPointer<QObject>> m_pending;    // aviso -> aba
    QHash<uint, QString> m_tokens;
};
