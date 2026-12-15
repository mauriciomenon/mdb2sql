# MDB2SQL (Rust + Tauri + Svelte) - technical notes

Moved from the README (which is for the user) on 2026-11-30, text unchanged.

## Testado

Windows 11 Pro 10.0.26300 amd64 (WebView2 157) e Debian 13 amd64 (WSL), Rust 1.99.1, Tauri 2.12.5, DuckDB 2.0.0,
SQLite 3.54.1, mdbtools 1.0.1. Copias de bancos reais do NMR5 e um .mdb pequeno gerado para o teste:

| Teste | Resultado |
| --- | --- |
| `2026-07-14 DB4.accdb` (115 MB) pelo mdbtools → SQLite, x conversoes de referencia (.duckdb e .sqlite) | 287 tabelas e 113.962 linhas, contagem igual tabela a tabela |
| O mesmo arquivo pelo driver ODBC x mdbtools | iguais celula a celula nas 287 tabelas |
| `2026-06-25 DB3 1.accdb` (115 MB) pelo mdbtools e pelo ODBC x referencias | 287 tabelas e 113.826 linhas, contagem igual tabela a tabela; ODBC x mdbtools iguais celula a celula |
| `tests/data/sample.mdb` (versionado, gerado por `scripts/make_test_mdb.ps1`) pelo mdbtools | tipos e NULL preservados no SQLite e na tela (`cargo test`, Windows e Debian) |
| Pesquisa `tension de campo` no DB4 | acha RTUNO 50 / PNTNO 9 em RANGER_SOANLG, fora das 100 primeiras linhas |

## Desempenho

Protocolo comum das 4 stacks (REGRA_DESEMPENHO): build release, copias dos bancos, 3 execucoes por caso, mediana,
um caso por processo (pico de memoria do processo). Maquina: Intel Core Ultra 7 258V (8 nucleos), 31,5 GB RAM, SSD
NVMe, Windows 11. "Lista" = ate a lista de tabelas; "1a tabela" = lista + esquema, 100 linhas e contagem da primeira
tabela; a conversao para SQLite termina junto com a lista. Exportar: so o tempo da exportacao, com o Access aberto pelo
ODBC. Antes = 1.3.0 com a releitura do SQLite e 4 mdb-export; depois = sem releitura e min(nucleos - 1, 6) mdb-export.

| Caso (s) | DB4 antes | DB4 depois | DB3 1 antes | DB3 1 depois | Pico de memoria |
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

`bench_open_protocol` (`MDB2SQL_BENCH_CASE=open`), DB3 (287 tabelas, 112.190 linhas), 3 execucoes intercaladas antes
e depois, mediana, segundos. a = lista na tela, b = 1a tabela com linhas, c = coluna Linhas preenchida, resto = o
que a 1a pesquisa em todas as tabelas, o SQL ou a exportacao ainda esperam.

| Banco | a antes | a depois | b antes | b depois | c antes | c depois | resto depois |
| --- | --- | --- | --- | --- | --- | --- | --- |
| DB3.sqlite | 2,69 | 0,03 | 2,78 | 0,05 | 2,78 | 0,09 | 1,92 |
| DB3.duckdb | 0,32 | 0,10 | 0,42 | 0,19 | 0,42 | 0,45 | 0 |
| DB3.accdb (ODBC) | 6,59 | 5,94 | 6,65 | 6,01 | 6,65 | 6,23 | 0 |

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
Com `MDB2SQL_TEST_DB3_DIR` (pasta com copias do DB3 e a lista de termos) o `cargo test` confere a aceitacao da pesquisa
de termos e mede a busca em todas as tabelas. Com `MDB2SQL_TEST_ACCDB`,
`MDB2SQL_TEST_DUCKDB` e `MDB2SQL_TEST_SQLITE` (copias) o `cargo test` tambem confere um Access real contra as
conversoes de referencia.

Stack: Rust 1.99.1, tauri 2.12 (tauri-cli 2.12.4, tauri-plugin-dialog 2.8, tauri-plugin-opener 2.7), crate duckdb
1.20000.2 (DuckDB 2.0.0 bundled), rusqlite 0.41.1 (SQLite bundled), odbc-api 29.3 (so Windows), rust_xlsxwriter
0.102, mdbtools 1.0.1 estatico, Svelte 5.57 + Vite 8.3. Versoes exatas: `rust-toolchain.toml`, `Cargo.lock` e
`pnpm-lock.yaml` (raiz).

## Versao

A fonte unica e `version` em `Cargo.toml`; `ui/package.json` repete o numero e o `cargo test` confere. O commit
(`git rev-parse HEAD`) e a data dele entram no About pelo build oficial; fora dele, "dev".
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
