<script>
  // NIVEL BASICO: Aba Schema: o nome da tabela, quantas colunas e a grade Coluna | Tipo | Aceita nulo (estado do App)
  import Grid from './Grid.svelte';

  let { t, selectedTable, schemaColumns, schemaRows, grid = $bindable(), cell = $bindable(), nullText, showStatus, showError } = $props();
</script>

        <!-- Schema: 6 px a mais de cada lado da celula (as colunas ficavam apertadas) -->
        <Grid
          table={selectedTable}
          keep="schema"
          bind:this={grid}
          bind:selected={cell}
          --cell-x="11px"
          columns={schemaColumns}
          rows={schemaRows}
          label={t('schema.label', { table: selectedTable })}
          emptyText={t('data.empty')}
          {t}
          {nullText}
          onstatus={showStatus}
          onerror={showError}
        />
