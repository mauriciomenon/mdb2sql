// NIVEL BASICO: Menus e atalhos: o que cada item faz e quando vale, copiar, menus de clique direito e foco (antes no
// App.svelte). attach(s) poe as funcoes no estado s (AppState); o corpo de cada uma e o de antes, com "s." no que e
// do estado
import { tick } from 'svelte';
import { clipText, SQL_TEMPLATES, toggleFavorite } from './grid.js';
import { LANGS } from './i18n.js';
import { EXPORT_MENU, MATCHES, ROW_CHOICES, SCOPES, THEMES } from './menus.js';
import { typedPath } from './paths.js';

export function attachCommands(s) {
  // NIVEL BASICO: O que cada item dos menus faz (run), quando fica desabilitado (off) e marcado (on; radio = um de um
  // grupo). Os atalhos passam por aqui: valem quando o item do menu vale
  let commands = $derived.by(() => {
    const open = !!s.openedPath;
    const onCell = !!s.grid && !!s.cell;
    const onData = s.tab === 'data' && onCell && !!s.selectedTable;
    const list = {
      open: { run: s.browse, off: s.busy },
      openPath: { run: () => s.openDatabase(), off: s.busy || !typedPath(s.dbPath) },
      reopen: { run: s.reload, off: s.busy },
      save: { run: () => s.save(false), off: s.busy || !open },
      saveAs: { run: () => s.save(true), off: s.busy || !open },
      export: { off: s.busy || !open },
      close: { run: s.closeDatabase, off: s.busy || !open },
      exit: { run: s.quit },
      copyValue: { run: () => s.grid.copy('value'), off: !onCell },
      copyRow: { run: () => s.grid.copy('row'), off: !onCell },
      copyRowHeader: { run: () => s.grid.copy('row-header'), off: !onCell },
      copyLog: { run: s.copyLog, off: !s.log.length },
      find: { run: s.focusSearch, off: !s.selectedTable },
      filterValue: { run: () => s.gridActions.filter(s.cell.col, s.cell.row[s.cell.col]), off: !onData },
      clearFilters: { run: () => s.setFilters([]), off: !s.filters.length },
      mark: { run: () => s.toggleMark(s.cell.row), off: !onData },
      unmarkAll: { run: s.unmarkAll, off: !s.markedRows.length },
      'tab.data': { run: () => (s.tab = 'data') },
      'tab.schema': { run: () => (s.tab = 'schema') },
      'tab.sql': { run: s.focusSql },
      'tab.terms': { run: s.focusTerms },
      limit: {},
      // so na aba Dados com uma tabela (dono 15/12, como o Go); as outras grades: clique direito no titulo
      columns: { run: () => s.openColumns('data'), off: s.tab !== 'data' || !s.columns.length },
      scope: {},
      onlyMarked: { run: () => (s.onlyMarked = !s.showOnly), on: s.showOnly, off: !s.markedRows.length },
      goTables: { run: s.focusTables, off: !s.tables.length },
      favorite: { run: () => s.setFavorite(s.selectedTable), off: !s.selectedTable },
      // desligado na Pesquisa Avancada, como no Python
      runSql: { run: () => ((s.tab = 'sql'), s.runSql()), off: s.busy || !open || !s.sql.trim() || s.tab === 'terms' },
      // a lista do Modelos... da aba SQL; depois dos tratadores deste clique, que fecham todo menu
      templates: { run: () => ((s.tab = 'sql'), setTimeout(() => (s.openMenu = 'sqlTemplates'))), off: !open },
      runTerms: { run: () => ((s.tab = 'terms'), s.runTerms()), off: !s.canRunTerms },
      log: { run: () => s.setLog(!s.logOpen), on: s.logOpen },
      theme: {},
      lang: {},
      defaultScope: {},
      match: {},
      showNull: { run: () => s.setShowNull(!s.showNull), on: s.showNull },
      preferences: { run: () => s.openPrefs(true) },
      about: { run: s.showAbout },
    };
    const radio = (id, run, on) => (list[id] = { run, on, radio: true });
    for (const n of ROW_CHOICES) radio(`limit.${n}`, () => s.setLimit(n), s.limit === n);
    // Exibir > Pesquisar em: o escopo da aba na tela (Termos tem o seu)
    for (const [id] of SCOPES) {
      radio(`scope.${id}`, () => (s.tab === 'terms' ? (s.termsScope = id) : s.setScope(id)), (s.tab === 'terms' ? s.termsScope : s.scope) === id);
      radio(`defaultScope.${id}`, () => s.setDefaultScope(id), s.defaultScope === id);
    }
    THEMES.forEach((_, i) => radio(`theme.${i}`, () => s.setTheme(i), s.themeIndex === i));
    for (const [code] of LANGS) radio(`lang.${code}`, () => s.setLang(code), s.lang === code);
    for (const [id] of MATCHES) radio(`match.${id}`, () => s.setDefaultMatch(id), s.defaultMatch === id);
    for (const [key] of SQL_TEMPLATES) list[key] = { run: () => s.insertTemplate(key) }; // menu do Modelos... da aba SQL
    // Exportar: "export.<o que>" (com submenu de formatos) ou "export.<o que>.<formato>"
    for (const [id, , formats] of EXPORT_MENU) {
      const [, kind, format] = id.split('.');
      if (!kind) continue; // o separador
      list[id] = { off: !s.canExport(kind) };
      for (const [leaf] of Array.isArray(formats) ? formats : [[id]]) {
        list[leaf] = { run: () => s.startExport(kind, format ?? leaf.split('.')[2]), off: !s.canExport(kind) };
      }
    }
    return list;
  });

  // roda o comando de um item de menu ou de um atalho, se estiver habilitado
  function run(id) {
    s.openMenu = null;
    const command = s.commands[id];
    if (command?.run && !command.off) command.run();
  }

  function toggleMenu(event, name) {
    event.stopPropagation();
    s.contextMenu = null;
    s.subPath = [];
    s.openMenu = s.openMenu === name ? null : name;
  }

  async function copyText(text) {
    try {
      await navigator.clipboard.writeText(clipText(text));
      return true;
    } catch (err) {
      s.showError(String(err), 'grid.copyFailed');
      return false;
    }
  }

  // barra de status: clique direito > Copiar (o texto tambem pode ser selecionado com o mouse); lista de tabelas: clique
  // direito numa tabela > Favoritar / Desfavoritar (table)
  function openStatusMenu(event, table) {
    event.preventDefault();
    event.stopPropagation();
    s.openMenu = null;
    s.contextMenu = { x: event.clientX, y: event.clientY, table };
  }

  // Exibir > Favoritar ou desfavoritar tabela (Ctrl+D, tabela atual) e o clique direito na lista
  function setFavorite(table) {
    s.contextMenu = null;
    s.favorites = toggleFavorite(s.favorites, table);
  }

  async function copyStatus() {
    s.contextMenu = null;
    if (await s.copyText(s.headline.text)) s.showStatus('status.textCopied');
  }

  async function copyLog() {
    if (await s.copyText(s.logText)) s.showStatus('status.logCopied');
  }

  // NIVEL BASICO: Atalhos, os mesmos nas 4 versoes e os dos itens de menu (valem quando o item vale): Ctrl+O abrir, F5
  // reabrir, Ctrl+S salvar, Ctrl+Shift+S salvar como, Ctrl+W fechar, Ctrl+Q sair, Ctrl+F pesquisar, Ctrl+D favoritar;
  // Ctrl+Enter so na caixa do SQL (SqlTab.svelte); na grade, Ctrl+C copia a celula e Espaco marca a linha (Grid.svelte).
  // Com um dialogo aberto so valem as teclas dele; F5 nunca recarrega a pagina do webview (a tela voltaria do zero)
  // o foco antes de um menu (focusin da janela): o Esc que fecha o menu o devolve, como um menu nativo (as 4)
  let opener = null;
  const keepFocus = (e) => e.target instanceof HTMLElement && !e.target.closest('[role="menu"]') && (opener = e.target);
  function shortcut(e) {
    // Esc fecha o menu aberto; sem menu nem dialogo, durante a abertura de um arquivo, pergunta se cancela (decisao 5)
    if (e.key === 'Escape') {
      if (document.activeElement?.closest('[role="menu"]')) opener?.focus();
      if (!s.openMenu && !s.contextMenu && s.opening && !document.querySelector('dialog[open]')) s.askCancelOpen();
      (s.openMenu = null), (s.contextMenu = null);
    }
    if (e.key === 'F5') e.preventDefault();
    const key = e.key.toLowerCase();
    // F51: com um dialogo ou um menu aberto nenhum atalho age atras dele, como Go, Python e Zig
    if (document.querySelector('dialog[open], [role="menu"]') || e.altKey) {
      // exportacao em andamento (a barra de progresso e um dialogo): Ctrl+Q pergunta antes de sair
      if (e.ctrlKey && key === 'q' && s.progress) s.quit();
      return;
    }
    if (e.key === 'F5' && !e.ctrlKey) return s.run('reopen');
    if (!e.ctrlKey) return;
    const ids = {
      o: 'open',
      s: e.shiftKey ? 'saveAs' : 'save',
      w: 'close',
      q: 'exit',
      f: 'find',
      d: 'favorite',
    };
    if (!ids[key]) return;
    e.preventDefault();
    s.run(ids[key]);
  }

  // Ctrl+F: aba Data com o campo de pesquisa em foco e o texto selecionado (sem tabela aberta nao ha campo)
  async function focusSearch() {
    s.tab = 'data';
    await tick();
    const field = document.querySelector('input.search');
    field?.focus();
    field?.select();
  }

  // Exibir > SQL: aba SQL com o editor em foco; Exibir > Pesquisa Avancada: aba Termos com a caixa dos termos em foco
  async function focusSql() {
    s.tab = 'sql';
    await tick();
    document.querySelector('.sql textarea')?.focus();
  }

  async function focusTerms() {
    s.tab = 'terms';
    await tick();
    document.getElementById('terms-text')?.focus();
  }

  // Exibir > Ir para a lista de tabelas: a lista em foco (setas, Home e End trocam a tabela)
  const focusTables = () => document.querySelector('.table-list')?.focus();

  Object.assign(s, { run, toggleMenu, copyText, openStatusMenu, setFavorite, copyStatus, copyLog, shortcut, keepFocus, focusSearch, focusSql, focusTerms, focusTables });
  Object.defineProperty(s, 'commands', { get: () => commands });
}
