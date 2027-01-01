// NIVEL BASICO: O estado da tela (antes as variaveis do App.svelte): idioma, menus, banco aberto, tabela, pesquisa,
// marcas, termos, SQL, log e barra de status, cada uma um campo com o mesmo $state/$derived de antes, e as
// configuracoes gravadas e o log (metodos). Um AppState por App: os testes montam o App muitas vezes
import { invoke } from '@tauri-apps/api/core';
import { favoritesFirst, importantEntry, fold, gridRows, hasAllWords, parseTerms, TABLES_LIST_MIN, searchWords, statusLine, groupDigits, termLines, toggleShown, unreadEntries, visibleColumns } from './grid.js';

const NONE = new Set(); // nenhuma coluna oculta (os Sets de ocultas nunca mudam: cada mudanca e um Set novo)
import { LANGS, describe, translator } from './i18n.js';
import { rowsChoice } from './menus.js';

// dono 13/12: os pesos de pesquisa, achou e nao achou (as divisorias da Pesquisa Avancada) ficam ate fechar o programa
export const termsShare = $state([1, 1, 1]);

export class AppState {
  loadSetting = (key) => {
    if (key in this.SETTINGS) return this.SETTINGS[key];
    let old = null;
    try {
      old = localStorage.getItem(key);
    } catch {
      return null; // sem armazenamento antigo: vale o padrao
    }
    if (old != null) this.saveSetting(key, old);
    return old;
  }

  saveSetting = (key, value) => {
    if (value) this.SETTINGS[key] = value;
    else delete this.SETTINGS[key];
    invoke('save_setting', { key, value: value || null }).catch((err) => this.showError(err)); // showError so existe depois
    try {
      localStorage.removeItem(key); // o arquivo e o unico lugar
    } catch {
      // sem armazenamento antigo: nada a tirar
    }
  }

  // lista gravada como JSON ([] ou {} se nao ha ou esta estragada)
  loadJson = (key, empty) => {
    try {
      const value = JSON.parse(this.loadSetting(key) || 'null');
      return value && typeof value === 'object' && Array.isArray(value) === Array.isArray(empty) ? value : empty;
    } catch {
      return empty;
    }
  }
  note = (level, entry) => {
    const time = new Date().toLocaleTimeString(this.lang, { hour12: false });
    this.log = [...this.log, { time, level, ...entry }];
  }

  showStatus = (key, values = {}) => {
    this.error = null;
    this.status = [key, values];
    this.note('info', { key, values });
  };
  // context: chave da frase que vem antes do detalhe do motor ("Could not open the database: <detalhe>")
  showError = (err, context) => {
    this.error = { err: String(err), context };
    this.note('error', this.error);
  };
  // aviso (exportacao ou pesquisa cancelada): amarelo na barra, nao erro vermelho (padrao dos dialogos: TA-A12, decisao 9)
  // more: [chave, valores] do aviso entre parenteses no fim de uma frase que nao e so aviso (textos cortados no Excel)
  showWarning = (key, values = {}, more = undefined) => {
    this.error = null;
    this.status = [key, values, more];
    this.note('warning', { key, values, more });
  };

  // abre/recolhe o painel de log (seta no log e na barra de status, Exibir > Log), so ate fechar o programa
  setLog = (open) => {
    this.openMenu = null;
    this.logOpen = open;
    this.seen = this.log.length;
  }
  // Limpar do Log: so o texto; a barra de status fica como esta
  clearLog = () => (this.log = []);

  // NIVEL BASICO: Preferencias da Pesquisa Avancada (secao 22): as desta pesquisa (botao Preferencias... da aba, so
  // nesta execucao) e os padroes gravados (Configuracoes > Preferencias..., que tambem passam a valer ja)
  loadTermPrefs = () => {
    const keep = (this.loadSetting(this.TERMS_KEEP_KEY) ?? '').split(',');
    const scope = this.loadSetting(this.TERMS_SCOPE_KEY) === 'table' ? 'table' : 'all';
    return { match: this.defaultMatch, scope, ignoreBlank: !keep.includes('blank'), ignoreDash: !keep.includes('dash') };
  }

