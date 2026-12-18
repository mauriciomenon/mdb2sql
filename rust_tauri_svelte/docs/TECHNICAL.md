# MDB2SQL (Rust + Tauri + Svelte) - technical notes

Moved from the README (which is for the user) on 2026-11-30, text unchanged.

## Testado

Windows 11 Pro 10.0.26300 amd64 (WebView2 157) e Debian 13 amd64 (WSL), Rust 1.99.1, Tauri 2.12.5, DuckDB 2.0.0,
SQLite 3.54.1, mdbtools 1.0.1. Dois bancos Access reais de 115 MB (287 tabelas cada: conjunto A com 113.962 linhas e
conjunto B com 113.826 linhas) e um `.mdb` pequeno gerado para o teste:

| Teste | Resultado |
| --- | --- |
| Conjunto A `.accdb` (115 MB) pelo mdbtools → SQLite, x conversoes de referencia (.duckdb e .sqlite) | 287 tabelas e 113.962 linhas, contagem igual tabela a tabela |
| O mesmo arquivo pelo driver ODBC x mdbtools | iguais celula a celula nas 287 tabelas |
| Conjunto B `.accdb` (115 MB) pelo mdbtools e pelo ODBC x referencias | 287 tabelas e 113.826 linhas, contagem igual tabela a tabela; ODBC x mdbtools iguais celula a celula |
| `tests/data/sample.mdb` (versionado, gerado por `scripts/make_test_mdb.ps1`) pelo mdbtools | tipos e NULL preservados no SQLite e na tela (`cargo test`, Windows e Debian) |
| Pesquisa na tabela inteira no conjunto A | acha registro com acentos fora das 100 primeiras linhas |

## Desempenho

Protocolo comum das 4 pilhas: build release, copias dos bancos, 3 execucoes por caso, mediana,
um caso por processo (pico de memoria do processo). Maquina: Intel Core Ultra 7 258V (8 nucleos), 31,5 GB RAM, SSD
NVMe, Windows 11. "Lista" = ate a lista de tabelas; "1a tabela" = lista + esquema, 100 linhas e contagem da primeira
tabela; a conversao para SQLite termina junto com a lista. Exportar: so o tempo da exportacao, com o Access aberto pelo
ODBC. Antes = 1.3.0 com a releitura do SQLite e 4 mdb-export; depois = sem releitura e min(nucleos - 1, 6) mdb-export.

| Caso (s) | Conj. A antes | Conj. A depois | Conj. B antes | Conj. B depois | Pico de memoria |
| --- | --- | --- | --- | --- | --- |
| Access pelo ODBC: lista / 1a tabela | 18,7 / 18,8 | 10,3 / 10,4 | 20,4 / 20,6 | 11,0 / 11,1 | ~327 MB |
| Access pelo mdbtools: lista / 1a tabela | 49,8 / 49,9 | 35,2 / 35,3 | 76,8 / 77,0 | 41,2 / 41,3 | ~226 MB |
| Reabrir o SQLite salvo | 3,3 | 2,9 | 4,8 | 4,0 | ~207 MB |
| Exportar para SQLite (so a exportacao) | 4,7 | 3,3 | 5,5 | 3,1 | ~329 MB |
| Exportar para DuckDB (so a exportacao) | 3,4 | 3,3 | 4,7 | 3,2 | ~415 MB |
| Abrir o .sqlite de referencia | 4,0 | 3,2 | 3,4 | 3,0 | ~208 MB |
| Abrir o .duckdb de referencia | 0,2 | 0,2 | 0,2 | 0,1 | ~52 MB |

Contagens tabela a tabela iguais a referencia antes e depois (teste com Access real). Nao feito: mostrar a lista de
tabelas antes do fim da conversao (o motor da tela e o DuckDB que a leitura preenche; abrir tabela no meio da carga
pede uma segunda conexao e travas por tabela; ganho so na espera da 1a tela), tabelas grandes primeiro (o mdbtools
nao informa o tamanho antes do mdb-export) e cache ao reabrir o mesmo .accdb (o temporario e salvo ou apagado ao
fechar; salvar o SQLite e reabri-lo ja da o mesmo ganho: ~3 s).

