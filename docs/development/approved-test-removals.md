# Testes e asserts removidos com ordem do dono

`scripts/checks/trava_remocao_testes.py` falha quando some um teste ou cai a contagem de asserts de um arquivo de teste. Cada
item abaixo cita o teste (com o nome antigo, numa linha so: a ferramenta procura o texto inteiro) ou o arquivo, a
data, a versao e o motivo. Desde 14/12 so vale a linha que a propria mudanca acrescenta: uma aprovacao antiga nao
libera uma remocao nova. O CI roda a ferramenta em todo pull request e em todo push no master e no dev
(`.github/workflows/trava_remocao_testes.yml`).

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
