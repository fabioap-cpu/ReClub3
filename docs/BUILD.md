# Compilar em Windows x64

1. Instala Git, Visual Studio 2022 com desenvolvimento em C++, Windows SDK, LLVM com Clang e LLD, CMake 3.25 ou superior e Ninja. O empacotamento também utiliza Python 3 e PowerShell.
2. Extrai a tua edição Remix da Xbox para assets na raiz do projeto. Confirma que assets/default.xbe corresponde ao SHA-1 indicado no README.
3. Executa build.bat. O CMake obtém as dependências pela Internet. Mantém o ficheiro config/game.toml e o SDK adaptado. O resultado fica em out/build/release.
4. Executa release.bat para criar o pacote em dist. Para repetir, escolhe outra pasta com o argumento -OutputDirectory dist/teste2. Se usares um DXC externo, indica a pasta com as licenças em -VendorDirectory.
5. Antes de publicar, executa python scripts/verify-distribution.py . --kind source sobre a árvore Git preparada. O empacotamento verifica a pasta e o ZIP e escreve SHA256SUMS.txt.

Distribui apenas o ZIP auditado e a soma SHA-256. A pasta de compilação contém dados locais que devem ficar fora do repositório.


## Verificar a tradução da edição Remix

Depois da compilação, executa `python scripts/check-translation.py generated/game`. O teste verifica as 128 unidades de tradução, a correspondência entre funções e endereços e a ausência de instruções sem implementação. Também aceita o caminho para `compiler/work/MidnightClub3` de uma preparação local.

Os intervalos em `config/game.toml` identificam dados embutidos em secções executáveis da revisão indicada no README. Os bytes continuam disponíveis para leitura. A pesquisa de funções permanece ativa fora desses intervalos. Ao adaptar outra revisão, volta a verificar os limites e a lista de funções antes de atualizar a referência do teste.

O argumento opcional `--log logs/compile.log` verifica se a tradução registou zero descodificações sobrepostas. As entradas explícitas de 0x3FA00 e 0x476E0 têm prioridade sobre os apontadores especulativos. A opção ignored_pointer_seeds ignora 0x3FB5E apenas durante a pesquisa de apontadores em secções de dados. Mantém a instrução nesse endereço e os saltos diretos.

## Shaders do Remaster

O CMake usa por defeito as duas tabelas pré-compiladas em `sdk/runtime/gpu/mc3/precompiled`. O utilizador recebe os shaders incorporados no executável. A preparação local do jogo usa os programas da pasta compiler.

Para editar HLSL, ativa `-DMC3_REBUILD_SHADERS=ON` no CMake com Python 3 instalado. Depois de validar as alterações, atualiza os dois ficheiros .inc a partir de native-shaders na pasta de compilação. As ferramentas de auditoria e empacotamento dos responsáveis pela distribuição também usam Python.