  // dialogo Abrir, sempre nesta ordem: Access, SQLite, DuckDB
  OPEN_FILTERS = [
    ['open.all', ['accdb', 'mdb', 'sqlite', 'sqlite3', 'db', 'duckdb']],
    ['open.access', ['accdb', 'mdb']],
    ['open.sqlite', ['sqlite', 'sqlite3', 'db']],
    ['open.duckdb', ['duckdb']],
    ['open.any', ['*']],
  ];
  TABS = [
    ['data', 'tabs.data'],
    ['schema', 'tabs.schema'],
    ['sql', 'tabs.sql'],
    ['terms', 'tabs.terms'],
  ];
  // preferencias gravadas no webview (ficam entre execucoes)
  THEME_KEY = 'mdb2sql.theme';
  LAST_DIR_KEY = 'mdb2sql.lastDir';
  SAVE_DIR_KEY = 'mdb2sql.lastSaveDir'; // ultima pasta em que o usuario salvou ou exportou (Salvar como...)
  DEFAULT_DIR_KEY = 'mdb2sql.defaultDir'; // pasta em que Arquivo > Abrir comeca (Preferencias; o backend le em open_dir)
  LANG_KEY = 'mdb2sql.lang';
  NULL_KEY = 'mdb2sql.showNull'; // 'on' = celula NULL mostra "NULL" (padrao, sem valor gravado: vazia)
  SCOPE_KEY = 'mdb2sql.searchScope'; // 'table' = a pesquisa comeca em Tabela atual (padrao: Todas as tabelas, secao 18 a)
  MATCH_KEY = 'mdb2sql.termMatch'; // 'contains' = a pesquisa de termos comeca em Contem (padrao: Exato)
  TERMS_SCOPE_KEY = 'mdb2sql.termScope'; // 'table' = a Pesquisa Avancada comeca em Tabela atual (padrao: Todas)
  TERMS_KEEP_KEY = 'mdb2sql.termKeep'; // 'blank', 'dash' ou 'blank,dash': linhas que viram termo (padrao: nenhuma)
  ROWS_KEY = 'mdb2sql.rows'; // Preferencias > Geral > Linhas padrao (1.5.4): '50' ... '1000' ou 'fit' (padrao: 100)
  // Access ja convertido e salvo (SQLite ou DuckDB): { [chave do Access]: { dest, destKey } } com as chaves de file_key
  // (caminho, tamanho, data). Fica entre execucoes; as 50 mais recentes
  SAVED_KEY = 'mdb2sql.savedSqlite';
  SAVED_MAX = 50;
  // pastas de arquivos originais que receberam o SQLite convertido (as pastas temporarias falharam): a limpeza das
  // sobras, ao abrir o app, passa por elas tambem
  TEMP_KEY = 'mdb2sql.tempDirs';
  // a pesquisa vai ao banco quando a digitacao para por este tempo
  SEARCH_DELAY_MS = 300;
  isAccess = (path) => /\.(mdb|accdb)$/i.test(path);

  // configuracoes num arquivo do backend (%APPDATA%\mdb2sql\rust-tauri-svelte.json), como as outras 3: lidas ao abrir
  // (window.__MDB2SQL_SETTINGS__, posto antes da pagina) e gravadas a cada mudanca. O que uma versao antiga deixou no
  // armazenamento do WebView passa para o arquivo na primeira leitura
  SETTINGS = window.__MDB2SQL_SETTINGS__ ?? {};

  // idioma: portugues por padrao (dono 07/12); a troca vale na hora (todo texto passa por t)
  storedLang = this.loadSetting(this.LANG_KEY);
  lang = $state(LANGS.some(([code]) => code === this.storedLang) ? this.storedLang : 'pt-BR');
  t = $derived(translator(this.lang));
  fmt = (n) => groupDigits(n, this.lang);
  // Settings > Exibir NULL (so a tela, a gosto do usuario): desligado por padrao, a celula NULL fica vazia; ligado,
  // mostra "NULL". Copiar, pesquisar e exportar nao mudam
  showNull = $state(this.loadSetting(this.NULL_KEY) === 'on');
  nullText = $derived(this.showNull ? this.t('grid.null') : '');

