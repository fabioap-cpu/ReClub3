# ReClub3

Port experimental de **Midnight Club 3: DUB Edition Remix** da Xbox original para Windows x64 por recompilação estática. Projeto independente, sem afiliação aos titulares do jogo.

**O jogo não está incluído.** Precisas da tua própria cópia da edição Remix da Xbox. O primeiro arranque gera a biblioteca do jogo localmente.

## v0.2.0 Remaster experimental

Inclui o renderizador D3D12, os shaders HLSL e a opção de estilo gráfico. A compilação dos shaders requer Python 3. A pasta compiler tem de acompanhar o executável.

## Reconstrução em C++

Na validação incremental de 29 de dezembro de 2026 às 01h05 UTC, a secção principal da Xbox atingiu **84,080% das entradas** (15 511 de 18 448) e **94,974% dos endereços de instrução** (972 384 de 1 023 847). O inventário completo atingiu 74,648% das entradas e 83,225% das instruções. Estes valores medem o código abrangido pelas rotinas reconstruídas. A validação integral do lote seguinte ficou em pausa.

Depois de atingir 100% de cobertura, será ainda preciso adaptar e validar o código para PC, incluindo instruções e precisão da CPU, gestão de memória, sincronização, comandos e shaders da GPU, áudio e dispositivos de entrada. A integração exige testes de equivalência e de condução.

[ReClub3 com Remaster](https://github.com/fabioap-cpu/ReClub3) · [Reconstrução em C++](https://github.com/fabioap-cpu/DeClub3)

## Instalação

1. Descarrega o ZIP **win64** na [página de releases](https://github.com/fabioap-cpu/ReClub3/releases/latest).
2. Extrai o ZIP completo para uma pasta com permissões de escrita. Mantém as DLLs e a pasta `compiler` junto ao executável.
3. Coloca **default.xbe** diretamente na pasta **assets**, com os restantes ficheiros e pastas do disco. Preserva os nomes e a estrutura original. O carregador também aceita imagens de disco Xbox com extensão .iso.
4. Abre **MidnightClub3.exe** e aguarda a preparação inicial. Quando terminar, prime Enter ou A para iniciar. As ferramentas de compilação estão incluídas.
5. Usa o teclado ou um comando compatível com SDL3. Em Cruise ou numa corrida de carreira, abre **Start → Options → Graphics**.

## Versão de referência

Midnight Club 3: DUB Edition Remix, Xbox original. Title ID 54540079, XDK 5849. SHA-1 de default.xbe **12a6c094f2b27178af7cc0e512fca7888c2e3324**. A edição base e outras revisões não foram validadas.

## Teclado

O teclado partilha a porta 1 com o comando. Ao perder o foco, a janela liberta as teclas. Os ícones no jogo continuam a ser os da Xbox.

| Tecla | Função na configuração de origem |
|---|---|
| W / S | Acelerar / travar e fazer marcha-atrás |
| A / D | Virar à esquerda / direita |
| Enter / Tab | Start e pausa / Back |
| Setas | Direcional e navegação |
| Espaço / Esc ou Backspace | A e confirmar / B e voltar |
| X / Y | Botões X / Y |
| E / Q | Botões preto / branco |
| F / G | Premir o analógico esquerdo / direito |
| J / L e I / K | Analógico direito na horizontal e vertical |
| Z / C | Analógico esquerdo para baixo / cima |

A entrada por teclado é digital. Um comando permite dosear o acelerador e a direção.

## Opções

Usa cima e baixo para selecionar, esquerda e direita para ajustar, A para avançar e B para voltar. Na última linha, usa esquerda e direita para mudar de página. As alterações ficam em settings.toml junto ao executável.

| Página | Definições |
|---|---|
| Display | Modo de ecrã, resolução até 4K, escala interna de 50% a 200%, limite de FPS e VSync |
| Quality | Perfil, texturas, anti-serrilhado, filtragem anisotrópica até 16× e reflexos |
| World | Distância de desenho, rodas, motion blur e rastos de luz |
| Camera & time | Campo de visão, efeito da velocidade, lógica variável ou fixa e cache de shaders |
| Driving | Condução arcade, danos, dificuldade da IA, polícia em Cruise e fogo por danos |

O ZIP começa em Direct3D 12, janela sem bordas, resolução do ambiente de trabalho, escala a 100% e limite de FPS do monitor. A lógica variável atua na condução. Os menus e a pausa podem ter um ritmo diferente. Para testar sem limite, seleciona FPS → Max com VSync desligado.

## Compatibilidade e suporte

Usa Windows x64, CPU compatível com x86-64-v2, GPU Direct3D 12 e teclado ou comando. A entrada via SDL3 suporta comandos Xbox, PlayStation e Switch. A validação foi parcial em Windows 11. Podem existir diferenças de iluminação, animação e temporização entre modos e equipamentos.

Preserva a pasta hdd ao atualizar. Se a preparação falhar, verifica logs/compile.log e logs/mc3.log e confirma o SHA-1 do executável Xbox.

Ver [compilação e distribuição](docs/BUILD.md) e [créditos](NOTICE.md).
