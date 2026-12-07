<script>
  // NIVEL BASICO: Aba Dados: a linha da busca (escopo, Linhas, Colunas...), os filtros por valor, a grade (ou as tabelas
  // achadas em Todas as tabelas) e a linha de baixo com as paginas e "So as marcadas". Tudo estado e acao do App
  import Grid from './Grid.svelte';
  import { filterLabel } from './grid.js';
  import { LIMITS, SCOPES } from './menus.js';

  let {
    t, fmt, search, onSearch, scope, setScope, limit, setLimit, openColumns, everywhere, showOnly, found, openFound,
    filters, setFilters, grid = $bindable(), cell = $bindable(), selectedTable, shownColumns, shownRows, nullText,
    showStatus, showError, gridActions, columns, hidden, markedRows, toggleMark, dataExtra, dataSort, sortBy, rowCount,
    rows, range, matchCount, offset, busy, goPage, onlyMarked = $bindable(),
  } = $props();
</script>

      <!-- Linhas [100]: na linha da busca da aba Dados (a aba SQL, como no Python, usa o mesmo limite sem mostrar o seletor) -->
      {#snippet rowLimit()}
        <label for="row-limit">{t('limit.label')}</label>
        <select id="row-limit" value={limit} onchange={(e) => setLimit(Number(e.currentTarget.value))}>
          {#each LIMITS as option}
            <option value={option}>{option}</option>
          {/each}
        </select>
      {/snippet}

      <!-- seletor de duas opcoes colado numa caixa so (escopo da pesquisa, comparacao dos termos) -->
      {#snippet choice(options, value, pick, label, tip)}
        <div class="scope" role="radiogroup" aria-label={label} title={tip}>
          {#each options as [id, key]}
            <button type="button" role="radio" aria-checked={value === id} class:active={value === id} onclick={() => pick(id)}>{t(key)}</button>
          {/each}
        </div>
      {/snippet}

        <!-- aba Dados igual nas 4 versoes (padrao item 24): (a) busca | Esta tabela | Todas as tabelas | Linhas | Colunas...
             numa linha (estreita, quebra como o Go); (b) filtros por valor, so quando houver; (c) a grade (ou as tabelas
             achadas), com as linhas marcadas sempre no topo; (d) a contagem embaixo e, com marcas, "So as marcadas" -->
        <div class="table-bar data-bar">
          <input
            class="search"
            type="search"
            value={search}
            oninput={onSearch}
            onkeydown={(e) => e.key === 'Enter' && !e.ctrlKey && !e.metaKey && onSearch(e)}
            aria-label={t('search.label')}
            placeholder={t('search.placeholder')}
          />
          <!-- escopo da pesquisa: controle segmentado de duas opcoes (o padrao vem de Settings) -->
          {@render choice(SCOPES, scope, setScope, t('scope.label'))}
          <span class="limit">{@render rowLimit()}</span>
          <button type="button" class="secondary columns-button" title={t('columns.tip')} onclick={openColumns}>{t('columns.button')}</button>
        </div>
        {#if everywhere && !showOnly}
          <!-- Todas as tabelas: as tabelas com linhas achadas; escolher uma abre ela com a mesma pesquisa -->
          <div class="found" role="group" aria-label={t('found.list')}>
            {#if found?.tables}
              {#each found.tables as f (f.table)}
                <button type="button" onclick={() => openFound(f.table)}>{t('found.item', { table: f.table, count: fmt(f.count) })}</button>
              {:else}
                <p>{t('data.noMatch')}</p>
              {/each}
            {/if}
          </div>
        {:else}
        {#if filters.length}
          <div class="filters" role="group" aria-label={t('filters.label')}>
            <span>{t('filters.prefix')}</span>
            {#each filters as f (f.column)}
              <span class="chip">
                {filterLabel(f)}
                <button
                  type="button"
                  aria-label={t('filters.remove', { filter: filterLabel(f) })}
                  title={t('filters.removeTip')}
                  onclick={() => setFilters(filters.filter((other) => other !== f))}>×</button
                >
              </span>
            {/each}
            <button type="button" class="secondary" onclick={() => setFilters([])}>{t('filters.clear')}</button>
          </div>
        {/if}
        <!-- table: larguras arrastadas a mao valem ate trocar de tabela (a grade e a mesma, so atualiza) -->
        <Grid
          table={selectedTable}
          first={showOnly ? 1 : offset + 1}
          bind:this={grid}
          bind:selected={cell}
          columns={shownColumns}
          rows={shownColumns.length ? shownRows : []}
          label={t('data.rows', { table: selectedTable })}
          emptyText={t(!shownColumns.length ? 'data.allHidden' : filters.length || search.trim() ? 'data.noMatch' : 'data.empty')}
          {t}
          {nullText}
          onstatus={showStatus}
          onerror={showError}
          actions={{ ...gridActions, all: columns, hidden, filtered: filters.length > 0 }}
          marks={{ has: (row) => markedRows.includes(row), toggle: toggleMark }}
          extra={dataExtra}
          sort={dataSort}
          onsort={sortBy}
        />
        {/if}
        <!-- (d) "{tabela}: linhas 1 a 100 de 36.804" (com busca ou filtro, "de N encontradas"; pagina vazia: "mostrando 0
             de Y") e ", N marcadas", com as paginas ◀ ▶; em Todas as tabelas, o resumo. A direita, so com marcas, a caixa
             "So as marcadas" (= Exibir > So as linhas marcadas) -->
        <p class="table-info">
          <span>
            {#if showOnly}
              {t('data.showing', { table: selectedTable, shown: fmt(markedRows.length), total: fmt(rowCount) })}
            {:else if everywhere}
              {!found ? t('found.searching') : found.tables ? t('found.summary', { count: fmt(found.tables.length) }) : ''}
            {:else if search.trim() || filters.length}
              {rows.length
                ? t('data.rangeMatches', { ...range, matching: fmt(matchCount) })
                : t('data.showingMatches', { table: selectedTable, shown: fmt(rows.length), matching: fmt(matchCount) })}
            {:else}
              {rows.length ? t('data.range', { ...range, total: fmt(rowCount) }) : t('data.showing', { table: selectedTable, shown: fmt(rows.length), total: fmt(rowCount) })}
            {/if}{markedRows.length ? t('marks.count', { count: fmt(markedRows.length) }) : ''}
            {#if !showOnly && !everywhere}
              <!-- paginas do tamanho de Linhas; desabilitadas na ponta -->
              <span class="pages">
                <button type="button" class="secondary" title={t('page.previous')} aria-label={t('page.previous')} disabled={busy || offset === 0} onclick={() => (grid.keepWidths(), goPage(-1))}>◀</button>
                <button type="button" class="secondary" title={t('page.next')} aria-label={t('page.next')} disabled={busy || offset + rows.length >= matchCount} onclick={() => (grid.keepWidths(), goPage(1))}>▶</button>
              </span>
            {/if}
          </span>
          {#if markedRows.length}
            <label class="only-marked"><input type="checkbox" checked={showOnly} onchange={(e) => (onlyMarked = e.currentTarget.checked)} />{t('marks.only')}</label>
          {/if}
        </p>

<style>
  /* Linhas [100]: rotulo e lista juntos */
  .limit {
    display: inline-flex;
    flex-shrink: 0;
    align-items: center;
    gap: 6px;
    color: var(--text); /* revisao 07/12: "Linhas" e o numero no texto normal, como nas outras 3 (era cinza e negrito) */
  }

  .limit label {
    color: inherit;
    font-weight: 400;
  }

  /* o select do Chromium ignora line-height (com 3 px ficava 1,4 px mais alto): 2,4 px em cima e embaixo da a altura
     dos botoes e campos da linha (27,6 px com a letra de 14 px; medido no exe) */
  .limit select {
    height: 29px;
    padding: 0 6px;
  }

  /* paginas ◀ ▶ logo depois da contagem, do tamanho dos botoes das linhas das abas */
  .pages {
    display: inline-flex;
    gap: 4px;
    margin-left: 10px;
    vertical-align: middle;
  }

  .pages button {
    padding: 4px 10px;
  }

  /* caixa discreta: no tamanho e na cor da contagem */
  .only-marked {
    display: inline-flex;
    flex-shrink: 0;
    align-items: center;
    gap: 6px;
    color: inherit;
    font-size: inherit;
    font-weight: 400;
  }

  .only-marked input {
    margin: 0;
  }

  .table-bar .columns-button {
    padding: 4px 10px;
    font-weight: 400;
  }

  /* escopo da pesquisa: dois botoes colados numa caixa so; o escolhido como a tabela escolhida na lista */
  .table-bar .scope {
    display: inline-flex;
    flex-shrink: 0;
    border: 1px solid var(--border);
    border-radius: 4px;
    overflow: hidden;
  }

  .scope button {
    padding: 4px 10px;
    border: none;
    border-radius: 0;
    background: var(--surface);
    color: var(--text);
    font-weight: 400;
  }

  .scope button + button {
    border-left: 1px solid var(--border);
  }

  .scope button.active {
    background: var(--accent);
    color: var(--accent-text);
  }

  /* a busca estica ate o fim da linha (sem largura maxima); com menos de 160 px vai para a linha de baixo (como o Go) */
  .table-bar .search {
    flex: 1 1 160px;
    min-width: 160px;
    padding: 3px 8px;
  }

  /* filtros ativos (clique direito > Filtrar por este valor), um chip por filtro */
  .filters {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 8px;
    color: var(--muted);
    font-size: inherit;
  }

  .chip {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    padding: 2px 4px 2px 10px;
    border: 1px solid var(--mark);
    border-radius: 999px;
    background: var(--row-hover);
    color: var(--text);
    font-family: inherit;
  }

  .chip button {
    padding: 0 6px;
    border: none;
    border-radius: 999px;
    background: none;
    color: var(--muted);
    line-height: 18px;
  }

  .chip button:hover {
    background: var(--accent);
    color: var(--accent-text);
  }

  .filters > button {
    padding: 2px 10px;
    font-weight: 400;
  }
</style>
