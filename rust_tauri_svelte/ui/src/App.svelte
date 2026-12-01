<script>
  // NIVEL BASICO: Visualizador e conversor de bancos (Access, SQLite, DuckDB)
  // Menus: Arquivo, Editar, Exibir, Configuracoes, Ajuda (a arvore esta em menus.js). Abas: Dados, Esquema, SQL, Termos.
  // Todo texto da tela vem dos catalogos de idioma (i18n.js); i18n.test.js confere que nada fica fora.
  // NIVEL TECNICO: Svelte 5 runes; every backend call goes through Tauri invoke()

  import { invoke } from '@tauri-apps/api/core';
  import { listen } from '@tauri-apps/api/event';
  import { getCurrentWebview } from '@tauri-apps/api/webview';
  import { onMount, tick } from 'svelte';
  import TopBar from './TopBar.svelte';
  import DataTab from './DataTab.svelte';
  import TermsTab from './TermsTab.svelte';
  import SchemaTab from './SchemaTab.svelte';
  import SqlTab from './SqlTab.svelte';
  import StatusBar from './StatusBar.svelte';
  import Sidebar from './Sidebar.svelte';
  import Dialogs from './Dialogs.svelte';
  import { ROW_ID, resolveContext, rowsToTsv, clipText, termsOutcome, toggleFavorite, toggleMarked, toggleShown, withFilter, withIds } from './grid.js';
  import { LANGS, translator } from './i18n.js';
  import { EXPORT_MENU, LIMITS, MATCHES, SCOPES, THEMES } from './menus.js';
  import { SAVE_FORMATS, baseName, defaultSaveDir, dirOf, joinPath, savedEntry, savedFormat, stem, suggestedName, withSaved } from './paths.js';
  import { AppState } from './state.svelte.js';
  import { attachSettings } from './settings.svelte.js';

  // o estado da tela (state.svelte.js) e os fluxos de cada modulo, que entram nele: s.<nome>
  const s = new AppState();
  attachSettings(s);

  $effect(() => {
    document.documentElement.lang = s.lang;
  });

  // NIVEL BASICO: O que cada exportacao precisa para estar habilitada (a lista e fixa; o que nao se aplica fica
  // desabilitado)
  function canExport(kind) {
    if (s.busy || !s.openedPath) return false;
    if (kind === 'table' || kind === 'tableSchema') return !!s.selectedTable;
    if (kind === 'marked') return s.markedRows.length > 0;
    if (kind === 'tables') return s.tables.length > 0;
    if (kind === 'sql') return !!s.sqlResult?.columns.length;
    if (kind === 'found') return s.everywhere && !!s.found?.tables?.length;
    if (kind === 'terms') return !!s.termsResult?.tables.length; // 0 tabelas achadas: nada a gravar (revisao 29/11)
    return true; // esquema do banco
  }

  // NIVEL BASICO: O que cada item dos menus faz (run), quando fica desabilitado (off) e marcado (on; radio = um de um
  // grupo). Os atalhos passam por aqui: valem quando o item do menu vale
  let commands = $derived.by(() => {
    const open = !!s.openedPath;
    const onCell = !!s.grid && !!s.cell;
    const onData = s.tab === 'data' && onCell && !!s.selectedTable;
    const list = {
      open: { run: browse, off: s.busy },
      openPath: { run: () => openDatabase(), off: s.busy || !s.dbPath.trim() },
      reopen: { run: reload, off: s.busy },
      save: { run: () => save(false), off: s.busy || !open },
      saveAs: { run: () => save(true), off: s.busy || !open },
      export: { off: s.busy || !open },
      close: { run: closeDatabase, off: s.busy || !open },
      exit: { run: quit },
      copyValue: { run: () => s.grid.copy('value'), off: !onCell },
      copyRow: { run: () => s.grid.copy('row'), off: !onCell },
      copyRowHeader: { run: () => s.grid.copy('row-header'), off: !onCell },
      copyLog: { run: copyLog, off: !s.log.length },
      find: { run: focusSearch, off: !s.selectedTable },
      filterValue: { run: () => gridActions.filter(s.cell.col, s.cell.row[s.cell.col]), off: !onData },
      clearFilters: { run: () => setFilters([]), off: !s.filters.length },
      mark: { run: () => toggleMark(s.cell.row), off: !onData },
      unmarkAll: { run: unmarkAll, off: !s.markedRows.length },
      'tab.data': { run: () => (s.tab = 'data') },
      'tab.schema': { run: () => (s.tab = 'schema') },
      'tab.sql': { run: focusSql },
      'tab.terms': { run: focusTerms },
      limit: {},
      columns: { run: openColumns, off: !s.selectedTable },
      scope: {},
      onlyMarked: { run: () => (s.onlyMarked = !s.showOnly), on: s.showOnly, off: !s.markedRows.length },
      goTables: { run: focusTables, off: !s.tables.length },
      favorite: { run: () => setFavorite(s.selectedTable), off: !s.selectedTable },
      runSql: { run: () => ((s.tab = 'sql'), runSql()), off: s.busy || !open || !s.sql.trim() },
      runTerms: { run: () => ((s.tab = 'terms'), runTerms()), off: !s.canRunTerms },
      log: { run: () => s.setLog(!s.logOpen), on: s.logOpen },
      theme: {},
      lang: {},
      defaultScope: {},
      match: {},
      showNull: { run: () => s.setShowNull(!s.showNull), on: s.showNull },
      preferences: { run: () => s.openPrefs(true) },
      about: { run: showAbout },
    };
    const radio = (id, run, on) => (list[id] = { run, on, radio: true });
    for (const n of LIMITS) radio(`limit.${n}`, () => setLimit(n), s.limit === n);
    // Exibir > Pesquisar em: o escopo da aba na tela (Termos tem o seu)
    for (const [id] of SCOPES) {
      radio(`scope.${id}`, () => (s.tab === 'terms' ? (s.termsScope = id) : setScope(id)), (s.tab === 'terms' ? s.termsScope : s.scope) === id);
      radio(`defaultScope.${id}`, () => s.setDefaultScope(id), s.defaultScope === id);
    }
    THEMES.forEach((_, i) => radio(`theme.${i}`, () => s.setTheme(i), s.themeIndex === i));
    for (const [code] of LANGS) radio(`lang.${code}`, () => s.setLang(code), s.lang === code);
    for (const [id] of MATCHES) radio(`match.${id}`, () => s.setDefaultMatch(id), s.defaultMatch === id);
    // Exportar: "export.<o que>" (com submenu de formatos) ou "export.<o que>.<formato>"
    for (const [id, , formats] of EXPORT_MENU) {
      const [, kind, format] = id.split('.');
      list[id] = { off: !canExport(kind) };
      for (const [leaf] of Array.isArray(formats) ? formats : [[id]]) {
        list[leaf] = { run: () => startExport(kind, format ?? leaf.split('.')[2]), off: !canExport(kind) };
      }
    }
    return list;
  });

  // roda o comando de um item de menu ou de um atalho, se estiver habilitado
  function run(id) {
    s.openMenu = null;
    const command = commands[id];
    if (command?.run && !command.off) command.run();
  }

  function toggleMenu(event, name) {
    event.stopPropagation();
    s.contextMenu = null;
    s.subPath = [];
    s.openMenu = s.openMenu === name ? null : name;
  }

  // NIVEL BASICO: Caixa com mais de um botao: todos com a mesma largura e altura, a do maior texto nos 3 idiomas (a caixa
  // fica igual em qualquer idioma). labels = [chave, valores] de cada botao, na ordem da tela
  // NIVEL TECNICO: each text is measured in a hidden copy of its own button (same class and font), never in the buttons
  // Svelte renders; the height is the same because every button is one line (nowrap) with the same padding
  function sameSize(actions, labels) {
    const buttons = [...actions.querySelectorAll(':scope > button')];
    let width = 0;
    buttons.forEach((button, i) => {
      const probe = button.cloneNode(false);
      probe.style.cssText = 'position: absolute; visibility: hidden; width: auto';
      actions.append(probe);
      for (const [code] of LANGS) {
        probe.textContent = translator(code)(...labels[i]);
        width = Math.max(width, probe.getBoundingClientRect().width);
      }
      probe.remove();
    });
    for (const button of buttons) button.style.width = `${Math.ceil(width)}px`;
  }

  // NIVEL BASICO: Pergunta com botoes (sair com banco nao salvo, exportacao em andamento, tabela inteira ou so as linhas
  // encontradas). Devolve o id do botao escolhido; Esc e o X da caixa devolvem null
  async function ask(asked) {
    const answer = new Promise((resolve) => (s.question = { ...asked, resolve }));
    s.askDialog.showModal();
    await tick();
    sameSize(s.askDialog.querySelector('.actions'), s.question.buttons.map(({ key, values }) => [key, values]));
    s.askDialog.querySelector('button.default')?.focus();
    return answer;
  }

  // dialogo Colunas...: os 3 botoes com a mesma largura (sameSize)
  function openColumns() {
    s.columnsDialog.showModal();
    sameSize(s.columnsDialog.querySelector('.actions'), [['columns.showAll'], ['columns.hideAll'], ['common.close']]);
  }

  function reply(id) {
    s.askDialog.close();
    s.question?.resolve(id);
    s.question = null;
  }

  // NIVEL BASICO: Sair do programa (Arquivo > Sair, Ctrl+Q, X da janela, Alt+F4). Exportacao em andamento: pergunta
  // antes de tudo, e Sair cancela a exportacao (sem arquivo pela metade). Access convertido e nao salvo: Salvar /
  // Voltar / Sair (Salvar abre a caixa de salvar; cancelada, a pergunta volta). So aqui se pergunta: fechar o arquivo,
  // abrir outro e reabrir apagam o convertido nao salvo sem perguntar. Pesquisa em andamento (a janela de progresso da
  // Pesquisa Avancada): cancelada sem perguntar, como o Python
  async function quit() {
    s.openMenu = null;
    if (s.question) return; // uma pergunta ja esta aberta
    if (s.progress?.terms) {
      await invoke('cancel_terms');
    } else if (s.progress) {
      const choice = await ask({
        title: s.t('exportRun.title'),
        text: s.t('exportRun.text', { name: baseName(s.progress.path) }),
        buttons: [
          { id: 'back', key: 'common.back', right: true, primary: true },
          { id: 'exit', key: 'file.exit', right: true },
        ],
      });
      if (choice !== 'exit') return;
      await invoke('cancel_export');
      await s.exportEnd;
    }
    if (s.quitting) return; // era o Salvar desta pergunta: cancelado, ela volta no quit que a abriu
    s.quitting = true;
    try {
      while (s.converted) {
        const choice = await ask({
          title: s.t('convert.title'),
          text: s.t('exit.text', { name: baseName(s.openedPath) }),
          x: true,
          buttons: [
            { id: 'save', key: 'file.save', primary: true },
            { id: 'back', key: 'common.back', right: true },
            { id: 'exit', key: 'file.exit', right: true },
          ],
        });
        if (choice === 'exit') break; // o backend apaga o temporario ao sair
        if (choice !== 'save') return; // Voltar, Esc ou X da caixa
        await save(false, true);
      }
      await invoke('exit_app');
    } finally {
      s.quitting = false;
    }
  }

  onMount(() => {
    const stored = THEMES.findIndex(([, value]) => value === s.loadSetting(s.THEME_KEY));
    if (stored > 0) s.setTheme(stored);
    const stops = [
      listen('open-progress', ({ payload: p }) => {
        s.status = [`status.${p.step}`, { done: p.done + 1, total: p.total, item: p.item }];
        if (p.done === 0) s.note('info', { key: s.status[0], values: s.status[1] });
      }),
      listen('export-progress', ({ payload }) => {
        if (s.progress) s.progress = { ...s.progress, ...payload };
      }),
      listen('terms-progress', ({ payload }) => {
        if (s.termsWork) s.termsWork = payload;
        if (s.progress?.terms) s.progress = { ...s.progress, ...payload };
      }),
      // fechar a janela com exportacao em andamento ou SQLite convertido nao salvo: o backend segura e pergunta aqui
      listen('close-requested', quit),
      // arquivo arrastado para a janela: abre (o primeiro, se vierem varios); nada com dialogo aberto ou trabalho em curso
      getCurrentWebview().onDragDropEvent(({ payload }) => {
        if (payload.type !== 'drop' || !payload.paths?.length || s.busy || document.querySelector('dialog[open]')) return;
        openDatabase(null, payload.paths[0]);
      }),
    ];
    // Linux sem X11 (janela no Wayland de reserva): aviso a cada abertura, enquanto a condicao existir
    invoke('display_warning').then((warning) => {
      if (!warning) return;
      s.x11 = warning;
      s.note('warning', { render: () => `${s.t('x11.title')}: ${s.x11Text}` });
      s.x11Dialog.showModal();
      s.x11Dialog.querySelector('button.default').focus();
    });
    // o app caiu antes? os SQLite convertidos que ficaram para tras somem (pastas temporarias e as de originais que
    // receberam um); quantos, no Log
    // (loadJson ja trouxe para SETTINGS o que estava no armazenamento antigo: sem a chave, nada a apagar)
    invoke('clean_stale', { beside: s.loadJson(s.TEMP_KEY, []) }).then((count) => {
      if (s.TEMP_KEY in s.SETTINGS) s.saveSetting(s.TEMP_KEY, null);
      if (count) s.note('info', { key: 'status.staleRemoved', values: { count: s.fmt(count) } });
    });
    // caminho da linha de comando ou de MDB2SQL_DB_PATH
    invoke('startup_path').then((path) => {
      if (path) {
        s.dbPath = path;
        openDatabase();
      }
    });
    return () => stops.forEach((stop) => stop.then((unlisten) => unlisten()));
  });

  // NIVEL BASICO: Arquivo salvo de cada Access (entre execucoes, como o Go): chave do Access -> { dest, destKey }
  // o arquivo salvo deste Access, se nenhum dos dois mudou (caminho, tamanho e data); senao null e o Access e convertido
  async function savedSqlite(key) {
    const entry = savedEntry(s.loadJson(s.SAVED_KEY, {}), key);
    if (!entry) return null;
    return (await invoke('file_key', { path: entry.dest })) === entry.destKey ? entry.dest : null;
  }

  // lembra o arquivo salvo do Access aberto; uma versao antiga do mesmo Access sai da lista
  async function rememberSaved(key, dest) {
    const destKey = key && (await invoke('file_key', { path: dest }));
    if (destKey) s.saveSetting(s.SAVED_KEY, JSON.stringify(withSaved(s.loadJson(s.SAVED_KEY, {}), key, dest, destKey, s.SAVED_MAX)));
  }

  // NIVEL BASICO: Arquivo > Salvar (Ctrl+S) e Salvar como... (Ctrl+Shift+S), com qualquer banco aberto: a caixa de
  // salvar nativa com SQLite, DuckDB e Excel, ja marcado o tipo do arquivo aberto (Access e SQLite: SQLite; DuckDB:
  // DuckDB). Salvar comeca na pasta do arquivo original; Salvar como, na ultima pasta em que o usuario salvou ou
  // exportou (sem ela, a do original). Devolve true se salvou. exiting: pedido pela pergunta de sair, que vale mesmo
  // com uma pesquisa ou consulta rodando (sair cancela a pesquisa)
  async function save(asLast, exiting = false) {
    s.openMenu = null;
    if ((s.busy && !exiting) || !s.openedPath) return false;
    const access = s.isAccess(s.openedPath);
    const selected = !access && s.source === 'DuckDB' ? 1 : 0;
    const dir = (asLast && s.loadSetting(s.SAVE_DIR_KEY)) || dirOf(s.openedPath);
    // o nome do original; se for o proprio arquivo aberto (mesma pasta e mesmo nome), "<nome> (copia)"
    const sameDir = dir.toLowerCase() === dirOf(s.readFile).toLowerCase();
    const name = suggestedName(stem(s.openedPath), SAVE_FORMATS[selected], sameDir ? s.readFile : '', (base) => s.t('save.copyName', { name: base }));
    try {
      const picked = await invoke('save_dialog', {
        title: s.t('save.title'),
        path: joinPath(dir, name),
        types: SAVE_FORMATS.map((format) => [s.t(`save.${format}`), format]),
        selected,
      });
      if (!picked) return false; // cancelada
      const { path, format } = savedFormat(...picked);
      s.saveSetting(s.SAVE_DIR_KEY, dirOf(path));
      // Access convertido para SQLite: copia o temporario; os outros, o banco inteiro. Os dois com a barra de progresso
      // (sair durante a copia pergunta antes, como numa exportacao)
      const copy = s.converted && format === 'sqlite';
      if (!(await runExport(s.t('file.save'), { scope: copy ? 'converted' : 'database', format, path }, copy ? null : 'Tables'))) {
        return false;
      }
      if (access) {
        // SQLite ou DuckDB: abrir de novo o mesmo Access, sem mudanca, abre o arquivo salvo. Salvo (tambem em Excel),
        // sair nao pergunta mais
        if (format !== 'xlsx') await rememberSaved(s.accessKey, path);
        if (s.converted) await invoke('discard_converted');
        s.converted = false;
      }
      return true;
    } catch (err) {
      s.showError(err);
      return false;
    }
  }

  // outro arquivo (ou nenhum): tabela, pesquisa, filtros, marcas e pesquisa de termos zerados, escopo de volta ao padrao
  function resetTable() {
    s.selectedTable = '';
    s.hidden = new Set();
    s.filters = [];
    s.search = '';
    s.scope = s.defaultScope;
    dropFound();
    s.columns = [];
    s.rows = [];
    s.rowCount = 0;
    s.matchCount = 0;
    s.offset = 0;
    s.marks = new Map();
    s.onlyMarked = false;
    dropTerms();
  }

  // NIVEL BASICO: Abre o banco; caminho vazio (Enter no campo vazio): a caixa de escolher arquivo
  // chosen: arquivo do dialogo Abrir ou arrastado para a janela. O Access convertido e nao salvo que estava aberto e
  // apagado sem pergunta quando o outro abre (linha no Log)
  async function openDatabase(event, chosen) {
    event?.preventDefault();
    s.openMenu = null;
    // "Copiar como caminho" do Windows cola o caminho entre aspas
    const path = (chosen ?? s.dbPath).trim().replace(/^"(.*)"$/, '$1');
    if (!path) return browse();
    s.dbPath = path;
    s.busy = true;
    const discarded = s.converted ? baseName(s.openedPath) : '';
    s.showStatus('status.opening');
    try {
      // Access ja convertido e salvo, sem mudanca: abre o arquivo salvo (nada de converter de novo)
      const key = s.isAccess(path) ? await invoke('file_key', { path }) : null;
      const saved = await savedSqlite(key);
      const opened = await invoke('load_database', { dbPath: path, saved });
      if (discarded) s.note('info', { key: 'status.discarded', values: { name: discarded } });
      s.tables = opened.tables;
      s.tableRows = new Map();
      s.rowsRun++;
      s.openedPath = opened.path;
      s.readFile = opened.file;
      s.source = opened.source;
      s.converted = opened.converted;
      s.accessKey = key;
      if (opened.beside) s.saveSetting(s.TEMP_KEY, JSON.stringify([...new Set([...s.loadJson(s.TEMP_KEY, []), opened.beside])]));
      s.dbPath = opened.path;
      clearTimeout(s.tableTimer);
      s.tableText = s.tableFilter = '';
      s.sqlResult = null;
      s.sqlError = '';
      s.log = resolveContext(s.log, 'err.sql'); // erro de SQL do arquivo anterior sai da barra de baixo tambem
      s.lastSql = '';
      s.saveSetting(s.LAST_DIR_KEY, dirOf(opened.path));
      s.showStatus('status.opened', { name: baseName(opened.path), count: s.fmt(s.tables.length) });
      // o formato vem do arquivo salvo como o backend o abriu (extensao e cabecalho): SQLite ou DuckDB, nunca fixo
      if (saved) s.note('info', { key: 'status.reused', values: { name: baseName(opened.path), format: s.source, path: saved } });
      s.note('info', { key: 'status.via', values: { source: s.source } });
      resetTable();
      // a lista e a 1a tabela primeiro; a coluna Linhas se preenche depois, em segundo plano
      if (s.tables.length > 0) {
        await openTable(s.tables[0]);
        countRows();
      }
    } catch (err) {
      // arquivo que nao existe: so 'Arquivo nao encontrado: {caminho}' (secao 14), sem o 'Nao foi possivel abrir'
      s.showError(err, String(err).startsWith('[[err.badPath]]') ? undefined : 'status.openFailed');
    } finally {
      s.busy = false;
    }
  }

  // NIVEL BASICO: Coluna Linhas da lista de tabelas, contada no backend depois que a lista e a 1a tabela aparecem.
  // Abrir outro arquivo ou fechar este para a contagem no backend (null) e a resposta atrasada e descartada
  async function countRows() {
    const run = s.rowsRun;
    try {
      const rows = await invoke('table_rows');
      if (rows && run === s.rowsRun) s.tableRows = new Map(s.tables.map((name, i) => [name, rows[i]]));
    } catch (err) {
      if (run === s.rowsRun) s.showError(err);
    }
  }

  // NIVEL BASICO: Arquivo > Fechar (Ctrl+W); o Access convertido e nao salvo e apagado sem pergunta (linha no Log)
  async function closeDatabase() {
    s.openMenu = null;
    if (!s.openedPath) return;
    try {
      await invoke('close_database');
    } catch (err) {
      s.showError(err);
      return;
    }
    const name = baseName(s.openedPath);
    if (s.converted) s.note('info', { key: 'status.discarded', values: { name } });
    s.tables = [];
    s.tableRows = new Map();
    s.rowsRun++;
    s.openedPath = '';
    s.readFile = '';
    s.source = '';
    s.converted = false;
    s.accessKey = null;
    s.sqlResult = null;
    s.sqlError = '';
    s.log = resolveContext(s.log, 'err.sql');
    s.lastSql = '';
    resetTable();
    s.showStatus('status.closed', { name });
  }

  // NIVEL BASICO: Seletor de arquivo nativo; o arquivo escolhido e aberto em seguida
  // NIVEL TECNICO: calls the dialog plugin command directly, no npm package for one call
  async function browse() {
    s.openMenu = null;
    try {
      const picked = await invoke('plugin:dialog|open', {
        options: {
          title: s.t('open.title'),
          defaultPath: defaultSaveDir(s.openedPath, s.loadSetting(s.LAST_DIR_KEY)) || undefined,
          filters: s.OPEN_FILTERS.map(([key, extensions]) => ({ name: s.t(key), extensions })),
        },
      });
      if (!picked) return; // cancelado
      await openDatabase(null, String(picked));
    } catch (err) {
      s.showError(err);
    }
  }

  // Linhas (100, 500, 1000): vale para a aba Dados, o resultado do SQL e a grade da aba Termos
  function setLimit(next) {
    s.limit = next;
    s.offset = 0;
    openTable(s.selectedTable);
    if (s.termsTable) openTermsTable(s.termsTable);
  }

  // NIVEL TECNICO: __SVELTE_VERSION__ is the bundled Svelte version, injected by vite.config.js
  async function showAbout() {
    s.openMenu = null;
    try {
      s.aboutInfo = await invoke('about', { svelteVersion: __SVELTE_VERSION__ });
      s.aboutDialog.showModal();
      s.aboutDialog.querySelector('button.default').focus(); // Enter = Fechar (o showModal focaria o 1o link)
    } catch (err) {
      s.showError(err);
    }
  }

  // NIVEL BASICO: Abre um link do Sobre no navegador padrao
  // NIVEL TECNICO: the opener plugin only accepts the two About URLs (capabilities/default.json);
  // preventDefault keeps the webview itself from leaving the app
  function openLink(event, url) {
    event.preventDefault();
    invoke('plugin:opener|open_url', { url }).catch((err) => s.showError(err));
  }
  function sortBy(column) {
    s.dataSort = s.dataSort?.column !== column ? { column, desc: false } : !s.dataSort.desc ? { column, desc: true } : null;
    s.offset = 0;
    openTable(s.selectedTable);
  }

  async function openTable(tableName, keep = '') {
    if (!tableName) return;
    if (tableName !== s.selectedTable) {
      s.search = keep;
      s.hidden = new Set();
      s.filters = [];
      s.onlyMarked = false;
      s.offset = 0;
      s.dataSort = null; // outra tabela: a ordem dela
      dropFound();
    }
    s.selectedTable = tableName;
    s.busy = true;
    s.error = null;
    try {
      const asked = s.filters;
      const at = s.offset;
      const words = s.search.trim();
      const narrowed = asked.length > 0 || words !== '';
      const marked = s.marks.get(tableName);
      const [schema, page, total, matching] = await Promise.all([
        invoke('get_table_schema', { tableName }),
        invoke('get_table_data', { tableName, limit: s.limit, offset: at, filters: asked, search: words, marked: (marked ?? []).map((row) => row[ROW_ID]), sort: s.dataSort }),
        invoke('get_row_count', { tableName, filters: [], search: '' }),
        narrowed ? invoke('get_row_count', { tableName, filters: asked, search: words }) : null,
      ]);
      // Ignora resposta atrasada se o usuario ja trocou de tabela, filtro ou pesquisa
      if (tableName !== s.selectedTable || asked !== s.filters || words !== s.search.trim() || at !== s.offset) return;
      s.columns = schema;
      s.rows = withIds(page.rows, page.ids);
      // as marcadas, relidas na ordem da tabela (se o usuario nao marcou outra enquanto a consulta rodava)
      if (marked && s.marks.get(tableName) === marked) setMarks(tableName, withIds(page.marked, page.marked_ids));
      s.rowCount = total;
      s.matchCount = matching ?? total;
    } catch (err) {
      s.showError(err);
    } finally {
      s.busy = false;
    }
  }

  // linhas marcadas de uma tabela (lista vazia tira a tabela do Map e desliga "So as marcadas")
  function setMarks(table, list) {
    const next = new Map(s.marks);
    if (list.length) next.set(table, list);
    else next.delete(table);
    s.marks = next;
    if (!list.length && table === s.selectedTable) s.onlyMarked = false;
  }

  // caixa da linha, Espaco na linha da celula escolhida, menu da celula e Editar > Marcar ou desmarcar linha. Sem
  // rowid (view) a identidade e texto e a marcada entra no fim: a tabela e relida para elas voltarem na ordem dela
  function toggleMark(row) {
    setMarks(s.selectedTable, toggleMarked(s.markedRows, row));
    if (typeof row[ROW_ID] !== 'number') openTable(s.selectedTable);
  }
  const unmarkAll = () => setMarks(s.selectedTable, []);

  // lista de tabelas: setas, Home e End trocam a tabela aberta
  async function tableKey(event) {
    const moves = { ArrowDown: 1, ArrowUp: -1, Home: -Infinity, End: Infinity };
    if (!(event.key in moves) || !s.visibleTables.length) return;
    event.preventDefault();
    const at = s.visibleTables.indexOf(s.selectedTable);
    const next = Math.max(0, Math.min(s.visibleTables.length - 1, (at < 0 ? -1 : at) + moves[event.key]));
    await openTable(s.visibleTables[next]);
    await tick();
    document.getElementById(`table-${next}`)?.scrollIntoView({ block: 'nearest' });
  }

  // filtro de tabelas e pesquisa da aba Data: valem quando a digitacao para por SEARCH_DELAY_MS; Enter vale na hora
  const delayOf = (event) => (event.key === 'Enter' ? 0 : s.SEARCH_DELAY_MS);

  function onTableFilter(event) {
    const text = event.currentTarget.value;
    clearTimeout(s.tableTimer);
    s.tableTimer = setTimeout(() => (s.tableFilter = text), delayOf(event));
  }

  function onSearch(event) {
    s.search = event.currentTarget.value;
    s.offset = 0; // outra pesquisa: volta a pagina 1
    dropFound();
    clearTimeout(s.searchTimer);
    s.searchTimer = setTimeout(runSearch, delayOf(event));
  }

  // a pesquisa vale para a tabela aberta; em Todas as tabelas (com termo) procura em todas
  function runSearch() {
    if (s.everywhere) searchAll();
    else openTable(s.selectedTable);
  }

  // esquece o resultado de Todas as tabelas (outro termo, escopo, tabela ou arquivo): a resposta da pesquisa que ainda
  // estiver em andamento e descartada
  function dropFound() {
    s.searchRun++;
    s.found = null;
  }

  // NIVEL BASICO: Todas as tabelas: lista as tabelas com linhas que tem o termo e quantas (backend: a mesma regra da
  // pesquisa da tabela, em todas as colunas). Resposta velha nunca aparece; a pesquisa nova para a antiga no backend.
  // Falha: sai o "Pesquisando" e o erro vai para a barra de status
  async function searchAll() {
    dropFound();
    const run = s.searchRun;
    const words = s.search.trim();
    s.busy = true;
    try {
      const tables = await invoke('search_all_tables', { search: words });
      if (run === s.searchRun) s.found = { tables };
    } catch (err) {
      if (run === s.searchRun) {
        s.found = { tables: null };
        s.showError(err);
      }
    } finally {
      s.busy = false;
    }
  }

  function setScope(next) {
    s.scope = next;
    dropFound();
    // campo vazio: o recarregamento que a digitacao agendou continua (senao a grade ficava filtrada sob o campo vazio) e
    // a pagina fica (a tabela na tela nao muda; antes a linha dizia "1 a 100" sobre as linhas da pagina 2)
    if (!s.search.trim()) return;
    s.offset = 0; // outra pesquisa: volta a pagina 1
    clearTimeout(s.searchTimer);
    runSearch();
  }

  // escolher uma tabela achada abre ela na aba Data com a mesma pesquisa (o escopo volta para Esta tabela) e sem os
  // filtros por valor: a grade mostra o numero da lista
  function openFound(name) {
    s.scope = 'table';
    s.filters = [];
    openTable(name, s.search);
  }

  // NIVEL BASICO: Troca os filtros e refaz a consulta da tabela aberta (as linhas vem do banco ja filtradas)
  // Se a consulta falhar (ex.: valor que o tipo da coluna nao aceita), voltam os filtros de antes,
  // que sao os das linhas que continuam na tela
  async function setFilters(next) {
    const before = s.filters;
    s.filters = next;
    s.offset = 0;
    await openTable(s.selectedTable);
    if (s.error && s.filters === next) s.filters = before;
  }

  // paginas da aba Dados (◀ ▶): a pagina anterior ou a seguinte, do tamanho de Linhas, com a mesma pesquisa e filtros
  function goPage(step) {
    s.offset = Math.max(0, s.offset + step * s.limit);
    openTable(s.selectedTable);
  }

  // acoes do menu de clique direito da grade da aba Data (cabecalho e celula); o menu nao oculta a ultima visivel
  const gridActions = {
    hide: (name) => (s.hidden = toggleShown(s.hidden, name, s.columns.length)),
    columns: openColumns,
    showAll: () => (s.hidden = new Set()),
    filter: (column, value) => setFilters(withFilter(s.filters, column, value)),
    clearFilters: () => setFilters([]),
  };

  // itens "<formato>..." de um submenu de exportacao, para os menus de clique direito das grades
  const exportItems = (kind, formats) => formats.map((format) => ({ label: s.t(`format.${format}`), run: () => startExport(kind, format) }));
  // menu da celula da aba Dados, depois de copiar: marcar a linha, exportar as marcadas, desmarcar todas
  let dataExtra = $derived([
    { label: s.t('edit.mark'), run: toggleMark },
    { label: s.t('marks.export'), off: !canExport('marked'), items: exportItems('marked', ['csv', 'xlsx']) },
    { label: s.t('edit.unmarkAll'), off: !s.markedRows.length, run: unmarkAll },
  ]);
  // menu da celula da aba Termos, depois de copiar: todas as linhas achadas da tabela e o relatorio
  let termsExtra = $derived([
    { label: s.t('terms.copyHits'), run: copyTermHits },
    { label: s.t('export.terms'), off: !canExport('terms'), items: exportItems('terms', ['xlsx', 'csv', 'sqlite', 'duckdb']) },
  ]);

  // NIVEL BASICO: SQL da aba SQL (so comandos de leitura); mostra ate o limite de linhas. Sem erro: sai o erro anterior da
  // linha do botao e da barra de baixo. Com erro: sai a grade do SQL anterior (pareceria o resultado deste) e o erro fica
  // nos dois lugares
  async function runSql() {
    if (!s.sql.trim()) return;
    s.busy = true;
    try {
      const query = s.sql;
      s.sqlResult = await invoke('run_sql', { sql: query, limit: s.limit });
      s.lastSql = query;
      s.sqlError = '';
      s.log = resolveContext(s.log, 'err.sql');
      // o comando recusado (sem prefixo, logo sem contexto) tambem sai da barra de baixo (padrao item 16, revisao 1.4.1)
      s.log = s.log.map((e) => (!e.resolved && String(e.err ?? '').includes('[[err.sqlReadOnly]]') ? { ...e, resolved: true } : e));
      if (s.sqlResult.columns.length) {
        s.showStatus('status.query', { rows: s.fmt(s.sqlResult.rows.length) + (s.sqlResult.truncated ? '+' : '') });
      } else {
        s.showStatus('status.executed');
      }
    } catch (err) {
      s.sqlResult = null;
      s.lastSql = '';
      s.sqlError = String(err);
      s.showError(err, s.sqlContext(err)); // erro do motor com o prefixo traduzido
    } finally {
      s.busy = false;
    }
  }

  // esquece a pesquisa de termos (outra pesquisa, outro arquivo): a resposta da que estiver em andamento e descartada
  function dropTerms() {
    s.termsRun++;
    s.termsWork = null;
    s.termsResult = null;
    s.termsTable = '';
    s.termsPage = null;
  }

  // Limpar (barra de saida da Pesquisa Avancada, secao 21): apaga os termos e o resultado
  function clearTerms() {
    if (s.termsWork) invoke('cancel_terms');
    s.termsText = '';
    dropTerms();
  }

  // caixa dos termos (secao 21): Enter pesquisa; Ctrl+Enter quebra a linha onde esta o cursor (o colado do Excel ja vem
  // com as quebras). O Enter para aqui: o atalho da janela nao pesquisa uma segunda vez
  function termsKeydown(e) {
    if (e.key !== 'Enter' || e.shiftKey || e.altKey) return;
    e.preventDefault();
    e.stopPropagation();
    if (!e.ctrlKey) return runTerms();
    const box = e.currentTarget;
    box.setRangeText('\n', box.selectionStart, box.selectionEnd, 'end');
    s.termsText = box.value;
  }

  // NIVEL BASICO: Pesquisar termos (botao Pesquisar, Enter na caixa dos termos e Exibir > Pesquisar termos): o backend pesquisa no motor, em todas as colunas
  // das tabelas do escopo, com progresso e Cancelar. Mostra o resumo, as tabelas com acerto (a primeira ja escolhida) e
  // os termos nao encontrados
  async function runTerms() {
    if (!s.canRunTerms) return;
    dropTerms();
    const run = s.termsRun;
    const { terms } = s.termList;
    s.busy = true;
    s.termsWork = { done: 0, total: 0, item: '' };
    // durante a busca, a janela de progresso com Cancelar, como nas outras 3 (revisao 30/11)
    s.progress = { label: s.t('tabs.terms'), terms: true, path: '', done: 0, total: 0, item: '' };
    s.progressDialog.showModal();
    try {
      const table = s.termsScope === 'table' ? s.selectedTable : null;
      const hits = await invoke('search_terms', { terms, ignore: s.ignore, whole: s.match === 'whole', table });
      if (run !== s.termsRun) return;
      s.termsResult = { terms, only: table, ...termsOutcome(terms, hits) };
      s.showStatus(termsKey(s.termsResult), termsValues(s.termsResult));
      if (s.termsResult.tables.length) await openTermsTable(s.termsResult.tables[0].table);
    } catch (err) {
      if (run === s.termsRun) s.showError(err);
    } finally {
      if (run === s.termsRun) s.termsWork = null;
      if (s.progress?.terms) {
        s.progress = null;
        s.progressDialog.close();
      }
      s.busy = false;
    }
  }

  const termsValues = (r) => ({ found: s.fmt(r.found), total: s.fmt(r.terms.length), rows: s.fmt(r.rows), tables: s.fmt(r.tables.length), table: r.only });
  // pesquisa so na tabela escolhida: o resumo diz "(só em {tabela})", para nunca parecer que o termo nao existe no banco
  const termsKey = (r) => (r.only ? 'terms.summaryIn' : 'terms.summary');

  // linhas achadas da tabela escolhida: a coluna Termo e as colunas da tabela, ate o limite de linhas
  async function openTermsTable(table) {
    s.termsTable = table;
    const run = s.termsRun;
    try {
      const page = await invoke('terms_rows', { table, limit: s.limit });
      if (run === s.termsRun && table === s.termsTable) s.termsPage = page;
    } catch (err) {
      if (run === s.termsRun) s.showError(err);
    }
  }

  // NIVEL BASICO: Copiar as linhas encontradas desta tabela: todas (nao so as da tela), com o cabecalho, separadas por TAB
  // e sem a coluna Termo; colar no Excel da exatamente as linhas achadas
  async function copyTermHits() {
    try {
      const all = await invoke('terms_rows', { table: s.termsTable, limit: 0 });
      const names = all.columns.map((col) => col.name);
      if (await copyText(rowsToTsv(names, all.rows))) s.showStatus('terms.copied', { count: s.fmt(all.rows.length) });
    } catch (err) {
      s.showError(err);
    }
  }

  async function copyNotFound() {
    const list = s.termsResult.notFound;
    if (await copyText(list.join('\r\n'))) s.showStatus('terms.copied', { count: s.fmt(list.length) });
  }

  // nome sugerido, o que vai ao backend e a unidade da frase final de cada exportacao
  const EXPORTS = {
    table: () => ({ name: s.selectedTable, unit: 'Rows', request: { scope: 'table', table: s.selectedTable } }),
    marked: () => ({
      name: `${s.selectedTable}_marcadas`,
      unit: 'Rows',
      request: { scope: 'marked', table: s.selectedTable, ids: s.markedRows.map((row) => row[ROW_ID]) },
    }),
    tableSchema: () => ({ name: `${s.selectedTable}_schema`, unit: 'Rows', request: { scope: 'schema', table: s.selectedTable, labels: schemaLabels() } }),
    dbSchema: () => ({ name: `${stem(s.openedPath)}_schema`, unit: 'Rows', request: { scope: 'schema', labels: schemaLabels() } }),
    tables: () => ({ folder: true, unit: 'Tables', request: { scope: 'tables' } }),
    sql: () => ({ name: 'query', unit: 'Rows', request: { scope: 'sql', sql: s.lastSql } }),
    found: () => ({ name: `${stem(s.openedPath)}_busca`, unit: 'Tables', request: { scope: 'found', search: s.search.trim() } }),
    terms: (format) => ({
      name: `${stem(s.openedPath)} - ${s.t('tabs.terms')}`, // "DB3 - Pesquisa Avançada.xlsx" (secao 19 e)
      folder: format === 'csv',
      unit: 'Tables',
      request: { scope: 'terms', labels: [] },
    }),
  };
  // titulos Tabela, Coluna, Tipo, Aceita nulo e os valores Sim e Nao do esquema exportado, no idioma da tela
  const schemaLabels = () => ['tables.name', 'schema.column', 'schema.type', 'schema.nullable', 'schema.yes', 'schema.no'].map((key) => s.t(key));

  // NIVEL BASICO: Um item de Exportar: pergunta onde salvar (pasta do arquivo aberto, senao a ultima usada) e exporta
  // fora da thread da interface, com barra de progresso e Cancelar. Exportacao para pasta (um CSV por tabela): seletor
  // de pasta e, se algum arquivo ja existe ali, uma pergunta so
  async function startExport(kind, format) {
    s.openMenu = null;
    if (!canExport(kind)) return;
    const item = EXPORT_MENU.find(([id]) => id.split('.')[1] === kind);
    const label = Array.isArray(item[2]) ? `${s.t(item[1])} - ${s.t(`format.${format}`)}` : s.t(item[1]);
    // o relatorio da Pesquisa Avancada: "Relatório da Pesquisa Avançada" na caixa, sem o formato, como Python, Go e Zig
    const title = kind === 'terms' ? s.t('export.terms') : label.replace(/\.\.\.$/, '');
    const { name, folder, unit, request } = EXPORTS[kind](format);
    // tabela com pesquisa ou filtro na grade (as 4 versoes): a tabela inteira ou so as linhas encontradas
    if (kind === 'table' && !s.everywhere && (s.search.trim() || s.filters.length)) {
      // a pesquisa digitada que ainda espera os 300 ms vale agora: o numero da pergunta e o das linhas exportadas
      clearTimeout(s.searchTimer);
      await openTable(s.selectedTable);
      const choice = await ask({
        title,
        buttons: [
          { id: 'all', key: 'export.wholeTable', primary: true },
          { id: 'found', key: 'export.foundRows', values: { count: s.fmt(s.matchCount) } },
          { id: 'cancel', key: 'common.cancel', right: true },
        ],
      });
      if (choice !== 'all' && choice !== 'found') return; // Cancelar ou Esc
      if (choice === 'found') Object.assign(request, { filters: s.filters, search: s.search.trim() });
    }
    const dir = defaultSaveDir(s.openedPath, s.loadSetting(s.LAST_DIR_KEY));
    try {
      const path = folder
        ? await invoke('plugin:dialog|open', { options: { title, directory: true, defaultPath: dir || undefined } })
        : await invoke('plugin:dialog|save', {
            options: {
              title,
              defaultPath: joinPath(dir, suggestedName(name, format, s.readFile)),
              filters: [{ name: s.t(`save.${format}`), extensions: [format] }],
            },
          });
      if (!path) return; // cancelado
      Object.assign(request, { format, path: String(path) });
      s.saveSetting(s.LAST_DIR_KEY, folder ? request.path : dirOf(request.path));
      s.saveSetting(s.SAVE_DIR_KEY, folder ? request.path : dirOf(request.path));
      if (folder) {
        const existing = await invoke('export_existing', { request });
        const message = s.t('ask.overwriteMany', { count: s.fmt(existing) });
        if (existing && (await invoke('plugin:dialog|message', { title, message, kind: 'warning', buttons: 'YesNo' })) !== 'Yes') return;
      }
      await runExport(title, request, unit);
    } catch (err) {
      s.showError(err);
    }
  }

  // NIVEL BASICO: Roda a exportacao (ou o Salvar do banco inteiro) com a barra de progresso e Cancelar; no fim, a frase
  // com as tabelas ou linhas gravadas (e as abas, se foi Excel); unit null: a copia do SQLite convertido (frase de salvo).
  // Devolve true se gravou
  async function runExport(label, request, unit) {
    let finish;
    s.exportEnd = new Promise((resolve) => (finish = resolve));
    s.progress = { label, path: request.path, done: 0, total: 0, item: '' };
    s.progressDialog.showModal();
    await tick();
    s.progressDialog.querySelector('button.default')?.focus();
    try {
      const done = await invoke('export', { request });
      const values = { count: s.fmt(done.count), sheets: s.fmt(done.sheets ?? 0), path: request.path };
      s.showStatus(unit ? `status.exported${unit}${done.sheets == null ? '' : 'Sheets'}` : 'status.sqliteSaved', values);
      return true;
    } catch (err) {
      s.showError(err);
      return false;
    } finally {
      s.progress = null;
      s.progressDialog.close();
      finish();
    }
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
    await copyText(s.headline.text);
  }

  async function copyLog() {
    if (await copyText(s.logText)) s.showStatus('status.logCopied');
  }

  // NIVEL BASICO: Atalhos, os mesmos nas 4 versoes e os dos itens de menu (valem quando o item vale): Ctrl+O abrir, F5
  // reabrir, Ctrl+S salvar, Ctrl+Shift+S salvar como, Ctrl+W fechar, Ctrl+Q sair, Ctrl+F pesquisar, Ctrl+T lista de
  // tabelas, Ctrl+1/2/3/4 abas, Ctrl+L log, Ctrl+Enter executar o SQL ou pesquisar os termos (na aba de cada um); na
  // grade, Ctrl+C copia a celula, Ctrl+Shift+C a linha e Espaco marca a linha (Grid.svelte).
  // Com um dialogo aberto so valem as teclas dele; F5 nunca recarrega a pagina do webview (a tela voltaria do zero)
  function shortcut(e) {
    if (e.key === 'Escape') (s.openMenu = null), (s.contextMenu = null);
    if (e.key === 'F5') e.preventDefault();
    const key = e.key.toLowerCase();
    if (document.querySelector('dialog[open]') || e.altKey) {
      // exportacao em andamento (a barra de progresso e um dialogo): Ctrl+Q pergunta antes de sair
      if (e.ctrlKey && key === 'q' && s.progress) quit();
      return;
    }
    if (e.key === 'F5' && !e.ctrlKey) return run('reopen');
    if (!e.ctrlKey) return;
    const ids = {
      o: 'open',
      s: e.shiftKey ? 'saveAs' : 'save',
      w: 'close',
      q: 'exit',
      f: 'find',
      t: 'goTables',
      d: 'favorite',
      l: 'log',
      1: 'tab.data',
      2: 'tab.schema',
      3: 'tab.sql',
      4: 'tab.terms',
      enter: s.tab === 'terms' ? 'runTerms' : s.tab === 'sql' ? 'runSql' : '',
    };
    if (!ids[key]) return;
    e.preventDefault();
    run(ids[key]);
  }

  // F5 e Arquivo > Reabrir: abre de novo o banco aberto (rele a lista de tabelas); sem banco aberto, a caixa de escolher
  // arquivo (secao 14: nunca um banco padrao relativo)
  function reload() {
    if (s.busy) return;
    if (!s.openedPath) return browse();
    s.dbPath = s.openedPath;
    openDatabase();
  }

  // Ctrl+F: aba Data com o campo de pesquisa em foco e o texto selecionado (sem tabela aberta nao ha campo)
  async function focusSearch() {
    s.tab = 'data';
    await tick();
    const field = document.querySelector('input.search');
    field?.focus();
    field?.select();
  }

  // Ctrl+3: aba SQL com o editor em foco; Ctrl+4: aba Termos com a caixa dos termos em foco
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

  // Ctrl+T: a lista de tabelas em foco (setas, Home e End trocam a tabela)
  const focusTables = () => document.querySelector('.table-list')?.focus();

  // menu perto da borda: puxa para dentro da janela. above: abre acima do ponto (barra de status, embaixo); senao abaixo
  // dele (lista de tabelas: o menu nao cobre a tabela clicada)
  const keepInside = (node, above = true) => {
    const box = node.getBoundingClientRect();
    node.style.left = `${Math.max(4, Math.min(box.left, innerWidth - box.width - 4))}px`;
    node.style.top = `${Math.max(4, Math.min(above ? box.top - box.height : box.top + 4, innerHeight - box.height - 4))}px`;
  };
  const focusNow = (node) => node.focus();

  // as funcoes que ficam aqui tambem vao para s: os modulos e o estado chamam s.<nome>
  Object.assign(s, { canExport, run, toggleMenu, sameSize, ask, openColumns, reply, quit, savedSqlite, rememberSaved, save, resetTable, openDatabase, countRows, closeDatabase, browse, setLimit, showAbout, openLink, sortBy, openTable, setMarks, toggleMark, unmarkAll, tableKey, delayOf, onTableFilter, onSearch, runSearch, dropFound, searchAll, setScope, openFound, setFilters, goPage, gridActions, exportItems, runSql, dropTerms, clearTerms, termsKeydown, runTerms, termsValues, termsKey, openTermsTable, copyTermHits, copyNotFound, EXPORTS, schemaLabels, startExport, runExport, copyText, openStatusMenu, setFavorite, copyStatus, copyLog, shortcut, reload, focusSearch, focusSql, focusTerms, focusTables, keepInside, focusNow });
