# Desempenho do Vox (0.1.1)

Este documento registra o diagnóstico feito antes de qualquer mudança, o que foi alterado e as
medições antes e depois. **Todas as medições foram feitas no ambiente de desenvolvimento**
(contêiner Ubuntu 24.04, 2 núcleos, sem GPU, Xvfb com renderização por software), **não** no
Dell Latitude 3400. Os números absolutos do seu computador serão diferentes. A comparação vale
porque as duas versões foram medidas na mesma máquina, do mesmo jeito. No fim há instruções para
repetir tudo no Dell.

## 1. Ponto de partida

Medição feita por você no Dell Latitude 3400 (i5-8265U, UHD 620, 8 GB, Debian 13, Plasma 6.3.6,
Wayland, 1366×768), com `time seq 1 2000000`:

| Terminal | real | user | sys | linhas/s |
|---|---|---|---|---|
| Konsole | 2,155 s | 0,041 s | 1,830 s | 928 074 |
| Vox 0.1.0 | 10,507 s | 0,043 s | 1,563 s | 190 349 |

## 2. Diagnóstico (antes de mudar qualquer coisa)

Ferramentas: `voxbench` (criado para isso, em `bench/`), `callgrind` (valgrind) no emulador e
no aplicativo, e cronometragem do aplicativo inteiro no X virtual.

**Separando as partes.** O `voxbench` mede três coisas isoladas: só a emulação (bytes →
libvterm → tela e histórico do Vox, sem desenhar), só o desenho de um quadro e o aplicativo
completo. No 0.1.0, numa tela de 40×160:

- só a emulação de `seq 1 2000000` levava **11,8 s**, praticamente o tempo inteiro do aplicativo;
- desenhar um quadro levava 0,3 a 2,6 ms. Mesmo a 60 quadros por segundo, isso daria no máximo
  cerca de 0,15 s em 10 s de saída;
- o tempo crescia com o tamanho da tela (27×115: 6,9 s; 40×160: 11,8 s). Isso apontava para
  algo proporcional à área da tela a cada linha.

**Onde o tempo ia (callgrind, emulação de `seq`, Vox 0.1.0):**

| Função | Parte do tempo | O que é |
|---|---|---|
| `vterm_screen_get_cell` | 35,4 % | o Vox lia célula por célula cada linha que saía para o histórico |
| `memmove` | 31,6 % | a camada de tela da libvterm move **a tela inteira** uma linha para cima a cada linha nova |
| `erase_internal` | 9,9 % | limpeza da linha nova, célula por célula |
| `sb_pushline_from_row` | 4,6 % | cópia da linha para o histórico (dentro da libvterm) |
| `pushLine` do Vox | 3,7 % | cópia de novo, para o histórico do Vox |
| `moverect_internal` | 3,2 % | idem à rolagem |
| interpretação do texto (`on_text`, `putglyph`, UTF-8) | menos de 5 % | o trabalho de emulação em si |

**Conclusão do diagnóstico:** o gargalo **não** era o PTY, nem o desenho, nem a interpretação
das sequências pela libvterm. Era a **camada de tela** da libvterm (`VTermScreen`, a parte
opcional que guarda a grade) somada ao jeito como o Vox lia essa grade: a cada linha que rolava,
a tela inteira era copiada e a linha que saía era lida e copiada duas vezes. Com linhas curtas
(`seq`) isso acontece 2 milhões de vezes.

O desenho e a leitura do PTY tinham custos menores, mas reais, e também foram melhorados (veja
abaixo). Threads não foram necessárias (seção 5).

## 3. O que mudou

### 3.1 Tela própria sobre o VTermState (o motor continua sendo a libvterm)

A libvterm tem duas camadas: o **VTermState** (interpreta as sequências: cursor, cores, modos,
tela alternativa, regiões de rolagem) e o **VTermScreen** (uma grade de células opcional). O Vox
continua usando a libvterm inteira para a emulação, mas trocou o VTermScreen por uma grade
própria, ligada diretamente aos avisos do VTermState (`putglyph`, `scrollrect`, `moverect`,
`erase`, `resize` etc.):

- **Rolar não copia mais a tela.** A grade é um anel de linhas com um mapa de índices; rolar a
  tela inteira é girar o mapa. A linha que sai vai direto para o histórico, sem ser lida célula a
  célula.
- **Cada linha sabe até onde está ocupada.** Limpar e guardar uma linha mexe só na parte usada
  (uma linha do `seq` tem 7 caracteres, não 160).