  openMenu = $state(null); // menu aberto: id de MENUS ou 'export' (botao Exportar... do topo)
  subPath = $state.raw([]); // submenus abertos dentro dele, um id por nivel
  tab = $state('data');
  themeIndex = $state(0);
  aboutDialog;
  aboutInfo = $state.raw(null); // dados do comando about (versoes, build, leitor do Access, links)
  columnsDialog;
  progressDialog;
  progress = $state.raw(null); // { label, path, done, total, item } da exportacao em andamento
  exportEnd = Promise.resolve(); // termina quando a exportacao em andamento para (sair espera por ela)
  openEnd = Promise.resolve(); // termina quando a abertura em andamento para (sair espera por ela)
  askDialog;
  prefsDialog; // Preferencias (da aba ou de Configuracoes), secao 22
  howDialog; // "Como a pesquisa compara", o ? da Pesquisa Avancada (dono 16/12, pedido 102)
  sameWidth = $state('');
  // largura da lista de tabelas (grid.js, regra unica nas 4): a do arquivo aberto (fitTables), nada gravado
  navWidth = $state(TABLES_LIST_MIN);
  pairWidth = $state('');
  question = $state.raw(null); // pergunta aberta: { title, text, x, buttons: [{ id, label, primary, right }], resolve }
  quitting = false; // a pergunta de sair (ou o Salvar dela) esta em andamento
  x11Dialog;
  x11 = $state.raw(null); // Linux sem X11: { missing, display, distro, command, link } (backend display.rs)

  dbPath = $state('');
  openedPath = $state('');
  source = $state('');
  converted = $state(false); // ha SQLite convertido do Access ainda nao salvo (so entao sair pergunta)
  readConverted = $state(false); // o arquivo aberto foi lido convertido para SQLite (barra de status; salvar nao muda)
  tables = $state([]);
  tableRows = $state.raw(new Map()); // linhas de cada tabela (coluna Linhas da lista), contadas depois de abrir
  rowsRun = 0; // numero do arquivo aberto: a contagem de um arquivo anterior que ainda chegar e descartada
  tableText = $state(''); // texto do filtro de tabelas; tableFilter e o que esta valendo na lista
  tableFilter = $state('');
  tableTimer;
  selectedTable = $state('');
  columns = $state([]); // [{ name, type, null }] na ordem real da tabela
  columnsOf = $state(''); // a tabela dessas colunas e das linhas na tela (a grade mede as larguras quando muda): outra ainda chegando nao empresta a 1a coluna a um modelo do SQL
  // raw: linhas so sao trocadas inteiras, sem proxy por celula
  rows = $state.raw([]);
  rowCount = $state(0); // linhas da tabela inteira
  matchCount = $state(0); // linhas que passam pelos filtros e pela pesquisa
  // valem para a tabela aberta; trocar de tabela ou de arquivo zera
  hidden = $state.raw(new Set()); // nomes das colunas ocultas
  // dono 14/12, o menu do cabecalho em toda grade: as ocultas do Schema, do SQL e da Pesquisa Avancada, por grade, enquanto
  // ela mostra a mesma tabela ou o mesmo resultado (of)
  hiddenOf = $state.raw({});
  colsGrid = $state('data'); // a grade da caixa Colunas: a do menu do cabecalho (Exibir > Colunas: a aba Dados)
  filters = $state.raw([]); // [{ column, value }] aplicados na consulta ao banco (AND)
  search = $state(''); // pesquisa na tabela inteira, no banco
  searchTimer;
  defaultScope = $state(this.loadSetting(this.SCOPE_KEY) === 'table' ? 'table' : 'all');
  scope = $state(this.defaultScope); // 'table' (tabela aberta) | 'all' (todas as tabelas)
  // { tables: [{ table, count }] } da pesquisa em todas as tabelas do termo, escopo, tabela e arquivo de agora; null =
  // pesquisando; tables null = falhou (erro na barra de status)
  found = $state.raw(null);
  searchRun = 0; // numero da pesquisa em todas as tabelas que vale; a resposta de uma anterior e descartada
  // { table, find }: a tabela dessa lista aberta em Tabela atual e o termo da lista, a volta a ela (dono 16/12, pedido 100)
  backTo = $state.raw(null);
  everywhere = $derived(this.scope === 'all' && this.search.trim() !== '');
  defaultRows = $state(rowsChoice(this.loadSetting(this.ROWS_KEY)));
  limit = $state(this.defaultRows); // Linhas: 50, 100, 500, 1000 ou FIT_ROWS (Ajustar a janela); comeca no padrao
  offset = $state(0); // primeira linha da pagina da aba Dados (paginas ◀ ▶ do tamanho de Linhas), a pedida
  shownOffset = $state(0); // a primeira linha da pagina NA TELA: muda quando ela chega, como no Go (item 8)
  // "linhas 1 a 100": a tabela, a primeira e a ultima linha da pagina na tela (ate a outra chegar, como Go e Python)
  range = $derived({ table: this.columnsOf, from: this.fmt(this.shownOffset + 1), to: this.fmt(this.shownOffset + this.rows.length) });
  busy = $state(false);
  waiting = $state(''); // tabela cuja carga passou de 1 s: "Carregando {tabela}" e a barra (dono 07/12)
  opening = $state(''); // nome do arquivo que esta abrindo: a barra de baixo mostra o progresso e o Cancelar (decisao 5)
  openWork = $state.raw(null); // { done, total } das tabelas do Access na abertura; null: sem progresso para mostrar