### Abertura sem esperar a copia do SQLite nem as contagens (1.4.1)

O SQLite abre so com a lista de tabelas (`sqlite_io::SqliteFile`): cada tabela e copiada para o DuckDB em memoria na
primeira vez que e aberta (tipos, texto de reserva e rowid como antes); o SQL, a pesquisa em todas as tabelas, a
Pesquisa Avancada e a exportacao copiam antes as que faltam ("resto"). A copia vai celula a celula para o Appender
sem `Vec<Value>` por linha nem `String` por texto. A coluna Linhas e contada depois da 1a tabela (`table_rows`,
`RowCount`), fora do lock, no proprio arquivo quando e SQLite; abrir outro banco ou fechar para a contagem.
A extensao sqlite do DuckDB leria direto do arquivo, mas sao 47 MB dentro do exe.

`bench_open_protocol` (`MDB2SQL_BENCH_CASE=open`), conjunto B (287 tabelas, 112.190 linhas), 3 execucoes intercaladas antes
e depois, mediana, segundos. a = lista na tela, b = 1a tabela com linhas, c = coluna Linhas preenchida, resto = o
que a 1a pesquisa em todas as tabelas, o SQL ou a exportacao ainda esperam.

| Banco | a antes | a depois | b antes | b depois | c antes | c depois | resto depois |
| --- | --- | --- | --- | --- | --- | --- | --- |
| conjunto_b.sqlite | 2,69 | 0,03 | 2,78 | 0,05 | 2,78 | 0,09 | 1,92 |
| conjunto_b.duckdb | 0,32 | 0,10 | 0,42 | 0,19 | 0,42 | 0,45 | 0 |
| conjunto_b.accdb (ODBC) | 6,59 | 5,94 | 6,65 | 6,01 | 6,65 | 6,23 | 0 |

## Build

```powershell
pwsh -NoProfile -File build_w11_amd64.ps1        # Windows -> dist\w11\amd64\ (exe, zip, NSIS, MSI)
pwsh -NoProfile -File build_debian_amd64_wsl.ps1 # Debian pelo WSL -> dist\debian\amd64\ (.deb, .zip)
```

Comandos, produtos, pastas de trabalho e limpeza: [README-BUILD.txt](README-BUILD.txt).

Testes: `cargo test` (abrir os tres formatos, Access pelo mdbtools com o `.mdb` versionado, SQLite convertido,
salvar/apagar/limpar o temporario e as pastas de reserva, pesquisa na tabela inteira e em todas as tabelas, aba SQL
so leitura, linhas marcadas, pesquisa de termos e relatorio, exportar e reabrir, Excel, CSV, filtros, Sobre, links
liberados, versoes) e `pnpm --filter mdb2sql-ui test` (`node --test`: funcoes da grade, dos caminhos e dos menus,
catalogos de idioma, nenhum texto fora do catalogo e os valores de CSS; `vitest`: a tela montada no jsdom com um
backend falso no lugar do invoke, executando abrir, menus, atalhos, sair, salvar, exportar, pesquisas, colunas, marcas,
Pesquisa Avancada e Log).
Com `MDB2SQL_TEST_DB3_DIR` (pasta com copias de um banco de teste e lista de termos) o `cargo test` confere a aceitacao da pesquisa
de termos e mede a busca em todas as tabelas. Com `MDB2SQL_TEST_ACCDB`,
`MDB2SQL_TEST_DUCKDB` e `MDB2SQL_TEST_SQLITE` (copias) o `cargo test` tambem confere um Access real contra as
conversoes de referencia.

