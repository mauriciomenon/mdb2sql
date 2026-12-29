<script>
  // NIVEL BASICO: As caixas de dialogo: Sobre, aviso de X11, pergunta com botoes, Preferencias, Colunas, o progresso
  // da exportacao ou da pesquisa e "Como a pesquisa compara". O App abre cada uma (showModal) pela referencia ligada aqui
  // (bind:this) e guarda o que elas mostram; as 7 dividem o CSS de caixa (dialog, .actions), por isso ficam num arquivo so
  import { invoke } from '@tauri-apps/api/core';
  import { cellsText, columnCellWidth, setListed, TERM_EXAMPLES, toggleShown, widestText } from './grid.js';
  import { LANGS, describe } from './i18n.js';
  import { MATCHES, SCOPES, THEMES } from './menus.js';
  import { onKeys, tabKeys } from './keys.js';
  import RowLimit from './RowLimit.svelte';
  // o icone do app (o mesmo desenho da janela e do exe), no Sobre como no Python
  import appIcon from '../../icons/icon.png';

  // a referencia de cada caixa (bind:this) e o que ela mostra ou muda: Sobre e X11; pergunta; Preferencias; Colunas; progresso
  let {
    t, aboutDialog = $bindable(), aboutInfo, aboutLines, openLink, x11Dialog = $bindable(), x11, x11Missing, copyText,
    askDialog = $bindable(), question, reply, prefsDialog = $bindable(), prefs = $bindable(), prefsKey, savePrefs, pairWidth,
    columnsDialog = $bindable(), columnSearch = $bindable(), columns, selectedTable, listedColumns, hidden, setHidden, shownColumns,
    progressDialog = $bindable(), progress, fmt, howDialog = $bindable(), tables,
  } = $props();

  // Cancelar, Esc e o X do progresso: a exportacao ou a pesquisa para; a caixa fecha quando ela parar
  const cancelProgress = () => invoke(progress?.terms ? 'cancel_terms' : 'cancel_export');

  // dono 17/12: a caixa do andamento fica de um tamanho so durante o trabalho: o texto mais largo dele (o nome de tabela
  // mais longo do arquivo, o total no lugar do numero) fica invisivel na celula do texto (.progress-text)
  // o nome mais largo em pixels (widestText, grid.js), medido uma vez por arquivo
  const longest = $derived(widestText(tables));
  // a exportacao para .xlsx mostra tambem "Salvando o arquivo .xlsx" no lugar do nome (PR 36)
  const longestExport = $derived(widestText([...tables, t('progress.saving')]));
  function progressText(p, item, done) {
    if (p.terms) return t('terms.progress', { done: fmt(done), total: fmt(p.total), item });
    if (item) return t(p.saving ? 'progress.saveToItem' : 'progress.exportToItem', { name: p.name, item: describe(t, item) });
    return t(p.saving ? 'progress.saveTo' : 'progress.exportTo', { name: p.name });
  }

  // Preferencias > Geral, Escolher...: a caixa de pasta nativa comeca na pasta do campo; cancelada, nada muda
  async function chooseDir() {
    const options = { title: t('prefs.defaultDir'), directory: true, defaultPath: prefs.general.defaultDir.trim() || undefined };
    const picked = await invoke('plugin:dialog|open', { options });
    if (picked && prefs) prefs = { ...prefs, general: { ...prefs.general, defaultDir: String(picked) } };
  }
