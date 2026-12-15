<script>
  // NIVEL BASICO: Lateral: o filtro e a lista de tabelas (Tabela | Linhas, favoritas no topo) e a borda que arrasta a
  // largura. O estado e as acoes sao do App (tableText ligado ao campo do filtro)
  let {
    t, fmt, navWidth, startNavResize, tables, tableText = $bindable(), onTableFilter, visibleTables, selectedTable, tableKey,
    openTable, openStatusMenu, favorites, tableRows,
  } = $props();
</script>

    <nav aria-label={t('tables.list')} style:width={`${navWidth}px`}>
      <input
        id="table-filter"
        type="search"
        aria-label={t('tables.filter', { count: fmt(tables.length) })}
        bind:value={tableText}
        oninput={onTableFilter}
        onkeydown={(e) => e.key === 'Enter' && !e.ctrlKey && !e.metaKey && onTableFilter(e)}
        placeholder={t('tables.filter', { count: fmt(tables.length) })}
        disabled={tables.length === 0}
      />
      <!-- nome inteiro numa linha (a lista rola de lado, como Python e Zig); setas, Home e End trocam de tabela -->
      <!-- svelte-ignore a11y_click_events_have_key_events -->
      <div
        class="table-list"
        role="listbox"
        tabindex="0"
        aria-label={t('tables.list')}
        aria-activedescendant={visibleTables.includes(selectedTable) ? `table-${visibleTables.indexOf(selectedTable)}` : undefined}
        aria-describedby={tables.length ? 'table-head' : undefined}
        onkeydown={tableKey}
      >
        <!-- como a lista do Zig: colunas Tabela e Linhas (o titulo fica no alto enquanto a lista rola); o leitor de tela
             ouve os titulos como descricao da lista (aria-describedby), nao como uma opcao -->
        {#if tables.length}
          <div class="table-head" id="table-head" aria-hidden="true"><span>{t('tables.name')}</span><span>{t('tables.rows')}</span></div>
        {/if}
        {#each visibleTables as name, i (name)}
          <div
            id="table-{i}"
            role="option"
            tabindex="-1"
            aria-selected={name === selectedTable}
            class:selected={name === selectedTable}
            onclick={() => name !== selectedTable && openTable(name)}
            oncontextmenu={(e) => openStatusMenu(e, name)}
          >
            <!-- favorita: "★ " antes do nome, na cor do texto -->
            <span class="name">{favorites.has(name) ? '★ ' : ''}{name}</span><span class="rows">{tableRows.get(name) == null ? '' : fmt(tableRows.get(name))}</span>
          </div>
        {/each}
      </div>
    </nav>
    <!-- a borda da lateral arrasta a largura (como Python e Zig); gravada -->
    <div class="nav-resize" role="separator" aria-orientation="vertical" aria-label={t('tables.list')} onpointerdown={startNavResize}></div>

<style>
  nav {
    display: flex;
    flex-direction: column;
    gap: 6px;
    flex-shrink: 0;
  }

  .nav-resize {
    width: 6px;
    margin: 0 -3px;
    flex-shrink: 0;
    cursor: col-resize;
  }

  /* lista de tabelas com o mesmo padrao das grades (dono 05/12): moldura, base e listra, linha tenue nas duas
     direcoes, mesma altura de linha e mesmo cabecalho. Duas colunas (nome | linhas) alinhadas em todas as linhas */
  .table-list {
    display: grid;
    grid-template-columns: minmax(max-content, 1fr) max-content;
    align-content: start;
    flex: 1;
    min-height: 0;
    overflow: auto;
    background: var(--list);
    border: 1px solid var(--border);
    border-radius: 4px;
    line-height: 20px; /* 27 px a linha com a borda (28 o cabecalho), como a grade, Go e Zig */
  }

  .table-head,
  .table-list [role='option'] {
    display: grid;
    grid-template-columns: subgrid;
    grid-column: 1 / -1;
    white-space: nowrap;
  }

  /* titulos Tabela | Linhas, presos no alto da lista */
  .table-head {
    position: sticky;
    top: 0;
    background: var(--surface);
    font-weight: 400; /* texto normal, como os titulos da grade (dono 10/12) */
  }

  .table-head span {
    padding: 3px var(--cell-x, 10px);
    border-bottom: 2px solid var(--border);
  }

  .table-list [role='option'] span {
    padding: 3px var(--cell-x, 10px);
    border-bottom: 1px solid var(--line);
  }

  .table-list .rows,
  .table-head span:last-child {
    border-left: 1px solid var(--line);
    text-align: right;
    font-variant-numeric: tabular-nums;
  }
  .table-head span:last-child { text-align: left; } /* titulos a esquerda (dono 10/12) */

  .table-list:focus-visible {
    outline: 2px solid var(--mark);
    outline-offset: 1px;
  }

  .table-list [role='option'] {
    cursor: pointer;
  }

  /* o titulo e o 1o filho: a 1a tabela fica na base e a 2a na listra, como as linhas da grade */
  .table-list [role='option']:nth-child(odd) {
    background: var(--row-alt);
  }

  .table-list [role='option']:hover {
    background: var(--row-hover);
  }

  .table-list [role='option'].selected {
    background: var(--accent);
    color: var(--accent-text);
  }
</style>
