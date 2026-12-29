# Vox — terminal do Perspicio OS  (v0.1.3)

*Vox*, do latim: **voz**. A conversa direta entre você e o sistema.

C++ / Qt 6 (QML). Requer Qt ≥ 6.7 (o Debian 13 traz 6.8).
A emulação do terminal usa a **libvterm** (licença MIT); a aparência vem do **Perspicio UI**
(`import Perspicio.UI`, pacote `qml6-module-perspicio-ui`): janela Liquid Glass com desfoque,
barra de título, botões, menus, janelinhas, barra lateral das configurações e avisos.
O Vox é o primeiro app feito desde o início com a biblioteca.

Licença: **MIT** (arquivo `LICENSE`). Copyright (c) 2026 Perspicio OS. Use, altere, redistribua
e venda à vontade, inclusive em projetos com outra licença; só mantenha o aviso de créditos.
Repositório: https://github.com/PerspicioOS/vox

![Vox no tema escuro](docs/images/vox-escuro.png)

## Novidades da 0.1.3

- **Ctrl+C e Ctrl+V como no Windows:** com texto selecionado, Ctrl+C copia; sem seleção,
  interrompe o programa. Ctrl+V cola (no vim e no nano a tecla continua sendo do programa).
- **Links com Ctrl+clique:** endereços da web, arquivos e pastas que aparecem no terminal.
  Programas nunca são executados: o Vox abre a pasta onde eles estão.
- **Arrastar arquivos** do Fine para o terminal cola o caminho, já entre aspas.
- **Aviso quando um comando demorado termina** numa aba que não está à vista.

Tudo pode ser desligado em Configurações → Comportamento. Detalhes em `CHANGELOG.md`.

## Novidades da 0.1.1

Versão de desempenho: saídas grandes ficaram muitas vezes mais rápidas (`seq 1 2000000`: de
12,7 s para 0,8 s no ambiente de testes), com a mesma aparência e as mesmas funções. Também
corrige perdas de texto ao redimensionar. Detalhes em `docs/DESEMPENHO.md` e `CHANGELOG.md`.

## O que tem desde a 0.1.0

- Terminal de verdade, com pseudoterminal (PTY): funciona com Bash, Zsh e Fish e com nano, vim,
  top, htop, less, tmux, ssh e sudo.
- Sequências ANSI/VT, 16 e 256 cores, cor real (true color), UTF-8 e Unicode (acentos, CJK,
  caracteres combinados), tela alternativa, mouse nos programas que usam mouse, histórico de
  saída com rolagem, redimensionamento com reorganização das linhas.
- Abas independentes (cada uma com o próprio shell, pasta, título e histórico). A barra de abas
  só aparece com duas abas ou mais, dentro da própria barra de título. Arrastar muda a ordem;
  clique duplo renomeia.
- Várias janelas num só processo (economiza memória).
- Pesquisa no terminal, seleção com o mouse (clique duplo = palavra, triplo = linha), copiar e
  colar, colar com o botão do meio.
- Configurações: tema, fonte, tamanho, opacidade, desfoque, cursor, esquema de cores, shell,
  pasta inicial, histórico, confirmações e atalhos (personalizáveis).
- Nada de mensagens de boas-vindas: o que aparece é só o que o seu shell escreve.

## Instalar (Debian 13)

Antes, o Perspicio UI precisa estar instalado (na pasta do `perspicio-ui`):

    ./build-deb.sh && sudo apt install ../qml6-module-perspicio-ui_0.1.0_amd64.deb

Depois, na pasta do Vox:

    ./build-deb.sh
    sudo apt install ../vox_0.1.3_amd64.deb

Instalar o Vox **não** remove o Konsole nem muda o terminal padrão.

### Usar o Vox como terminal padrão (e no "Abrir no terminal" do Fine)

O Fine 0.1.4 procura o terminal nesta ordem: o escolhido no KDE, `xdg-terminal-exec`,
`x-terminal-emulator` e uma lista de terminais conhecidos. Para o Fine abrir o Vox, escolha um:

- **KDE Plasma:** Configurações do sistema → Aplicativos padrão → Emulador de terminal → Vox.
- **Debian:** `sudo update-alternatives --config x-terminal-emulator` e escolha `/usr/bin/vox`.

Nos dois casos o Fine inicia o Vox com a pasta como diretório de trabalho, e o Vox abre nela.
Nada no Fine precisa mudar.

