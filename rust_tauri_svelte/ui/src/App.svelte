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
  import { clipText, toggleFavorite } from './grid.js';
  import { LANGS, translator } from './i18n.js';
  import { EXPORT_MENU, LIMITS, MATCHES, SCOPES, THEMES } from './menus.js';
  import { AppState } from './state.svelte.js';
  import { attachSettings } from './settings.svelte.js';
  import { attachDatabase } from './database.svelte.js';
  import { attachData } from './data.svelte.js';
  import { attachSearch } from './search.svelte.js';
  import { attachExporting } from './exporting.svelte.js';

  // o estado da tela (state.svelte.js) e os fluxos de cada modulo, que entram nele: s.<nome>
  const s = new AppState();
  attachSettings(s);
  attachDatabase(s);
  attachData(s);
  attachSearch(s);
  attachExporting(s);

  $effect(() => {
    document.documentElement.lang = s.lang;
  });

  // NIVEL BASICO: O que cada item dos menus faz (run), quando fica desabilitado (off) e marcado (on; radio = um de um
  // grupo). Os atalhos passam por aqui: valem quando o item do menu vale
  let commands = $derived.by(() => {
    const open = !!s.openedPath;
    const onCell = !!s.grid && !!s.cell;
    const onData = s.tab === 'data' && onCell && !!s.selectedTable;
    const list = {
      open: { run: s.browse, off: s.busy },
      openPath: { run: () => s.openDatabase(), off: s.busy || !s.dbPath.trim() },
      reopen: { run: s.reload, off: s.busy },
      save: { run: () => s.save(false), off: s.busy || !open },
      saveAs: { run: () => s.save(true), off: s.busy || !open },
      export: { off: s.busy || !open },
      close: { run: s.closeDatabase, off: s.busy || !open },
      exit: { run: s.quit },
      copyValue: { run: () => s.grid.copy('value'), off: !onCell },
      copyRow: { run: () => s.grid.copy('row'), off: !onCell },
      copyRowHeader: { run: () => s.grid.copy('row-header'), off: !onCell },
      copyLog: { run: copyLog, off: !s.log.length },
      find: { run: focusSearch, off: !s.selectedTable },
      filterValue: { run: () => s.gridActions.filter(s.cell.col, s.cell.row[s.cell.col]), off: !onData },
      clearFilters: { run: () => s.setFilters([]), off: !s.filters.length },
      mark: { run: () => s.toggleMark(s.cell.row), off: !onData },
      unmarkAll: { run: s.unmarkAll, off: !s.markedRows.length },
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
      runSql: { run: () => ((s.tab = 'sql'), s.runSql()), off: s.busy || !open || !s.sql.trim() },
      runTerms: { run: () => ((s.tab = 'terms'), s.runTerms()), off: !s.canRunTerms },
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
    for (const n of LIMITS) radio(`limit.${n}`, () => s.setLimit(n), s.limit === n);
    // Exibir > Pesquisar em: o escopo da aba na tela (Termos tem o seu)
    for (const [id] of SCOPES) {
      radio(`scope.${id}`, () => (s.tab === 'terms' ? (s.termsScope = id) : s.setScope(id)), (s.tab === 'terms' ? s.termsScope : s.scope) === id);
      radio(`defaultScope.${id}`, () => s.setDefaultScope(id), s.defaultScope === id);
    }
    THEMES.forEach((_, i) => radio(`theme.${i}`, () => s.setTheme(i), s.themeIndex === i));
    for (const [code] of LANGS) radio(`lang.${code}`, () => s.setLang(code), s.lang === code);
    for (const [id] of MATCHES) radio(`match.${id}`, () => s.setDefaultMatch(id), s.defaultMatch === id);
    // Exportar: "export.<o que>" (com submenu de formatos) ou "export.<o que>.<formato>"
    for (const [id, , formats] of EXPORT_MENU) {
      const [, kind, format] = id.split('.');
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
      listen('close-requested', s.quit),
      // arquivo arrastado para a janela: abre (o primeiro, se vierem varios); nada com dialogo aberto ou trabalho em curso
      getCurrentWebview().onDragDropEvent(({ payload }) => {
        if (payload.type !== 'drop' || !payload.paths?.length || s.busy || document.querySelector('dialog[open]')) return;
        s.openDatabase(null, payload.paths[0]);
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
        s.openDatabase();
      }
    });
    return () => stops.forEach((stop) => stop.then((unlisten) => unlisten()));
  });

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
      if (e.ctrlKey && key === 'q' && s.progress) s.quit();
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
  Object.assign(s, { run, toggleMenu, sameSize, ask, openColumns, reply, showAbout, openLink, copyText, openStatusMenu, setFavorite, copyStatus, copyLog, shortcut, focusSearch, focusSql, focusTerms, focusTables, keepInside, focusNow });
</script>

<div class="app">
  <TopBar t={s.t} openMenu={s.openMenu} {toggleMenu} {commands} {run} bind:subPath={s.subPath} bind:dbPath={s.dbPath} openDatabase={s.openDatabase} browse={s.browse} busy={s.busy} openedPath={s.openedPath} bind:sameWidth={s.sameWidth} bind:pairWidth={s.pairWidth} />

  <Dialogs
    t={s.t} bind:aboutDialog={s.aboutDialog} aboutInfo={s.aboutInfo} aboutLines={s.aboutLines} {openLink} bind:x11Dialog={s.x11Dialog} x11={s.x11} x11Missing={s.x11Missing} {copyText} bind:askDialog={s.askDialog} question={s.question}
    {reply} bind:prefsDialog={s.prefsDialog} bind:prefs={s.prefs} prefsKey={s.prefsKey} savePrefs={s.savePrefs} pairWidth={s.pairWidth} bind:columnsDialog={s.columnsDialog} bind:columnSearch={s.columnSearch} columns={s.columns}
    selectedTable={s.selectedTable} listedColumns={s.listedColumns} bind:hidden={s.hidden} shownColumns={s.shownColumns} bind:progressDialog={s.progressDialog} progress={s.progress}
  />

  <div class="workspace">
    <Sidebar
      t={s.t} fmt={s.fmt} navWidth={s.navWidth} startNavResize={s.startNavResize} tables={s.tables} bind:tableText={s.tableText} onTableFilter={s.onTableFilter} visibleTables={s.visibleTables} selectedTable={s.selectedTable} tableKey={s.tableKey}
      openTable={s.openTable} {openStatusMenu} favorites={s.favorites} tableRows={s.tableRows}
    />

    <main aria-busy={s.busy}>
      <div class="tabs" role="tablist" aria-label={s.t('tabs.view')}>
        {#each s.TABS as [id, key]}
          <button type="button" role="tab" aria-selected={s.tab === id} class:active={s.tab === id} onclick={() => (s.tab = id)}>{s.t(key)}</button>
        {/each}
      </div>

      {#if s.tab === 'sql'}
        <SqlTab
          t={s.t} fmt={s.fmt} bind:sql={s.sql} runSql={s.runSql} busy={s.busy} openedPath={s.openedPath} sqlError={s.sqlError} errorLine={s.errorLine} sqlContext={s.sqlContext} sqlResult={s.sqlResult} bind:grid={s.grid} bind:cell={s.cell} nullText={s.nullText}
          showStatus={s.showStatus} showError={s.showError}
        />
      {:else if s.tab === 'terms'}
        <TermsTab
          t={s.t} fmt={s.fmt} bind:termsText={s.termsText} termsKeydown={s.termsKeydown} inputLines={s.inputLines} sameWidth={s.sameWidth} clearTerms={s.clearTerms} termsResult={s.termsResult} runTerms={s.runTerms} canRunTerms={s.canRunTerms} termsKey={s.termsKey}
          termsValues={s.termsValues} termsTable={s.termsTable} openTermsTable={s.openTermsTable} termsPage={s.termsPage} bind:grid={s.grid} bind:cell={s.cell} nullText={s.nullText} showStatus={s.showStatus} showError={s.showError} termsExtra={s.termsExtra}
          openPrefs={s.openPrefs} openMenu={s.openMenu} {toggleMenu} canExport={s.canExport} {commands} {run} bind:subPath={s.subPath} copyTermHits={s.copyTermHits} startExport={s.startExport} copyNotFound={s.copyNotFound}
        />
      {:else if !s.selectedTable}
        <p class="empty">{s.t('data.noTable')}</p>
      {:else if s.tab === 'schema'}
        <SchemaTab t={s.t} selectedTable={s.selectedTable} columns={s.columns} schemaColumns={s.schemaColumns} schemaRows={s.schemaRows} bind:grid={s.grid} bind:cell={s.cell} nullText={s.nullText} showStatus={s.showStatus} showError={s.showError} />
      {:else}
        <DataTab
          t={s.t} fmt={s.fmt} search={s.search} onSearch={s.onSearch} scope={s.scope} setScope={s.setScope} limit={s.limit} setLimit={s.setLimit} {openColumns} everywhere={s.everywhere} showOnly={s.showOnly} found={s.found} openFound={s.openFound}
          filters={s.filters} setFilters={s.setFilters} bind:grid={s.grid} bind:cell={s.cell} selectedTable={s.selectedTable} shownColumns={s.shownColumns} shownRows={s.shownRows} nullText={s.nullText} showStatus={s.showStatus} showError={s.showError}
          gridActions={s.gridActions} columns={s.columns} hidden={s.hidden} markedRows={s.markedRows} toggleMark={s.toggleMark} dataExtra={s.dataExtra} dataSort={s.dataSort} sortBy={s.sortBy} rowCount={s.rowCount} rows={s.rows} range={s.range}
          matchCount={s.matchCount} offset={s.offset} busy={s.busy} goPage={s.goPage} bind:onlyMarked={s.onlyMarked}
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
