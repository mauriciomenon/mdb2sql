<script>
  // NIVEL BASICO: A caixa "So as marcadas" da linha de baixo da grade (aba Dados e Pesquisa Avancada), so com marcas.
  // pick(ligada): o que muda
  let { t, checked, pick } = $props();
</script>

<label class="only-marked"><input type="checkbox" {checked} onchange={(e) => pick(e.currentTarget.checked)} />{t('marks.only')}</label>

<style>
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
</style>