  // linhas marcadas de cada tabela (Map tabela -> linhas, cada uma com a identidade em ROW_ID), enquanto o arquivo
  // estiver aberto; ficam sempre no topo da grade, qualquer que seja a pesquisa
  marks = $state.raw(new Map());
  markedRows = $derived(this.marks.get(this.columnsOf) ?? []); // as da tabela na tela: outra escolhida ainda pode estar chegando
  onlyMarked = $state(false); // "So as marcadas": a grade mostra so elas
  showOnly = $derived(this.onlyMarked && this.markedRows.length > 0);
  shownRows = $derived(gridRows(this.markedRows, this.rows, this.showOnly));
  grid = $state(); // a grade na tela (uma por vez) e a celula escolhida nela: menu Editar
  cell = $state.raw(null);

  // aba Termos
  termsText = $state('');
  defaultMatch = $state(this.loadSetting(this.MATCH_KEY) === 'contains' ? 'contains' : 'whole');
  match = $state(this.defaultMatch); // 'whole' (Exato) | 'contains'
  // padroes gravados de Configuracoes > Preferencias... (secao 22): onde pesquisar (Todas as tabelas, nunca o escopo
  // da aba Dados: secao 17) e as linhas que nao viram termo; o botao Preferencias... da aba muda so esta execucao
  savedPrefs = $state.raw(this.loadTermPrefs());
  termsScope = $state(this.savedPrefs.scope);
  ignore = $state.raw({ blank: this.savedPrefs.ignoreBlank, dash: this.savedPrefs.ignoreDash });
  termList = $derived(parseTerms(this.termsText, this.ignore)); // { terms, repeated }
  inputLines = $derived(termLines(this.termsText).length); // as linhas da caixa (secao 22)
  prefs = $state.raw(null); // a janela de Preferencias aberta: { general (so a de Configuracoes), terms, tab }
  termsRun = 0; // numero do resultado de termos que vale; a grade de um anterior e descartada
  termsWork = $state.raw(null); // { done, total, item } da pesquisa em andamento
  // pesquisa em etapas (1.5.11, como o Python): as que valem, [{ text (a caixa), terms, ignore, match }], cada uma filtra
  // as linhas da anterior, todas na tabela termsOnly (null: todas), a da primeira
  termsSteps = $state.raw([]);
  termsOnly = null;
  termsTarget = $state('new'); // 'new' (Nova pesquisa) | 'results' (No resultado: a caixa vira mais uma etapa)
  // as faixas na caixa: uma etapa so em Nova pesquisa ja tem o texto dela na caixa
  shownSteps = $derived(this.termsTarget === 'results' || this.termsSteps.length > 1 ? this.termsSteps : []);
  canBackTerms = $derived(!this.busy && this.shownSteps.length > 0);
  termsResult = $state.raw(null); // { terms, only, modes, tables: [{ table, count }], notFound, found, rows }
  termsTable = $state(''); // tabela escolhida na lista das que tem acerto
  termsPage = $state.raw(null); // { columns, rows, table, run, key, only } dela (ate o limite de linhas; key: a grade; only: so as marcadas)
  // linhas marcadas da Pesquisa Avancada (1.5.11): Map tabela -> identidades (ROW_ID), a parte das da aba Dados
  termsMarks = $state.raw(new Map());
  termsMarked = $derived(this.termsMarks.get(this.termsPage?.table) ?? []);
  termsOnlyMarked = $state(false); // "So as marcadas": a consulta traz so elas
  termsWaiting = $state(''); // a tabela escolhida cujas linhas passaram de 1 s: "Carregando {tabela}" e a barra
  canRunTerms = $derived(!this.busy && !!this.openedPath && this.termList.terms.length > 0 && (this.termsScope === 'all' || !!this.selectedTable));