## Compilar sem empacotar (para testar)

    sudo apt install build-essential cmake ninja-build pkg-config qt6-base-dev \
        qt6-declarative-dev qt6-declarative-dev-tools libvterm-dev \
        qml6-module-qtquick qml6-module-qtquick-controls qml6-module-qtquick-layouts \
        qml6-module-qtquick-window qml6-module-qtquick-templates qml6-module-qtqml-workerscript
    cmake -S . -B build -G Ninja
    cmake --build build
    ./build/vox
    cd build && ctest --output-on-failure      # testes automáticos

## Linha de comando

| Comando | O que faz |
|---|---|
| `vox` | Abre na pasta inicial das configurações (padrão: a pasta de onde foi chamado; pelo menu, a pasta pessoal) |
| `vox --working-directory PASTA` | Abre na pasta (aceita espaços, acentos e qualquer caractere; também `-w` e `--workdir`) |
| `vox -e comando [args…]` | Roda o comando em vez do shell; tudo depois de `-e` é do comando. A aba fecha quando ele termina |
| `vox -T "título" …` / `--title` | Título da aba |
| `vox --hold -e …` | Mantém a aba aberta quando o comando termina |
| `vox --help`, `vox --version` | Ajuda e versão (funcionam sem tela, por SSH) |

O Vox nunca monta uma linha de comando de shell: o programa e os argumentos vão direto ao
sistema (`execvp`). `vox -e "htop -d 10"` (tudo num argumento só, como alguns lançadores fazem)
é separado em argumentos respeitando as aspas, sem executar shell nenhum.

## Atalhos

| Ação | Atalho |
|---|---|
| Nova aba | Ctrl + Shift + T |
| Nova janela | Ctrl + Shift + N |
| Fechar aba | Ctrl + Shift + W |
| Copiar / Colar | Ctrl + Shift + C / Ctrl + Shift + V |
| Localizar | Ctrl + Shift + F (Enter = para cima, Shift+Enter = para baixo, Esc fecha) |
| Fonte maior / menor / normal | Ctrl + + / Ctrl + − / Ctrl + 0 (também Ctrl + roda do mouse) |
| Próxima / anterior aba | Ctrl + Page Down / Ctrl + Page Up |
| Tela cheia | F11 |
| Rolar o histórico | Shift + Page Up / Page Down, Ctrl + Shift + Home / End, roda do mouse |

Ctrl+C, Ctrl+D, Ctrl+Z, Ctrl+L, Ctrl+R, Ctrl+W, Ctrl+Q, Tab, Esc e as teclas com Alt **sempre**
vão para o shell e os programas. As configurações não deixam criar atalhos que os roubem.

**Mouse em programas que usam mouse** (htop, mc, vim com `mouse=a`, tmux): os cliques vão para o
programa. Segure **Shift** para selecionar texto ou abrir o menu do Vox.

## Privacidade e segurança

- Nenhuma conexão de rede, telemetria, anúncio ou coleta de dados. O Vox não guarda os comandos
  digitados: o histórico de comandos é o do próprio shell; o histórico de saída fica só na memória.
- Roda com os privilégios do usuário; recusa abrir como root (use `sudo` só nos comandos).
- Colar várias linhas ou texto com caracteres de controle escondidos pede confirmação; os
  caracteres de controle são removidos antes de colar.
- Programas que tentam escrever na área de transferência (OSC 52) só conseguem com a sua
  autorização; ler a área de transferência é sempre negado.
- Fechar uma aba ou janela com um programa em execução pede confirmação; ao fechar, os processos
  recebem SIGHUP (como em qualquer terminal) e são recolhidos, sem zumbis.
- Títulos enviados pelos programas são limpos de caracteres de controle.

## Estrutura

```text
vox/
├── src/
│   ├── core/          PTY e processos, emulação (libvterm), histórico, sessões, cores
│   ├── ui/            área do terminal (desenho, teclado, mouse, seleção), linhas de caixa
│   ├── app/           preferências, janelas, integração com o sistema
│   └── main.cpp       linha de comando
├── qml/               janela, abas, pesquisa, configurações (com Perspicio UI)
├── assets/icons/      ícone oficial (SVG + PNG 16 a 256)
├── data/              .desktop e metadados AppStream
├── debian/            empacotamento
├── tests/             testes automáticos (QtTest)
├── docs/              motor, arquitetura, dependências, testes, Perspicio UI, manual (vox.1)
├── CMakeLists.txt
├── build-deb.sh
├── CHANGELOG.md
└── LICENSE
```

Documentação técnica:
[motor de terminal](docs/MOTOR.md) ·
[arquitetura](docs/ARQUITETURA.md) ·
[dependências e licenças](docs/DEPENDENCIAS.md) ·
[uso do Perspicio UI e propostas](docs/PERSPICIO-UI.md) ·
[relatório de testes e limitações](docs/TESTES.md)
