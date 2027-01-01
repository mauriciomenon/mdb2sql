<script>
  // NIVEL BASICO: Embaixo: o painel do Log (aberto pelas setas ou Exibir > Log) e a barra de status com a linha
  // mais importante, os nao lidos, as colunas ocultas e o modo de leitura. O log e a barra sao estado do App
  let { t, logOpen, setLog, copyLog, clearLog, log, logText, headline, unread, hidden, source, converted, openStatusMenu, opening, openWork, cancelOpen, waiting, busy } = $props();
  // dono 09/12: SQL e Todas as tabelas tambem mostram a barra depois de 1 s, como nas outras 3
  let late = $state(false);
  $effect(() => {
    late = false;
    if (!busy) return;
    const timer = setTimeout(() => (late = true), 1000);
    return () => clearTimeout(timer);
  });

  let logArea = $state();
  // o log rola sozinho para a ultima mensagem
  $effect(() => {
    logText;
    if (logArea) logArea.scrollTop = logArea.scrollHeight;
  });
</script>

  {#if logOpen}
    <section class="log" aria-labelledby="log-title">
      <div class="log-bar">
        <button type="button" class="log-toggle" title={t('log.hide')} aria-label={t('log.hide')} aria-expanded="true" onclick={() => setLog(false)}>{@render chevron(false)}</button>
        <h2 id="log-title">{t('log.title')}</h2>
        <span class="log-actions">
          <button type="button" class="secondary" onclick={copyLog} disabled={!log.length}>{t('log.copyAll')}</button>
          <button type="button" class="secondary" onclick={clearLog} disabled={!log.length}>{t('terms.clear')}</button>
        </span>
      </div>
      <textarea bind:this={logArea} readonly value={logText} aria-labelledby="log-title" spellcheck="false"></textarea>
    </section>
  {/if}

  <!-- a esquerda a seta do log (desenhada como a do Python, dono 10/12: 10 x 6 px, traco de ~1 px) e a linha mais importante
       (erro > aviso > acao; clique nela abre o log); a direita os erros/avisos nao lidos, as colunas ocultas e o modo de leitura -->
  {#snippet chevron(up)}<svg width="10" height="6" viewBox="0 0 10 6" aria-hidden="true" style="display: block"><path d={up ? 'M.6 5.4 5 1l4.4 4.4' : 'M.6 .6 5 5l4.4-4.4'} fill="none" stroke="currentColor" stroke-width="1.25" /></svg>{/snippet}
  <footer
    class="statusbar"
    class:error={headline.level === 'error'}
    class:warning={headline.level === 'warning'}
    role="status"
    aria-live="polite"
    oncontextmenu={openStatusMenu}
  >
    <button
      type="button"
      class="log-toggle"
      title={t(logOpen ? 'log.hide' : 'log.show')}
      aria-label={t(logOpen ? 'log.hide' : 'log.show')}
      aria-expanded={logOpen}
      onclick={() => setLog(!logOpen)}>{@render chevron(!logOpen)}</button
    >
    <button type="button" class="message" title={headline.full} onclick={() => setLog(true)}>{headline.text}</button>
    {#if opening}
      <!-- abrindo um arquivo (decisao 5): o progresso e um Cancelar com cara de texto, so enquanto abre; a tela fica livre -->
      {#if openWork?.total}<progress aria-label={headline.text} max={openWork.total} value={openWork.done}></progress>{:else}<progress aria-label={headline.text}></progress>{/if}
      <button type="button" class="open-cancel" onclick={cancelOpen}>{t('common.cancel')}</button>
    {:else if waiting || late}<progress aria-label={waiting ? t('data.loading', { table: waiting }) : headline.text}></progress>
    {/if}
    {#if unread.length}<span class="badge" title={t('log.unread', { count: unread.length })}>{unread.length}</span>{/if}
    {#if hidden.size}<span class="source">{t(hidden.size === 1 ? 'status.hiddenOne' : 'status.hiddenMany', { count: hidden.size })}</span>{/if}
    {#if source}<span class="source" title={t('status.viaTip')}>{t(converted ? 'status.viaConverted' : 'status.via', { source })}</span>{/if}
  </footer>

<style>
  /* View > Log: mensagens da sessao, selecionaveis (Ctrl+C) */
  .log {
    display: flex;
    flex-direction: column;
    gap: 4px;
  }

  .log-bar {
    display: flex;
    align-items: center;
    gap: 6px;
  }

  .log-bar button {
    padding: 2px 10px;
    font-weight: 400;
  }

  /* Copiar tudo e Limpar: a largura do maior, a 8 px um do outro como os botoes das outras barras */
  .log-actions {
    display: grid;
    grid-auto-flow: column;
    grid-auto-columns: 1fr;
    gap: 8px;
  }

  /* ~10% da altura, de 3 linhas a 25%; a borda de baixo do campo redimensiona; fonte de codigo no minimo do app */
  .log textarea {
    height: 10vh;
    min-height: calc(3 * 1.4em + 10px);
    max-height: 25vh;
    padding: 4px 8px;
    resize: vertical;
    font-family: inherit;
    font-size: inherit;
    line-height: 1.4;
    white-space: pre;
  }

  /* cabecalho do log compacto (rotulo do tamanho dos outros rotulos), para o painel ficar baixo */
  .log-bar h2 {
    margin-right: auto;
    color: var(--muted);
    font-size: inherit;
  }

  /* seta de abrir/recolher o log: discreta, sem caixa, no meio da altura da linha */
  .log-toggle {
    align-self: stretch;
    padding: 0 6px;
    border: 0;
    background: none;
    color: var(--muted);
  }

  .log-toggle:hover,
  .open-cancel:hover {
    color: var(--text);
  }

  /* abertura de um arquivo: o progresso e o Cancelar discreto (texto da barra, sem fundo nem cor) */
  .statusbar progress {
    width: 120px;
    accent-color: var(--mark); /* dono 17/12: a linha fina das 4 na cor do traco fino (antes o azul do Chromium) */
  }

  .open-cancel {
    padding: 0 6px;
    border-color: transparent;
    background: none;
    color: inherit;
    font: inherit;
  }

  .statusbar {
    display: flex;
    align-items: center;
    gap: 16px;
    margin-top: calc(var(--tight) - 10px); /* a caixa, padrao das 4 (dono 10/12), a --tight da linha de baixo (.app: gap 10 px) */
    padding: 4px 10px;
    border-radius: 4px;
    background: var(--surface);
    border: 1px solid var(--border);
    color: var(--muted);
    font-size: inherit;
  }

  .statusbar.error {
    background: var(--error-bg);
    border-color: var(--error-text);
    color: var(--error-text);
  }

  .statusbar .message {
    flex: 1;
    padding: 0;
    border: none;
    background: none;
    color: inherit;
    font: inherit;
    text-align: left;
    /* uma linha so, cortada no fim com "…"; o texto inteiro na dica e no log (padrao dos dialogos, decisao 7) */
    min-width: 0;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    cursor: pointer;
  }

  .statusbar.warning {
    background: var(--warn-bg);
    border-color: var(--warn-text);
    color: var(--warn-text);
  }

  /* contador de erros/avisos nao lidos: numero na cor do fundo sobre um circulo na cor do texto da barra */
  .statusbar .badge {
    padding: 0 7px;
    border-radius: 999px;
    background: var(--muted);
    color: var(--surface);
    font-weight: 600;
  }

  .statusbar.error .badge {
    background: var(--error-text);
    color: var(--error-bg);
  }

  .statusbar.warning .badge {
    background: var(--warn-text);
    color: var(--warn-bg);
  }

  /* colunas ocultas e modo de leitura no texto da barra, sem destaque (como no Go) */
  .statusbar .source {
    white-space: nowrap;
  }
</style>
