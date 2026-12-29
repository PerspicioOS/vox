// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QSettings>
#include <QString>
#include <QVariantList>

// Preferências do Vox, guardadas em ~/.config/Perspicio/Vox.conf ($XDG_CONFIG_HOME respeitado),
// fora da pasta do programa: sobrevivem a atualizações. Um só objeto para todas as janelas.
class Settings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // Aparência
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY changed)                  // system, light, dark
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY changed)   // vazio = fonte fixa do sistema
    Q_PROPERTY(qreal fontSize READ fontSize WRITE setFontSize NOTIFY changed)
    Q_PROPERTY(qreal defaultFontSize READ defaultFontSize CONSTANT)
    Q_PROPERTY(int opacity READ opacity WRITE setOpacity NOTIFY changed)               // 74..100 (%)
    Q_PROPERTY(bool blur READ blur WRITE setBlur NOTIFY changed)
    Q_PROPERTY(int cursorShape READ cursorShape WRITE setCursorShape NOTIFY changed)    // 0 bloco, 1 sublinhado, 2 barra
    Q_PROPERTY(bool cursorBlink READ cursorBlink WRITE setCursorBlink NOTIFY changed)
    Q_PROPERTY(QString colorScheme READ colorScheme WRITE setColorScheme NOTIFY changed)

    // Comportamento
    Q_PROPERTY(QString shell READ shell WRITE setShell NOTIFY changed)                  // vazio = shell do usuário
    Q_PROPERTY(QString startDirectory READ startDirectory WRITE setStartDirectory NOTIFY changed)   // inherit, home, custom
    Q_PROPERTY(QString customDirectory READ customDirectory WRITE setCustomDirectory NOTIFY changed)
    Q_PROPERTY(int scrollbackLines READ scrollbackLines WRITE setScrollbackLines NOTIFY changed)
    Q_PROPERTY(bool confirmClose READ confirmClose WRITE setConfirmClose NOTIFY changed)
    Q_PROPERTY(QString newTabDirectory READ newTabDirectory WRITE setNewTabDirectory NOTIFY changed)   // current, home, start
    Q_PROPERTY(bool confirmPaste READ confirmPaste WRITE setConfirmPaste NOTIFY changed)
    Q_PROPERTY(QString clipboardAccess READ clipboardAccess WRITE setClipboardAccess NOTIFY changed)   // ask, deny
    // Ctrl+C copia (com seleção) e Ctrl+V cola, como no Windows
    Q_PROPERTY(bool windowsClipboardKeys READ windowsClipboardKeys WRITE setWindowsClipboardKeys NOTIFY changed)
    Q_PROPERTY(bool openLinks READ openLinks WRITE setOpenLinks NOTIFY changed)        // Ctrl+clique abre links
    // Avisar quando um comando demorado termina numa aba fora de vista: segundos (0 = não avisar)
    Q_PROPERTY(int notifyAfterSeconds READ notifyAfterSeconds WRITE setNotifyAfterSeconds NOTIFY changed)

    // Atalhos (a revisão muda sempre que algum atalho muda, para o QML religar)
    Q_PROPERTY(int shortcutsRevision READ shortcutsRevision NOTIFY shortcutsChanged)
    Q_PROPERTY(QVariantList shortcutActions READ shortcutActions CONSTANT)

public:
    explicit Settings(QObject *parent = nullptr);
    // Para testes: arquivo de configuração explícito
    explicit Settings(const QString &file, QObject *parent = nullptr);

    QString theme() const;
    void setTheme(const QString &v);
    QString fontFamily() const;
    void setFontFamily(const QString &v);
    qreal fontSize() const;
    void setFontSize(qreal v);
    qreal defaultFontSize() const;
    int opacity() const;
    void setOpacity(int v);
    bool blur() const;
    void setBlur(bool v);
    int cursorShape() const;
    void setCursorShape(int v);
    bool cursorBlink() const;
    void setCursorBlink(bool v);
    QString colorScheme() const;
    void setColorScheme(const QString &v);

    QString shell() const;
    void setShell(const QString &v);
    QString startDirectory() const;
    void setStartDirectory(const QString &v);
    QString customDirectory() const;
    void setCustomDirectory(const QString &v);
    int scrollbackLines() const;
    void setScrollbackLines(int v);
    bool confirmClose() const;
    void setConfirmClose(bool v);
    QString newTabDirectory() const;
    void setNewTabDirectory(const QString &v);
    bool confirmPaste() const;
    void setConfirmPaste(bool v);
    QString clipboardAccess() const;
    void setClipboardAccess(const QString &v);
    bool windowsClipboardKeys() const;
    void setWindowsClipboardKeys(bool v);
    bool openLinks() const;
    void setOpenLinks(bool v);
    int notifyAfterSeconds() const;
    void setNotifyAfterSeconds(int v);

    int shortcutsRevision() const { return m_shortcutsRevision; }
    QVariantList shortcutActions() const;
    Q_INVOKABLE QString shortcut(const QString &action) const;
    Q_INVOKABLE QString defaultShortcut(const QString &action) const;
    // Devolve "" se aceitou; senão, a explicação (em português) do porquê não
    Q_INVOKABLE QString setShortcut(const QString &action, const QString &sequence);
    Q_INVOKABLE QString validateShortcut(const QString &action, const QString &sequence) const;
    Q_INVOKABLE void resetShortcuts();
    // Texto do atalho para mostrar (ex.: "Ctrl+Shift+T")
    Q_INVOKABLE QString shortcutText(const QString &sequence) const;
    // Monta a sequência a partir de uma tecla pressionada (gravação de atalho)
    Q_INVOKABLE QString sequenceFor(int key, int modifiers) const;

    static constexpr int kMinOpacity = 74;      // PHIG: o vidro nunca abaixo de 74%
    static constexpr int kMinScrollback = 0;
    static constexpr int kMaxScrollback = 100000;
    static constexpr qreal kMinFontSize = 6;
    static constexpr qreal kMaxFontSize = 48;

signals:
    void changed();
    void shortcutsChanged();

private:
    void set(const char *key, const QVariant &value);
    QSettings m_s;
    int m_shortcutsRevision = 0;
};
