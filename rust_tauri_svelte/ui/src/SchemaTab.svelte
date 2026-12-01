<script>
  // NIVEL BASICO: Aba Schema: o nome da tabela, quantas colunas e a grade Coluna | Tipo | Aceita nulo (estado do App)
  import Grid from './Grid.svelte';

  let { t, selectedTable, columns, schemaColumns, schemaRows, grid = $bindable(), cell = $bindable(), nullText, showStatus, showError } = $props();
</script>

        <div class="table-bar"><h2>{selectedTable}</h2><span>{t('schema.columns', { count: columns.length })}</span></div>
        <!-- Schema: 6 px a mais de cada lado da celula (as colunas ficavam apertadas) -->
        {#key selectedTable}
        <Grid
          bind:this={grid}
          bind:selected={cell}
          --cell-x="16px"
          columns={schemaColumns}
          rows={schemaRows}
          label={t('schema.label', { table: selectedTable })}
          emptyText={t('data.empty')}
          {t}
          {nullText}
          onstatus={showStatus}
          onerror={showError}
        />
        {/key}
