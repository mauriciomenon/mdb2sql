# Testes e asserts removidos com ordem do dono

`scripts/checks/trava_remocao_testes.py` falha quando some um teste ou cai a contagem de asserts de um arquivo de
teste. Um teste que sai de um arquivo e entra, na mesma mudanca, em outro arquivo de teste da mesma linguagem conta
como movido, nao como removido, e os asserts dele vao junto (a queda no arquivo de origem e paga pelo que o arquivo de
destino ganhou; desde 15/12). Cada item abaixo cita o teste (com o nome antigo, numa linha so: a ferramenta procura o
nome inteiro, nao um pedaco dele) ou o arquivo, a data, a versao e o motivo. Desde 14/12 so vale a linha que a propria mudanca
acrescenta: uma aprovacao antiga nao libera uma remocao nova. O CI roda a ferramenta em todo pull request e em todo
push no master e no dev (`.github/workflows/trava_remocao_testes.yml`); o pre-commit a roda nos arquivos preparados
para o commit (id `trava-remocao-testes` em `.pre-commit-config.yaml`).

- 2026-12-29, C++ 0.3.4, ordem do dono (29/12, sobre o decimal com mais de 15 digitos no SQLite: "ja foi decidido"; a
  regra das outras versoes: numero fica numero): o teste de cpp_qt6/tests/RegressaoDadosTests.cpp mudou de nome e de
  valores, com 2 asserts a mais. Nome antigo: `decimalLongoViraTextoExatoNoSqlite`

- 2026-12-17, 1.5.5, ordem do dono (17/12 ~10h: "mude logo", sobre trocar o teste do FreeType; antes: "nao queria
  FreeType, nao queria nada diferente entre os sistemas operacionais na renderizacao"): o FreeType do Qt no Windows saiu
  do Python (main.py, theme.py) e o teste que o exigia (letra cinza) em python_pyqt6/tests/test_main_window.py virou
  test_no_font_engine_of_its_own_on_any_system (nenhum fontengine). Nome antigo:
  `test_text_is_smoothed_in_gray_as_webview2`

- 2026-12-14, 1.5.3, ordem do dono (questionario de 14/12 13h56, lista de tabelas: "Encaixa, 262 px a 35%": "Go e Rust
  deixam de gravar a largura"): o teste da lateral do Rust em rust_tauri_svelte/ui/src/app.spec.js mudou de nome e de
  valores (a largura gravada nao vale mais; o arraste nao grava). Nome antigo:
  `sidebar: width from the settings file, dragged by its border and saved`
- 2026-12-14, 1.5.3, mesma ordem (lista de tabelas "Encaixa, 262 px a 35%"): o teste da largura da lista do Zig em
  zig_imgui/src/gridtools.zig mudou de nome (40% virou 35%, a regra das 4) com os mesmos 3 asserts. Nome antigo:
  `table list width: Table and Rows whole with the thin bar (no sideways bar), never under 262 nor over 40% of the window`
- 2026-12-14, 1.5.3, ordem do dono ("arrume ja", 14/12 13h20, sobre "searchRows/rowSearchText do Go sao codigo
  morto; recomendo apagar com os testes deles"): as duas funcoes sairam de go_wails_react/frontend/src/logic.ts (so os
  testes as chamavam; a aba SQL nao filtra no front) e com elas os 2 testes e 11 asserts em
  go_wails_react/frontend/src/App.test.jsx:
  `searches every column, ignoring case`
  `finds rows with one cell holding every word, in any order, ignoring accents`

- 2026-12-14, 1.5.3, zig_imgui/src/gridtools.zig: o teste mudou de nome junto com a largura da lista de tabelas (260
  para 262 px, decisao do dono de 13/12); o corpo continua. Nome antigo:
  `table list width: Table and Rows whole with the thin bar (no sideways bar), never under 260 nor over 40% of the window`
- 2026-12-14, 1.5.3, ordem do dono ("tabela ... fica parecendo que tem uma coluna apos [a ultima coluna] e nao tem ...
  usar o espaco reservado para a tabela e tudo mais mas 'fechar' ali apos [a ultima coluna] e deixar todo o fundo
  padrao sem as linhas e alternacao de cores mais na direita ... em todas esta igual. nao precisa criar uma quebra
  absurda nao quero que a area reservada mude nao, mas nao dar a impressao que tem colunas sem nome fantasmas."): o
  teste da grade do Python em python_pyqt6/tests/test_main_window.py mudou de nome e de valores (depois da ultima
  coluna so o fundo da lista, sem titulo, listra nem linha) com os mesmos 3 asserts. Nome antigo:
  `test_the_grid_title_stripes_and_lines_go_to_the_edge`
- 2026-12-14, 1.5.3, ordem do dono ("se tem diferenca visual tem que resolver agora ... comportamento igual entre dados
  e entradas da mesma natureza"), a pilha que destoava alinhada as outras 3: 3 testes do Zig mudaram de nome e de
  valores, com os mesmos asserts (ou mais). zig_imgui/src/gridtools.zig (o Enter na busca da caixa Colunas fecha, como
  nas outras 3), nome antigo:
  `Columns dialog keys: Enter in the search box does not close, Esc always does`
  zig_imgui/src/log.zig (a linha do Log com 2 espacos depois da hora e com as quebras de linha do texto), nome antigo:
  `log lines carry the time, stay one line each and drop the oldest past the limit`
  zig_imgui/src/screen.zig (abrir aparece na hora na barra de baixo, como nas outras 3), nome antigo:
  `owner 09/12: every wait shows in the status bar only after 1 s; opening, exporting and the terms search at 0.15 s`
- 2026-12-16, 1.5.4, ordem do dono (spec A46, secao 0, 14h10: "Os DOIS blocos da caixa vazia ficam LADO A LADO ... o
  escolhido a esquerda ... nada um embaixo do outro"): o teste da caixa vazia do Rust em rust_tauri_svelte/ui/src/app.spec.js
  mudou de nome (o escolhido fica a esquerda, nao em cima) com os mesmos asserts. Nome antigo:
  `the empty terms box shows the rules of both modes, the chosen one on top, and hides them with text`
- 2026-12-16, 1.5.4, ordem do dono (16h30, a pergunta de sair: "e evidente que tem que ser com a barra ou emular ela"):
  as 2 perguntas de sair do Go voltam a ter a faixa de titulo; o teste das faixas em
  go_wails_react/frontend/src/dialogs.browser.test.jsx mudou de nome (as perguntas de sair tambem com a faixa) e mede as
  duas com a regra da faixa (STRIP) e o mesmo assert. Nome antigo:
  `draws every dialog with the title strip of a window, the exit questions without it (%s)`
