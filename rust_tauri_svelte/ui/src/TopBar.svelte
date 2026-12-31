<script>
  // NIVEL BASICO: Faixa de cima: a barra de menus e a linha do caminho do banco, com Abrir... e Exportar... Os botoes
  // da barra e da Pesquisa Avancada tem a largura medida aqui (sameWidth, pairWidth: estado do App)
  import Menu from './Menu.svelte';
  import { barKeys, onKeys } from './keys.js';
  import { sameButtonWidth } from './grid.js';
  import { LANGS, translator } from './i18n.js';
  import { EXPORT_MENU, MENUS } from './menus.js';

  let { t, openMenu, toggleMenu, commands, run, subPath = $bindable(), dbPath = $bindable(), openDatabase, browse, busy, openedPath, sameWidth = $bindable(), pairWidth = $bindable() } = $props();

  // secao 22: os botoes da barra de cima e da Pesquisa Avancada com uma largura so, a do maior texto deles nos 3
  // idiomas + 32 px com a borda (medida uma vez: o texto num clone invisivel do Abrir..., sem margem nem borda),
  // nunca a do proprio texto. O par OK/Cancelar das Preferencias: o maior dos dois, nunca menos que os da barra
  // (padrao dos dialogos, decisao 2)
  const SAME_KEYS = ['file.open', 'header.export', 'terms.clear', 'common.back', 'terms.search', 'terms.preferences', 'terms.copyRows', 'file.save', 'status.copy', 'sql.templates', 'sql.run'];
  const PAIR_KEYS = ['common.ok', 'common.cancel'];
  function measureSame(button) {
    const probe = button.cloneNode(false);
    probe.style.cssText = 'position: absolute; visibility: hidden; width: auto; padding: 0; border: 0';
    button.after(probe);
    const widths = (keys) =>
      LANGS.flatMap(([code]) =>
        keys.map((key) => {
          probe.textContent = translator(code)(key);
          return probe.getBoundingClientRect().width;
        }),
      );
    sameWidth = `${sameButtonWidth(widths(SAME_KEYS))}px`;
    pairWidth = `${sameButtonWidth(widths([...PAIR_KEYS, ...SAME_KEYS]))}px`;
    probe.remove();
  }
  let pathFocused = $state(false); // campo do caminho em edicao: mostra o texto inteiro, sem cortar o comeco
</script>

  <div class="menubar" role="menubar" aria-label={t('menu.main')} use:onKeys={barKeys}>
    {#each MENUS as [id, text, items]}
      <div class="menu-root">
        <button type="button" role="menuitem" aria-haspopup="menu" aria-expanded={openMenu === id} onclick={(e) => toggleMenu(e, id)}>{t(text)}</button>
        {#if openMenu === id}
          <Menu {items} label={t(text)} {commands} {run} {t} bind:subPath />
        {/if}
      </div>
    {/each}
  </div>

  <!-- topo (BRIEF secao 14): o caminho ocupa a linha, Abrir... (a caixa de escolher arquivo, = Arquivo > Abrir...) e
       Exportar... a direita; Enter no campo abre o caminho digitado (vazio: a caixa); arrastar um arquivo tambem abre -->
  <header>
    <form onsubmit={openDatabase}>
      <div class="path">
        <input
          id="db-path"
          type="text"
          class:elided={!pathFocused && dbPath}
          bind:value={dbPath}
          aria-label={t('header.database')}
          placeholder={t('header.placeholder')}
          spellcheck="false"
          autocomplete="off"
          onfocus={() => (pathFocused = true)}
          onblur={() => (pathFocused = false)}
        />
        {#if !pathFocused && dbPath}
          <!-- caminho maior que o campo perde o comeco (com ...), nunca o nome do arquivo (ElideLeft do Zig) -->
          <span class="path-view" aria-hidden="true"><bdi dir="ltr">{dbPath}</bdi></span>
        {/if}
      </div>
      <button type="button" class="secondary" style:width={sameWidth} use:measureSame onclick={browse} disabled={busy}>{t('file.open')}</button>
      <div class="menu-root">
        <button
          type="button"
          class="secondary"
          style:width={sameWidth}
          aria-haspopup="menu"
          aria-expanded={openMenu === 'export'}
          disabled={busy || !openedPath}
          onclick={(e) => toggleMenu(e, 'export')}>{t('header.export')}</button
        >
        {#if openMenu === 'export'}
          <Menu items={EXPORT_MENU} cls="end" label={t('file.export')} {commands} {run} {t} bind:subPath />
        {/if}
      </div>
    </form>
  </header>

<style>
  /* faixa de cima do mockup v8 (revisao 1.4.1, y da area interna): menu de 0 a 31 (30 + a linha), barra do caminho de
     31 a 78 (campo e botoes de 29 px em y=40), abas em y=86, rotulo em y=134, caixa dos termos em y=160 */
  .menubar {
    display: flex;
    align-items: center;
    gap: 0;
    height: 30px;
    margin: 0 -16px;
    padding: 0 8px;
    background: var(--surface);
    border-bottom: 1px solid var(--border);
  }

  .menubar > .menu-root > button {
    background: none;
    border-color: transparent;
    color: var(--text);
    font-weight: 400;
    padding: 4px 6px;
  }

  .menubar > .menu-root > button:hover,
  .menubar > .menu-root > button[aria-expanded='true'] {
    background: var(--row-hover);
  }

  /* 9 + 29 + 8 + a linha = 47 px (os 46 e a linha do mockup v8); a margem de -10 px anula o gap da .app em cima e
     embaixo e a de -16 px leva a linha fina de ponta a ponta da janela, como no Go */
  header {
    display: flex;
    align-items: center;
    margin: -10px -16px;
    padding: 9px 16px 8px;
    border-bottom: 1px solid var(--border);
  }

  form {
    display: flex;
    flex: 1;
    align-items: center;
    gap: 8px;
  }

  /* campo do caminho: ocupa a linha ate os botoes */
  .path {
    position: relative;
    display: flex;
    flex: 1;
    min-width: 0;
  }

  /* fora de foco o texto do campo fica por baixo do .path-view, na mesma letra e no mesmo recuo */
  .path input.elided {
    color: transparent;
  }

  /* ElideLeft: em rtl o que nao cabe sai pelo comeco, com "..." ali; o <bdi> mantem o caminho na ordem normal */
  .path-view {
    position: absolute;
    top: 50%;
    right: 11px;
    left: 11px;
    overflow: hidden;
    direction: rtl;
    text-align: left;
    text-overflow: ellipsis;
    white-space: nowrap;
    pointer-events: none;
    transform: translateY(-50%);
  }

  form input {
    flex: 1;
    min-width: 0;
    margin: 0;
  }
</style>