  // status = [chave, valores, aviso no fim (showWarning)] da ultima acao; error = { err, context } ou { key, values } do ultimo erro (null depois de uma acao ok).
  // Tudo guardado como chave: troca de idioma traduz de novo a barra de status e o log
  status = $state.raw(['status.noDatabase', {}]);
  error = $state.raw(null);
  errorLine = (err, context) => (context ? `${this.t(context)}: ` : '') + describe(this.t, err);
  // barra de status: erro do motor em uma linha (statusLine); o texto inteiro fica no log
  phrase = (key, values, more) => this.t(key, values) + (more ? ` (${this.t(...more)})` : '');
  statusText = $derived(this.phrase(...this.status));
  errorText = $derived(this.error ? this.entryText(this.error) : '');
  // menu de clique direito: { x, y } da barra de status (Copiar) ou { x, y, table } da lista de tabelas (favoritar)
  contextMenu = $state.raw(null);
  // log da sessao: { time, level: 'error' | 'warning' | 'info', key, values } | { ..., err, context } | { ..., render }
  log = $state.raw([]);
  logOpen = $state(false); // o Log sempre comeca fechado (secao 18 d), nada gravado
  seen = $state(0); // entradas do log ja vistas (painel aberto)
  entryText = (e) => (e.render ? e.render() : e.err !== undefined ? this.errorLine(e.err, e.context) : this.phrase(e.key, e.values, e.more));
  logText = $derived(this.log.map((e) => `${e.time}  ${this.entryText(e)}`).join('\n'));
  // log recolhido: erros e avisos nao vistos nem resolvidos; a barra de status mostra o ultimo erro > ultimo aviso > ultima
  // acao
  unread = $derived(this.logOpen ? [] : unreadEntries(this.log.slice(this.seen)));
  headline = $derived.by(() => {
    // abrindo um arquivo: a frase da abertura, ao lado do progresso e do Cancelar (decisao 5)
    if (this.opening) return { text: this.statusText, full: this.statusText, level: 'info' };
    const pick = importantEntry(this.unread);
    // full: o texto inteiro, na dica da barra (decisao 7: a barra tem uma linha so)
    if (pick) return { text: statusLine(this.entryText(pick)), full: this.entryText(pick), level: pick.level };
    if (this.errorText) return { text: statusLine(this.errorText), full: this.errorText, level: 'error' };
    return { text: this.statusText, full: this.statusText, level: 'info' };
  });

  sql = $state('');
  sqlResult = $state.raw(null); // { columns, rows, truncated, ms }
  sqlError = $state(''); // erro do ultimo SQL, na linha do botao Executar; some quando um SQL roda sem erro
  lastSql = ''; // SQL que gerou sqlResult (o que a exportacao repete)
  sqlRunning = false; // um SQL em andamento: a tabela que abre enquanto isso nao libera a tela (busy)
  // comando recusado pela aba SQL (so leitura): a frase do catalogo, sem o prefixo de erro de consulta
  sqlContext = (err) => (String(err).includes('[[err.sqlReadOnly]]') ? undefined : 'err.sql');

  accessKey = null; // chave do Access aberto (file_key ao abrir): o arquivo salvo dele fica lembrado
  readFile = ''; // arquivo lido de fato (o arquivo salvo, quando o Access abriu por ele): Salvar nao o sugere

