<script>
  // NIVEL BASICO: Aba Dados: a linha da busca (escopo, Linhas, Colunas), os filtros por valor, a grade (ou as tabelas
  // achadas em Todas as tabelas) e a linha de baixo com as paginas e "So as marcadas". Tudo estado e acao do App
  import Choice from './Choice.svelte';
  import Grid from './Grid.svelte';
  import { filterLabel } from './grid.js';
  import { FIT_ROWS, ROW_CHOICES, SCOPES } from './menus.js';

  let {
    t, fmt, search, onSearch, scope, setScope, limit, setLimit, openColumns, everywhere, showOnly, found, openFound,
    filters, setFilters, grid = $bindable(), cell = $bindable(), selectedTable, shownColumns, shownRows, nullText,
    showStatus, showError, gridActions, columns, hidden, markedRows, toggleMark, dataExtra, dataSort, sortBy, rowCount,
    rows, range, matchCount, offset, shownOffset, busy, goPage, onlyMarked = $bindable(), waiting, columnsOf, backTo, backToList,
  } = $props();
  // a linha de baixo (d): a espera, as marcadas, Todas as tabelas, a pagina; e ", N marcadas"
  const info = $derived(
    (waiting && !everywhere
      ? t('data.loading', { table: waiting })
      : showOnly
        ? t('data.showing', { table: selectedTable, shown: fmt(markedRows.length), total: fmt(rowCount) })
        : everywhere
          ? !found ? t('found.searching') : found.tables ? t('found.summary', { count: fmt(found.tables.length) }) : ''
          : search.trim() || filters.length
            ? rows.length
              ? t('data.rangeMatches', { ...range, matching: fmt(matchCount) })
              : t('data.showingMatches', { table: columnsOf, shown: fmt(rows.length), matching: fmt(matchCount) })
            : rows.length
              ? t('data.range', { ...range, total: fmt(rowCount) })
              : t('data.showing', { table: columnsOf, shown: fmt(rows.length), total: fmt(rowCount) })) +
      (markedRows.length && (everywhere || !waiting) ? t('marks.count', { count: fmt(markedRows.length) }) : ''),
  );
