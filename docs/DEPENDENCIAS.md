# Dependências e licenças

O código original do Vox é **MIT** (Copyright (c) 2026 Perspicio OS). Nenhuma dependência é
copiada para dentro do projeto: todas vêm de pacotes do Debian e são ligadas dinamicamente ou
carregadas em tempo de execução. Nenhuma impõe condição extra à distribuição do Vox.

## Execução (pacote `vox`)

| Pacote Debian 13 | Para quê | Licença | Observação |
|---|---|---|---|
| `libvterm0` (0.3.3) | emulação do terminal | MIT | — |
| `libqt6core6`, `libqt6gui6`, `libqt6qml6`, `libqt6quick6`, `libqt6quickcontrols2-6` (≥ 6.7) | interface | LGPL-3 / GPL-2 / GPL-3 (Qt) | ligação dinâmica, como no Fine e no Iris: o MIT do Vox continua valendo |
| `libqt6dbus6` (≥ 6.7) | aviso de comando concluído (serviço de notificações da sessão) | LGPL-3 (Qt) | parte do qt6-base; só conversa com a sessão local |
| `qml6-module-qtquick`, `-controls`, `-layouts`, `-window`, `-templates`, `qml6-module-qtqml-workerscript` | módulos QML | idem (Qt) | — |
| `qml6-module-perspicio-ui` (≥ 0.1.0, << 0.2~) | aparência (tema, janela, menus, diálogos…) | MIT | biblioteca do ecossistema; **não** é copiada para o Vox |
| `qt6-svg-plugins` | ícone SVG na janela "Sobre" | Qt | — |
| `libc6`, `libstdc++6` | sistema | LGPL / GPL com exceção de runtime | — |

Recomendados (não obrigatórios): `fonts-hack` ou `fonts-dejavu-core` (fonte monoespaçada) e
`breeze-icon-theme` (ícones da barra lateral das configurações).

O desfoque do KWin vem do Perspicio UI (que usa o KF6WindowSystem, LGPL); o Vox não depende do
KDE Frameworks diretamente.

**Não é dependência:** a Perspicio UI Gallery, o Konsole, o Fine.

## Compilação

`debhelper` (≥ 13), `cmake` (≥ 3.21), `ninja-build`, `pkg-config`, `qt6-base-dev`,
`qt6-declarative-dev`, `qt6-declarative-dev-tools`, `libvterm-dev` (≥ 0.3),
`qml6-module-perspicio-ui`. Testes: Qt Test e Qt D-Bus (vêm em `qt6-base-dev`); o teste do aviso usa `dbus-run-session` (pacote `dbus`) quando existe, senão se pula.

## Componentes de terceiros reaproveitados

Código adaptado de terceiros:

| Item | Origem | Licença |
|---|---|---|
| `TerminalEmulator::resizeGrid()` em `src/core/terminalemulator.cpp` (reorganização das linhas ao redimensionar) | adaptado de `resize_buffer()` de `src/screen.c` da libvterm 0.3.3, com correções para não perder texto | MIT, Copyright (c) 2008 Paul Evans; aviso original em `LICENSES/libvterm-MIT.txt` e em `debian/copyright` |

Itens de origem própria do ecossistema:

| Item | Origem | Licença |
|---|---|---|
| `src/ui/iconprovider.*` (ícones do tema do sistema no QML) | Fine 0.1.4 | MIT, mesmo autor |
| `qml/controls/SettingSwitch.qml` (botão liga/desliga) | proposta da Perspicio UI Gallery | MIT, mesmo autor |
| Paletas "Tango" e "Solarized" | valores de cores públicos (Tango: domínio público; Solarized: MIT, Ethan Schoonover) | — |
| Paleta "Perspicio" e ícone do Vox | originais | MIT |
