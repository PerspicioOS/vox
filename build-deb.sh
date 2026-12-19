#!/bin/sh
# Gera o pacote .deb do Vox (rodar dentro da pasta do projeto, no Debian 13).
set -e
cd "$(dirname "$0")"

# Evita erro de "relógio" quando o zip veio de outro computador
find . -type f -exec touch {} +

# O Vox usa o Perspicio UI: o pacote qml6-module-perspicio-ui precisa estar instalado
if ! dpkg -s qml6-module-perspicio-ui >/dev/null 2>&1; then
    echo "Falta o Perspicio UI. Gere e instale primeiro (na pasta do perspicio-ui):"
    echo "    ./build-deb.sh && sudo apt install ../qml6-module-perspicio-ui_*.deb"
    exit 1
fi

sudo apt install -y build-essential debhelper dpkg-dev fakeroot cmake ninja-build pkg-config \
    qt6-base-dev qt6-declarative-dev qt6-declarative-dev-tools libvterm-dev

dpkg-buildpackage -us -uc -b

VERSION=$(dpkg-parsechangelog -S Version)
ARCH=$(dpkg --print-architecture)
echo
echo "Pronto! O pacote está na pasta acima:"
ls -1 "../vox_${VERSION}_${ARCH}.deb"
echo "Instalar:  sudo apt install ../vox_${VERSION}_${ARCH}.deb"
echo "Instalar o Vox não muda o terminal padrão. Para usar com o \"Abrir no terminal\" do Fine:"
echo "    Configurações do sistema > Aplicativos padrão > Emulador de terminal > Vox"
echo "    ou: sudo update-alternatives --config x-terminal-emulator"
