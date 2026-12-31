<script>
  // NIVEL BASICO: Seletor de duas opcoes colado numa caixa so, uma marcada: o escopo da aba Dados e o modo da Pesquisa
  // Avancada (dono 16/12, pedido 102: o mesmo controle). options = [[id, chave do texto]]; o estilo e o .scope do app.css
  // off: o id da opcao desligada
  let { options, value, pick, label, tip = undefined, off = undefined, t } = $props();
</script>

<div class="scope" role="radiogroup" aria-label={label} title={tip}>
  {#each options as [id, key]}
    <button type="button" role="radio" aria-checked={value === id} class:active={value === id} disabled={off === id} onclick={() => pick(id)}>{t(key)}</button>
  {/each}
</div>
