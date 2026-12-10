<script>
  // NIVEL BASICO: Um menu aberto (barra de menus, Exportar... do topo e da Pesquisa Avancada) com os submenus. cls: as
  // classes a mais da caixa (end: abre para a esquerda; up: abre para cima); subPath: os submenus abertos (App.svelte)
  import { menuKeys, onKeys } from './keys.js';
  let { items, cls = '', label, commands, run, t, subPath = $bindable() } = $props();

  // submenu ao lado do item; sem lugar a direita, abre para a esquerda
  const beside = (node) => {
    if (node.getBoundingClientRect().right > innerWidth - 4) node.classList.add('left');
  };
</script>

<!-- itens de um menu (e, dentro deles, os submenus): a arvore vem de menus.js e o que cada id faz, de `commands`. A
     lista de exportacao e uma so, mostrada pelo menu Arquivo e pelo botao Exportar... do topo -->
{#snippet menuItems(items, depth)}
  {@const checks = items.some((item) => item !== '-' && commands[item[0]]?.on !== undefined)}
  {#each items as item}
    {#if item === '-'}
      <div class="separator" role="separator"></div>
    {:else}
      {@const [id, text, extra] = item}
      {@const command = commands[id] ?? {}}
      {#if Array.isArray(extra)}
        <div class="submenu-root" role="none" onmouseenter={() => (subPath = [...subPath.slice(0, depth), id])}>
          <button
            type="button"
            role="menuitem"
            aria-haspopup="menu"
            aria-expanded={subPath[depth] === id}
            disabled={command.off}
            onclick={(e) => {
              e.stopPropagation(); // o clique abre o submenu, nao fecha o menu
              subPath = [...subPath.slice(0, depth), id];
            }}
          >
            {#if checks}<span class="check"></span>{/if}{t(text)} <span class="arrow">▸</span>
          </button>
          {#if subPath[depth] === id && !command.off}
            <div class="dropdown sub" role="menu" aria-label={t(text)} use:beside>{@render menuItems(extra, depth + 1)}</div>
          {/if}
        </div>
      {:else}
        <button
          type="button"
          role={command.on === undefined ? 'menuitem' : command.radio ? 'menuitemradio' : 'menuitemcheckbox'}
          aria-checked={command.on}
          disabled={command.off}
          onmouseenter={() => (subPath = subPath.slice(0, depth))}
          onclick={() => run(id)}
        >
          {#if checks}<span class="check">{command.on ? (command.radio ? '●' : '✓') : ''}</span>{/if}{t(text)}{#if extra}<kbd>{t(extra)}</kbd>{/if}
        </button>
      {/if}
    {/if}
  {/each}
{/snippet}

<div class={['dropdown', cls]} role="menu" aria-label={label} use:onKeys={menuKeys}>{@render menuItems(items, 0)}</div>

<style>
  .dropdown {
    position: absolute;
    z-index: 20;
    top: 100%;
    left: 0;
    display: flex;
    flex-direction: column;
    min-width: 240px;
    padding: 4px;
    background: var(--surface);
    border: 1px solid var(--border);
    border-radius: 4px;
    box-shadow: 0 6px 18px rgb(0 0 0 / 0.3);
  }

  .dropdown button {
    display: flex;
    align-items: center;
    background: none;
    border-color: transparent;
    color: var(--text);
    font-weight: 400;
    text-align: left;
  }

  /* atalho e seta do submenu na ponta direita do item, como no menu da grade */
  .dropdown kbd,
  .dropdown .arrow {
    margin-left: auto;
    padding-left: 16px;
    color: var(--muted);
    font: inherit;
  }

  /* submenu (Arquivo > Exportar, os formatos de cada exportacao, Tema, Idioma...): abre ao lado do item, do tamanho
     dos textos; sem lugar a direita, abre para a esquerda */
  .submenu-root {
    position: relative;
    display: flex;
    flex-direction: column;
  }

  .dropdown.sub {
    top: -5px;
    left: 100%;
    min-width: 120px;
  }

  .dropdown.sub:global(.left) {
    right: 100%;
    left: auto;
  }

  .dropdown button:hover:not(:disabled),
  .dropdown button:focus-visible {
    background: var(--row-hover);
    outline: none; /* dono 10/12: o item com o foco mostra so o fundo, sem anel */
  }

  .dropdown .separator {
    margin: 4px 0;
    border-top: 1px solid var(--border);
  }

  .check {
    display: inline-block;
    width: 1.4em;
    color: var(--mark);
  }

  /* menu do botao Exportar... (no fim da linha): abre para a esquerda, dentro da janela */
  .dropdown.end {
    right: 0;
    left: auto;
  }

  .dropdown.up {
    top: auto;
    bottom: 100%;
  }
</style>
