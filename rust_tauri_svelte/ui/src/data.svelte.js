// NIVEL BASICO: Aba Dados: tabela aberta, paginas, ordem, marcas, filtro da lista, pesquisa, escopo, filtros por
// valor e menus da grade (antes no App.svelte). attach(s) poe as funcoes no estado s (AppState); o corpo de cada uma
// e o de antes, com "s." no que e do estado
import { invoke } from '@tauri-apps/api/core';
import { tick } from 'svelte';
import { kept, pageRows, ROW_ID, rowsArea, toggleMarked, toggleShown, withFilter, withIds, withMarks } from './grid.js';
import { DEFAULT_ROWS, FIT_ROWS } from './menus.js';
import { termsShare } from './state.svelte.js';

export const FIT_DELAY_MS = 150; // a altura parada por este tempo: Ajustar a janela mede a grade de novo (como o Go)

export function attachData(s) {
  let loadReq = 0; // numero da carga de tabela que vale para a espera
  let dataRows = DEFAULT_ROWS; // as linhas pedidas na ultima carga da tabela (Ajustar a janela: medidas entao)
  let leftFor = ''; // a tabela escolhida depois de sair de outra: chega sem as ocultas e larguras de antes
  // (A, B e A de novo antes de B chegar zera como Python, Go e Zig; auditoria 15/12)
  // a tabela da tela com a pesquisa, os filtros, a pagina, a ordem e as Linhas das linhas dela: outra tabela que falha
  // devolve o que o clique nela tirou, como o Zig, que nada muda ate a tabela chegar (revisao 16/12)
  let shown = { table: '', search: '', filters: [], offset: 0, dataSort: null, limit: DEFAULT_ROWS, rows: DEFAULT_ROWS };
  let leftOnly = false; // "So as marcadas" da tabela da tela quando o clique em outra o tirou (a falha dela devolve; OC-3)
  // Linhas (50, 100, 500, 1000, Ajustar a janela): vale para a aba Dados, o resultado do SQL e a grade da aba Termos
  function setLimit(next) {
    s.limit = next;
    s.offset = 0;
    s.openTable(s.selectedTable);
    if (s.termsTable) s.openTermsTable(s.termsTable);
  }
  function sortBy(column) {
    s.dataSort = s.dataSort?.column !== column ? { column, desc: false } : !s.dataSort.desc ? { column, desc: true } : null;
    s.offset = 0;
    s.openTable(s.selectedTable);
  }

  async function openTable(tableName) {
    if (!tableName) return;
    if (tableName !== s.selectedTable) {
      // spec A46 secao 8 (como Python e Go): o termo da caixa fica e vale para a outra tabela; a lista de Todas as tabelas
      // e do termo, nao da tabela, e fica tambem
      if (s.selectedTable === shown.table) leftOnly = s.onlyMarked;
      s.filters = [];
      s.onlyMarked = false;
      s.offset = 0;
      s.dataSort = null; // outra tabela: a ordem dela
      leftFor = tableName;
    }
    s.selectedTable = tableName;
    s.busy = true;
    s.error = null;
    // a espera so aparece depois de 1 s, como no Python e no Zig (dono 07/12: so avisa que o programa nao travou)
    const req = ++loadReq;
    if (s.waiting) s.waiting = tableName;
    // outro arquivo ou Fechar no meio (resetTable tira a tabela escolhida): a espera nao aparece sem tabela
    const wait = setTimeout(() => req === loadReq && s.selectedTable === tableName && (s.waiting = tableName), 1000);
    try {
      // Ajustar a janela: a 1a tabela mede a grade depois de desenhada; fora da aba Dados valem as linhas de antes
      if (s.limit === FIT_ROWS && !rowsArea('data')) await tick();
      const rows = (dataRows = pageRows(s.limit, rowsArea('data'), dataRows));
      const limit = s.limit;
      const asked = s.filters;
      const at = s.offset;
      const words = s.search.trim();
      const narrowed = asked.length > 0 || words !== '';
      const marked = s.marks.get(tableName);
      const [schema, page, total, matching] = await Promise.all([
        invoke('get_table_schema', { tableName }),
        invoke('get_table_data', { tableName, limit: rows, offset: at, filters: asked, search: words, marked: (marked ?? []).map((row) => row[ROW_ID]), sort: s.dataSort }),
        invoke('get_row_count', { tableName, filters: [], search: '' }),
        narrowed ? invoke('get_row_count', { tableName, filters: asked, search: words }) : null,
      ]);
      // Ignora resposta atrasada: outra carga depois desta (Linhas, ordem; revisao 15/12), outra tabela, filtro ou pesquisa
      if (req !== loadReq || tableName !== s.selectedTable || asked !== s.filters || words !== s.search.trim() || at !== s.offset) return;
      // outra tabela (ou a mesma de outro arquivo: columnsOf passou por ''), quando ela chega: a grade velha ficou com as
      // ocultas dela ate aqui; as grades de Dados e Schema fora da tela medem de novo e o Schema mostra todas
      if (s.columnsOf !== tableName || leftFor === tableName) {
        leftFor = '';
        s.hidden = new Set();
        delete kept.data;
        delete kept.schema;
        const { schema: _, ...others } = s.hiddenOf;
        s.hiddenOf = others;
        if (s.columnsOf === tableName) {
          s.columnsOf = ''; // a mesma tabela de volta antes da outra chegar: as grades medem de novo, como outra tabela
          await tick();
          // outra carga pode ter comecado durante o tick (Linhas, pagina, ordem): vale a mais nova (PR 35)
          if (req !== loadReq || tableName !== s.selectedTable) return;
        }
      }
      s.columns = schema;
      s.columnsOf = tableName;
      shown = { table: tableName, search: s.search, filters: asked, offset: at, dataSort: s.dataSort, limit, rows };
      s.rows = withIds(page.rows, page.ids);
      s.shownOffset = at;
      // as marcadas, relidas na ordem da tabela (se o usuario nao marcou outra enquanto a consulta rodava)
      if (marked && s.marks.get(tableName) === marked) s.setMarks(tableName, withIds(page.marked, page.marked_ids));
      s.rowCount = total;
      s.matchCount = matching ?? total;
    } catch (err) {
      if (req === loadReq) {
        s.showError(err, 'status.tableError'); // "Erro ao carregar a tabela: <motor>", como o Python
        // a lista volta para a tabela da tela: o clique tenta de novo, como o Zig (revisao 15/12). Sem grade na tela (F5
        // ou outro arquivo: o resetTable limpou as colunas) nenhuma fica escolhida, e o clique tenta de novo (revisao 16/12).
        // A mesma tabela que falha (ordem, pagina, filtro, pesquisa) tambem volta ao que as linhas da tela tem (PR 35)
        // Linhas tambem volta ao das linhas da tela: a pagina seguinte anda esse tanto, sem pular linhas (OC-2)
        const back = s.columns.length > 0 ? shown : { table: '', search: s.search, filters: [], offset: 0, dataSort: null, limit: s.limit, rows: dataRows };
        const otherRows = back.limit !== s.limit;
        s.selectedTable = back.table;
        Object.assign(s, { filters: back.filters, offset: back.offset, dataSort: back.dataSort, limit: back.limit });
        dataRows = back.rows;
        // a grade da Pesquisa Avancada que o outro Linhas recarregou volta para este (a carga dela fica velha)
        if (otherRows && s.termsTable) s.openTermsTable(s.termsTable);
        // com a lista de Todas as tabelas na tela a caixa e da lista e fica (R4-2, como o Zig); em Tabela atual volta para a
        // pesquisa das linhas da tela, sem a digitacao agendada antes da falha (OC-6)
        if (!s.everywhere) {
          s.search = back.search;
          clearTimeout(s.searchTimer);
        }
        // "So as marcadas" e so da tela (nao vai na consulta): a falha da mesma tabela nao a muda; a de outra devolve a
        // que o clique tirou (OC-3)
        if (back.table !== tableName) s.onlyMarked = back.table ? leftOnly : false;
        if (leftFor === tableName) leftFor = ''; // a tabela da tela nao saiu: o proximo Linhas fica com a grade dela
        return false; // esta carga falhou (openFound volta a lista)
      }
    } finally {
      clearTimeout(wait);
      // so a ultima carga solta: uma antiga que termina depois nao reabilita ◀ ▶ nem tira a espera da nova
      if (req === loadReq) {
        s.waiting = '';
        s.busy = s.sqlRunning;
      }
    }
  }

  // linhas marcadas de uma tabela (lista vazia tira a tabela do Map e desliga "So as marcadas")
  function setMarks(table, list) {
    s.marks = withMarks(s.marks, table, list);
    if (!list.length && table === s.selectedTable) s.onlyMarked = false;
  }

  // caixa da linha, Espaco na linha da celula escolhida, menu da celula e Editar > Marcar ou desmarcar linha. Sem
  // rowid (view) a identidade e texto e a marcada entra no fim: a tabela e relida para elas voltarem na ordem dela. A marca e
  // da tabela das linhas na tela (columnsOf), como no Python: com outra ainda chegando ia para a linha de mesmo numero dela
  function toggleMark(row) {
    s.setMarks(s.columnsOf, toggleMarked(s.markedRows, row));
    if (typeof row[ROW_ID] !== 'number' && s.columnsOf === s.selectedTable) s.openTable(s.selectedTable);
  }
  const unmarkAll = () => s.setMarks(s.columnsOf, []);

  // lista de tabelas: setas, Home e End trocam a tabela aberta
  async function tableKey(event) {
    const moves = { ArrowDown: 1, ArrowUp: -1, Home: -Infinity, End: Infinity };
    if (!(event.key in moves) || !s.visibleTables.length) return;
    event.preventDefault();
    const at = s.visibleTables.indexOf(s.selectedTable);
    const next = Math.max(0, Math.min(s.visibleTables.length - 1, (at < 0 ? -1 : at) + moves[event.key]));
    // na ponta da lista a tabela e a aberta: nao recarrega, como o clique nela (Sidebar.svelte)
    if (next !== at) await s.openTable(s.visibleTables[next]);
    await tick();
    document.getElementById(`table-${next}`)?.scrollIntoView({ block: 'nearest' });
  }

  // filtro de tabelas e pesquisa da aba Data: valem quando a digitacao para por SEARCH_DELAY_MS; Enter vale na hora
  const delayOf = (event) => (event.key === 'Enter' ? 0 : s.SEARCH_DELAY_MS);

  function onTableFilter(event) {
    const text = event.currentTarget.value;
    clearTimeout(s.tableTimer);
    s.tableTimer = setTimeout(() => (s.tableFilter = text), s.delayOf(event));
  }

  function onSearch(event) {
    s.search = event.currentTarget.value;
    s.offset = 0; // outra pesquisa: volta a pagina 1
    s.dropFound();
    clearTimeout(s.searchTimer);
    s.searchTimer = setTimeout(s.runSearch, s.delayOf(event));
  }

  // a pesquisa vale para a tabela aberta; em Todas as tabelas (com termo) procura em todas
  function runSearch() {
    if (s.everywhere) s.searchAll();
    else s.openTable(s.selectedTable);
  }

  // esquece o resultado de Todas as tabelas (outro termo, escopo ou arquivo; outra tabela fica com o termo e a lista
  // dele, spec A46 secao 8): a resposta da pesquisa que ainda estiver em andamento e descartada
  function dropFound() {
    s.searchRun++;
    s.found = null;
  }

  // NIVEL BASICO: Todas as tabelas: lista as tabelas com linhas que tem o termo e quantas (backend: a mesma regra da
  // pesquisa da tabela, em todas as colunas). Resposta velha nunca aparece; a pesquisa nova para a antiga no backend.
  // Falha: sai o "Pesquisando" e o erro vai para a barra de status
  async function searchAll() {
    s.dropFound();
    const run = s.searchRun;
    const words = s.search.trim();
    s.busy = true;
    try {
      const tables = await invoke('search_all_tables', { search: words });
      if (run === s.searchRun) s.found = { tables };
    } catch (err) {
      if (run === s.searchRun) {
        s.found = { tables: null };
        s.showError(err, 'status.error');
      }
    } finally {
      s.busy = s.sqlRunning;
    }
  }

  function setScope(next) {
    s.scope = next;
    s.dropFound();
    // campo vazio: o recarregamento que a digitacao agendou continua (senao a grade ficava filtrada sob o campo vazio) e
    // a pagina fica (a tabela na tela nao muda; antes a linha dizia "1 a 100" sobre as linhas da pagina 2)
    if (!s.search.trim()) return;
    s.offset = 0; // outra pesquisa: volta a pagina 1
    clearTimeout(s.searchTimer);
    s.runSearch();
  }

  // escolher uma tabela achada abre ela na aba Data com a mesma pesquisa (o escopo volta para Tabela atual) e sem os
  // filtros por valor: a grade mostra o numero da lista; a busca ganha a seta de voltar a esta lista (dono 16/12, pedido 100).
  // Ela falhou: o escopo e a caixa voltam ao que eram, a lista de novo, sem a seta (spec A46 R4-3, como o Zig;
  // PR 35); a falha de uma recarga depois dela fica com a seta
  async function openFound(name) {
    const before = { scope: s.scope, search: s.search };
    s.scope = 'table';
    s.filters = [];
    const loaded = s.openTable(name);
    s.backTo = { table: name, find: s.search.trim() };
    if ((await loaded) === false) Object.assign(s, before, { backTo: null });
  }

  // a volta a lista vale enquanto a tabela dela fica aberta em Tabela atual com o termo dela na caixa; outro termo, escopo
  // ou tabela a tiram (a tabela da lista que falha tambem; outro arquivo, F5 e Fechar: resetTable)
  $effect(() => {
    if (s.backTo && (s.scope !== 'table' || s.search.trim() !== s.backTo.find || s.selectedTable !== s.backTo.table)) s.backTo = null;
  });
  // a seta: Todas as tabelas com o termo da lista, que vem de novo (pesquisada outra vez no banco: o mesmo resultado); o
  // foco fica na busca (a seta some)
  function backToList() {
    const { find } = s.backTo;
    s.backTo = null;
    s.search = find;
    s.setScope('all');
    document.querySelector('input.search')?.focus();
  }

  // NIVEL BASICO: Troca os filtros e refaz a consulta da tabela aberta (as linhas vem do banco ja filtradas)
  // Se a consulta falhar (ex.: valor que o tipo da coluna nao aceita), o openTable devolve os filtros de antes,
  // que sao os das linhas que continuam na tela
  async function setFilters(next) {
    s.filters = next;
    s.offset = 0;
    await s.openTable(s.selectedTable);
  }

  // paginas da aba Dados (◀ ▶): a pagina anterior ou a seguinte, do tamanho de Linhas (Ajustar a janela: as linhas que
  // cabem agora, como o Python), com a mesma pesquisa e filtros. ▶ comeca na linha depois da tela (anda as linhas da tela:
  // logo depois de um resize, antes da recarga do Ajustar, as medidas agora pulavam linhas; PR 35); ◀ termina na linha
  // antes da tela
  function goPage(step) {
    const rows = step > 0 ? shown.rows : pageRows(s.limit, rowsArea('data'), dataRows);
    s.offset = Math.max(0, s.offset + step * rows);
    s.openTable(s.selectedTable);
  }

  // Ajustar a janela (dono 15/12, 1.5.4): outra altura da area da grade (janela, Log, linha dos filtros, aba, as caixas
  // da Pesquisa Avancada) pede a pagina com as linhas que cabem agora, a partir da que tem a 1a linha da tela; a grade da
  // Pesquisa Avancada tambem (fitTerms); o resultado do SQL mede no Executar. Sem ResizeObserver (Grid.svelte, revisao
  // 10/12): a janela, o soltar do mouse (a borda do Log) e o estado que muda a altura, como o fitTick do Go
  let fitTimer;
  function fitNow() {
    if (s.limit !== FIT_ROWS) return;
    const rows = pageRows(FIT_ROWS, rowsArea('data'), dataRows);
    if (rows !== dataRows && s.columnsOf && s.columnsOf === s.selectedTable) {
      s.offset = Math.floor(s.shownOffset / rows) * rows;
      s.openTable(s.selectedTable);
    }
    s.fitTerms();
  }
  const fitLater = () => (clearTimeout(fitTimer), (fitTimer = setTimeout(fitNow, FIT_DELAY_MS)));
  $effect(() => {
    if (s.limit !== FIT_ROWS) return;
    addEventListener('resize', fitLater);
    addEventListener('pointerup', fitLater);
    return () => (clearTimeout(fitTimer), removeEventListener('resize', fitLater), removeEventListener('pointerup', fitLater));
  });
  $effect(() => {
    // o texto dos filtros, nao so quantos: outro valor no chip da mesma coluna pode quebrar a linha de outro jeito (PR 35)
    // columnsOf: a tabela que chega depois de um resize durante a carga dela e medida entao (revisao das correcoes)
    void [s.tab, s.logOpen, JSON.stringify(s.filters), termsShare.join(), s.columnsOf];
    if (s.limit === FIT_ROWS) fitLater();
  });

  // acoes do menu de clique direito da grade da aba Data (cabecalho e celula); o menu nao oculta a ultima visivel
  const gridActions = {
    hide: (name) => (s.hidden = toggleShown(s.hidden, name, s.columns.length)),
    columns: () => s.openColumns(), // na hora do clique: openColumns entra em s depois (attachDialogs)
    showAll: () => (s.hidden = new Set()),
    filter: (column, value) => s.setFilters(withFilter(s.filters, column, value)),
    clearFilters: () => s.setFilters([]),
  };

  // itens "<formato>..." de um submenu de exportacao, para os menus de clique direito das grades
  const exportItems = (kind, formats) => formats.map((format) => ({ label: s.t(`format.${format}`), run: () => s.startExport(kind, format) }));
  // menu da celula da aba Dados, depois de copiar: marcar a linha, exportar as marcadas, desmarcar todas
  let dataExtra = $derived([
    { label: s.t('edit.mark'), run: s.toggleMark },
    { label: s.t('marks.export'), off: !s.canExport('marked'), items: s.exportItems('marked', ['csv', 'xlsx', 'sqlite', 'duckdb']) },
    { label: s.t('edit.unmarkAll'), off: !s.markedRows.length, run: s.unmarkAll },
  ]);

  Object.assign(s, { setLimit, sortBy, openTable, setMarks, toggleMark, unmarkAll, tableKey, delayOf, onTableFilter, onSearch, runSearch, dropFound, searchAll, setScope, openFound, backToList, setFilters, goPage, gridActions, exportItems });
  Object.defineProperty(s, 'dataExtra', { get: () => dataExtra });
}
