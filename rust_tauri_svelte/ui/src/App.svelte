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
  import { THEMES } from './menus.js';
  import { focusNow, keepInside, onKeys, tabKeys } from './keys.js';
  import { AppState } from './state.svelte.js';
  import { attachSettings } from './settings.svelte.js';
  import { attachDatabase } from './database.svelte.js';
  import { attachData } from './data.svelte.js';
  import { attachSearch } from './search.svelte.js';
  import { attachExporting } from './exporting.svelte.js';
  import { attachCommands } from './commands.svelte.js';
  import { attachDialogs } from './dialogs.svelte.js';
  import { tablesListWidth } from './grid.js';

  // o estado da tela (state.svelte.js) e os fluxos de cada modulo, que entram nele: s.<nome>
  const s = new AppState();
  attachSettings(s);
  attachDatabase(s);
  attachData(s);
  attachSearch(s);
  attachExporting(s);
  attachCommands(s);
  attachDialogs(s);

  $effect(() => {
    document.documentElement.lang = s.lang;
  });

  onMount(() => {
    const stored = THEMES.findIndex(([, value]) => value === s.loadSetting(s.THEME_KEY));
    if (stored > 0) s.setTheme(stored);
    const stops = [
      listen('open-progress', ({ payload }) => s.openProgress(payload)),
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
    invoke('display_warning').then(async (warning) => {
      if (!warning) return;
      s.x11 = warning;
      s.note('warning', { render: () => `${s.t('x11.title')}: ${s.x11Text}` });
      s.x11Dialog.showModal();
      await tick();
      // Copiar e OK com a mesma largura, a dos dois textos nos 3 idiomas (TA-D3)
      const copy = s.x11Dialog.querySelector('.command button');
      s.sameSize(s.x11Dialog.querySelector('.actions'), [['common.ok']], copy ? [[copy, ['x11.copy']]] : []);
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
</script>

<div class="app">
  <TopBar t={s.t} openMenu={s.openMenu} toggleMenu={s.toggleMenu} commands={s.commands} run={s.run} bind:subPath={s.subPath} bind:dbPath={s.dbPath} openDatabase={s.openDatabase} browse={s.browse} busy={s.busy} openedPath={s.openedPath} bind:sameWidth={s.sameWidth} bind:pairWidth={s.pairWidth} />

  <Dialogs
    t={s.t} bind:aboutDialog={s.aboutDialog} aboutInfo={s.aboutInfo} aboutLines={s.aboutLines} openLink={s.openLink} bind:x11Dialog={s.x11Dialog} x11={s.x11} x11Missing={s.x11Missing} copyText={s.copyText} bind:askDialog={s.askDialog} question={s.question}
    reply={s.reply} bind:prefsDialog={s.prefsDialog} bind:prefs={s.prefs} prefsKey={s.prefsKey} savePrefs={s.savePrefs} pairWidth={s.pairWidth} bind:columnsDialog={s.columnsDialog} bind:columnSearch={s.columnSearch} columns={s.dlgColumns}
    selectedTable={s.dlgTable} listedColumns={s.listedColumns} hidden={s.dlgHidden} setHidden={(v) => s.setHiddenIn(s.colsGrid, v)} shownColumns={s.dlgShown} bind:progressDialog={s.progressDialog} progress={s.progress} fmt={s.fmt} bind:howDialog={s.howDialog} tables={s.tables}
  />

  <div class="workspace">
    <Sidebar
      t={s.t} fmt={s.fmt} navWidth={s.navWidth} startNavResize={s.startNavResize} tables={s.tables} bind:tableText={s.tableText} onTableFilter={s.onTableFilter} visibleTables={s.visibleTables} selectedTable={s.selectedTable} tableKey={s.tableKey}
      openTable={s.openTable} openStatusMenu={s.openStatusMenu} favorites={s.favorites} tableRows={s.tableRows}
    />

    <main aria-busy={s.busy}>
      {#if !s.openedPath}
        <p class="empty">{s.t('status.noDatabase')}</p>
      {:else}
      <div class="tabs" role="tablist" aria-label={s.t('tabs.view')} use:onKeys={tabKeys}>
        {#each s.TABS as [id, key]}
          <button type="button" role="tab" aria-selected={s.tab === id} class:active={s.tab === id} onclick={() => (s.tab = id)}>{s.t(key)}</button>
        {/each}
      </div>

      {#if s.tab === 'sql'}
        <SqlTab
          t={s.t} fmt={s.fmt} bind:sql={s.sql} runSql={s.runSql} busy={s.busy} openedPath={s.openedPath} sqlError={s.sqlError} errorLine={s.errorLine} sqlContext={s.sqlContext} sqlResult={s.sqlResult} bind:grid={s.grid} bind:cell={s.cell} nullText={s.nullText} hiding={s.hiding('sql')}
          showStatus={s.showStatus} showError={s.showError} sameWidth={s.sameWidth} openMenu={s.openMenu} toggleMenu={s.toggleMenu} commands={s.commands} run={s.run} bind:subPath={s.subPath}
        />
      {:else if s.tab === 'terms'}
        <TermsTab
          t={s.t} fmt={s.fmt} bind:termsText={s.termsText} termsKeydown={s.termsKeydown} inputLines={s.inputLines} bind:match={s.match} termsScope={s.termsScope} sameWidth={s.sameWidth} clearTerms={s.clearTerms} termsResult={s.termsResult} runTerms={s.runTerms} canRunTerms={s.canRunTerms} termsKey={s.termsKey}
          termsValues={s.termsValues} termsTable={s.termsTable} openTermsTable={s.openTermsTable} termsPage={s.termsPage} termsWaiting={s.termsWaiting} bind:grid={s.grid} bind:cell={s.cell} nullText={s.nullText} showStatus={s.showStatus} showError={s.showError} termsExtra={s.termsExtra} hiding={s.hiding('terms')}
          openPrefs={s.openPrefs} openMenu={s.openMenu} toggleMenu={s.toggleMenu} canExport={s.canExport} commands={s.commands} run={s.run} bind:subPath={s.subPath} copyTermHits={s.copyTermHits} startExport={s.startExport} copyNotFound={s.copyNotFound} showHow={s.showHow}
          hasSteps={s.termsSteps.length > 0} steps={s.shownSteps} target={s.termsTarget} setTarget={s.setTermsTarget} canBack={s.canBackTerms} back={s.backTerms} takeStep={s.takeStep} marked={s.termsMarked} toggleMark={s.toggleTermsMark} onlyMarked={s.termsOnlyMarked} setOnlyMarked={s.setTermsOnlyMarked} unmarkAll={s.unmarkTerms}
        />
      {:else if !s.selectedTable}
        <p class="empty">{s.t('data.noTable')}</p>
      {:else if s.tab === 'schema'}
        <SchemaTab t={s.t} selectedTable={s.selectedTable} shown={s.gridOf('schema')} schemaColumns={s.schemaColumns} schemaRows={s.schemaRows} bind:grid={s.grid} bind:cell={s.cell} nullText={s.nullText} showStatus={s.showStatus} showError={s.showError} hiding={s.hiding('schema')} />
      {:else}
        <DataTab
          t={s.t} fmt={s.fmt} search={s.search} onSearch={s.onSearch} scope={s.scope} setScope={s.setScope} limit={s.limit} setLimit={s.setLimit} openColumns={s.openColumns} everywhere={s.everywhere} showOnly={s.showOnly} found={s.found} openFound={s.openFound}
          filters={s.filters} setFilters={s.setFilters} bind:grid={s.grid} bind:cell={s.cell} selectedTable={s.selectedTable} shownColumns={s.shownColumns} shownRows={s.shownRows} nullText={s.nullText} showStatus={s.showStatus} showError={s.showError}
          gridActions={s.gridActions} columns={s.columns} hidden={s.hidden} markedRows={s.markedRows} toggleMark={s.toggleMark} dataExtra={s.dataExtra} dataSort={s.dataSort} sortBy={s.sortBy} rowCount={s.rowCount} rows={s.rows} range={s.range}
          matchCount={s.matchCount} offset={s.offset} shownOffset={s.shownOffset} busy={s.busy} goPage={s.goPage} bind:onlyMarked={s.onlyMarked} waiting={s.waiting} columnsOf={s.columnsOf} backTo={s.backTo} backToList={s.backToList}
        />
      {/if}
      {/if}
    </main>
  </div>

  <StatusBar t={s.t} logOpen={s.logOpen} setLog={s.setLog} copyLog={s.copyLog} clearLog={s.clearLog} log={s.log} logText={s.logText} headline={s.headline} unread={s.unread} hidden={s.hiddenIn(s.tab)} source={s.source} converted={s.readConverted} openStatusMenu={s.openStatusMenu} opening={s.opening} openWork={s.openWork} cancelOpen={s.cancelOpen} waiting={s.waiting || s.termsWaiting} busy={s.busy} />

  {#if s.contextMenu?.table}
    {@const text = s.t(s.favorites.has(s.contextMenu.table) ? 'fav.remove' : 'fav.add')}
    <div class="context" role="menu" aria-label={text} style="left: {s.contextMenu.x}px; top: {s.contextMenu.y}px" use:keepInside={{ shift: 4 }}>
      <button type="button" role="menuitem" use:focusNow onclick={() => s.setFavorite(s.contextMenu.table)}>{text}</button>
    </div>
  {:else if s.contextMenu}
    <div class="context" role="menu" aria-label={s.t('status.copy')} style="left: {s.contextMenu.x}px; top: {s.contextMenu.y}px" use:keepInside={{ above: true }}>
      <button type="button" role="menuitem" use:focusNow onclick={s.copyStatus}>{s.t('status.copy')}</button>
    </div>
  {/if}
</div>

<!-- janela redimensionada: a lista de tabelas volta para dentro de TABLES_LIST_MIN..TABLES_LIST_MAX (grid.js) -->
<svelte:window onclick={() => ((s.openMenu = null), (s.contextMenu = null))} onkeydown={s.shortcut} onfocusin={s.keepFocus} onresize={() => (s.navWidth = tablesListWidth(s.navWidth, innerWidth))} />

<style>
  /* NIVEL BASICO: Cores em variaveis; o tema (Settings > Theme) troca o esquema da janela. --accent: destaque cheio
     (selecao, botao em destaque); --mark: traco fino (foco, sublinhado, marca); --list/--row-alt/--line: listas e grades */
  :global(:root) {
    color-scheme: light dark;
    --font-size: 14px; --font-size-tab: 15px; --font-size-small: 13px; /* texto, aba (peso normal), numero da linha: dono 10/12 */
    --tight: 4px; /* vao minimo (dono 10/12): grade -> linha de baixo -> caixa da barra; no texto da linha, metade em cima e embaixo */
    --bg: #f6f7f9;
    --surface: #ffffff;
    --border: #d5d9e0; --control-border: #8690a0; /* control: botoes e caixas, contraste 3 (WCAG) nos 2 fundos (dono 10/12) */
    --text: #1c2330;
    --muted: #5d6778;
    --hint: #b4b9c1; /* dono 17/12: a dica da caixa vazia e a ajuda da Pesquisa Avancada, bem mais apagadas */
    --accent: #1a5fb4;
    --accent-text: #ffffff;
    --mark: #1a5fb4;
    --line: #d8dce2;
    --list: #ffffff;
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
      --border: #3a414b; --control-border: #677080;
      --text: #e6e9ed;
      --muted: #9aa3ad;
      --hint: #646c76;
      --accent: #2f5d8f;
      --accent-text: #e6e9ed;
      --mark: #5aa0f0;
      --line: #2c323a;
      --list: #1b1f24;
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
    font: var(--font-size)/1.4 'Segoe UI', system-ui, -apple-system, 'Roboto', sans-serif;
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
    gap: 8px; /* 1.5.3: 16 px da lista ao conteudo (2 x 8, com o pegador de 6 px e margem -3), como Go, Python e Zig */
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
    background: var(--row-hover); outline: none; /* como os menus da barra: so o fundo */
  }

  main {
    display: flex;
    flex-direction: column;
    flex: 1;
    min-width: 0;
    gap: 8px; margin-top: calc(var(--tight) - 8px); /* dono 10/12: as abas a --tight da barra de cima (a lateral fica nos 8 px) */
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
