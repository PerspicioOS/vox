// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// Aviso de "comando concluído" pelo serviço de notificações da sessão (D-Bus local).
// Roda num barramento particular (dbus-run-session) com um serviço de notificações falso.
#include "app/notifier.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QSignalSpy>
#include <QTest>
#include <QVariantMap>

namespace {
const QString kService = QStringLiteral("org.perspicioos.VoxTestNotifications");
const QString kPath = QStringLiteral("/org/freedesktop/Notifications");
const QString kInterface = QStringLiteral("org.freedesktop.Notifications");
}

// Serviço de notificações falso: guarda o que recebeu
class FakeNotifications : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    QVariantList last;
    int calls = 0;

public slots:
    uint Notify(const QString &app, uint replaces, const QString &icon, const QString &summary,
                const QString &body, const QStringList &actions, const QVariantMap &hints, int timeout)
    {
        ++calls;
        last = {app, replaces, icon, summary, body, actions, hints, timeout};
        return 7;
    }
};

class TestNotifier : public QObject
{
    Q_OBJECT

    QDBusConnection m_fakeBus{QStringLiteral("nenhuma")};
    FakeNotifications m_fake;

    void emitSignal(const QString &name, const QVariantList &args)
    {
        QDBusMessage msg = QDBusMessage::createSignal(kPath, kInterface, name);
        msg.setArguments(args);
        QVERIFY(m_fakeBus.send(msg));
    }

private slots:
    void initTestCase()
    {
        if (!QDBusConnection::sessionBus().isConnected())
            QSKIP("Sem barramento D-Bus de sessão (rode com dbus-run-session)");
        m_fakeBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("falso"));
        QVERIFY(m_fakeBus.isConnected());
        QVERIFY(m_fakeBus.registerService(kService));
        QVERIFY(m_fakeBus.registerObject(kPath, &m_fake, QDBusConnection::ExportAllSlots));
    }

    void noServiceMeansNoNotification()
    {
        Notifier n(QDBusConnection::sessionBus(), QStringLiteral("org.perspicioos.NaoExiste"));
        QVERIFY(!n.available());
        QObject tab;
        QVERIFY(!n.notify(QStringLiteral("a"), QStringLiteral("b"), &tab));
    }

    void sendsOnlyWhatItIsGiven()
    {
        Notifier n(QDBusConnection::sessionBus(), kService);
        QVERIFY(n.available());
        QObject tab;
        const int before = m_fake.calls;
        QVERIFY(n.notify(QStringLiteral("Comando concluído"), QStringLiteral("«sleep» terminou depois de 3 s."), &tab));
        QTRY_COMPARE(m_fake.calls, before + 1);
        QCOMPARE(m_fake.last.at(0).toString(), QStringLiteral("Vox"));
        QCOMPARE(m_fake.last.at(2).toString(), QStringLiteral("vox"));
        QCOMPARE(m_fake.last.at(3).toString(), QStringLiteral("Comando concluído"));
        QCOMPARE(m_fake.last.at(4).toString(), QStringLiteral("«sleep» terminou depois de 3 s."));
        QVERIFY(m_fake.last.at(5).toStringList().contains(QStringLiteral("default")));
        const QVariantMap hints = m_fake.last.at(6).toMap();
        QCOMPARE(hints.value(QStringLiteral("desktop-entry")).toString(), QStringLiteral("vox"));
        // Só as dicas de aparência; nada sobre o usuário, a pasta ou o comando
        QCOMPARE(hints.size(), 2);
    }

    void clickShowsTheTab()
    {
        Notifier n(QDBusConnection::sessionBus(), kService);
        QSignalSpy activated(&n, &Notifier::activated);
        QObject tab;
        QVERIFY(n.notify(QStringLiteral("x"), QStringLiteral("y"), &tab));
        QTest::qWait(300);                                  // a resposta (número 7) chega
        emitSignal(QStringLiteral("ActivationToken"), {uint(7), QStringLiteral("token-abc")});
        emitSignal(QStringLiteral("ActionInvoked"), {uint(7), QStringLiteral("default")});
        QTRY_COMPARE(activated.count(), 1);
        QCOMPARE(activated.at(0).at(0).value<QObject *>(), &tab);
        QCOMPARE(activated.at(0).at(1).toString(), QStringLiteral("token-abc"));

        // De novo, o mesmo aviso: já foi usado
        emitSignal(QStringLiteral("ActionInvoked"), {uint(7), QStringLiteral("default")});
        QTest::qWait(300);
        QCOMPARE(activated.count(), 1);
    }

    void ignoresOtherNotificationsAndClosedOnes()
    {
        Notifier n(QDBusConnection::sessionBus(), kService);
        QSignalSpy activated(&n, &Notifier::activated);
        QObject tab;
        QVERIFY(n.notify(QStringLiteral("x"), QStringLiteral("y"), &tab));
        QTest::qWait(300);
        emitSignal(QStringLiteral("ActionInvoked"), {uint(99), QStringLiteral("default")});   // de outro programa
        emitSignal(QStringLiteral("NotificationClosed"), {uint(7), uint(2)});
        emitSignal(QStringLiteral("ActionInvoked"), {uint(7), QStringLiteral("default")});
        QTest::qWait(400);
        QCOMPARE(activated.count(), 0);
    }

    void closedTabIsForgotten()
    {
        Notifier n(QDBusConnection::sessionBus(), kService);
        QSignalSpy activated(&n, &Notifier::activated);
        auto *tab = new QObject;
        QVERIFY(n.notify(QStringLiteral("x"), QStringLiteral("y"), tab));
        QTest::qWait(300);
        delete tab;                                         // a aba foi fechada antes do clique
        emitSignal(QStringLiteral("ActionInvoked"), {uint(7), QStringLiteral("default")});
        QTest::qWait(400);
        QCOMPARE(activated.count(), 0);
    }
};

QTEST_GUILESS_MAIN(TestNotifier)
#include "tst_notifier.moc"