</script>

  <dialog bind:this={aboutDialog} class="about" aria-labelledby="about-title">
    <button type="button" class="dialog-x" aria-label={t('common.close')} title={t('common.close')} onclick={() => aboutDialog.close()}>✕</button>
    {#if aboutInfo}
      <!-- secao 18 b: igual nas 4, "MDB2SQL (Rust)" e as linhas de aboutLines, nada mais; os links por ultimo. A esquerda o
           icone do app, 72 x 72, no alto e a 16 px do texto, como o Python (dono 01/12) -->
      <div class="about-body">
        <img class="about-icon" src={appIcon} alt="" width="72" height="72" />
        <div>
          <!-- "Sobre o mdb2sql" no titulo e "MDB2SQL (Rust)" na 1a linha, como Python, Go e Zig (TA-D2); o titulo vai para
               a faixa de cima da caixa (dono 16/12, pedido 108) -->
          <h2 id="about-title">{t('help.about')}</h2>
          <!-- 1.5.4 (dono 15/12): a hora do build ao lado do nome, para saber qual exe abriu -->
          <p>{t('about.title')}{aboutInfo.built ? ` - ${aboutInfo.built}` : ''}</p>
          {#each aboutLines as line}
            <p>{line}</p>
          {/each}
          <p class="links">
            {#each aboutInfo.links as [label, url], i}
              {#if i}{' / '}{/if}
              <a href={url} title={t('about.linkTip')} onclick={(e) => openLink(e, url)} onauxclick={(e) => e.preventDefault()}>{label}</a>
            {/each}
          </p>
        </div>
      </div>
    {/if}
    <div class="actions">
      <button type="button" class="secondary default close" onclick={() => aboutDialog.close()}>{t('common.close')}</button>
    </div>
  </dialog>

  <!-- Linux: X11 indisponivel, janela no Wayland (reserva); texto selecionavel -->
  <dialog bind:this={x11Dialog} class="x11" aria-labelledby="x11-title">
    <button type="button" class="dialog-x" aria-label={t('common.close')} title={t('common.close')} onclick={() => x11Dialog.close()}>✕</button>
    <h2 id="x11-title">{t('x11.title')}</h2>
    {#if x11}
      <p>{t('x11.wayland')}</p>
      <p>{x11Missing}</p>
      {#if x11.command}
        <p class="command">
          <span>{x11.distro}:</span>
          <code>{x11.command}</code>
          <button type="button" class="secondary" onclick={() => copyText(x11.command)}>{t('x11.copy')}</button>
        </p>
      {/if}
    {/if}
    <div class="actions">
      <a href={x11?.link} onclick={(e) => openLink(e, x11.link)} onauxclick={(e) => e.preventDefault()}>{t('x11.help')}</a>
      <button type="button" class="secondary default close" onclick={() => x11Dialog.close()}>{t('common.ok')}</button>
    </div>
  </dialog>

  <!-- pergunta com botoes: sair com o banco convertido nao salvo (Salvar a esquerda; Voltar e Sair a direita, lado a
       lado), exportacao em andamento ao sair, tabela inteira ou so as linhas encontradas. Esc e o X da caixa nao
       escolhem nada (Voltar, Cancelar) -->
  <dialog
    bind:this={askDialog}
    class={['ask', question?.exit && 'exit', question?.wide && 'wide']}
    aria-labelledby="ask-title"
    oncancel={(e) => {
      e.preventDefault();
      reply(null);
    }}
  >
    {#if question}
      {#if question.x}
        <button type="button" class="dialog-x" aria-label={t(question.x)} title={t(question.x)} onclick={() => reply(null)}>✕</button>
      {/if}
      <h2 id="ask-title">{question.title}</h2>
      {#if question.text}<p>{question.text}</p>{/if}
      <div class="actions">
        {#each question.buttons as button, i}
          <button
            type="button"
            class={button.primary ? 'secondary default' : 'secondary'}
            class:close={button.right && !question.buttons[i - 1]?.right}
            onclick={() => reply(button.id)}>{t(button.key, button.values)}</button
          >
        {/each}
      </div>
    {/if}
  </dialog>

  <!-- secao 22: Preferencias da Pesquisa Avancada (botao da aba: so esta execucao) ou Configuracoes > Preferencias...
       (Geral = o que o menu Configuracoes tem; Pesquisa Avancada = os padroes, gravados). Um item por linha, linha
       tenue entre os grupos; OK grava/aplica, Cancelar e Esc nao mudam nada -->
  {#snippet radios(title, options, value, pick, tip = undefined)}
    <fieldset class="pref-group">
      <legend>{title}</legend>
      {#each options as [id, label]}
        <label title={tip}><input type="radio" name={title} checked={value === id} onchange={() => pick(id)} />{label}</label>
      {/each}
    </fieldset>
  {/snippet}
  <!-- Configuracoes > Preferencias (settings): minimo de 460 px; as da aba, de 340; as duas paginas montadas no mesmo
       lugar e a caixa do tamanho da maior: nao muda ao trocar a aba, como o QTabWidget do Python (decisao 14). O X =
       Cancelar (decisao 11) -->
  <dialog bind:this={prefsDialog} class="prefs" class:settings={prefs?.general} aria-labelledby="prefs-title" onclose={() => (prefs = null)} onkeydown={prefsKey}>
    {#if prefs}
      <button type="button" class="dialog-x" aria-label={t('common.close')} title={t('common.close')} onclick={() => prefsDialog.close()}>✕</button>
      <h2 id="prefs-title">{prefs.general ? t('prefs.title') : t('terms.prefsTitle')}</h2>
      {#if prefs.general}
        <div class="tabs" role="tablist" use:onKeys={tabKeys}>
          {#each [['general', 'prefs.general'], ['terms', 'tabs.terms']] as [id, key]}
            <button type="button" role="tab" class:active={prefs.tab === id} aria-selected={prefs.tab === id} onclick={() => (prefs = { ...prefs, tab: id })}>{t(key)}</button>
          {/each}
        </div>
      {/if}
      <div class="pref-pages">
        {#if prefs.general}
          {@const g = prefs.general}
          {@const setG = (change) => (prefs = { ...prefs, general: { ...g, ...change } })}
          {@const off = prefs.tab !== 'general'}
          <div class="pref-page" class:inactive={off} role="tabpanel" aria-label={t('prefs.general')} aria-hidden={off ? 'true' : undefined} inert={off}>
            {@render radios(t('settings.theme'), THEMES.map(([key], i) => [i, t(key)]), g.theme, (theme) => setG({ theme }))}
            <hr class="faint" />
            {@render radios(t('settings.language'), LANGS.map(([code, name]) => [code, name]), g.lang, (lang) => setG({ lang }))}
            <hr class="faint" />
            {@render radios(t('settings.searchScope'), SCOPES.map(([id, key]) => [id, t(key)]), g.scope, (scope) => setG({ scope }))}
            <hr class="faint" />
            <!-- 1.5.4 (dono 15/12): as Linhas com que o programa abre, a ultima Ajustar a janela (como Python e Go); dono
                 16/12: o controle da aba Dados numa linha (as 5 opcoes em lista passavam da janela de 1280 x 800) -->
            <RowLimit id="pref-rows" label={t('prefs.rows')} value={g.rows} pick={(rows) => setG({ rows })} {t} />
            <hr class="faint" />
            <label><input type="checkbox" checked={g.showNull} onchange={(e) => setG({ showNull: e.currentTarget.checked })} />{t('settings.showNull')}</label>
            <hr class="faint" />
            <fieldset class="pref-group">
              <legend>{t('prefs.defaultDir')}</legend>
              <div class="dir-row">
                <input type="text" aria-label={t('prefs.defaultDir')} value={g.defaultDir} oninput={(e) => setG({ defaultDir: e.currentTarget.value })} />
                <button type="button" class="secondary" style:width={pairWidth} onclick={chooseDir}>{t('prefs.choose')}</button>
              </div>
            </fieldset>
          </div>
        {/if}
        {#if prefs.terms}
          {@const p = prefs.terms}
          {@const setP = (change) => (prefs = { ...prefs, terms: { ...p, ...change } })}
          {@const off = !!prefs.general && prefs.tab !== 'terms'}
          <div class="pref-page" class:inactive={off} role={prefs.general ? 'tabpanel' : undefined} aria-label={prefs.general ? t('tabs.terms') : undefined} aria-hidden={off ? 'true' : undefined} inert={off}>
            {@render radios(t('settings.match'), MATCHES.map(([id, key]) => [id, t(key)]), p.match, (match) => setP({ match }), t('match.help'))}
            <hr class="faint" />
            {@render radios(t('scope.label'), SCOPES.map(([id, key]) => [id, t(key)]), p.scope, (scope) => setP({ scope }))}
            <hr class="faint" />
            <fieldset class="pref-group">
              <legend>{t('terms.inputLines')}</legend>
              <label><input type="checkbox" checked={p.ignoreBlank} onchange={(e) => setP({ ignoreBlank: e.currentTarget.checked })} />{t('terms.ignoreBlank')}</label>
              <label><input type="checkbox" checked={p.ignoreDash} onchange={(e) => setP({ ignoreDash: e.currentTarget.checked })} />{t('terms.ignoreDash')}</label>
            </fieldset>
          </div>
        {/if}
      </div>
      <div class="actions">
        <button type="button" class="secondary default close" style:width={pairWidth} onclick={savePrefs}>{t('common.ok')}</button>
        <button type="button" class="secondary" style:width={pairWidth} onclick={() => prefsDialog.close()}>{t('common.cancel')}</button>
      </div>
    {/if}
  </dialog>

  <!-- marcar/desmarcar vale na hora; da para trocar varias colunas e fechar. A grade de caixas tem quantas
       colunas couberem (1 a 6) pelo nome mais longo; so rola na vertical. Mostrar/Ocultar todas: so as listadas -->
  <dialog
    bind:this={columnsDialog}
    class="columns"
    aria-labelledby="columns-title"
    onclose={() => (columnSearch = '')}
    onkeydown={(e) => {
      // Enter fecha de qualquer lugar (o filtro, uma caixa), como nas outras caixas; num botao, ele faz o seu (TA-D5)
      if (e.key !== 'Enter' || e.target.closest('button')) return;
      e.preventDefault();
      columnsDialog.close();
    }}
    style="--cell: {columnCellWidth(columns)}"
  >
    <button type="button" class="dialog-x" aria-label={t('common.close')} title={t('common.close')} onclick={() => columnsDialog.close()}>✕</button>
    <h2 id="columns-title">{t('columns.title', { table: selectedTable })}</h2>
    <div class="col-top">
      <input
        class="column-search"
        type="search"
        bind:value={columnSearch}
        aria-label={t('columns.search')}
        placeholder={t('columns.search')}
      />
      <span>{t('columns.count', { shown: shownColumns.length, total: columns.length })}</span>
    </div>
    <div class="column-list" role="group" aria-label={t('columns.list')}>
      {#each listedColumns as col (col.name)}
        <!-- so o nome, como o Python (TA-A11) -->
        <label>
          <input
            type="checkbox"
            checked={!hidden.has(col.name)}
            disabled={!hidden.has(col.name) && shownColumns.length === 1}
            onchange={() => setHidden(toggleShown(hidden, col.name, columns.length))}
          />
          <span>{col.name}</span>
        </label>
      {:else}
        <p class="none">{t('columns.none')}</p>
      {/each}
    </div>
    <div class="actions">
      <button type="button" class="secondary" onclick={() => setHidden(setListed(hidden, listedColumns.map((c) => c.name), false))}>{t('columns.showAll')}</button>
      <button type="button" class="secondary" onclick={() => setHidden(setListed(hidden, listedColumns.map((c) => c.name), true, columns.length))}>{t('columns.hideAll')}</button>
      <button type="button" class="secondary default close" onclick={() => columnsDialog.close()}>{t('common.close')}</button>
    </div>
  </dialog>

  <!-- Esc = Cancelar a exportacao (o dialogo fecha quando ela para) -->
  <dialog
    bind:this={progressDialog}
    class="progress"
    aria-labelledby="progress-title"
    oncancel={(e) => {
      e.preventDefault();
      cancelProgress();
    }}
  >
    {#if progress}
      <!-- como o Python (padrao dos dialogos): Exportar, Salvar ou Pesquisar termos; o arquivo e o item; numeros com
           milhar; o X (Fechar, como o do Go) = Cancelar -->
      <button type="button" class="dialog-x" aria-label={t('common.close')} title={t('common.close')} onclick={cancelProgress}>✕</button>
      <h2 id="progress-title">{t(progress.title)}</h2>
      <progress max={progress.total || 1} value={progress.total ? progress.done : 0}></progress>
      <div class="progress-text">
        <p>{progressText(progress, progress.item, progress.total ? progress.done + 1 : 0)}</p>
        <p class="ghost" aria-hidden="true">{progressText({ ...progress, total: tables.length }, progress.terms ? longest : longestExport, tables.length)}</p>
      </div>
      <div class="actions">
        <button type="button" class="secondary default" onclick={cancelProgress}>{t('common.cancel')}</button>
      </div>
    {/if}
  </dialog>

  <!-- dono 16/12 (pedido 102): "Como a pesquisa compara", o ? da linha do Exato | Contem da Pesquisa Avancada: a dica dos modos,
       os 6 exemplos da caixa vazia numa tabela (Modo | Termo | Acha | Nao acha) e as regras; Fechar (o foco: Enter), o X e
       o Esc fecham -->
  <dialog bind:this={howDialog} class="how" aria-labelledby="how-title">
    <button type="button" class="dialog-x" aria-label={t('common.close')} title={t('common.close')} onclick={() => howDialog.close()}>✕</button>
    <h2 id="how-title">{t('terms.how')}</h2>
    <p>{t('match.help')}</p>
    <table>
      <thead>
        <tr>{#each ['terms.colMode', 'terms.colTerm', 'terms.colFinds', 'terms.colMisses'] as key}<th>{t(key)}</th>{/each}</tr>
      </thead>
      <tbody>
        {#each MATCHES as [id, key]}
          {#each TERM_EXAMPLES[id] as [term, finds, misses]}
            <tr><td>{t(key)}</td><td>{term}</td><td>{cellsText(t, finds)}</td><td>{cellsText(t, misses)}</td></tr>
          {/each}
        {/each}
      </tbody>
    </table>
    <ul>
      {#each ['terms.howLines', 'terms.howIgnored', 'terms.howNumbers', 'terms.howWhere'] as key}<li>{t(key)}</li>{/each}
    </ul>
    <div class="actions">
      <button type="button" class="secondary default close" onclick={() => howDialog.close()}>{t('common.close')}</button>
    </div>
  </dialog>

<style>
  /* decisao 15 do padrao (dono 01/12): texto, campos e botoes a 20 px das 4 bordas; os botoes no canto de baixo a
     direita a 20 px das duas bordas, 8 px entre eles (.actions); o X a 10 px da direita (TA-A14: eram 20 x 24).
     Dono 16/12 (pedido 108, opcao 1 do questionario): a faixa de titulo de uma janela, com a linha de baixo
     (--dialog-head), e o corpo --dialog-gap abaixo da linha. Dono 16/12 (spec_x_prefs, a amostra aprovada): o ✕ com a
     ponta direita a --x-right da borda de dentro, o padding --x-pad dos lados e o clique com --x-hit de altura; no meio
     da faixa a linha de base dele (Segoe UI 14 px) caia --x-baseline abaixo de um px inteiro da caixa: com a caixa numa
     fracao de px (centrada na janela) a tinta descia 1 px. Subida desse tanto, ela fica nas linhas 11 a 20 da caixa,
     como na amostra, em qualquer posicao */
  dialog {
    --dialog-edge: 20px;
    --dialog-head: 32px;
    --dialog-gap: 16px;
    --dialog-radius: 8px;
    --x-right: 10px;
    --x-pad: 8px;
    --x-hit: 24px;
    --x-baseline: 0.703125px;
    max-width: 640px;
    padding: var(--dialog-edge);
    background: var(--surface);
    color: var(--text);
    border: 1px solid var(--border);
    border-radius: var(--dialog-radius);
    user-select: text;
  }

  dialog::backdrop {
    background: rgb(0 0 0 / 0.45);
  }

  /* a faixa: de borda a borda, no fundo da janela (--bg), a linha de 1 px na cor da borda, os cantos de cima no raio de
     dentro da caixa; o titulo a 20 px da esquerda, no meio da altura (o peso normal vem do h2 do app.css). O 1o elemento
     do corpo junta a margem dele com a de baixo da faixa: o corpo fica a 16 px da linha */
  dialog h2 {
    display: flex;
    align-items: center;
    box-sizing: border-box;
    min-height: var(--dialog-head);
    margin: calc(-1 * var(--dialog-edge)) calc(-1 * var(--dialog-edge)) var(--dialog-gap);
    padding: 0 var(--dialog-edge);
    background: var(--bg);
    border-bottom: 1px solid var(--border);
    border-radius: calc(var(--dialog-radius) - 1px) calc(var(--dialog-radius) - 1px) 0 0;
  }

  dialog p {
    margin: 8px 0;
    overflow-wrap: anywhere;
  }

  dialog button {
    display: block;
    margin: 16px 0 0 auto;
  }

  /* progresso: do texto mais largo do trabalho (dono 17/12: nao muda de tamanho com o nome de cada tabela), de 460 ate
     640 px de texto, como Go e Python (antes crescia ate a janela); o mais longo quebra a linha; o Cancelar a direita.
     74 px: 32 de folga, 40 de margem e 2 de borda (content-box) */
  dialog.progress {
    --progress-min: 460px;
    --progress-max: 640px;
    position: relative;
    width: max-content;
    min-width: var(--progress-min);
    max-width: min(var(--progress-max), calc(100vw - 74px));
  }

  /* o texto de agora e o mais largo do trabalho (invisivel) na mesma celula: a caixa fica do tamanho do maior */
  .progress-text {
    display: grid;
  }

  .progress-text > p {
    grid-area: 1 / 1;
  }

  .progress-text > .ghost {
    visibility: hidden;
  }

  dialog.progress .actions {
    justify-content: flex-end;
    margin-top: 16px;
  }

  /* Sobre: do tamanho do conteudo (a linha mais longa ao lado do icone), como o Python, ate a janela (TA-A10). O titulo
     fica no bloco das linhas (o leitor de tela le os dois juntos) e vai para a faixa por cima (pedido 108): o corpo
     comeca embaixo dela */
  dialog.about {
    position: relative;
    width: max-content;
    max-width: calc(100vw - 74px);
    padding-top: calc(var(--dialog-head) + var(--dialog-gap));
  }

  dialog.about h2 {
    position: absolute;
    inset: 0 0 auto;
    margin: 0;
  }

  dialog.about .actions,
  dialog.how .actions {
    margin-top: 16px;
  }

  /* o icone a esquerda, alinhado em cima, 16 px ate o texto (como o Python) */
  dialog.about .about-body {
    display: flex;
    align-items: flex-start;
    gap: 16px;
  }

  dialog.about .about-icon {
    flex-shrink: 0;
  }

  /* Sobre: uma linha por informacao, texto simples (secao 18 b) */
  dialog.about p {
    margin: 4px 0;
  }

  dialog.about .links a {
    color: var(--mark);
    text-decoration: underline;
    cursor: pointer;
  }

  dialog.about .links a:focus-visible {
    outline: 2px solid var(--mark);
    outline-offset: 2px;
  }

  /* "Como a pesquisa compara" (dono 16/12, pedido 102): ate 640 px e nunca alem da janela (74 px: 32 de folga, 40 de
     margem e 2 de borda, como a pergunta); os exemplos com a moldura, os titulos e a listra das grades; as regras numa
     lista; o Fechar a direita, como o do Sobre */
  dialog.how {
    position: relative;
    max-width: min(640px, calc(100vw - 74px));
  }

  dialog.how table {
    margin: 8px 0;
    border: 1px solid var(--border);
    border-radius: 4px;
    border-spacing: 0;
    background: var(--list);
  }

  dialog.how :is(th, td) {
    padding: 3px 10px;
    border-bottom: 1px solid var(--line);
    font-weight: 400;
    text-align: left;
  }

  dialog.how tr:last-child td {
    border-bottom: none;
  }

  dialog.how tbody tr:nth-child(even) {
    background: var(--row-alt);
  }

  dialog.how ul {
    margin: 8px 0;
    padding-left: 20px;
  }

  /* Colunas: ~65% da janela (420 a 900 px), ate 70% da altura; titulo, busca e botoes fixos, so a lista rola */
  dialog.columns {
    --columns-gap: 10px;
    position: relative;
    box-sizing: border-box;
    width: clamp(420px, 65vw, 900px);
    max-width: calc(100vw - 32px);
    max-height: 70vh;
  }

  dialog.columns[open] {
    display: flex;
    flex-direction: column;
    gap: var(--columns-gap);
  }

  /* na coluna as margens nao se juntam: o vao dela ja conta nos 16 px da faixa ate a busca (pedido 108) */
  dialog.columns h2 {
    margin-bottom: calc(var(--dialog-gap) - var(--columns-gap));
  }

  /* janela de 720: o Fechar que nao cabe desce, a direita; o contador numa linha so */
  dialog.columns .actions {
    flex-wrap: wrap;
    white-space: nowrap;
  }

  .col-top {
    display: flex;
    align-items: center;
    gap: 12px;
    color: var(--muted);
    white-space: nowrap;
  }

  .column-search {
    flex: 1;
    min-width: 0;
    padding: 4px 8px;
  }

  dialog .actions {
    display: flex;
    align-items: center;
    gap: 8px;
    color: var(--muted);
  }

  /* os botoes nao encolhem: com a mesma largura (sameSize) a caixa cresce para caber, nunca aperta um deles */
  dialog .actions button {
    flex-shrink: 0;
    margin: 0;
    padding: 4px 12px;
  }

  dialog .actions .close {
    margin-left: auto;
  }

  /* grade responsiva: cada caixa tem a largura do nome mais longo (--cell, de columnCellWidth), de 1 a 6 por linha; dono
     17/12, como o Go (.col-list): 12 px entre as colunas e o respiro de 8 e 10 px dentro da moldura */
  .column-list {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(min(100%, max(var(--cell), calc((100% - 5 * 12px) / 6))), 1fr));
    align-content: start;
    gap: 2px 12px;
    box-sizing: border-box; /* os 80 px com o respiro e a borda, como o .col-list do Go (eram 98 na foto do build 21) */
    min-height: 80px;
    padding: 8px 10px;
    overflow: hidden auto;
    border: 1px solid var(--border);
    border-radius: 4px;
  }

  /* dono 17/12, Colunas pelo Go: a caixinha a 11 px da borda (respiro 10 + borda), 6 px ate o nome (eram 26 e 8) */
  .column-list label {
    display: flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
    padding: 2px 0;
    border-radius: 4px;
    color: var(--text);
    font-size: inherit;
    font-weight: 400;
    cursor: pointer;
  }

  /* nome inteiro, sem reticencias: nome maior que a caixa quebra a linha */
  .column-list label input {
    flex: none;
    margin: 0;
  }

  .column-list label span {
    min-width: 0;
    overflow-wrap: anywhere;
  }

  .column-list label:hover {
    background: var(--row-hover);
  }

  .column-list .none {
    grid-column: 1 / -1;
    margin: 8px;
    color: var(--muted);
  }

  /* a barra a 16 px da faixa (pedido 108: a margem da faixa; eram 4 + 12 abaixo do titulo), em bloco: na linha de texto
     ela descia 4 px */
  dialog.progress progress {
    display: block;
    width: 100%;
  }

  dialog.x11 {
    position: relative;
    width: 520px;
  }

  dialog.x11 p {
    margin: 4px 0;
  }

  /* comando selecionavel, em fonte de codigo, com o botao Copiar ao lado */
  dialog.x11 .command {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: 8px;
    margin-top: 10px;
  }

  dialog.x11 code {
    padding: 2px 6px;
    border: 1px solid var(--border);
    border-radius: 4px;
    font-family: inherit;
    user-select: all;
  }

  /* Copiar com a altura e a largura do OK (29 px, sameSize): so sem a margem dos botoes de caixa (TA-D3) */
  dialog.x11 .command button {
    flex-shrink: 0;
    margin: 0;
  }

  dialog.x11 .actions {
    margin-top: 16px;
  }

  dialog.x11 .actions a {
    color: var(--mark);
  }

  /* pergunta com botoes (sair, exportacao em andamento, tabela inteira ou linhas encontradas): titulo, frase e os
     botoes numa linha, os da direita lado a lado */
  /* a caixa cresce ate caber a linha dos botoes (3 botoes de "Solo las 12.345 filas encontradas"); na janela estreita a
     linha quebra e o que nao cabe desce, alinhado a direita: nada sai da caixa (TA-D1, o mesmo defeito do Go). 74 px:
     32 de folga ate a janela, mais 40 de margem e 2 de borda, que ficam fora da largura (content-box) */
  dialog.ask {
    position: relative;
    width: max-content;
    min-width: 460px;
    max-width: calc(100vw - 74px);
  }

  /* a frase quebra em 460 px, como no Python: so a linha de botoes alarga a caixa; 6 px abaixo do titulo e 14 acima
     dos botoes, como o Go (a caixa de sair com 130 px nos dois; eram 134) */
  dialog.ask p {
    max-width: 460px;
    margin-top: 6px;
  }

  /* as duas perguntas ao sair: 580 px (538 de texto + 40 + 2), 1 linha em en/es com mdb2sql_test (dono 13/12), as 4 */
  dialog.ask.exit {
    min-width: min(538px, calc(100vw - 74px)); /* janela estreita: o limite da janela, como o Go (min com 100%) */
  }

  /* dono 16/12 16h30: as duas com a faixa e o titulo, como toda caixa (o "sem faixa" das 15h saiu), a frase 16 px abaixo
     da linha */
  dialog.ask.exit p {
    max-width: 538px;
  }

  /* inteiros que nao cabem no SQLite (dono 28/12): as linhas do texto como vieram; o maior valor de 128 bits e o limite
     (471 px) cabem numa linha, nos mesmos 538 px */
  dialog.ask.wide p {
    max-width: 538px;
    white-space: pre-line;
  }

  dialog.ask .actions {
    flex-wrap: wrap;
    justify-content: flex-end;
    margin-top: 14px;
  }

  /* X do dialogo: fecha sem escolher, como o Esc (decisao 11: toda caixa tem); no meio da faixa, sem a linha (pedido 108).
     Dono 16/12 (spec_x_prefs, a amostra aprovada): o ✕ na letra do texto, sem borda, a ponta direita a --x-right da borda
     de dentro; o clique com --x-hit de altura no meio da faixa */
  dialog .dialog-x {
    position: absolute;
    z-index: 1; /* por cima do titulo do Sobre, que vai para a faixa por cima da caixa */
    top: calc((var(--dialog-head) - 1px) / 2 - var(--x-baseline));
    right: calc(var(--x-right) - var(--x-pad));
    translate: 0 -50%;
    height: var(--x-hit);
    margin: 0;
    padding: 0 var(--x-pad);
    border: 0;
    background: none;
    color: var(--muted);
    font-size: inherit;
    font-weight: 400;
    line-height: 1.4;
  }

  dialog .dialog-x:hover {
    color: var(--text);
  }

  /* o anel do foco pelo teclado dentro do clique: a 2 px da borda da caixa ele saia cortado */
  dialog .dialog-x:focus-visible {
    outline-offset: -2px;
  }

  /* foco inicial sempre visivel no botao padrao (o showModal veio de clique, nao de teclado); sem cor de destaque, o
     padrao aparece pelo foco (decisao 3): dono 14/12, so a propria borda um pouco mais forte (a cor apagada do texto),
     sem anel em volta, como as outras 3; o Tab leva essa borda ao botao com o foco (o x e as abas ficam com o anel) */
  dialog button:not(.dialog-x):not([role='tab']):focus {
    outline: none;
    border-color: var(--muted);
  }

  /* Preferencias: um item por linha embaixo do titulo do grupo; a caixa inteira com no minimo 340 px (as da aba) ou 460
     (Configuracoes), como o Python (decisao 14) */
  dialog.prefs {
    position: relative;
    box-sizing: border-box;
    min-width: 340px;
  }

  dialog.prefs.settings {
    min-width: 460px;
  }

  dialog.prefs .tabs {
    display: flex;
    margin: 12px 0 4px;
  }

  /* as duas paginas na mesma celula: a caixa fica do tamanho da maior, a inativa invisivel */
  .pref-pages {
    display: grid;
  }

  .pref-pages > .pref-page {
    grid-area: 1 / 1;
  }

  .pref-page.inactive {
    visibility: hidden;
  }

  .pref-page {
    display: flex;
    flex-direction: column;
    gap: 6px;
    margin: 12px 0 28px; /* 28 px ate o OK, como no Go e no Python */
  }

  /* as da aba nao tem as abas: a 1a linha a 16 px da faixa, como nas outras caixas (os 12 px sao o vao abaixo das abas) */
  dialog.prefs:not(.settings) .pref-page {
    margin-top: 0;
  }

  /* os itens no texto normal (o label do app e cinza e em negrito), como no Python e no Go */
  .pref-page label {
    display: flex;
    align-items: center;
    gap: 8px;
    color: var(--text);
    font-weight: 400;
  }

  /* as abas da janela encostadas a esquerda: sem a margem automatica dos botoes de dialogo */
  dialog.prefs .tabs button {
    margin: 0;
  }

  .pref-group {
    display: flex;
    flex-direction: column;
    gap: 6px;
    margin: 0;
    padding: 0;
    border: 0;
  }

  .pref-group legend {
    padding: 0 0 4px;
    color: var(--muted);
  }

  /* pasta padrao: o campo com a largura da linha e o Escolher... a direita, 8 px entre eles (como os botoes da caixa) */
  .dir-row {
    display: flex;
    gap: 8px;
  }

  .dir-row input {
    flex: 1;
    min-width: 0;
  }

  .dir-row button {
    flex-shrink: 0;
    margin: 0;
  }
</style>
