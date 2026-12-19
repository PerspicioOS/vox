// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class QQuickWindow;

// Opções da linha de comando para a primeira janela
struct LaunchOptions {
    QString workingDirectory;   // --working-directory (vazio = conforme as configurações)
    QStringList command;        // -e (vazio = shell)
    QString title;              // -T / --title
    bool hold = false;          // --hold
};

// Integração do Vox com o sistema e gerência das janelas (um só processo para várias janelas,
// o que economiza memória). Exposto ao QML como o singleton "VoxApp".
class VoxApp : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString homePath READ homePath CONSTANT)
    Q_PROPERTY(QString inheritedDirectory READ inheritedDirectory CONSTANT)
    Q_PROPERTY(int windowCount READ windowCount NOTIFY windowCountChanged)

public:
    // Sem construtor padrão de propósito: o QML usa create(), que devolve o objeto do main()
    explicit VoxApp(QObject *parent);
    static VoxApp *create(QQmlEngine *qmlEngine, QJSEngine *jsEngine);
    static VoxApp *instance();

    void setEngine(QQmlEngine *engine) { m_engine = engine; }
    void setInheritedDirectory(const QString &dir) { m_inheritedDir = dir; }

    QString version() const;
    QString homePath() const;
    QString inheritedDirectory() const { return m_inheritedDir; }
    int windowCount() const { return int(m_windows.size()); }

    // Cria uma janela. Devolve false se o QML não pôde ser carregado.
    bool openWindow(const LaunchOptions &options);
    void destroyAllWindows();                            // ao sair (encerra as sessões)

    Q_INVOKABLE void newWindow(const QString &workingDirectory);
    Q_INVOKABLE void releaseWindow(QObject *window);     // chamado quando a janela fecha
    Q_INVOKABLE void closeAllWindows();
    Q_INVOKABLE void openSettings();                     // uma só janela de configurações

    // Pasta inicial conforme as configurações (start: inherit/home/custom)
    Q_INVOKABLE QString startDirectory(const QString &mode, const QString &custom) const;
    Q_INVOKABLE bool isDirectory(const QString &path) const;
    Q_INVOKABLE QString displayPath(const QString &path) const;    // /home/ana/x -> ~/x

    Q_INVOKABLE QVariantList availableShells() const;               // [{path, name}]
    Q_INVOKABLE QString userShell() const;
    Q_INVOKABLE QStringList monospaceFamilies() const;
    Q_INVOKABLE QString systemMonospaceFamily() const;
    Q_INVOKABLE QVariantList colorSchemes() const;                  // [{id, name}]
    // Fundo do esquema de cores (transparente = vidro do Perspicio UI)
    Q_INVOKABLE QColor schemeBackground(const QString &id, bool dark) const;
    Q_INVOKABLE QVariantList schemeColors(const QString &id, bool dark) const;   // 16 cores ANSI

    Q_INVOKABLE void copyToClipboard(const QString &text);          // OSC 52 autorizado pelo usuário
    Q_INVOKABLE void alertWindow(QObject *window);                  // aviso sonoro com a janela no fundo

signals:
    void windowCountChanged();

private:
    QQmlEngine *m_engine = nullptr;
    QList<QPointer<QQuickWindow>> m_windows;
    QPointer<QQuickWindow> m_settingsWindow;
    QString m_inheritedDir;
};
