<script>
  // NIVEL BASICO: Aba Pesquisa Avancada (secao 22): a caixa dos termos, o resultado (tabelas achadas e a grade), as acoes
  // e os nao encontrados. A pesquisa e o resultado sao estado do App (termsText ligado a caixa)
  import Grid from './Grid.svelte';
  import { termsShare as share } from './state.svelte.js';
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

  // divisoria entre duas das 3 caixas (dono 13/12): o arraste passa altura de uma para a outra, 80 px no minimo cada;
  // o peso de cada caixa e a altura dela, e a janela as faz crescer e encolher juntas
  let boxes = $state([]);
  function drag(event, a) {
    const line = event.currentTarget;
    let y = event.clientY;
    line.setPointerCapture(event.pointerId);
    line.onpointermove = (m) => {
      const h = boxes.map((el) => el?.getBoundingClientRect().height ?? 0);
      const dy = Math.max(80 - h[a], Math.min(m.clientY - y, h[a + 1] - 80));
      [h[a], h[a + 1], y] = [h[a] + dy, h[a + 1] - dy, y + dy];
      h.forEach((v, i) => (share[i] = v - 10)); // o peso e a altura acima da base de 10 px (CSS abaixo)
    };
    line.onlostpointercapture = () => (line.onpointermove = null);
  }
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
            bind:this={boxes[0]}
            style:flex-grow={share[0]}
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
          <hr class="faint divider" onpointerdown={(e) => drag(e, 0)} />
          <section class="terms-result" aria-labelledby="terms-summary">
            <!-- o resumo e o "mostrando" ficam no lugar tambem antes de pesquisar (vazios), como Python e Zig: a caixa dos
                 encontrados nao anda quando chega o resultado -->
            <h2 id="terms-summary">{termsResult ? t(termsKey(termsResult), termsValues(termsResult)) : '\u00a0'}</h2>
            <!-- o achou e sempre desenhado: uma das 3 caixas de mesmo peso (dono 13/12) -->
            <div class="terms-found" bind:this={boxes[1]} style:flex-grow={share[1]}>
              {#if termsResult}
                <div class="found" role="group" aria-label={t('found.list')}>
                  <!-- sem tabela achada: a lista vazia, como Python, Go e Zig (1.5.3; aqui havia a frase data.noMatch) -->
                  {#each termsResult.tables as f (f.table)}
                    <button type="button" class:selected={f.table === termsTable} onclick={() => openTermsTable(f.table)}>{t('found.item', { table: f.table, count: fmt(f.count) })}</button>
                  {/each}
                </div>
              {:else}
                <!-- antes de pesquisar: a lista e a grade vazias, desenhadas como a pesquisa e os nao encontrados (e o Python) -->
                <div class="found" aria-hidden="true"></div>
              {/if}
              <div class="terms-grid">
                {#if termsResult && termsPage}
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
                {:else}
                  <div class="grid-frame" aria-hidden="true"></div>
                {/if}
              </div>
            </div>
                <p class="table-info">
                  {#if termsResult && (termsPage || termsWaiting)}
                  {termsWaiting ? t('data.loading', { table: termsWaiting }) : t('data.showing', { table: termsPage.table, shown: fmt(termsPage.rows.length), total: fmt(termsResult.tables.find((f) => f.table === termsPage.table)?.count ?? 0) })}
                  {:else}{'\u00a0'}{/if}
                </p>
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
          <hr class="faint divider" onpointerdown={(e) => drag(e, 1)} />
          <section class="not-found" aria-labelledby="not-found-title">
            <h2 id="not-found-title">{t('terms.notFound', { count: fmt(termsResult?.notFound.length ?? 0) })}</h2>
            <textarea readonly rows="5" class:empty={!termsResult?.notFound.length} tabindex={termsResult?.notFound.length ? undefined : -1} bind:this={boxes[2]} style:flex-grow={share[2]} value={termsResult?.notFound.join('\n') ?? ''} aria-labelledby="not-found-title" spellcheck="false"></textarea>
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
    resize: none; /* as divisorias mudam a altura (dono 13/12) */
    font-family: inherit;
    font-size: inherit;
  }

  /* dono 13/12: pesquisa, achou e nao achou dividem a altura da aba em partes iguais e crescem e encolhem juntas com a
     janela (flex-grow = o peso que as divisorias mudam), 80 px no minimo cada; abaixo disso a aba rola. O resultado e
     os nao encontrados nao tem caixa propria: as partes deles sao linhas da coluna da aba */
  .terms-tab > textarea,
  .terms-found,
  .not-found textarea {
    box-sizing: border-box;
    flex: 1 1 10px; /* a base: o respiro e a borda da caixa de texto (4 + 1 de cada lado), as 3 iguais */
    min-height: 80px;
  }

  .terms-tab > .terms-result,
  .terms-tab > .not-found {
    display: contents;
  }

  .terms-result > :not(.terms-found),
  .not-found > :not(textarea) {
    flex: none;
  }

  .terms-tab > hr.divider {
    cursor: row-resize;
    box-sizing: content-box; /* 9 px para pegar, a linha de 1 px no meio (como Python e Zig) */
    padding: 4px 0;
    margin: 0;
    background-clip: content-box;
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

  .terms-found {
    display: flex;
    gap: 8px;
  }

  /* o resumo e "Nao encontrados (n)" em texto normal, como Python, Go e Zig (o h2 do app e 600) */
  .terms-tab h2 {
    font-weight: 400;
  }

  .terms-found .found {
    flex: 0 0 220px;
    box-sizing: border-box; /* 220 px with the border, as Go, Python and Zig (1.5.3) */
  }

  .terms-grid {
    display: flex;
    flex-direction: column;
    flex: 1;
    min-width: 0;
  }

  /* dono 13/12: so a caixa dos termos e de entrada; os nao encontrados vazios sem ponteiro de texto nem clique, como
     os encontrados; com termos, selecionaveis e copiaveis (as 4) */
  .not-found textarea.empty {
    pointer-events: none;
  }

  /* a grade vazia (sem tabela escolhida): a moldura da grade (Grid.svelte .grid) */
  .grid-frame {
    flex: 1;
    background: var(--list);
    border: 1px solid var(--border);
    border-radius: 4px;
  }

  /* termos nao encontrados: o titulo, a caixa so de leitura e o Copiar embaixo dela, a direita */
  .not-found button {
    align-self: flex-end;
  }
</style>
