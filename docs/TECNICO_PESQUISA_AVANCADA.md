# Pesquisa Avançada (secao 22) - documento tecnico das 4 versoes

Para quem mexe no codigo. O README de cada versao e para o usuario; este arquivo explica como a aba funciona por dentro.
Especificacao aprovada: BRIEF secao 22 e mockup v8 (fora do repo, na pasta de trabalho do dono).

## Regras comuns (iguais nas 4)
- Termo = cada linha da caixa sem espacos nas pontas; a linha inteira e um termo (espacos de dentro ficam). A quebra no
  fim da colagem do Excel nao abre linha; a caixa vazia nao tem linha. Repetido (sem diferenciar maiusculas) entra uma
  vez e conta em "repetidos" (acentuadas tambem: Tensao/TENSAO). Linha = quebra CRLF, LF ou CR. "N linhas de
  entrada" = as linhas da caixa (em branco, "-" e repetidas incluidas); nao muda com as Preferencias.
- Preferencias: ignorar linha em branco e linha so com "-" (" - " sai, "CGS-1" fica), ambos ligados por padrao.
  Desligado, a linha vira termo: o termo vazio acha a celula vazia (texto vazio depois de tirar os espacos), nos dois
  modos, nunca toda linha; "-" e termo comum.
- Valor inteiro: celula como texto, sem espacos nas pontas, igual ao termo (sem maiusculas); termo que se le como numero
  casa tambem as colunas numericas do schema pelo valor. Contem: a celula contem o termo. Nas Preferencias as duas
  opcoes mostram essa explicacao na dica (1.5.3, as 4).
- Enter nas Preferencias = OK (como o botao padrao do Qt); so um botao de acao com o foco (OK, Cancelar) faz a sua
  acao. Esc = Cancelar. Com uma janela aberta, o resto da tela nao recebe foco nem atalhos.
- Preferencias desta pesquisa (botao da aba): so ate fechar o app. Configuracoes > Preferencias...: abas Geral (= menu
  Configuracoes) e Pesquisa Avancada (padroes gravados, aplicados na hora).
- Acoes: Exportar..., Copiar Dados e Salvar so com alguma tabela achada; Copiar dos nao encontrados so com algum;
  Limpar so com algo a limpar; Pesquisar em "Esta tabela" so com uma tabela aberta.
- Botoes da barra de cima e da aba com uma largura (maior texto nos 3 idiomas + 32 px com a borda, como o mockup v8)
  e uma altura; numeros com separador de milhar no idioma da tela; em destaque so
  Pesquisar, Salvar e o Copiar dos nao encontrados. Linha tenue de 1 px (10% da cor do texto sobre o fundo) entre a
  entrada, o resultado e os nao encontrados. A aba rola quando nao cabe; nada rola sozinho.
- Estas regras de desenho ficam aqui, nao nos READMEs das versoes (o README e do usuario).

## Onde esta em cada versao
| Parte | Python (PyQt6) | Go (Wails/React) | Rust (Tauri/Svelte) | Zig (ImGui) |
|---|---|---|---|---|
| Ler os termos | backend/terms.py parse_terms | frontend/src/logic.ts parseTerms, termLines; backend/terms.go CleanTerms | ui/src/grid.js parseTerms | src/terms.zig parse |
| Termo vazio no SQL | terms.py _hits_cte (CASE ... list_contains) | backend/terms.go termsWith | src/backend/terms.rs search | src/terms.zig writeMatches |
| Aba | ui/terms_tab.py _create_terms_page | frontend/src/TermsTab.tsx (componente TermsTab, montado em App.tsx) e TermsTab.css .terms | App.svelte (tab === 'terms') e ui/src/TermsTab.svelte | src/gui/terms_tab.zig drawTerms, drawTermsResult |
| Preferencias | ui/dialogs.py SearchOptions (dica terms.match_tip), TermsPreferences, Preferences | frontend/src/Preferences.tsx Radios (dica terms.matchTip) | ui/src/Dialogs.svelte snippet radios (dica match.help) | src/gui/dialogs.zig drawPrefs, prefsTerms (dica match_tip), PrefsWindow |
| Gravado | QSettings terms_match, terms_scope, terms_ignore_blank, terms_ignore_dash | settings.go termMatch, termScope, termKeepBlank, termKeepDash | arquivo rust-tauri-svelte.json (saveSetting em ui/src/state.svelte.js, src/backend/settings.rs) mdb2sql.termMatch, .termScope, .termKeep; o localStorage so e lido uma vez para migrar | settings.zig term_match, terms_scope, terms_keep_blank, terms_keep_dash |
| Largura unica | main_window.py _size_buttons | logic.ts SAME_BUTTONS + Sized.tsx | TopBar.svelte measureSame, state.svelte.js sameWidth | src/gui/widgets.zig sameWidth, sizedButton |
| Destaque | dialogs.py MAIN_BUTTON_STYLE (QSS) | classe primary | botao sem classe secondary | sizedButton(..., true) |
| Linha tenue | ui/widgets.py FaintLine | hr.faint | hr.faint | src/gui/widgets.zig faintLine |
| Testes | tests/test_terms.py, test_main_window.py | backend/features_test.go, frontend/src/App.test.jsx | src/backend/tests.rs, ui/src/*.test.js | src/terms.zig, about.zig, i18n.zig |

## Diferencas e problemas conhecidos (a corrigir; as 4 sao gemeas)
Lista viva no handoff e em ERROS_SECAO22_2026-11-29.md (pasta de passagem do dono): milhar no Go, fim de linha ao copiar,
progresso durante a busca, cabecalho da grade com tipo no Tauri, abas, Executar, zebra, barra lateral, paleta, ordenacao,
onde as configuracoes sao gravadas; arquivos-deus e consultas tabela a tabela; codigo so de captura dentro do app Zig.