Stack: Rust 1.99.1, tauri 2.12 (tauri-cli 2.12.4, tauri-plugin-dialog 2.8, tauri-plugin-opener 2.7), crate duckdb
1.20000.2 (DuckDB 2.0.0 bundled), rusqlite 0.41.1 (SQLite bundled), odbc-api 29.3 (so Windows), rust_xlsxwriter
0.102, mdbtools 1.0.1 estatico, Svelte 5.57 + Vite 8.3. Versoes exatas: `rust-toolchain.toml`, `Cargo.lock` e
`pnpm-lock.yaml` (raiz).

## Versao

A fonte unica e `version` em `Cargo.toml`; `ui/package.json` repete o numero e o `cargo test` confere. O commit
(`git rev-parse HEAD`, `MDB2SQL_COMMIT`) entra no About pelo build
oficial ("Versao 1.5.5 - commit <40 digitos>", `BUILD_LABEL` em `build.rs`); fora dele, "dev". Desde
1.5.4 a hora do build ate o minuto (`MDB2SQL_BUILD_TIME`, `BUILD_TIME`) vai ao lado do nome ("MDB2SQL (Rust) -
AAAA-MM-DDTHH:MM"; `scripts/build_w11.ps1`, `scripts/build_debian.sh`).
Historico: [CHANGELOG.md](CHANGELOG.md).

## Interface

Desde 1.5.3 `ui/src/app.css` desenha a caixa de marcar e o circulo de opcao (`appearance: none`, 13 px) nos dois
temas; com `@media (forced-colors: active)` (tema de contraste do Windows) volta a caixa nativa. A borda da lista de
tabelas (`startNavResize` em `ui/src/settings.svelte.js`) acaba o arraste no primeiro movimento sem botao, para um
soltar fora da janela que nao chega a pagina; a coluna da grade e a linha da Pesquisa Avancada seguram o ponteiro
(`setPointerCapture`).

Largura da lista de tabelas (1.5.3, a mesma regra e os mesmos nomes de constante nas 4, em minusculas no Zig, em
`ui/src/grid.js`): `TABLES_LIST_MIN`
262 px e `TABLES_LIST_MAX` 0,35 da janela (`tablesListWidth`) ao abrir o arquivo (`fitTables` em
`ui/src/settings.svelte.js`, chamado por `ui/src/database.svelte.js`: o nome mais longo, com a estrela se for
favorita, e o maior entre `TABLES_ROWS_SAMPLE` e o titulo `tables.rows`, medidos na letra do app, mais `TABLES_LIST_PAD`) e ao redimensionar a janela (`onresize` em `ui/src/App.svelte`);
`TABLES_DRAG_MIN` 160 px e `TABLES_DRAG_MAX` 0,5, nunca abaixo de `TABLES_LIST_MIN` (`tablesDragWidth`), no arraste
da borda. Nada e gravado: a chave
`mdb2sql.navWidth` de um arquivo de configuracao antigo nao e lida. O menu da linha de status abre acima do clique
(`keepInside` com `above` em `ui/src/keys.js`). As favoritas sao ordenadas pelo nome em minusculas, codigo a codigo
(`favoritesFirst` em `ui/src/grid.js`), como nas outras 3.

## 1.5.5

A caixa Colunas (`Dialogs.svelte`) poe `--cell` = `columnCellWidth` (`grid.js`):
`max(160px, calc(<nome mais longo> * 1.6ch + 36px))`, `COLUMN_CELL_MIN` 160 (dono 17/12, a regra do Go), de 1 a 6 por
linha, 12 px entre elas; a lista com `box-sizing: border-box` (80 px com o respiro e a borda, como o Go).

## 1.5.4

Exibir > Colunas so vale na aba Dados com colunas (`ui/src/commands.svelte.js`: `off: s.tab !== 'data' ||
!s.columns.length`). O clique na tabela ja aberta nao faz nada (`Sidebar.svelte`: `name !== selectedTable &&
openTable(name)`); o clique na tabela ja escolhida da lista da Pesquisa Avancada (`TermsTab.svelte`) e a seta, Home
ou End na ponta da lista de tabelas (`tableKey` em `ui/src/data.svelte.js`) tambem nao.

Linhas: `LIMITS` (50, 100, 500, 1000), `FIT_ROWS` (0, Ajustar a janela) e `ROW_CHOICES` em `ui/src/menus.js`. O padrao
vai em `mdb2sql.rows` (`ROWS_KEY` em `state.svelte.js`): '50' a '1000' ou 'fit'; sem valor ou com outro, 100
(`rowsChoice`). `pageRows` (`grid.js`) troca `FIT_ROWS` pelas linhas que cabem inteiras na area `data-rows-area`:
(clientHeight - `GRID_BAR` - altura do `thead`) / altura de uma `tbody tr`, ao menos 1; antes da 1a medida 28 e 27 px
(`GRID_HEAD`, `GRID_ROW`); `GRID_BAR` (5 px) so na moldura vazia; area fora da tela: as linhas pedidas antes. Em
Ajustar a janela `fitLater` (`data.svelte.js`) chama `fitNow` `FIT_DELAY_MS` (150 ms) depois do ultimo resize da
janela ou pointerup (a borda do Log) e da troca de aba, Log, numero de filtros ou altura das caixas da Pesquisa
Avancada. `fitNow` so recarrega quando a conta muda, a partir da pagina que tem a 1a linha da tela
(`floor(shownOffset / rows) * rows`), e `fitTerms` (`search.svelte.js`) faz o mesmo na grade da Pesquisa Avancada. O
resultado do SQL mede no Executar.

Carga que falha deixa a tabela da tela como estava. `openTable` (`data.svelte.js`) so aplica a resposta da ultima carga
(`loadReq`, conferido de novo depois do `tick`), da mesma tabela, filtros, pesquisa e pagina: resposta antiga nunca
troca a nova. `shown` guarda a tabela da tela com a pesquisa, os filtros, a pagina, a ordem, a escolha de Linhas e as
linhas medidas. No erro da ultima carga `shown` volta: tabela escolhida, filtros, pagina, ordem, `limit` e `dataRows`
(Ajustar a janela tambem; nada gravado), e a grade da Pesquisa Avancada que o outro Linhas recarregou e pedida de novo
com esse Linhas. Em Tabela atual a caixa volta para `shown.search` e a digitacao agendada para (`searchTimer`); com a
lista de Todas as tabelas a caixa fica com o termo da lista. So as marcadas: a falha da mesma tabela nao muda; a de
outra devolve o que o clique tirou (`leftOnly`). Sem grade na tela (F5 ou outro arquivo) nenhuma tabela fica
escolhida, e o clique tenta de novo. `openTable` devolve `false` e `openFound` volta o escopo e a caixa, sem a seta. Na
Pesquisa Avancada `openTermsTable` (`search.svelte.js`) descarta resposta velha por `termsReq` e, no erro, volta a
lista para a tabela da grade (`termsPage`) sem recarregar.

Acentos na Pesquisa Avancada: o motor compara `strip_accents(lower(trim(...)))` nos dois modos (`term_keys`,
`cell_keys` e `hit_cte` em `src/backend/terms.rs`). `clean` tira so o repetido por maiusculas (`to_lowercase`); o
repetido so por acento sai no motor, por um `DELETE` em `"mdb2sql terms"` do termo com o mesmo
`strip_accents(lower(term))` de um anterior (sem crate de Unicode a mais). A tela conta os repetidos com `fold`
(`parseTerms` em `grid.js`: NFD e `\p{M}`). Contem tambem exige `strip_accents(lower(trim(term))) <> ''`: um termo so
de acento nao acha nada (`contains(cell, '')` achava toda linha).

Caixa vazia da Pesquisa Avancada: `.terms-rules` fica sobre a textarea, na mesma celula da grade (`.terms-box`), so com
a caixa vazia; `modes` poe o modo escolhido a esquerda. Em `TermsTab.svelte` `.terms-rules` e
`grid-template-columns: repeat(2, minmax(0, 1fr))` com `gap: 8px` (como a lista e a grade dos encontrados) e o
respiro dos campos, `padding: var(--box-pad-y) var(--box-pad-x)` (4 e 12 px); cada `.terms-rule` tem o mesmo respiro
e 3 colunas `max-content` com `column-gap: var(--box-pad-x)` (12 px), cortadas por `overflow: clip` e
`overflow-clip-margin: content-box` (a janela estreita corta o exemplo antes do respiro). O espacamento e o do tema e
nao diminui para caber (dono 16/12): `fitRules` mede cada moldura inteira e, se uma nao cabe na metade, poe a classe
`one` e so o modo escolhido aparece. Na janela de 1280 os dois cabem nos 3 idiomas desde que o Exato "nao encontra
ABC-1234, AB" (com "ABC" o es pedia 465,9 px de 460). Os exemplos, 3 por modo desde 17/12 (o terceiro, U9A, mais estreito que os outros em cada coluna), sao `TERM_EXAMPLES` em `grid.js`.
O terceiro so aparece quando cabe inteiro na altura da caixa: `fitRules` poe a classe `short`, que o esconde, primeiro
(pela altura) e depois decide `one` medindo o que aparece.

Busca da aba Dados: o placeholder segue o escopo (`search.placeholderAll`, ou `search.placeholderTable` com a tabela
escolhida, em `DataTab.svelte`). `backTo` (`state.svelte.js`, `{ table, find }`) e gravado por `openFound`; com ele a
caixa ganha a classe `back` e o botao `search-back` (a seta curva) fica dentro dela, a esquerda do x. Um `$effect` em
`data.svelte.js` o tira com outro escopo, termo ou tabela; `resetTable` (`database.svelte.js`) com outro arquivo, F5 e
Fechar. `backToList` volta a Todas as tabelas com `backTo.find` e pesquisa de novo. Outra tabela fica com o termo da
caixa: `openTable` nao limpa `s.search`.

O mesmo arquivo: `samePath` (`ui/src/paths.js`) diz a `database.svelte.js` se o arquivo aberto e o mesmo (F5: o
filtro da lista fica). No Windows (pelo user agent do WebView) / vira \ e os dois textos vao para minusculas
(`toLowerCase`, letras acentuadas tambem); nos outros sistemas o texto tem de ser igual.

Nome dos pacotes: `scripts/package_w11.ps1` da `mdb2sql-<versao>-<commit>-w11-amd64-rust-tauri-svelte`, com
`<commit>` = `git rev-parse --short=12 HEAD` e `-dirty` quando `git status --porcelain` mostra alteracao.
`scripts/build_debian.sh` usa os mesmos 12 digitos e para com alteracao nao commitada: o nome do Debian nunca leva
`-dirty`.

Limite conhecido: no Exato, um termo so de acento (U+0301 sozinho, por exemplo) fica vazio sem o acento e acha as
celulas vazias (`''`, nao NULL), como uma linha em branco mantida pelas Preferencias. Entrada patologica; fica como
esta.

## Seguranca

O banco e aberto so para leitura (DuckDB por ATTACH READ_ONLY, SQLite com SQLITE_OPEN_READ_ONLY, Access com
ReadOnly=1 no ODBC; o mdbtools so le). Nomes de tabela sao conferidos contra a lista do banco; nome de coluna vai
entre aspas e todo valor de filtro e palavra da pesquisa vai como parametro da consulta, nunca no texto do SQL.
Temporarios sao criados de forma exclusiva (nome reservado no sistema de arquivos, sem "confere e depois cria") e na
pasta do usuario. O plugin opener so abre os dois links do About (`capabilities/default.json`; o `cargo test`
confere).

Alertas Dependabot desta stack (2026-11-18): `glib` 0.18 (GHSA-wrw7-89jp-8q8g, so Linux, puxado pelo Tauri 2 via
gtk-rs 0.18; a correcao 0.20 exige o Tauri 3, ainda alfa; o app nao usa `VariantStrIter`) e `picomatch` 4.0.7
(GHSA-fc5q-39xc-vjpf, ferramenta de build do Vite, sem versao corrigida publicada). Nenhum dos dois vai no exe do
Windows.
