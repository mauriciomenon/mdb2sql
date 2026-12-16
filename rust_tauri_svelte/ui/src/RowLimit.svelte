<script>
  // NIVEL BASICO: Linhas [100]: o rotulo e a lista das Linhas (50 / 100 / 500 / 1000 / Ajustar a janela), o mesmo controle
  // na linha da busca da aba Dados e em Preferencias > Geral (dono 16/12: as 5 opcoes em lista passavam da janela de 800)
  import { FIT_ROWS, ROW_CHOICES } from './menus.js';

  let { id, label, value, pick, t } = $props();
</script>

<span class="limit">
  <label for={id}>{label}</label>
  <select {id} {value} onchange={(e) => pick(Number(e.currentTarget.value))}>
    {#each ROW_CHOICES as option}
      <option value={option}>{option === FIT_ROWS ? t('limit.fit') : option}</option>
    {/each}
  </select>
</span>

<style>
  /* rotulo e lista juntos */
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
</style>
