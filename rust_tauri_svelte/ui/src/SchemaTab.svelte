<script>
  // NIVEL BASICO: Aba Schema: o nome da tabela, quantas colunas e a grade Coluna | Tipo | Aceita nulo (estado do App)
  import Grid from './Grid.svelte';
  import { visibleColumns } from './grid.js';

  // hiding: as ocultas e o menu do cabecalho desta grade (dono 14/12: o menu inteiro em toda grade)
  let { t, selectedTable, schemaColumns, schemaRows, grid = $bindable(), cell = $bindable(), nullText, showStatus, showError, hiding } = $props();
</script>

        <!-- Schema: 6 px a mais de cada lado da celula (as colunas ficavam apertadas) -->
        <Grid
          table={selectedTable}
          keep="schema"
          bind:this={grid}
          bind:selected={cell}
          --cell-x="11px"
          columns={visibleColumns(schemaColumns, hiding.hidden)}
          actions={hiding}
          rows={schemaRows}
          label={t('schema.label', { table: selectedTable })}
          emptyText={t('data.empty')}
          {t}
          {nullText}
          onstatus={showStatus}
          onerror={showError}
        />
