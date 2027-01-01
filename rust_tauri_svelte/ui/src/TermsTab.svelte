<script>
  // NIVEL BASICO: Aba Pesquisa Avancada (secao 22): a caixa dos termos, o resultado (tabelas achadas e a grade), as acoes
  // e os nao encontrados. A pesquisa e o resultado sao estado do App (termsText ligado a caixa)
  import Choice from './Choice.svelte';
  import Grid from './Grid.svelte';
  import { termsShare as share } from './state.svelte.js';
  import Menu from './Menu.svelte';
  import OnlyMarked from './OnlyMarked.svelte';
  import { EXPORT_MENU, MATCHES, TARGETS } from './menus.js';
  import { cellsText, ROW_ID, TERM_EXAMPLES, visibleColumns } from './grid.js';

  // hiding: as ocultas e o menu do cabecalho da grade (dono 14/12: o menu inteiro em toda grade)
  let {
    t, fmt, termsText = $bindable(), termsKeydown, inputLines, match = $bindable(), termsScope, sameWidth, clearTerms, termsResult, runTerms, canRunTerms,
    termsKey, termsValues, termsTable, openTermsTable, termsPage, termsWaiting, grid = $bindable(), cell = $bindable(), nullText,
    showStatus, showError, termsExtra, openPrefs, openMenu, toggleMenu, canExport, commands, run, subPath = $bindable(),
    copyTermHits, startExport, copyNotFound, hiding, showHow, hasSteps, steps, target, setTarget, canBack, back, takeStep,
    marked, toggleMark, onlyMarked, setOnlyMarked, unmarkAll,
  } = $props();

  // a linha de baixo da grade: a espera ou "mostrando X de Y" e ", N marcadas". So as marcadas: a desmarcada fica na grade ate
  // a proxima consulta, entao o total nunca e menor que as linhas na tela. Sem resultado, a altura fica
  const info = $derived.by(() => {
    if (termsResult && termsWaiting) return t('data.loading', { table: termsWaiting });
    if (!termsResult || !termsPage) return '\u00a0';
    const { table, rows, only } = termsPage;
    const total = only ? Math.max(marked.length, rows.length) : (termsResult.tables.find((f) => f.table === table)?.count ?? 0);
    return t('data.showing', { table, shown: fmt(rows.length), total: fmt(total) }) + (marked.length ? t('marks.count', { count: fmt(marked.length) }) : '');
  });

  // as faixas das etapas (1.5.11), como no Python: "1. termo1, termo2 (+3 termos) · Contém"; a dica com a etapa inteira
  const LABEL_TERMS = 2;
  const TIP_TERMS = 30;
  const shorten = (terms, max, sep, end) => terms.slice(0, max).join(sep) + (terms.length > max ? end + t('terms.more', { count: fmt(terms.length - max) }) : '');
  const stepLabel = (step, i) => `${i + 1}. ${shorten(step.terms, LABEL_TERMS, ', ', ' ')} · ${t(`match.${step.match}`)}`;
  const stepTip = (step, i) => `${t('terms.stepTip', { step: fmt(i + 1), mode: t(`match.${step.match}`) })}\n${shorten(step.terms, TIP_TERMS, '\n', '\n')}`;
  // a dica da caixa vazia embaixo das faixas: so com esta altura livre (px), como o Python
  const RULES_MIN = 54;

  // Salvar/Exportar... da barra de saida: os 4 formatos de Exportar > Relatorio da Pesquisa Avancada
  const TERMS_EXPORT = EXPORT_MENU.find(([id]) => id === 'export.terms')[2];
  // as regras da caixa vazia, o modo escolhido a esquerda (dono 16/12, pedido 102 e 14h10)
  const modes = $derived(match === 'whole' ? MATCHES : [...MATCHES].reverse());
  // "N linhas de entrada · Exato · Todas as tabelas" (terms.mode) em itens inteiros, o "·" colado no fim de cada um: numa
  // janela estreita a linha quebra so entre eles, nunca com o "·" no comeco da linha de baixo (16/12, linha 15 das diferencas)
  const MODE_SEP = ' · '; // o separador dos itens em terms.mode, nos 3 idiomas
  const modeParts = $derived(
    t('terms.mode', { lines: t('terms.lines', { count: fmt(inputLines) }), match: t(`match.${match}`), scope: t(`scope.${termsScope}`) })
      .split(MODE_SEP)
      .map((part, i, all) => (i < all.length - 1 ? `${part}${MODE_SEP.trimEnd()}` : part)),
  );
  // dono 16/12 ~14h58: os dois modos lado a lado so quando os dois cabem inteiros no espacamento padrao; senao so o
  // escolhido (o outro esta no "Como a pesquisa compara"), sempre com a moldura inteira. Confere de novo quando a caixa
  // muda de tamanho e quando o idioma ou o modo trocam o texto (`texts`); o jsdom nao tem ResizeObserver nem medida
  function fitRules(node, texts) {
    // a largura que a moldura pede inteira (o texto, o respiro e a borda): uma copia dela na largura do conteudo
    const need = (frame) => {
      const copy = frame.cloneNode(true);
      copy.style.cssText = 'position: absolute; width: max-content; visibility: hidden';
      node.append(copy);
      const width = copy.getBoundingClientRect().width;
      copy.remove();
      return width;
    };
    const fit = () => {
      node.classList.remove('one', 'short');
      // dono 17/12 ("mais exemplos, se couber"): o terceiro exemplo so quando cabe inteiro na caixa (a 720 px saia
      // cortado): .short o esconde enquanto a moldura do escolhido passa do fim da caixa. Primeiro a altura (nenhuma
      // linha da moldura quebra, entao .one nao a muda), depois .one medido no que aparece, como o min-width: max-content
      // do Go; na ordem inversa a copia de need() levava o .short da medida anterior (PR 36)
      const box = getComputedStyle(node);
      node.classList.toggle('none', steps.length > 0 && node.clientHeight - 2 * parseFloat(box.paddingBottom) < RULES_MIN);
      const bottom = node.getBoundingClientRect().bottom - parseFloat(box.paddingBottom) - parseFloat(box.borderBottomWidth);
      node.classList.toggle('short', node.firstElementChild?.getBoundingClientRect().bottom > bottom + 0.5);
      node.classList.toggle('one', [...node.children].some((frame) => need(frame) > frame.getBoundingClientRect().width + 0.5));
    };
    const watch = globalThis.ResizeObserver && new ResizeObserver(fit);
    watch?.observe(node);
    fit();
    return { update: fit, destroy: () => watch?.disconnect() };
  }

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

        <!-- secao 22 (mockup v8 aprovado pelo dono), de cima para baixo: a linha do Exato | Contem e a caixa dos termos (Enter
             pesquisa, Ctrl+Enter quebra a linha; em cima, as etapas); "N linhas de entrada" | Nova pesquisa/No resultado
             Limpar Voltar Pesquisar; linha tenue; o resultado
             (resumo, tabelas e grade, a contagem); Preferencias... | Exportar... Copiar Dados Salvar; linha tenue; os nao
             encontrados com Copiar embaixo a direita. Botoes da mesma largura (sameWidth); em destaque so Pesquisar,
             Salvar e esse Copiar. A aba rola quando nao cabe; nada rola sozinho -->
        <div class="terms-tab">
          <!-- dono 16/12 (pedido 102) e 29/12 (sem o rotulo "Termos para pesquisa"): Exato | Contem (o seletor do escopo da aba Dados; o modo desta pesquisa,
               o mesmo das Preferencias...) e, a direita, a ajuda e o ? de "Como a pesquisa compara"; numa janela estreita
               a ajuda e o ? descem inteiros para a linha de baixo, como a barra da aba Dados -->
          <div class="table-bar terms-head">
            <Choice options={MATCHES} value={match} pick={(id) => (match = id)} label={t('settings.match')} tip={t('match.help')} {t} />
            <span class="terms-help">{t('terms.help')}<button type="button" class="terms-how" aria-label={t('terms.how')} title={t('terms.how')} onclick={showHow}>
                <svg viewBox="0 0 16 16" aria-hidden="true"><circle cx="8" cy="8" r="7" /><path d="M6 6.2a2 2 0 1 1 2.8 1.8c-.5.3-.8.7-.8 1.3v.6M8 11.8v.01" /></svg>
              </button></span>
          </div>
          <!-- a caixa vazia mostra a regra e 3 exemplos de cada modo (2 ate 17/12), lado a lado, o escolhido a esquerda, como um
               placeholder: no tom apagado, some com texto e nao pega o clique (vai para a caixa) -->
          <div class="terms-box" bind:this={boxes[0]} style:flex-grow={share[0]} style:--steps={steps.length}>
            {#if steps.length}
              <!-- as etapas anteriores (1.5.11, como o Python): o clique na faixa edita, o × tira; as outras de novo -->
              <div class="terms-steps">
                {#each steps as step, i}
                  <div class="terms-step">
                    <button type="button" class="step-edit" title={stepTip(step, i)} onclick={() => takeStep(i, true)}>{stepLabel(step, i)}</button>
                    <button type="button" class="step-remove" title={t('terms.stepRemove', { step: fmt(i + 1) })} aria-label={t('terms.stepRemove', { step: fmt(i + 1) })} onclick={() => takeStep(i, false)}>
                      <svg viewBox="0 0 16 16" aria-hidden="true"><path d="m4.5 4.5 7 7m0-7-7 7" /></svg>
                    </button>
                  </div>
                {/each}
              </div>
            {/if}
            <textarea
              id="terms-text"
              bind:value={termsText}
              rows="8"
              aria-label={t('tabs.terms')}
              aria-describedby={termsText ? undefined : 'terms-rules'}
              spellcheck="false"
              onkeydown={termsKeydown}
            ></textarea>
            {#if !termsText}
              <div id="terms-rules" class="terms-rules" aria-hidden="true" use:fitRules={[t, match, steps]}>
                {#each modes as [id]}
                  <div class="terms-rule">
                    <p>{t(id === 'whole' ? 'terms.ruleWhole' : 'terms.ruleContains')}</p>
                    {#each TERM_EXAMPLES[id] as [term, finds, misses]}
                      <span>{term}</span><span>{t('terms.finds')} {cellsText(t, finds)}</span><span>{t('terms.misses')} {cellsText(t, misses)}</span>
                    {/each}
                  </div>
                {/each}
              </div>
            {/if}
          </div>
          <div class="terms-bar">
            <span class="terms-lines">{#each modeParts as part, i}{#if i}{' '}{/if}<span>{part}</span>{/each}</span>
            <Choice options={TARGETS} value={target} pick={setTarget} label={t('terms.target')} off={hasSteps ? undefined : 'results'} {t} />
            <button type="button" class="secondary" style:width={sameWidth} onclick={clearTerms} disabled={!termsText && !termsResult && !hasSteps}>{t('terms.clear')}</button>
            <button type="button" class="secondary" style:width={sameWidth} onclick={back} disabled={!canBack}>{t('common.back')}</button>
            <button type="button" style:width={sameWidth} onclick={runTerms} disabled={!canRunTerms}>{t('terms.search')}</button>
          </div>
          <hr class="faint divider" onpointerdown={(e) => drag(e, 0)} />
          <section class="terms-result" aria-labelledby="terms-summary">
            <!-- o titulo e o "mostrando" ficam no lugar tambem antes de pesquisar, como Python e Zig: a caixa dos encontrados
                 nao anda quando chega o resultado. Dono 17/12: "Encontrados (0)" antes, como "Nao encontrados (0)"; depois o
                 resumo na mesma linha, "Encontrados (2 de 3 termos): ..." -->
            <h2 id="terms-summary">{termsResult ? t(termsKey(termsResult), termsValues(termsResult)) : t('terms.foundTitle', { count: fmt(0) })}</h2>
            <!-- o achou e sempre desenhado: uma das 3 caixas de mesmo peso (dono 13/12); dono 17/12: numa moldura so, a
                 borda da caixa dos termos e dos nao encontrados, com a linha tenue entre a lista e a grade -->
            <div class="terms-found" bind:this={boxes[1]} style:flex-grow={share[1]}>
              {#if termsResult}
                <div class="found" role="group" aria-label={t('found.list')}>
                  <!-- sem tabela achada: a lista vazia, como Python, Go e Zig (1.5.3; aqui havia a frase data.noMatch) -->
                  {#each termsResult.tables as f (f.table)}
                    <button type="button" class:selected={f.table === termsTable} onclick={() => f.table !== termsTable && openTermsTable(f.table)}>{t('found.item', { table: f.table, count: fmt(f.count) })}</button>
                  {/each}
                </div>
              {:else}
                <!-- antes de pesquisar: a lista e a grade vazias, desenhadas como a pesquisa e os nao encontrados (e o Python) -->
                <div class="found" aria-hidden="true"></div>
              {/if}
              <div class="terms-grid">
                {#if termsResult && termsPage}
                      <Grid
                        table={termsPage.key}
                        keep="terms"
                        bind:this={grid}
                        bind:selected={cell}
                        columns={visibleColumns(termsPage.columns, hiding.hidden)}
                        actions={hiding}
                        rows={termsPage.rows}
                        label={t('data.rows', { table: termsPage.table })}
                        emptyText={t('data.noMatch')}
                        {t}
                        {nullText}
                        onstatus={showStatus}
                        onerror={showError}
                        marks={{ has: (row) => marked.includes(row[ROW_ID]), toggle: toggleMark }}
                        extra={termsExtra}
                      />
                {:else}
                  <div class="grid-frame" data-rows-area="terms" aria-hidden="true"></div>
                {/if}
              </div>
            </div>
                <p class="table-info">
                  <span class="info-text">{info}</span>
                  {#if marked.length}
                    <span class="mark-tools">
                      <OnlyMarked {t} checked={onlyMarked} pick={setOnlyMarked} />
                      <button type="button" class="secondary" onclick={unmarkAll}>{t('terms.unmark')}</button>
                    </span>
                  {/if}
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
    /* dono 16/12 ~14h58: as regras da caixa vazia no espacamento padrao do tema, nunca menor para caber: o respiro das
       caixas de texto do app (app.css: 4px 12px) dentro de cada moldura e da borda da caixa ate elas; o horizontal dele
       entre as 3 colunas dos exemplos */
    --box-pad-y: 4px;
    --box-pad-x: 12px;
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
  .terms-tab > .terms-box,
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

  /* "N linhas de entrada" a esquerda; Nova pesquisa | No resultado, Limpar, Voltar e Pesquisar a direita. Preferencias...
     a esquerda; Exportar..., Copiar Dados e Salvar a direita */
  .terms-bar,
  .terms-actions {
    display: flex;
    flex-wrap: wrap; /* janela de 720: o botao que nao cabe desce, a direita, sem encolher nem rolar de lado */
    justify-content: flex-end;
    align-items: center;
    gap: 8px;
  }

  .terms-bar {
    row-gap: var(--tight); /* as duas linhas da janela estreita, como o Python */
  }

  .terms-lines,
  .terms-actions .prefs-button {
    margin-right: auto;
  }

  /* 1.5.0: a linha com o modo ativo e longa; na janela estreita o texto quebra. 1.5.11: nunca com menos que os 160 px do
     Python: o par fica ao lado e os 3 botoes descem; na linha de baixo da grade descem a caixa e o botao das marcadas */
  .terms-lines,
  .info-text {
    flex: 1 1 0;
    min-width: 160px;
  }

  .terms-lines > span {
    white-space: nowrap; /* um item da linha do modo nunca quebra (modeParts) */
  }

  /* a ajuda e o ? a direita da linha do Exato | Contem, no tom apagado de dica (o da .table-bar) */
  .terms-help {
    display: flex;
    align-items: center;
    gap: var(--tight);
    margin-left: auto;
    color: var(--hint); /* dono 17/12: a ajuda tao apagada quanto a dica da caixa */
  }

  /* o ? de "Como a pesquisa compara" (dono 16/12 14h): o icone classico de ajuda, um circulo com o ? dentro, da altura da
     linha do texto, no tom apagado; no traco fino (--mark) com o mouse em cima e no foco, como o Python e o Go */
  .terms-head .terms-how {
    display: flex;
    padding: 0;
    border: 0;
    border-radius: 50%;
    background: none;
    color: inherit;
  }

  .terms-head .terms-how:is(:hover, :focus-visible) {
    color: var(--mark);
  }

  .terms-how svg {
    width: 1lh;
    height: 1lh;
    fill: none;
    stroke: currentColor;
    stroke-width: 1.2;
    stroke-linecap: round;
  }

  /* dono 16/12 (pedido 102): as regras da caixa vazia na mesma celula da grade da caixa, com a mesma borda (transparente);
     o clique vai para a caixa; o que nao cabe e cortado, como um placeholder */
  .terms-box {
    display: grid;
    container-type: size; /* os cqh do --steps-h */
    --steps-h: 0px;
  }

  .terms-box > * {
    grid-area: 1 / 1;
    min-height: 0;
  }

  /* 1.5.11: as faixas das etapas, dentro da borda da caixa, no topo, as medidas do Python: 24 px cada e a linha de baixo,
     ate metade da caixa (dai em diante rolam). O texto e a dica comecam embaixo delas: a borda de cima da altura das
     faixas, que a cobrem menos a linha de 1 px da caixa */
  .terms-box:has(.terms-steps) {
    --step-row: 24px;
    --step-close: 18px;
    --steps-h: min(calc(var(--steps) * var(--step-row) + 1px), calc(50cqh - 1px));
  }

  .terms-box > :is(textarea, .terms-rules) {
    border-top-width: calc(var(--steps-h) + 1px);
  }

  .terms-steps {
    z-index: 1;
    box-sizing: border-box;
    height: var(--steps-h);
    margin: 1px 1px 0;
    overflow: hidden auto;
    background: var(--row-alt);
    border-bottom: 1px solid var(--line);
    border-radius: 3px 3px 0 0; /* os 4 px da caixa menos a borda */
  }

  .terms-step {
    display: flex;
    align-items: center;
    box-sizing: border-box;
    width: calc(100cqw - 2px); /* a barra de rolagem fica sobre o respiro da direita: o × nao anda quando ela aparece */
    height: var(--step-row);
    padding-right: var(--box-pad-x);
    color: var(--muted);
  }

  .terms-step + .terms-step {
    box-shadow: inset 0 1px var(--line); /* a linha entre as faixas, sem tirar 1 px da altura delas */
  }

  .terms-step:hover {
    background: var(--row-hover);
  }

  .terms-step button {
    border-color: transparent;
    background: none;
    color: inherit;
  }

  .terms-step .step-edit {
    flex: 1;
    align-self: stretch; /* a faixa inteira e clicavel */
    min-width: 0;
    overflow: hidden; /* a faixa e uma linha; a etapa inteira esta na dica */
    padding: 0 6px 0 var(--box-pad-x);
    border: 0;
    text-align: left;
  }

  .terms-step .step-edit:focus-visible {
    outline-offset: -2px;
  }

  .terms-step .step-remove {
    display: grid;
    width: var(--step-close);
    height: var(--step-close);
    padding: 0;
    border-radius: 3px;
  }

  .terms-step:hover .step-remove {
    background: var(--surface);
    border-color: var(--border);
  }

  .terms-step:hover .step-edit:hover,
  .terms-step:hover .step-remove {
    color: var(--text);
  }

  .terms-step .step-remove:hover {
    border-color: var(--control-border);
  }

  .step-remove svg {
    fill: none;
    stroke: currentColor;
    stroke-width: 1.4;
    stroke-linecap: round;
  }

  /* dono 16/12 14h10: os dois modos lado a lado, cada um numa metade da caixa (o escolhido a esquerda), nunca um embaixo
     do outro; 8 px entre as molduras, como a lista e a grade dos encontrados. Os dois nao cabem inteiros (fitRules): so o
     escolhido, na largura da caixa */
  .terms-rules {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    align-items: start;
    gap: 8px;
    overflow: hidden;
    padding: var(--box-pad-y) var(--box-pad-x);
    border: 1px solid transparent;
    pointer-events: none;
    color: var(--hint); /* dono 17/12: bem mais apagada (era --muted) */
  }

  /* a classe one vem do fitRules (o Svelte nao a ve no modelo: :global) */
  .terms-rules:global(.one) {
    grid-template-columns: minmax(0, 1fr);
  }

  .terms-rules:global(.one) > .terms-rule + .terms-rule {
    display: none;
  }

  /* dono 17/12: o terceiro exemplo (as 3 celulas depois da regra e de 2 exemplos) so quando cabe inteiro (fitRules) */
  .terms-rules:global(.short) .terms-rule > :nth-child(n + 8) {
    display: none;
  }

  .terms-rules:global(.none) {
    visibility: hidden; /* as faixas nao deixam altura para a regra e os exemplos (RULES_MIN) */
  }

  /* cada modo sem moldura (dono 17/12): a regra numa linha, depois os exemplos (termo | encontra | nao
     encontra) em 3 colunas alinhadas */
  .terms-rule {
    display: grid;
    grid-template-columns: repeat(3, max-content);
    column-gap: var(--box-pad-x);
    overflow: clip;
    overflow-clip-margin: content-box; /* a janela estreita corta o exemplo antes do respiro, nunca colado na moldura */
    padding: var(--box-pad-y) var(--box-pad-x);
    border: 1px solid transparent; /* dono 17/12: sem moldura em cada modo (o lugar da linha fica) */
    border-radius: 4px;
  }

  .terms-rule p {
    grid-column: 1 / -1;
    margin: 0;
  }

  .terms-rule span {
    white-space: nowrap; /* um valor nunca quebra no hifen (abc-123); a caixa estreita corta a linha, como um placeholder */
  }

  /* dono 17/12: a lista e a grade numa moldura so, a borda das caixas de texto (--control-border, 4 px nos cantos), como
     a caixa dos termos e a dos nao encontrados; entre elas a linha tenue das grades (--border), sem moldura propria */
  .terms-found {
    display: flex;
    overflow: hidden; /* os cantos da lista e da grade dentro do raio da moldura */
    background: var(--list);
    border: 1px solid var(--control-border);
    border-radius: 4px;
  }

  .terms-found .found {
    flex: 0 0 220px;
    box-sizing: border-box; /* 220 px with the line at its right, as Go, Python and Zig */
    border: 0;
    border-right: 1px solid var(--border);
    border-radius: 0;
  }

  .terms-found :global(:is(.grid, .grid-frame)) {
    border: 0;
    border-radius: 0;
  }

  /* o foco da grade por dentro da moldura (a de fora o overflow cortaria) */
  .terms-found :global(.grid:focus-visible) {
    outline-offset: -2px;
  }

  /* a linha de baixo da grade com a altura do botao Desmarcar todas (app.css) no lugar que ja era o do texto: nada anda */
  .table-info {
    flex-wrap: wrap;
    row-gap: var(--tight);
    margin: calc(var(--tight) / -2) 0;
  }

  .mark-tools {
    display: flex;
    align-items: center;
    gap: 12px;
    margin-left: auto;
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


  /* termos nao encontrados: o titulo, a caixa so de leitura e o Copiar embaixo dela, a direita */
  .not-found button {
    align-self: flex-end;
  }
</style>
