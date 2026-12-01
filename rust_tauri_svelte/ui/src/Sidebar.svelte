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
        onkeydown={(e) => e.key === 'Enter' && onTableFilter(e)}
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
        onkeydown={tableKey}
      >
        <!-- como a lista do Zig: colunas Tabela e Linhas (o titulo fica no alto enquanto a lista rola) -->
        {#if tables.length}
          <div class="table-head" aria-hidden="true"><span>{t('tables.name')}</span><span>{t('tables.rows')}</span></div>
        {/if}
        {#each visibleTables as name, i (name)}
          <div
            id="table-{i}"
            role="option"
            tabindex="-1"
            aria-selected={name === selectedTable}
            class:selected={name === selectedTable}
            onclick={() => openTable(name)}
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

  /* lista de tabelas: nome inteiro (quebra a linha, nada cortado) e as linhas a direita, rola so na vertical */
  .table-list {
    flex: 1;
    min-height: 0;
    padding: 0 4px 4px;
    overflow: auto;
    background: var(--surface);
    border: 1px solid var(--border);
    border-radius: 4px;
  }

  /* titulos Tabela | Linhas, presos no alto da lista */
  .table-head {
    position: sticky;
    top: 0;
    display: flex;
    gap: 12px;
    margin-bottom: 4px;
    padding: 6px 6px 4px;
    background: var(--surface);
    border-bottom: 1px solid var(--border);
    color: var(--muted);
    font-size: inherit;
    font-weight: 600;
  }

  .table-list .name {
    min-width: 0;
  }

  .table-head span:last-child,
  .table-list .rows {
    margin-left: auto;
    font-variant-numeric: tabular-nums;
  }

  .table-list:focus-visible {
    outline: 2px solid var(--accent);
    outline-offset: 1px;
  }

  .table-list [role='option'] {
    display: flex;
    align-items: baseline;
    gap: 12px;
    padding: 4px 6px;
    border-radius: 4px;
    white-space: nowrap;
    cursor: pointer;
  }

  .table-list [role='option']:hover {
    background: var(--row-hover);
  }

  .table-list [role='option'].selected {
    background: var(--accent);
    color: var(--accent-text);
  }
</style>
