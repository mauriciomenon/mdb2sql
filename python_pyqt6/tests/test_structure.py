"""Trava de estrutura (dono 01/12): o total do app (src), o total dos testes e a janela principal nao crescem sem
decisao, para o codigo nao voltar para o main nem se duplicar. Sem teto por arquivo. Os tetos sao os do fecho da
1.4.1 e so descem (o passo 5 encolhe); a 1.5.0 soma as linhas exatas do Modelos... da aba SQL e do modo ativo da Pesquisa Avancada (SPEC_142 itens 1 e 2) e da espera ao abrir (decisao 5: Cancelar e Esc)."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
# 1.5.1: a base e a contagem do fecho da 1.5.1 e o teto e ela mais 3% (o teto exato quebrava a cada conserto de uma
# linha); duplicar um modulo ou voltar codigo para o main (centenas de linhas) ainda quebra. A base so muda no fecho.
# 1.5.2 (dono 13/12, "deixe as linhas pouco acima disso"): a base e a contagem do fecho da 1.5.2; 1.5.3: src +27, testes +13
# 1.5.4: a base e a contagem do fecho da 1.5.3 (f656dfd, publicada 15/12)
BASE = {"src": 6833, "tests": 6584, "src/ui/main_window.py": 338}
# e o que os consertos da revisao do PR 35 somaram aos testes (falha da tabela da tela, menus depois dela, A, B e A: 19)
# e os pedidos 98 (Pesquisa Avancada sem acentos: 13) e 101 (dica da busca: 2, e 2 do teste dela corrigido) do dono
# A46 (pedidos 98 b, 100 e 102: modo no resumo, seta de voltar, linha do rotulo, dica da caixa vazia e o ?): src e testes
# +15: a caixa da lista em Todas as tabelas (revisao 16/12); +25: teste do Linhas que falha (OC-2), com esta linha
# A46 v2 (dono 16/12 14h: rotulo numa caixa, ? classico, encontra, blocos lado a lado inteiros a 1280): src +61, testes +55
# R4-3 (spec A46, como Rust 22a5718 e Zig): testes +45, o da tabela da lista que falha ao abrir, com esta linha;
# dica da caixa vazia no respiro do tema (dono 16/12 ~14h58): testes +10, o respiro medido e a estreita, com esta linha
# Preferencias na janela de 1280x800 com Linhas = o controle da aba Dados (dono 16/12): src +4 (rows_field), testes +36;
# pergunta ao sair "Banco nao salvo" numa linha com nome longo nos 3 idiomas (dono 16/12 16h30): testes +29, com esta linha
# PR 35 (16/12 20h): src +8 (dica da busca no clique, Ajustar a janela depois de uma carga que falha, a pagina
# da tela so para a tabela dela, o divisor do SQL que nao some), testes +5 (a dica no clique, 3, e estas 2 linhas)
# padronizar 16/12 (PR 35 A e C; ALVOS 15, 21 e 25): src +30 (o passo de ◀ ▶, o termo so de acentos e a quebra do
# fim, ItemsLabel, os vaos da linha da busca, o Sobre), testes +76 (o de A com o ◀, o de C, o das linhas e estas 2 linhas)
# tudo pelo Rust (dono 17/12 0h): src +111 (RowsCombo, TextButton, cores do desabilitado, respiro 4/12, cantos, abas, a tabela do ?,
# as Preferencias e a aba Dados nas medidas do Rust), testes +11 (as medidas novas nos testes e estas 2 linhas)
# tudo pelo Rust, o resto (dono 17/12 7h): src +3 (a busca de 27 px, o par numa moldura so, os lados do rotulo), testes +7
# revisao 17/12 8h: src +6 (a folha so da lista Linhas, o par sem 1 px a mais, os vaos com nome, o ? de 640 px), testes +6
# fotos do build 16 (17/12 8h30): src +1 (4 px embaixo da Pesquisa Avancada, como Go e Rust), testes +25 (sem rolagem a 704 px)
# revisao 2 (17/12 9h): src +4 (o ? limitado a janela, como o max-width de Go e Rust), testes +7 (a janela de 720 e esta linha)
# dono 17/12 10h30: src +15 (a caixa de andamento fixa no texto mais largo do arquivo, PROGRESS_WIDTHS), testes +13 (o tamanho fixo e esta linha)
# dono 17/12 11h: src +6 (a espera da barra de baixo na linha fina das 4, WAIT_TRACK), testes +3 (a linha fina e esta linha)
# dono 17/12 11h30: src +29 (Colunas com a caixa de marcar da grade, paint_check e CheckListDelegate, e o respiro da lista), testes +6
# dono 17/12 11h50: src +7 (a lista e a grade numa moldura so, ResultArea, FOUND_LIST, e o titulo Encontrados), testes +7 (as cores e esta linha)
# 12h40: src +3 (um terceiro exemplo por modo, U9A e U9), testes +2 (o exemplo na dica e esta linha)
# 13h05 (PR 36): src +5 (ROWS_WIDEST da exportacao por linhas), testes +9 (essa largura, o motor de letra em todo o fonte, esta linha)
# 13h10: src +4 (Colunas com a altura das linhas, COLUMN_LIST_MIN, como o Go), testes +2 (a lista no minimo e esta linha)
# 13h20 (PR 36): src +6 (widest_text: o nome mais largo em pixels), testes +2 (o teste dele e esta linha)
# 14h (dono 17/12 "se couber"): src +10 (shown_rows, HINT_ROWS_MIN: o terceiro exemplo so inteiro), testes +5 (as alturas e esta linha)
# 14h40 (PR 36): src +1 (o total de linhas so na exportacao por linhas), testes +1 (esta linha)
# 15h1x: src +4 (a espera como o <progress> do WebView2, WAIT_WIDTH; Colunas com o piso do Go, COLUMN_CELL_MIN), testes +11 (pixels, piso, esta linha)
# 16h: src +2 (a caixa de andamento da pesquisa com o total do arquivo, como Go e Rust), testes +1 (esta linha)
# 17h2x (PR 36): testes +2 (o teste do motor de letra le cada arquivo pelo caminho, os 3 __init__.py; esta linha)
# 17h4x (medido no exe do build 21): src +14 (o Cancelar da espera como o do Go, LINK_PAD e CANCEL_GAP; a etiqueta do leitor
# so com banco), testes +13 (a tinta a 22 px da linha e estas 3 linhas)
# 19h1x (PR 36): src +4 (_cancel_text: o idioma trocado na abertura refaz a largura), testes +13 (o caso sem
# banco medido, a largura com outro texto, estas 3 linhas)
# 19h4x (Sonar no PR 36): src +1 (a linha do andamento num ajudante so, terms.progress 1 vez), testes +1 (esta linha)
# 20h (pendencia 412): src +14 (a view do SQLite sobre tabela apagada nao derruba a abertura), testes +21 (o teste e esta linha)
# 20h5x (A15 e 391): testes +24 (o idioma ja na tela nao refaz nada; Esc com menu aberto na abertura; o fim da grade
# nos 2 temas; estas 2 linhas)
# 23h5x (PR 36): testes +5 (as pesquisas em todas as tabelas passam pela view quebrada; esta linha)
# 02h (PR 36): testes +6 (a exportacao do arquivo inteiro para na view quebrada e o import dela; esta linha)
# 24/12 (prototipo Pesquisa Avancada: filtro sobre filtro em etapas, TermsStepsBar, Nova pesquisa | No resultado + Voltar,
# marcas independentes da aba Dados, confirmacoes ao exportar/salvar/copiar e testes): src +554, testes +205 (com estas 2)
# 26/12 (1.5.8 Debian offscreen: metricas de fonte Linux nos testes de geometria/barra/saida e esta linha): testes +6
# 26/12 (1.5.9 menu compacto + accessibleName em not_found_edit e default_dir, e esta linha): src +5, testes +1
# 26/12 (1.5.10 ODBC escape/filtro de tabela, UTF-16 sheet_name, HUGEINT/UBIGINT TEXT no SQLite e esta linha): src +19, testes +9
# 28/12 (a lista colada volta no F5 e um so alvo da pesquisa marcado, e esta linha): src +6, testes +12
# 28/12 (inteiro grande no SQLite, etapa editada e cancelada, 2 linhas que estavam juntas): src +24, testes +27
# 28/12 (Single 0,1 do Access pelo ODBC): src +11, testes +5
# 28/12 (Access 97: o mdbtools quando o driver recusa o arquivo): src +13, testes +25
# 28/12 (a pergunta dos inteiros que nao cabem no SQLite): src +63, testes +36
# 28/12 (SQL sem uso fora, Cancelar durante as marcas, o total com So as marcadas, as abas Schema e SQL no lugar das outras): src -12, testes +17
# 29/12 (true e false em minusculas, a linha embaixo da barra de cima, o destaque nas tabelas com acerto, Cancelar antes da pergunta dos inteiros, o trilho liso da rolagem, e esta linha): src +14, testes +12
# 29/12 (o Schema com o tipo do arquivo SQLite, o binario como texto, funcoes menores, e esta linha): src +28, testes +29
# 31/12 (1.5.11: a tabela vazia com o rodape das outras versoes, e esta linha): src +1, testes +1
# 31/12 (1.5.11, dono: Exportar com Banco inteiro e SQLite/DuckDB de uma tabela, aviso ao copiar e de texto cortado no Excel, Cancelar no meio de uma consulta, e esta linha): src +98, tests +71
# 31/12 (1.5.11: a moldura da caixa de marcar no estilo Fusion, tema escuro, o Cancelar e o Voltar de uma etapa conferidos, o escopo das etapas ao Cancelar, a tabela WITHOUT ROWID, a data com fuso, e esta linha): src +11, testes +38
# 31/12 (1.5.11, dono "arrume": a tabela exportada na ordem da grade, Limpar e o tempo do SQL no Log, Chave primaria no Schema, Desmarcar todas, e esta linha): src +30, testes +44
# 01/01 (1.5.11: Copiar tudo e Limpar apagados com o Log vazio, a celula fora da chave vazia com Exibir NULL, e esta linha): src +6, testes +13
# 01/01 (1.5.11, dono: os botoes do Log com moldura e a mesma largura, e esta linha): src +7, testes +10
MORE = {"src": 1 + 239 + 61 + 4 + 8 + 30 + 111 + 3 + 6 + 1 + 4 + 15 + 6 + 29 + 7 + 3 + 5 + 4 + 6 + 10 + 1 + 4 + 2 + 14 + 4 + 1 + 14 + 554 + 5 + 19 + 6 + 24 + 11 + 13 + 63 - 12 + 14 + 28 + 17 + 98 + 11 + 30 + 6 + 7, "tests": 1 + 19 + 13 + 2 + 2 + 144 + 15 + 25 + 55 + 45 + 10 + 36 + 29 + 5 + 76 + 11 + 7 + 6 + 25 + 7 + 13 + 3 + 6 + 7 + 2 + 9 + 2 + 2 + 5 + 1 + 11 + 1 + 2 + 13 + 13 + 1 + 21 + 24 + 5 + 6 + 205 + 6 + 1 + 9 + 12 + 27 + 5 + 25 + 36 + 17 + 12 + 29 + 71 + 38 + 44 + 13 + 10}
CAPS = {key: n * 103 // 100 + MORE.get(key, 0) for key, n in BASE.items()}


def lines(paths) -> int:
    return sum(len(p.read_text(encoding="utf-8").splitlines()) for p in paths)


def test_structure_caps() -> None:
    found = {
        "src": lines((ROOT / "src").rglob("*.py")),
        "tests": lines((ROOT / "tests").rglob("*.py")),
        "src/ui/main_window.py": lines([ROOT / "src/ui/main_window.py"]),
    }
    assert all(found[k] <= cap for k, cap in CAPS.items()), f"linhas {found} passaram dos tetos {CAPS}"
