// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QStandardPaths>
#include <QTextStream>
#include <QUrl>

#include <fcntl.h>
#include <unistd.h>

#include "app/application.h"
#include "core/ptyprocess.h"
#include "ui/iconprovider.h"

namespace {

// Se o Vox foi aberto sem entrada/saída padrão, os descritores 0–2 ficam com /dev/null (evita
// que um descritor do próprio Vox ocupe esses números e vaze para o shell)
void ensureStandardDescriptors()
{
    for (int fd = 0; fd <= 2; ++fd) {
        if (::fcntl(fd, F_GETFD) == -1) {
            const int n = ::open("/dev/null", O_RDWR);
            if (n >= 0 && n != fd) {
                ::dup2(n, fd);
                ::close(n);
            }
        }
    }
}

// A pasta de onde o Vox foi chamado. $PWD preserva o caminho com links simbólicos, se for o mesmo lugar.
QString inheritedDirectory()
{
    const QString cwd = QDir::currentPath();
    const QString pwd = qEnvironmentVariable("PWD");
    if (!pwd.isEmpty() && QFileInfo(pwd).isDir()
        && QFileInfo(pwd).canonicalFilePath() == QFileInfo(cwd).canonicalFilePath())
        return QDir::cleanPath(pwd);
    return cwd;
}

QString resolveDirectory(const QString &arg)
{
    QString path = arg;
    if (path.startsWith(QLatin1String("file:")))
        path = QUrl(path).toLocalFile();
    if (path == QLatin1String("~"))
        path = QDir::homePath();
    else if (path.startsWith(QLatin1String("~/")))
        path = QDir::homePath() + path.mid(1);
    const QFileInfo fi(QDir::current(), path);
    return fi.isDir() ? QDir::cleanPath(fi.absoluteFilePath()) : QString();
}

}   // namespace

int main(int argc, char *argv[])
{
    ensureStandardDescriptors();

    // 1) Linha de comando, sem interface gráfica: "vox --help", "vox --version" e o aviso de root
    //    funcionam até sem tela (por SSH, num console de texto).
    LaunchOptions launch;
    QString inheritedDir;
    {
        QCoreApplication core(argc, argv);
        core.setApplicationName(QStringLiteral("Vox"));
        core.setApplicationVersion(QStringLiteral(VOX_VERSION));
        inheritedDir = inheritedDirectory();

        // Tudo depois de -e (ou --) é o comando a executar, com os próprios argumentos (contrato do
        // x-terminal-emulator do Debian). Esses argumentos não são opções do Vox.
        QStringList options;
        QStringList command;
        const QStringList all = core.arguments();
        options << all.value(0);
        for (int i = 1; i < all.size(); ++i) {
            const QString &a = all.at(i);
            if (a == QLatin1String("-e") || a == QLatin1String("--execute") || a == QLatin1String("-x")
                || a == QLatin1String("--")) {
                command = all.mid(i + 1);
                break;
            }
            if (a.startsWith(QLatin1String("--execute="))) {
                command = QStringList{a.mid(10)} + all.mid(i + 1);
                break;
            }
            options << a;
        }

        QCommandLineParser parser;
        parser.setApplicationDescription(QStringLiteral(
            "Vox - terminal do Perspicio OS\n\n"
            "Exemplos:\n"
            "  vox\n"
            "  vox --working-directory ~/Documentos\n"
            "  vox -e htop\n"
            "  vox -T \"Servidor\" -e ssh usuario@servidor"));
        const QCommandLineOption helpOption = parser.addHelpOption();
        const QCommandLineOption versionOption = parser.addVersionOption();
        const QCommandLineOption dirOption({QStringLiteral("w"), QStringLiteral("working-directory"), QStringLiteral("workdir")},
            QStringLiteral("Abre o terminal nesta pasta."), QStringLiteral("pasta"));
        const QCommandLineOption titleOption({QStringLiteral("T"), QStringLiteral("title")},
            QStringLiteral("Título da aba."), QStringLiteral("título"));
        const QCommandLineOption holdOption(QStringLiteral("hold"),
            QStringLiteral("Mantém a aba aberta quando o comando termina."));
        const QCommandLineOption rootOption(QStringLiteral("allow-root"),
            QStringLiteral("Permite abrir o Vox como administrador (root). Não recomendado."));
        parser.addOption(dirOption);
        parser.addOption(titleOption);
        parser.addOption(holdOption);
        parser.addOption(rootOption);
        parser.addPositionalArgument(QStringLiteral("-e"),
            QStringLiteral("Executa o comando (e os argumentos que vierem depois) em vez do shell."),
            QStringLiteral("[-e comando [argumentos…]]"));

        if (!parser.parse(options)) {
            QTextStream(stderr) << parser.errorText() << "\n" << "Use vox --help para ver as opções.\n";
            return 2;
        }
        if (parser.isSet(helpOption))
            parser.showHelp(0);
        if (parser.isSet(versionOption))
            parser.showVersion();

        if (::geteuid() == 0 && !parser.isSet(rootOption)) {
            QTextStream(stderr) << "O Vox não deve ser aberto como administrador (root).\n"
                                   "Abra o Vox como usuário comum e use sudo só nos comandos que precisarem.\n";
            return 1;
        }

        if (parser.isSet(dirOption)) {
            launch.workingDirectory = resolveDirectory(parser.value(dirOption));
            if (launch.workingDirectory.isEmpty())
                QTextStream(stderr) << "vox: pasta não encontrada: " << parser.value(dirOption) << "\n";
        } else if (const QStringList pos = parser.positionalArguments(); pos.size() == 1) {
            // Compatibilidade: "vox /uma/pasta"
            launch.workingDirectory = resolveDirectory(pos.first());
        }
        launch.title = parser.value(titleOption);
        launch.hold = parser.isSet(holdOption);

        // "-e 'programa arg'" num único argumento (comum em lançadores): é separado em argumentos
        // como um shell faria com as aspas, mas sem executar shell nenhum
        if (command.size() == 1 && command.first().contains(QLatin1Char(' '))
            && !QFileInfo(command.first()).isExecutable()
            && QStandardPaths::findExecutable(command.first()).isEmpty())
            command = QProcess::splitCommand(command.first());
        launch.command = command;
    }

    // 2) Interface
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Vox"));
    app.setOrganizationName(QStringLiteral("Perspicio"));
    app.setApplicationDisplayName(QStringLiteral("Vox"));
    app.setApplicationVersion(QStringLiteral(VOX_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral("vox"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("vox")));

    // Estilo "Basic": o mais leve, e deixa o visual todo por conta do Perspicio UI
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    if (QIcon::themeName().isEmpty())
        QIcon::setThemeName(QStringLiteral("breeze"));
    QIcon::setFallbackThemeName(QStringLiteral("hicolor"));

    VoxApp voxApp(nullptr);
    voxApp.setInheritedDirectory(inheritedDir);

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("icon"), new IconProvider);
    voxApp.setEngine(&engine);
    if (!voxApp.openWindow(launch))
        return 1;

    const int rc = app.exec();
    voxApp.destroyAllWindows();
    PtyProcess::reapAll(2000);
    return rc;
}