</script>

      <!-- Linhas [100]: na linha da busca da aba Dados (a aba SQL, como no Python, usa o mesmo limite sem mostrar o seletor) -->
      {#snippet rowLimit()}
        <label for="row-limit">{t('limit.label')}</label>
        <select id="row-limit" value={limit} onchange={(e) => setLimit(Number(e.currentTarget.value))}>
          {#each ROW_CHOICES as option}
            <option value={option}>{option === FIT_ROWS ? t('limit.fit') : option}</option>
          {/each}
        </select>
      {/snippet}

        <!-- aba Dados igual nas 4 versoes (padrao item 24): (a) busca | Tabela atual | Todas as tabelas | Linhas | Colunas
             numa linha (estreita, quebra como o Go); (b) filtros por valor, so quando houver; (c) a grade (ou as tabelas
             achadas), com as linhas marcadas sempre no topo; (d) a contagem embaixo e, com marcas, "So as marcadas" -->
        <div class="table-bar data-bar">
          <span class="search-box">
            <input
              class="search"
              class:back={!!backTo}
              type="search"
              value={search}
              oninput={onSearch}
              onkeydown={(e) => e.key === 'Enter' && !e.ctrlKey && !e.metaKey && onSearch(e)}
              aria-label={t('search.label')}
              placeholder={scope === 'all' ? t('search.placeholderAll') : t('search.placeholderTable', { table: selectedTable }).trim()}
            />
            <!-- dono 16/12 (pedido 100): a seta curva de voltar a lista de Todas as tabelas, dentro da caixa a direita, a
                 esquerda do X de limpar -->
            {#if backTo}
              <button type="button" class="search-back" aria-label={t('search.back')} title={t('search.back')} onclick={backToList}>
                <svg viewBox="0 0 16 16" aria-hidden="true"><path d="M5 3 1.5 6.5 5 10M2 6.5h7.5a4 4 0 0 1 0 8H7" /></svg>
              </button>
            {/if}
          </span>
          <!-- escopo da pesquisa: controle segmentado de duas opcoes (o padrao vem de Settings) -->
          <Choice options={SCOPES} value={scope} pick={setScope} label={t('scope.label')} {t} />
          <span class="limit">{@render rowLimit()}</span>
          <button type="button" class="secondary columns-button" title={t('columns.tip')} onclick={() => openColumns('data')}>{t('columns.button')}</button>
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
        <!-- table: a tabela das linhas na tela (chega com elas): outra tabela mede as larguras nas linhas dela -->
        <Grid
          table={columnsOf}
          keep="data"
          first={showOnly ? 1 : shownOffset + 1}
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
             de Y") e ", N marcadas"; em Todas as tabelas, o resumo. Dono 09/12: a linha tem sempre a altura dos botoes (a
             grade nao muda de altura); o texto a esquerda, nunca cortado (longo, quebra); a direita, fixas, a caixa "So as
             marcadas" (so com marcas; = Exibir > So as linhas marcadas) e as paginas ◀ ▶, desabilitadas sem pagina -->
        <p class="table-info">
          <span class="info-text">{info}</span>
          {#if markedRows.length}
            <label class="only-marked"><input type="checkbox" checked={showOnly} onchange={(e) => (onlyMarked = e.currentTarget.checked)} />{t('marks.only')}</label>
          {/if}
          <!-- paginas do tamanho de Linhas, botoes da altura desta linha; desabilitadas na ponta -->
          <span class="pages">
            <button type="button" class="secondary" title={t('page.previous')} aria-label={t('page.previous')} disabled={showOnly || everywhere || busy || offset === 0} onclick={() => goPage(-1)}>◀</button>
            <button type="button" class="secondary" title={t('page.next')} aria-label={t('page.next')} disabled={showOnly || everywhere || busy || offset + rows.length >= matchCount} onclick={() => goPage(1)}>▶</button>
          </span>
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

  /* paginas ◀ ▶ fixas na direita; dono 10/12: botoes da altura da linha de baixo, a do texto (20 px) + 2 em cima e embaixo */
  .pages {
    display: inline-flex;
    flex-shrink: 0;
    gap: var(--tight);
  }

  /* aba Dados: --tight fixos entre a grade e a linha de baixo (main tem gap 8 px); a grade estica ate ela (dono 10/12) */
  .table-info {
    margin-top: calc(var(--tight) - 8px);
  }

  .info-text {
    flex: 1;
    min-width: 0;
    overflow-wrap: anywhere; /* nome sem espaco quebra em qualquer letra, como no Python (omp 09/12) */
  }

  .pages button {
    height: calc(20px + var(--tight));
    padding: 0 10px;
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

  /* a busca estica ate o fim da linha (sem largura maxima); com menos de 160 px vai para a linha de baixo (como o Go). A
     caixa leva dentro a seta de voltar a lista de Todas as tabelas (dono 16/12, pedido 100) */
  .table-bar .search-box {
    --search-pad: 8px; /* o respiro dos lados da busca */
    --search-x: 10px; /* o X de limpar que o WebView2 desenha na busca (letra de 14 px), e a seta ao lado dele */
    position: relative;
    display: flex;
    flex: 1 1 160px;
    min-width: 160px;
  }

  .table-bar .search {
    flex: 1;
    min-width: 0;
    padding: 3px var(--search-pad);
  }

  /* com a seta, o X de limpar fica no lugar dele e o texto para antes da seta */
  .search.back::-webkit-search-cancel-button {
    margin-inline-start: calc(var(--search-x) + 2 * var(--tight));
  }

  /* a seta curva (o "desfazer"), no tom apagado de dica e do tamanho do X, a esquerda dele, sem moldura */
  .search-box .search-back {
    position: absolute;
    top: 50%;
    right: calc(var(--search-pad) + var(--search-x) + var(--tight));
    display: flex;
    padding: 0;
    border: 0;
    background: none;
    color: var(--muted);
    transform: translateY(-50%);
  }

  .search-back svg {
    width: var(--search-x);
    height: var(--search-x);
    fill: none;
    stroke: currentColor;
    stroke-width: 1.5;
    stroke-linecap: round;
    stroke-linejoin: round;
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
