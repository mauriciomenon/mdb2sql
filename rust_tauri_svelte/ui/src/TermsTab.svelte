<script>
  // NIVEL BASICO: Aba Pesquisa Avancada (secao 22): a caixa dos termos, o resultado (tabelas achadas e a grade), as acoes
  // e os nao encontrados. A pesquisa e o resultado sao estado do App (termsText ligado a caixa)
  import Grid from './Grid.svelte';
  import Menu from './Menu.svelte';
  import { EXPORT_MENU } from './menus.js';

  let {
    t, fmt, termsText = $bindable(), termsKeydown, inputLines, match, termsScope, sameWidth, clearTerms, termsResult, runTerms, canRunTerms,
    termsKey, termsValues, termsTable, openTermsTable, termsPage, termsWaiting, grid = $bindable(), cell = $bindable(), nullText,
    showStatus, showError, termsExtra, openPrefs, openMenu, toggleMenu, canExport, commands, run, subPath = $bindable(),
    copyTermHits, startExport, copyNotFound,
  } = $props();

  // Salvar/Exportar... da barra de saida: os 4 formatos de Exportar > Relatorio da Pesquisa Avancada
  const TERMS_EXPORT = EXPORT_MENU.find(([id]) => id === 'export.terms')[2];
</script>

        <!-- secao 22 (mockup v8 aprovado pelo dono), de cima para baixo: o rotulo e a caixa dos termos (Enter pesquisa,
             Ctrl+Enter quebra a linha); "N linhas de entrada" | Limpar Pesquisar; linha tenue; o resultado (resumo,
             tabelas e grade, a contagem); Preferencias... | Exportar... Copiar Dados Salvar; linha tenue; os nao
             encontrados com Copiar embaixo a direita. Botoes da mesma largura (sameWidth); em destaque so Pesquisar,
             Salvar e esse Copiar. A aba rola quando nao cabe; nada rola sozinho -->
        <div class="terms-tab">
          <label class="terms-label" for="terms-text">{t('terms.label')}</label>
          <textarea
            id="terms-text"
            bind:value={termsText}
            rows="8"
            aria-label={t('tabs.terms')}
            placeholder={t('terms.hint')}
            spellcheck="false"
            onkeydown={termsKeydown}
          ></textarea>
          <div class="terms-bar">
            <span class="terms-lines">{t('terms.mode', { lines: t('terms.lines', { count: fmt(inputLines) }), match: t(`match.${match}`), scope: t(`scope.${termsScope}`) })}</span>
            <button type="button" class="secondary" style:width={sameWidth} onclick={clearTerms} disabled={!termsText && !termsResult}>{t('terms.clear')}</button>
            <button type="button" style:width={sameWidth} onclick={runTerms} disabled={!canRunTerms}>{t('terms.search')}</button>
          </div>
          <hr class="faint" />
          <section class="terms-result" aria-labelledby="terms-summary">
            {#if termsResult}
              <h2 id="terms-summary">{t(termsKey(termsResult), termsValues(termsResult))}</h2>
            {/if}
            {#if termsResult}
              <div class="terms-found">
                <div class="found" role="group" aria-label={t('found.list')}>
                  {#each termsResult.tables as f (f.table)}
                    <button type="button" class:selected={f.table === termsTable} onclick={() => openTermsTable(f.table)}>{t('found.item', { table: f.table, count: fmt(f.count) })}</button>
                  {:else}
                    <p>{t('data.noMatch')}</p>
                  {/each}
                </div>
                {#if termsPage}
                  <div class="terms-grid">
                      <Grid
                        table={termsPage}
                        bind:this={grid}
                        bind:selected={cell}
                        columns={termsPage.columns}
                        rows={termsPage.rows}
                        label={t('data.rows', { table: termsPage.table })}
                        emptyText={t('data.noMatch')}
                        {t}
                        {nullText}
                        onstatus={showStatus}
                        onerror={showError}
                        extra={termsExtra}
                      />
                  </div>
                {/if}
              </div>
              {#if termsPage || termsWaiting}
                <p class="table-info">
                  {termsWaiting ? t('data.loading', { table: termsWaiting }) : t('data.showingMatches', { table: termsPage.table, shown: fmt(termsPage.rows.length), matching: fmt(termsResult.tables.find((f) => f.table === termsPage.table)?.count ?? 0) })}
                </p>
              {/if}
            {/if}
          </section>
          <div class="terms-actions">
            <button type="button" class="secondary prefs-button" style:width={sameWidth} onclick={() => openPrefs(false)}>{t('terms.preferences')}</button>
            <div class="menu-root">
              <button
                type="button"
                class="secondary"
                style:width={sameWidth}
                aria-haspopup="menu"
                aria-expanded={openMenu === 'termsExport'}
                disabled={!canExport('terms')}
                onclick={(e) => toggleMenu(e, 'termsExport')}>{t('header.export')}</button
              >
              {#if openMenu === 'termsExport'}
                <Menu items={TERMS_EXPORT} cls="end up" label={t('export.terms')} {commands} {run} {t} bind:subPath />
              {/if}
            </div>
            <button type="button" class="secondary" style:width={sameWidth} onclick={copyTermHits} disabled={!termsTable}>{t('terms.copyRows')}</button>
            <button type="button" style:width={sameWidth} onclick={() => startExport('terms', 'xlsx')} disabled={!canExport('terms')}>{t('file.save')}</button>
          </div>
          <hr class="faint" />
          <section class="not-found" aria-labelledby="not-found-title">
            <h2 id="not-found-title">{t('terms.notFound', { count: fmt(termsResult?.notFound.length ?? 0) })}</h2>
            <textarea readonly rows="5" value={termsResult?.notFound.join('\n') ?? ''} aria-labelledby="not-found-title" spellcheck="false"></textarea>
            <button type="button" style:width={sameWidth} onclick={copyNotFound} disabled={!termsResult?.notFound.length}>{t('status.copy')}</button>
          </section>
        </div>

<style>
  /* Pesquisa Avancada (secao 22, mockup v8): rotulo, caixa, linha de baixo; linha tenue; o resultado (ocupa o resto);
     as acoes; linha tenue; os nao encontrados. A aba so rola numa janela menor que a de 1280 x 800 */
  .terms-tab {
    display: flex;
    flex-direction: column;
    flex: 1;
    min-height: 0;
    gap: 6px;
    overflow-y: auto;
    padding-top: 6px; /* com o espaco embaixo das abas: 14 px do titulo da aba ao rotulo */
  }

  .terms-tab > * {
    flex: none;
  }

  .terms-tab textarea {
    resize: vertical;
    font-family: inherit;
    font-size: inherit;
  }

  /* mockup v8, os mesmos px nas 4 (revisao 1.4.1): termos 170 px, nao encontrados 110 px, com a borda (rows=8 e rows=5
     davam alturas diferentes em cada versao) */
  .terms-tab > textarea {
    box-sizing: border-box;
    height: 170px;
  }

  .not-found textarea {
    box-sizing: border-box;
    height: 110px;
  }

  /* "N linhas de entrada" a esquerda; Limpar e Pesquisar a direita. Preferencias... a esquerda; Exportar..., Copiar
     Dados e Salvar a direita */
  .terms-bar,
  .terms-actions {
    display: flex;
    flex-wrap: wrap; /* janela de 720: o botao que nao cabe desce, a direita, sem encolher nem rolar de lado */
    justify-content: flex-end;
    align-items: center;
    gap: 8px;
  }

  .terms-lines,
  .terms-actions .prefs-button {
    margin-right: auto;
  }

  /* 1.5.0: a linha com o modo ativo e longa; na janela estreita o texto quebra e Limpar e Pesquisar ficam na linha */
  .terms-lines {
    flex: 1 1 0;
    min-width: 0;
  }

  /* o rotulo acima da caixa no texto normal (o label do app e cinza e em negrito) */
  .terms-tab .terms-label {
    color: var(--text);
    font-weight: 400;
    line-height: 20px; /* 20 px de altura, como no mockup v8: a caixa fica 6 px abaixo, em y=160 */
  }

  /* o resultado e a parte que cresce e encolhe (como no Python); a grade e a lista rolam por dentro. Sem o minimo de
     200 px: a 1280 x 800 a aba inteira cabe, com a caixa e o Copiar dos nao encontrados a vista */
  .terms-tab > .terms-result {
    display: flex;
    flex-direction: column;
    flex: 1 1 0;
    min-height: 0;
    gap: 8px;
  }

  .terms-found {
    display: flex;
    flex: 1;
    min-height: 0;
    gap: 8px;
  }

  .terms-found .found {
    flex: 0 0 220px;
  }

  .terms-grid {
    display: flex;
    flex-direction: column;
    flex: 1;
    min-width: 0;
  }

  /* termos nao encontrados: o titulo, a caixa so de leitura e o Copiar embaixo dela, a direita */
  .not-found {
    display: flex;
    flex-direction: column;
    gap: 6px;
  }

  .not-found button {
    align-self: flex-end;
  }
</style>