</script>

<div class="app">
  <TopBar t={s.t} openMenu={s.openMenu} {toggleMenu} {commands} {run} bind:subPath={s.subPath} bind:dbPath={s.dbPath} {openDatabase} {browse} busy={s.busy} openedPath={s.openedPath} bind:sameWidth={s.sameWidth} bind:pairWidth={s.pairWidth} />

  <Dialogs
    t={s.t} bind:aboutDialog={s.aboutDialog} aboutInfo={s.aboutInfo} aboutLines={s.aboutLines} {openLink} bind:x11Dialog={s.x11Dialog} x11={s.x11} x11Missing={s.x11Missing} {copyText} bind:askDialog={s.askDialog} question={s.question}
    {reply} bind:prefsDialog={s.prefsDialog} bind:prefs={s.prefs} prefsKey={s.prefsKey} savePrefs={s.savePrefs} pairWidth={s.pairWidth} bind:columnsDialog={s.columnsDialog} bind:columnSearch={s.columnSearch} columns={s.columns}
    selectedTable={s.selectedTable} listedColumns={s.listedColumns} bind:hidden={s.hidden} shownColumns={s.shownColumns} bind:progressDialog={s.progressDialog} progress={s.progress}
  />

  <div class="workspace">
    <Sidebar
      t={s.t} fmt={s.fmt} navWidth={s.navWidth} startNavResize={s.startNavResize} tables={s.tables} bind:tableText={s.tableText} {onTableFilter} visibleTables={s.visibleTables} selectedTable={s.selectedTable} {tableKey}
      {openTable} {openStatusMenu} favorites={s.favorites} tableRows={s.tableRows}
    />

    <main aria-busy={s.busy}>
      <div class="tabs" role="tablist" aria-label={s.t('tabs.view')}>
        {#each s.TABS as [id, key]}
          <button type="button" role="tab" aria-selected={s.tab === id} class:active={s.tab === id} onclick={() => (s.tab = id)}>{s.t(key)}</button>
        {/each}
      </div>

      {#if s.tab === 'sql'}
        <SqlTab
          t={s.t} fmt={s.fmt} bind:sql={s.sql} {runSql} busy={s.busy} openedPath={s.openedPath} sqlError={s.sqlError} errorLine={s.errorLine} sqlContext={s.sqlContext} sqlResult={s.sqlResult} bind:grid={s.grid} bind:cell={s.cell} nullText={s.nullText}
          showStatus={s.showStatus} showError={s.showError}
        />
      {:else if s.tab === 'terms'}
        <TermsTab
          t={s.t} fmt={s.fmt} bind:termsText={s.termsText} {termsKeydown} inputLines={s.inputLines} sameWidth={s.sameWidth} {clearTerms} termsResult={s.termsResult} {runTerms} canRunTerms={s.canRunTerms} {termsKey}
          {termsValues} termsTable={s.termsTable} {openTermsTable} termsPage={s.termsPage} bind:grid={s.grid} bind:cell={s.cell} nullText={s.nullText} showStatus={s.showStatus} showError={s.showError} {termsExtra}
          openPrefs={s.openPrefs} openMenu={s.openMenu} {toggleMenu} {canExport} {commands} {run} bind:subPath={s.subPath} {copyTermHits} {startExport} {copyNotFound}
        />
      {:else if !s.selectedTable}
        <p class="empty">{s.t('data.noTable')}</p>
      {:else if s.tab === 'schema'}
        <SchemaTab t={s.t} selectedTable={s.selectedTable} columns={s.columns} schemaColumns={s.schemaColumns} schemaRows={s.schemaRows} bind:grid={s.grid} bind:cell={s.cell} nullText={s.nullText} showStatus={s.showStatus} showError={s.showError} />
      {:else}
        <DataTab
          t={s.t} fmt={s.fmt} search={s.search} {onSearch} scope={s.scope} {setScope} limit={s.limit} {setLimit} {openColumns} everywhere={s.everywhere} showOnly={s.showOnly} found={s.found} {openFound}
          filters={s.filters} {setFilters} bind:grid={s.grid} bind:cell={s.cell} selectedTable={s.selectedTable} shownColumns={s.shownColumns} shownRows={s.shownRows} nullText={s.nullText} showStatus={s.showStatus} showError={s.showError}
          {gridActions} columns={s.columns} hidden={s.hidden} markedRows={s.markedRows} {toggleMark} {dataExtra} dataSort={s.dataSort} {sortBy} rowCount={s.rowCount} rows={s.rows} range={s.range}
          matchCount={s.matchCount} offset={s.offset} busy={s.busy} {goPage} bind:onlyMarked={s.onlyMarked}
        />
      {/if}
    </main>
  </div>

  <StatusBar t={s.t} logOpen={s.logOpen} setLog={s.setLog} {copyLog} log={s.log} logText={s.logText} headline={s.headline} unread={s.unread} hidden={s.hidden} source={s.source} {openStatusMenu} />

  {#if s.contextMenu?.table}
    {@const text = s.t(s.favorites.has(s.contextMenu.table) ? 'fav.remove' : 'fav.add')}
    <div class="context" role="menu" aria-label={text} style="left: {s.contextMenu.x}px; top: {s.contextMenu.y}px" use:keepInside={false}>
      <button type="button" role="menuitem" use:focusNow onclick={() => setFavorite(s.contextMenu.table)}>{text}</button>
    </div>
  {:else if s.contextMenu}
    <div class="context" role="menu" aria-label={s.t('status.copy')} style="left: {s.contextMenu.x}px; top: {s.contextMenu.y}px" use:keepInside>
      <button type="button" role="menuitem" use:focusNow onclick={copyStatus}>{s.t('status.copy')}</button>
    </div>
  {/if}
</div>

<svelte:window onclick={() => ((s.openMenu = null), (s.contextMenu = null))} onkeydown={shortcut} />

<style>
  /* NIVEL BASICO: Cores em variaveis; o tema (Settings > Theme) troca o esquema da janela */
  :global(:root) {
    color-scheme: light dark;
    --bg: #f6f7f9;
    --surface: #ffffff;
    --border: #d5d9e0;
    --text: #1c2330;
    --muted: #5d6778;
    --accent: #1a5fb4;
    --accent-text: #ffffff;
    --row-alt: #f2f4f7;
    --row-hover: #e3edfb;
    --error-bg: #fde8e8;
    --error-text: #9b1c1c;
    --warn-bg: #fdf3d8;
    --warn-text: #7a4b00;
  }

  @media (prefers-color-scheme: dark) {
    :global(:root) {
      --bg: #1b1f24;
      --surface: #22272e;
      --border: #3a414b;
      --text: #e6e9ed;
      --muted: #9aa3ad;
      --accent: #5aa0f0;
      --accent-text: #0b1a2b;
      --row-alt: #262b32;
      --row-hover: #2c323a;
      --error-bg: #4a1f1f;
      --error-text: #ffc9c9;
      --warn-bg: #45381a;
      --warn-text: #ffe2a0;
    }
  }

  :global(html),
  :global(body),
  :global(#app) {
    height: 100%;
    margin: 0;
  }

  :global(body) {
    background: var(--bg);
    color: var(--text);
    /* 14px: o tamanho de letra das 4 versoes (o do Go/Wails) */
    font: 14px/1.4 'Segoe UI', system-ui, -apple-system, 'Roboto', sans-serif;
  }

  .app {
    display: flex;
    flex-direction: column;
    height: 100%;
    box-sizing: border-box;
    padding: 0 16px 6px;
    gap: 10px;
  }

  /* lateral e conteudo com 8 px em cima (mockup v8): o filtro e as abas em y=86 */
  .workspace {
    display: flex;
    flex: 1;
    min-height: 0;
    gap: 12px;
    padding-top: 8px;
  }

  /* menu Copiar da barra de status */
  .context {
    position: fixed;
    z-index: 30;
    display: flex;
    flex-direction: column;
    min-width: 140px;
    padding: 4px;
    background: var(--surface);
    border: 1px solid var(--border);
    border-radius: 4px;
    box-shadow: 0 6px 18px rgb(0 0 0 / 0.3);
  }

  .context button {
    background: none;
    border-color: transparent;
    color: var(--text);
    font-weight: 400;
    text-align: left;
  }

  .context button:hover,
  .context button:focus-visible {
    background: var(--row-hover);
  }

  main {
    display: flex;
    flex-direction: column;
    flex: 1;
    min-width: 0;
    gap: 8px;
  }

  /* abas da janela com 33 px (19 + 6 + 6 + a marca de 2 px) e a linha embaixo, como o mockup v8; as da janela
     Preferencias nao mudam */
  main > .tabs button {
    padding: 6px 12px;
  }

  .empty {
    margin: auto;
    color: var(--muted);
  }

</style>
