<script>
  // NIVEL BASICO: Aba SQL: o editor, o Executar com o erro ou o resumo na mesma linha e a grade do resultado. O SQL, o
  // resultado e o erro sao estado do App (sql ligado ao editor; grid e cell: a grade na tela, para o menu Editar)
  import Grid from './Grid.svelte';
  import Menu from './Menu.svelte';
  import { SQL_TEMPLATES, statusLine } from './grid.js';

  let {
    t, fmt, sql = $bindable(), runSql, busy, openedPath, sqlError, errorLine, sqlContext, sqlResult, grid = $bindable(),
    cell = $bindable(), nullText, showStatus, showError, sameWidth, openMenu, toggleMenu, commands, run, subPath = $bindable(),
  } = $props();
  const TEMPLATES = SQL_TEMPLATES.map(([key]) => [key, key]); // itens do menu do Modelos...: o id e o rotulo sao a chave
  const SQL_HINT = 'SELECT * FROM ...'; // dica do editor vazio (a mesma nas 4 versoes, SQL nao se traduz)
</script>

        <div class="sql">
          <textarea
            bind:value={sql}
            aria-label={t('sql.label')}
            spellcheck="false"
            placeholder={SQL_HINT}
            onkeydown={(e) => e.ctrlKey && e.key === 'Enter' && (e.preventDefault(), run('runSql'))}
          ></textarea>
          <div class="table-bar">
            <!-- Modelos... (1.5.0): o menu poe um modelo na caixa, nunca executa; a esquerda do Executar, da mesma largura -->
            <div class="menu-root">
              <button type="button" class="secondary" style:width={sameWidth} aria-haspopup="menu" aria-expanded={openMenu === 'sqlTemplates'} onclick={(e) => toggleMenu(e, 'sqlTemplates')}>{t('sql.templates')}</button>
              {#if openMenu === 'sqlTemplates'}
                <Menu items={TEMPLATES} label={t('sql.templates')} {commands} {run} {t} bind:subPath />
              {/if}
            </div>
            <button type="button" title={t('sql.runTip')} style:width={sameWidth} onclick={runSql} disabled={busy || !openedPath || !sql.trim()} class="secondary">{t('sql.run')}</button>
            {#if sqlError}
              <span class="sql-error">{statusLine(errorLine(sqlError, sqlContext(sqlError)))}</span>
            {:else if sqlResult}
              <span>{t('sql.summary', { rows: fmt(sqlResult.rows.length) + (sqlResult.truncated ? '+' : ''), columns: sqlResult.columns.length })}</span>
            {/if}
          </div>
        </div>
        {#if sqlResult?.columns.length}
          <Grid bind:this={grid} bind:selected={cell} table={sqlResult} columns={sqlResult.columns} rows={sqlResult.rows} label={t('sql.result')} emptyText={t('sql.noRows')} {t} {nullText} onstatus={showStatus} onerror={showError} />
        {:else}
          <!-- 1.5.3: antes de executar, a moldura vazia da grade, como Python e Go (e a Pesquisa Avancada) -->
          <div class="grid-frame" aria-hidden="true"></div>
        {/if}

<style>
  /* erro do SQL: texto do motor, pode ser longo; quebra a linha em vez de passar da janela */
  .table-bar > .sql-error {
    min-width: 0;
    white-space: normal;
    overflow-wrap: anywhere;
  }

  /* Modelos... e Executar a 8 px um do outro, como os botoes das outras barras (o gap da .table-bar e 12 px) */
  .table-bar > .menu-root {
    margin-right: -4px;
  }

  .sql {
    display: flex;
    flex-direction: column;
    gap: 8px;
  }

  /* o resultado do lado do Executar na cor do texto, como as outras 3 (a .table-bar e apagada) */
  .table-bar > span:not(.sql-error) {
    color: var(--text);
  }

  /* a grade vazia (sem resultado): a moldura da grade (Grid.svelte .grid), como na Pesquisa Avancada */
  .grid-frame {
    flex: 1;
    background: var(--list);
    border: 1px solid var(--border);
    border-radius: 4px;
  }

  .sql textarea {
    min-height: 90px;
    resize: vertical;
    font-family: inherit;
    font-size: inherit;
  }
</style>