- **O histórico reaproveita memória.** Com o histórico cheio, a linha mais antiga sai e a memória
  dela é reaproveitada pela nova (sem alocar).
- **O Vox sabe quais linhas mudaram** e passa só essas para o desenho.

O motor de emulação não foi trocado (a libvterm continua interpretando tudo). A correção da
nova grade foi verificada com um **teste diferencial**: o mesmo fluxo de bytes vai para o Vox e
para a libvterm com o VTermScreen original, e as duas telas são comparadas célula por célula
(texto, largura, atributos, cores, cursor e histórico), incluindo 12 sequências aleatórias de
milhares de comandos (`tests/tst_screen_oracle.cpp`).

### 3.2 Desenho

- Só as linhas que mudaram são redesenhadas (antes, a área inteira a cada atualização). O
  cursor piscando redesenha só a linha dele.
- Glifos pré-calculados: cada caractere é convertido em glifo da fonte uma vez só
  (`QRawFont`); o texto é desenhado em blocos com posições exatas (`QGlyphRun`). Caracteres que
  a fonte principal não tem (emoji, alguns símbolos) e letras com acentos combinados continuam no
  caminho antigo, com a fonte reserva do sistema.
- O aviso de "o histórico mudou" (que atualiza a barra de rolagem) sai no máximo uma vez por
  quadro, e não a cada bloco de saída.

O resultado foi comparado **pixel a pixel** com o 0.1.0 em 7 cenas (atributos nos temas escuro,
claro e Solarized, `seq`, linhas coloridas, Unicode e linhas de caixa, tela do htop): **0 pixels
diferentes** em todas.

### 3.3 Leitura do PTY

- Lê em blocos de 64 KiB numa área de memória reaproveitada (sem alocar a cada leitura) e entrega
  ao emulador sem cópia.
- Lê vários blocos seguidos por rodada, até no máximo ~8 ms. Depois devolve o controle ao Qt, para
  o teclado (Ctrl+C) e o desenho não esperarem. Nada é descartado e a ordem é mantida.

### 3.4 Atualizações por quadro

A saída é processada assim que chega, sem limite de quadros. O desenho é pedido ao Qt Quick, que
junta tudo num só quadro sincronizado com a tela. Assim o emulador não fica preso à taxa de
atualização do monitor, e o último estado sempre aparece (verificado: ao fim do `seq` a tela
mostra `2000000` e o prompt).

## 4. Resultados (ambiente de desenvolvimento)

### 4.1 Aplicativo completo: `time seq 1 2000000`

Janela de 1366×738 numa tela virtual de 1366×768 (como no Dell), tema claro, com vidro e
transparência ligados:

| Versão | Medições (real) | Média |
|---|---|---|
| Vox 0.1.0 | 12,35 · 12,87 · 12,59 · 12,89 s | **12,7 s** |
| Vox 0.1.1 | 0,70 · 0,84 · 0,86 · 0,83 · 0,80 · 0,70 · 0,62 s | **0,77 s** |

**Cerca de 16 vezes mais rápido** neste ambiente. Aqui o 0.1.0 levou 12,7 s, contra 10,5 s no
seu Dell, então as máquinas têm ordem de grandeza parecida. Se a proporção se mantiver, o 0.1.1
deve ficar abaixo de 1 s no Dell, mas **isso é uma estimativa, não uma medição**. Precisa ser
confirmado no Dell (seção 6). O Konsole não pôde ser medido aqui.

### 4.2 Só a emulação (`voxbench`)

| Teste | 0.1.0 (27×115) | 0.1.1 (27×115) | 0.1.0 (40×160) | 0.1.1 (40×160) |
|---|---|---|---|---|
| `seq 1 2000000` | 5 781 ms | **297 ms** | 10 258 ms | **300 ms** |
| 40 MB em linhas de 76 caracteres | 2 341 ms | **719 ms** | 3 529 ms | **714 ms** |
| 200 mil linhas coloridas | 962 ms | **340 ms** | 1 388 ms | **329 ms** |
| 3000 telas redesenhadas (tipo htop) | 150 ms | 152 ms | 301 ms | 303 ms |
| 300 mil linhas Unicode | 1 388 ms | **459 ms** | 2 031 ms | **447 ms** |

O tempo da 0.1.1 não depende mais do tamanho da janela. Agora o que sobra é quase todo a
interpretação do texto pela libvterm, que é inerente. O redesenho de telas inteiras (htop) já
era rápido e ficou igual.

### 4.3 Desenho de um quadro (média de 200)

