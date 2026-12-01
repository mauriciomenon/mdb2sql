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
  import { LANGS, translator } from './i18n.js';
  import { THEMES } from './menus.js';
  import { AppState } from './state.svelte.js';
  import { attachSettings } from './settings.svelte.js';
  import { attachDatabase } from './database.svelte.js';
  import { attachData } from './data.svelte.js';
  import { attachSearch } from './search.svelte.js';
  import { attachExporting } from './exporting.svelte.js';
  import { attachCommands } from './commands.svelte.js';

  // o estado da tela (state.svelte.js) e os fluxos de cada modulo, que entram nele: s.<nome>
  const s = new AppState();
  attachSettings(s);
  attachDatabase(s);
  attachData(s);
  attachSearch(s);
  attachExporting(s);
  attachCommands(s);

  $effect(() => {
    document.documentElement.lang = s.lang;
  });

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

  // menu perto da borda: puxa para dentro da janela. above: abre acima do ponto (barra de status, embaixo); senao abaixo
  // dele (lista de tabelas: o menu nao cobre a tabela clicada)
  const keepInside = (node, above = true) => {
    const box = node.getBoundingClientRect();
    node.style.left = `${Math.max(4, Math.min(box.left, innerWidth - box.width - 4))}px`;
    node.style.top = `${Math.max(4, Math.min(above ? box.top - box.height : box.top + 4, innerHeight - box.height - 4))}px`;
  };
  const focusNow = (node) => node.focus();

  // as funcoes que ficam aqui tambem vao para s: os modulos e o estado chamam s.<nome>
  Object.assign(s, { sameSize, ask, openColumns, reply, showAbout, openLink, keepInside, focusNow });
</script>

<div class="app">
  <TopBar t={s.t} openMenu={s.openMenu} toggleMenu={s.toggleMenu} commands={s.commands} run={s.run} bind:subPath={s.subPath} bind:dbPath={s.dbPath} openDatabase={s.openDatabase} browse={s.browse} busy={s.busy} openedPath={s.openedPath} bind:sameWidth={s.sameWidth} bind:pairWidth={s.pairWidth} />

  <Dialogs
    t={s.t} bind:aboutDialog={s.aboutDialog} aboutInfo={s.aboutInfo} aboutLines={s.aboutLines} {openLink} bind:x11Dialog={s.x11Dialog} x11={s.x11} x11Missing={s.x11Missing} copyText={s.copyText} bind:askDialog={s.askDialog} question={s.question}
    {reply} bind:prefsDialog={s.prefsDialog} bind:prefs={s.prefs} prefsKey={s.prefsKey} savePrefs={s.savePrefs} pairWidth={s.pairWidth} bind:columnsDialog={s.columnsDialog} bind:columnSearch={s.columnSearch} columns={s.columns}
    selectedTable={s.selectedTable} listedColumns={s.listedColumns} bind:hidden={s.hidden} shownColumns={s.shownColumns} bind:progressDialog={s.progressDialog} progress={s.progress}
  />

  <div class="workspace">
    <Sidebar
      t={s.t} fmt={s.fmt} navWidth={s.navWidth} startNavResize={s.startNavResize} tables={s.tables} bind:tableText={s.tableText} onTableFilter={s.onTableFilter} visibleTables={s.visibleTables} selectedTable={s.selectedTable} tableKey={s.tableKey}
      openTable={s.openTable} openStatusMenu={s.openStatusMenu} favorites={s.favorites} tableRows={s.tableRows}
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
          openPrefs={s.openPrefs} openMenu={s.openMenu} toggleMenu={s.toggleMenu} canExport={s.canExport} commands={s.commands} run={s.run} bind:subPath={s.subPath} copyTermHits={s.copyTermHits} startExport={s.startExport} copyNotFound={s.copyNotFound}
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

  <StatusBar t={s.t} logOpen={s.logOpen} setLog={s.setLog} copyLog={s.copyLog} log={s.log} logText={s.logText} headline={s.headline} unread={s.unread} hidden={s.hidden} source={s.source} openStatusMenu={s.openStatusMenu} />

  {#if s.contextMenu?.table}
    {@const text = s.t(s.favorites.has(s.contextMenu.table) ? 'fav.remove' : 'fav.add')}
    <div class="context" role="menu" aria-label={text} style="left: {s.contextMenu.x}px; top: {s.contextMenu.y}px" use:keepInside={false}>
      <button type="button" role="menuitem" use:focusNow onclick={() => s.setFavorite(s.contextMenu.table)}>{text}</button>
    </div>
  {:else if s.contextMenu}
    <div class="context" role="menu" aria-label={s.t('status.copy')} style="left: {s.contextMenu.x}px; top: {s.contextMenu.y}px" use:keepInside>
      <button type="button" role="menuitem" use:focusNow onclick={s.copyStatus}>{s.t('status.copy')}</button>
    </div>
  {/if}
</div>

<svelte:window onclick={() => ((s.openMenu = null), (s.contextMenu = null))} onkeydown={s.shortcut} />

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