  // tabelas favoritas, pelo nome, so enquanto o programa estiver aberto (fechar, abrir outro e F5 mantem)
  favorites = $state.raw(new Set());
  // lista de tabelas: o filtro, e as favoritas no topo em ordem alfabetica
  visibleTables = $derived.by(() => {
    const words = searchWords(this.tableFilter);
    return favoritesFirst(this.tables.filter((name) => hasAllWords(fold(name), words)), this.favorites);
  });
  shownColumns = $derived(visibleColumns(this.columns, this.hidden));
  // a grade (data, schema, sql, terms): o que mostra, as colunas, as ocultas e o menu do cabecalho dela
  // (os titulos do Schema sao traduzidos: outro idioma e outra grade, como no Python; a tabela e a das colunas na tela,
  // columnsOf: outro arquivo passa por '' ate a tabela chegar, e a grade montada mede de novo; o F5 nao, como na Dados)
  gridOf = (grid) => ({ data: this.selectedTable, schema: `${this.columnsOf}\n${this.lang}`, sql: this.sqlResult, terms: this.termsPage?.key })[grid];
  gridColumnsOf = (grid) => ({ data: this.columns, schema: this.schemaColumns, sql: this.sqlResult?.columns, terms: this.termsPage?.columns })[grid] ?? [];
  hiddenIn = (grid) => (grid === 'data' ? this.hidden : (this.hiddenOf[grid]?.of ?? NONE) === this.gridOf(grid) ? this.hiddenOf[grid].set : NONE);
  setHiddenIn = (grid, set) => (grid === 'data' ? (this.hidden = set) : (this.hiddenOf = { ...this.hiddenOf, [grid]: { of: this.gridOf(grid), set } }));
  hiding = (grid) => ({
    all: this.gridColumnsOf(grid),
    hidden: this.hiddenIn(grid),
    hide: (name) => this.setHiddenIn(grid, toggleShown(this.hiddenIn(grid), name, this.gridColumnsOf(grid).length)),
    showAll: () => this.setHiddenIn(grid, NONE),
    columns: () => this.openColumns(grid), // na hora do clique: openColumns entra depois (attachDialogs)
  });
  // a caixa Colunas da grade colsGrid
  dlgColumns = $derived(this.gridColumnsOf(this.colsGrid));
  dlgHidden = $derived(this.hiddenIn(this.colsGrid));
  dlgShown = $derived(visibleColumns(this.dlgColumns, this.dlgHidden));
  dlgTable = $derived(this.colsGrid === 'sql' ? this.t('sql.result') : this.colsGrid === 'terms' ? (this.termsPage?.table ?? '') : this.selectedTable);
  columnSearch = $state(''); // busca do dialogo Colunas
  listedColumns = $derived.by(() => {
    const words = searchWords(this.columnSearch);
    return this.dlgColumns.filter((col) => hasAllWords(fold(col.name), words));
  });
  // Schema: Coluna, Tipo, Aceita nulo (sem a coluna "#"); a nulidade traduzida (Sim/Nao, Yes/No, Si/No); na tabela com chave
  // primaria, tambem a posicao da coluna nela (1, 2...)
  schemaColumns = $derived(
    [['schema.column'], ['schema.type'], ['schema.nullable'], ...(this.columns.some((c) => c.key) ? [['schema.key', 'INTEGER']] : [])].map(
      ([key, type = '']) => ({ name: this.t(key), type }),
    ),
  );
  schemaRows = $derived(
    this.columns.map((c) => {
      const values = [c.name, c.type, this.t(c.null === 'NO' ? 'schema.no' : 'schema.yes'), c.key || null];
      return Object.fromEntries(this.schemaColumns.map(({ name }, k) => [name, values[k]]));
    }),
  );
  // aviso de X11 em 3 linhas curtas (dialogo e log): situacao, o fato (sem rotulo "Falta:"), comando da distro (sem comando em
  // distro desconhecida)
  x11Missing = $derived(
    this.x11 ? this.t(this.x11.missing === 'no_display' ? 'x11.noDisplay' : 'x11.noServer', { display: this.x11.display }) : ''
  );
  x11Text = $derived(
    this.x11 ? [this.t('x11.wayland'), this.x11Missing, this.x11.command ? `${this.x11.distro}: ${this.x11.command}` : ''].filter(Boolean).join(' ') : ''
  );
  // Sobre igual nas 4 (secao 18 b): so estas linhas, nesta ordem, texto tecnico; depois os links GitHub / GitLab
  aboutLines = $derived(
    this.aboutInfo
      ? [
          this.t('about.version', { version: this.aboutInfo.version, build: this.aboutInfo.build }),
          this.aboutInfo.runtime,
          this.t('about.tools', { tools: this.aboutInfo.tools }),
          this.t('about.odbc'),
          this.t('about.author', { name: this.aboutInfo.author }),
          this.t('about.license'),
        ]
      : [],
  );

  // NIVEL BASICO: Busca schema, linhas e contagens da tabela em paralelo; filtros e pesquisa vao na consulta. As
  // linhas marcadas da tabela vem a parte (todas, qualquer que seja a pesquisa).
  // Outra tabela comeca sem filtros e com o termo da caixa (spec A46 secao 8, como Python e Go)
  // o cabecalho da aba Dados ordena a tabela inteira no motor e volta a pagina 1: crescente, decrescente e de novo a
  // ordem da tabela (como Zig, Python e Go; revisao 30/11)
  dataSort = $state.raw(null);
}