| Cena | 0.1.0 (27×115) | 0.1.1 (27×115) | 0.1.0 (40×160) | 0.1.1 (40×160) |
|---|---|---|---|---|
| números (`seq`), tema escuro | 0,15 ms | **0,07 ms** | 0,29 ms | **0,15 ms** |
| texto longo, tema claro | 0,57 ms | **0,39 ms** | 0,91 ms | **0,62 ms** |
| linhas coloridas | 0,76 ms | **0,31 ms** | 1,20 ms | **0,54 ms** |
| Unicode e linhas de caixa | 1,36 ms | **0,75 ms** | 2,24 ms | **1,22 ms** |

Isso é o quadro inteiro. Na maior parte do tempo, só as linhas que mudaram são redesenhadas.

### 4.4 Memória, abertura, resposta e uso ocioso

Memória residente (VmRSS) do processo, mesma sequência de passos nas duas versões:

| Situação | 0.1.0 | 0.1.1 |
|---|---|---|
| 1 aba, ociosa | 70,6 MB | 70,3 MB |
| 1 aba + 10 mil linhas | 72,6 MB | 72,5 MB |
| 1 aba, histórico cheio (10 mil linhas, depois de 1 milhão) | 72,8 MB | 72,6 MB |
| 3 abas | 88,3 MB | 87,6 MB |

A memória ficou igual ou um pouco menor, e o histórico configurado continua inteiro. Os valores
são maiores que os seus (66/73 MB) porque aqui o Qt vem do conda-forge e a renderização é por
software.

| Item | 0.1.0 | 0.1.1 |
|---|---|---|
| Janela aparecendo após iniciar | 0,12 s | 0,12 s |
| CPU ociosa com o cursor piscando (10 s) | 0,07 s de CPU | 0,06 s de CPU |
| Ctrl+C durante uma inundação de saída (tecla → programa recebe SIGINT) | — | 12 a 18 ms |
| Troca de abas | instantânea, sem diferença de memória | idem |

## 5. Threads

Não foram usadas. Com o emulador processando cerca de 6,7 milhões de linhas curtas por segundo na
thread principal, e o desenho de um quadro levando menos de 1,3 ms, mover a emulação para outra
thread traria travas, cópias da tela entre threads e risco com a afinidade de objetos do Qt, sem
ganho que justificasse. O tempo restante do `seq` no aplicativo (0,8 s para 2 milhões de linhas)
fica perto do custo da própria interpretação. O limite de ~8 ms por rodada de leitura já mantém o
teclado responsivo durante inundações.

## 6. Como repetir as medições no Dell

1. Aplicativo completo, numa janela maximizada e sem outros programas pesados abertos:

        time seq 1 2000000

   Repita 3 a 5 vezes e use a média. Faça o mesmo no Konsole, na mesma situação.

2. Ferramenta de medição (opcional; não vai no pacote):

        cmake -S . -B build-bench -G Ninja -DCMAKE_BUILD_TYPE=Release -DVOX_BUILD_BENCH=ON
        cmake --build build-bench
        ./build-bench/voxbench            # tela de 27×115
        ./build-bench/voxbench 40 160     # outro tamanho (linhas colunas)

   `VOXBENCH_SEQ=500000` muda a quantidade de linhas do teste `seq`. `voxbench snap PASTA`
   salva as 7 imagens de referência usadas na comparação pixel a pixel.

3. Memória: `grep VmRSS /proc/$(pidof vox)/status` com 1 aba e com 3 abas.

## 7. Diferenças propositais em relação à camada de tela da libvterm

O teste diferencial encontrou três pontos em que a libvterm original perde ou estraga dados. O
Vox faz diferente de propósito:

- **Meio caractere largo.** Ao escrever, apagar ou inserir em cima de uma das metades de um
  caractere largo (CJK, emoji), a libvterm deixa a outra metade "solta". O Vox a apaga, como o
  xterm.
- **Redimensionar.** A libvterm perde o fim de uma linha longa quando o começo dela já está no
  histórico, e corta na nova largura as linhas que traz de volta do histórico. O Vox reorganiza
  a linha lógica inteira nos dois casos e nunca perde texto. Isso é verificado por um teste
  com 30 sequências aleatórias de 25 redimensionamentos cada.
- **Caractere largo na borda.** Quando um caractere largo não cabe na última coluna, sobra uma
  célula vazia. O Vox marca essa célula: ela não vira espaço ao copiar e some ao reorganizar as
  linhas. Ao reorganizar, um caractere largo nunca é partido entre duas linhas.
