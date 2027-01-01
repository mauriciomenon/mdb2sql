<script>
  // NIVEL BASICO: Grade de dados (tabela aberta, esquema, resultado do SQL ou da pesquisa de termos) com menu de copia
  // e de colunas. Clique seleciona a celula; botao direito ou tecla de menu abre o menu; Ctrl+C copia o valor.
  // Cabecalho: arrastar a borda direita muda a largura; botao direito > Ajustar coluna / todas.
  // Aba Dados: primeira coluna com a caixa de marcar a linha (Espaco marca a linha da celula escolhida)
  import { tick, untrack } from 'svelte';
  import { cellText, clipText, kept, rowToTsv } from './grid.js';
  import { beside, focusNow, keepInside, menuKeys, onKeys } from './keys.js';

  // actions (dono 14/12: em toda grade, o menu inteiro do cabecalho): { hide(nome), columns(), showAll(), all (todas as
  // colunas), hidden (Set das ocultas) } e, so na aba Data, filter(nome, valor), clearFilters() e filtered (o menu da celula)
  // t: traducao do idioma escolhido (i18n.js); nullText: texto da celula NULL na grade (Settings > Exibir NULL)
  // selected ({ row, col }, celula escolhida): quem usa a grade le para os itens do menu Editar
  // marks (aba Dados e Pesquisa Avancada): { has(linha), toggle(linha) } das linhas marcadas
  // extra: itens a mais no fim do menu da celula: { label, off, run(linha) }, { label, off, items: [{ label, run }] } ou '-'
  let {
    columns,
    rows,
    label,
    emptyText,
    t,
    onstatus,
    onerror,
    actions = null,
    nullText = '',
    selected = $bindable(null),
    marks = null,
    extra = [],
    sort = null, // aba Dados: { column, desc } da ordem pedida no cabecalho
    onsort = null, // aba Dados: o cabecalho ordena (no banco, pelo App)
    table = null, // o que a grade mostra (tabela, resultado): outro volta as larguras arrastadas e a rolagem
    first = 1, // numero da 1a linha (aba Dados: a pagina comeca em offset + 1)
    keep = null, // a aba da grade (data, schema, sql, terms): as larguras dela ficam guardadas em kept
  } = $props();
  let box = $state(); // a area que rola

  // largura (px, com a margem) de cada coluna: a medida quando a tabela abre ou a arrastada pela borda do cabecalho. Cada
  // grade guarda as suas enquanto outra aba esta na tela (kept[keep], a aba sai da pagina): voltar nao mede de novo, como
  // nas outras 3 (1.5.3: so a aba Dados guardava)
  let widthsOf = untrack(() => (keep && kept[keep]?.table === table ? table : null));
  let widths = $state(widthsOf === null ? {} : kept[keep].widths);
  $effect(() => {
    if (keep) kept[keep] = { table, widths };
  });

  // onda 4: a grade e atualizada, nao recriada ({#key}); outra tabela (outro resultado do SQL, outra tabela achada) comeca
  // com as larguras do conteudo e do comeco, como quando a grade era recriada. Antes de desenhar (.pre): a medida abaixo
  // nao le a tabela nova ainda com as larguras da anterior
  $effect.pre(() => {
    if (table === widthsOf) return;
    widthsOf = table;
    untrack(() => {
      widths = {};
      if (box) box.scrollTop = box.scrollLeft = 0;
    });
  });

  // dono 07/12: na aba Dados a largura nao muda com outra pagina ou ordem. Coluna sem largura (a tabela acabou de abrir,
  // Ajustar coluna, coluna mostrada de novo) fica com a que o navegador da para as linhas da tela, antes de pintar
  $effect(() => {
    if (!onsort || !box) return;
    rows;
    for (const th of box.querySelectorAll('th[data-c]')) {
      const name = columns[th.dataset.c]?.name;
      const w = name && !widths[name] ? Math.ceil(th.getBoundingClientRect().width) : 0;
      if (w > 0) widths[name] = w; // 0: nada desenhado (jsdom)
    }
  });

  let menu = $state.raw(null); // { x, y, header }: menu aberto; header = nome da coluna do cabecalho clicado
  let openSub = $state(-1); // item de `extra` com o submenu aberto
  let last = $derived(columns.length === 1); // so uma coluna na tela: o menu nao deixa oculta-la

  // outra tabela, outra busca ou outro resultado: a celula escolhida antes nao vale mais (copiaria dado velho); marcar
  // uma linha so muda a ordem, e a celula escolhida continua
  $effect(() => {
    const shown = rows;
    // untrack: escolher uma celula nao roda este efeito (ele fecharia o menu que acabou de abrir)
    untrack(() => {
      if (selected && !shown.includes(selected.row)) selected = null;
    });
    menu = null;
  });

  const isNumeric = (type) => /INT|DOUBLE|FLOAT|DECIMAL|REAL|NUMERIC/i.test(type);

  // coluna com largura: fixa e o que passa fica escondido (sem "..."); Ajustar coluna mede de novo
  const sized = (name) => {
    const w = widths[name];
    return w ? `box-sizing: border-box; width: ${w}px; min-width: ${w}px; max-width: ${w}px; overflow: hidden` : undefined;
  };

  // a borda fica sob o ponteiro enquanto ele arrasta; 24 px no minimo
  function startResize(event, name) {
    event.preventDefault();
    const grip = event.currentTarget;
    const start = event.clientX - grip.parentElement.getBoundingClientRect().width;
    grip.setPointerCapture(event.pointerId);
    grip.onpointermove = (e) => (widths[name] = Math.max(24, Math.round(e.clientX - start)));
    grip.onlostpointercapture = () => (grip.onpointermove = null);
  }

  // Ajustar coluna (name) / Ajustar todas as colunas (null): medidas de novo nas linhas da tela
  function fit(name) {
    menu = null;
    if (name) delete widths[name];
    else widths = {};
  }

  // NIVEL BASICO: Celula sob o clique (td tem o indice da coluna, tr o da linha)
  function selectCell(event) {
    const td = event.target.closest('td[data-c]');
    if (td) selected = { row: rows[td.parentElement.dataset.r], col: columns[td.dataset.c].name };
  }

  function openMenu(event) {
    event.preventDefault();
    // a tecla de menu do teclado nao tem posicao de mouse: abre no canto da grade
    const box = event.currentTarget.getBoundingClientRect();
    const at = { x: event.clientX || box.left + 40, y: event.clientY || box.top + 40 };
    // clique direito no cabecalho: menu de colunas (ajustar, ocultar e mostrar)
    const th = event.target.closest('th[data-c]');
    if (th) {
      menu = { ...at, header: columns[th.dataset.c].name };
      return;
    }
    selectCell(event);
    openSub = -1;
    if (selected) menu = { ...at, header: null };
  }

  // fecha o menu e chama a acao da grade (actions)
  function act(name, ...args) {
    menu = null;
    actions[name](...args);
  }

  // NIVEL BASICO: kind = 'value' (celula), 'row' ou 'row-header' (linha separada por TAB); tambem chamado pelo menu
  // Editar da janela
  export async function copy(kind) {
    menu = null;
    if (!selected) return;
    const names = columns.map((col) => col.name);
    const text =
      kind === 'value'
        ? cellText(selected.row[selected.col])
        : rowToTsv(names, selected.row, kind === 'row-header');
    try {
      await navigator.clipboard.writeText(clipText(text));
      // chave + valores: o log da tela traduz de novo se o idioma mudar
      if (kind === 'value') onstatus('grid.copiedValue', { column: selected.col });
      else onstatus(kind === 'row-header' ? 'grid.copiedRowHeader' : 'grid.copiedRow', { count: names.length });
    } catch (err) {
      onerror(String(err), 'grid.copyFailed');
    }
  }

  function gridKey(event) {
    // com texto selecionado pelo mouse vale o Ctrl+C normal do navegador
    if (event.ctrlKey && !event.shiftKey && event.key.toLowerCase() === 'c' && selected && !String(getSelection())) {
      event.preventDefault();
      copy('value');
    }
    // Espaco marca ou desmarca a linha da celula escolhida (na propria caixa de marcar o Espaco ja e dela)
    if (event.key === ' ' && marks && selected && event.target.tagName !== 'INPUT') {
      event.preventDefault();
      marks.toggle(selected.row);
    }
    // setas: a celula escolhida anda (sem escolhida, entra na primeira) e fica a vista, como nas outras 3; nos titulos
    // e nas caixas de marcar as setas sao deles
    const [dr, dc] = { ArrowUp: [-1, 0], ArrowDown: [1, 0], ArrowLeft: [0, -1], ArrowRight: [0, 1] }[event.key] ?? [];
    if (dr === undefined || event.target !== box || event.ctrlKey || event.altKey || !rows.length || !columns.length) return;
    event.preventDefault();
    const at = (list, i, d) => (i < 0 ? 0 : Math.max(0, Math.min(list.length - 1, i + d)));
    const r = at(rows, rows.indexOf(selected?.row), dr);
    const c = at(columns, columns.findIndex((col) => col.name === selected?.col), dc);
    selected = { row: rows[r], col: columns[c].name };
    tick().then(() => box.querySelector(`tr[data-r="${r}"] td[data-c="${c}"]`)?.scrollIntoView?.({ block: 'nearest', inline: 'nearest' }));
  }
</script>

<!-- tabindex: a area rolavel precisa de foco para rolar pelo teclado -->
<!-- svelte-ignore a11y_no_noninteractive_tabindex, a11y_no_noninteractive_element_interactions, a11y_click_events_have_key_events -->
<div
  bind:this={box}
  class="grid"
  data-rows-area={keep}
  tabindex="0"
  role="region"
  aria-label={label}
  onclick={selectCell}
  oncontextmenu={openMenu}
  onkeydown={gridKey}
>
  <table>
    <thead>
      <tr>
        <!-- numero da linha (como o Python), depois a coluna das caixas de marcar: estreita, sem titulo (a dica diz) -->
        <th class="n" aria-hidden="true"></th>
        {#if marks}<th class="mark" title={t('marks.tip')}></th>{/if}
        {#each columns as col, c (c)}
          <!-- coluna estreitada a mao: o nome inteiro fica na dica -->
          <th
            scope="col"
            data-c={c}
            class:num={isNumeric(col.type)}
            style={sized(col.name)}
            title={widths[col.name] ? col.name : undefined}
            aria-sort={sort?.column === col.name ? (sort.desc ? 'descending' : 'ascending') : undefined}
          >
            {#if onsort}
              <!-- aba Dados: o nome e um botao que ordena (crescente, decrescente, a ordem da tabela) -->
              <button type="button" class="sort-head" onclick={() => onsort(col.name)}
                >{col.name}<span class="arrow-place" class:off={sort?.column !== col.name} aria-hidden="true"
                  >{sort?.column === col.name && sort.desc ? ' ▼' : ' ▲'}</span
                ></button
              >
            {:else}
              {col.name}
            {/if}
            <!-- svelte-ignore a11y_no_static_element_interactions -->
            <span class="grip" aria-hidden="true" onpointerdown={(e) => startResize(e, col.name)}></span>
          </th>
        {/each}
      </tr>
    </thead>
    <tbody>
      {#each rows as row, r}
        <tr data-r={r}>
          <td class="n" aria-hidden="true">{first + r}</td>
          {#if marks}
            <!-- a linha marcada sobe na aba Dados e esta caixa passa a mostrar outra: o clique e desfeito nela, e a marca a
                 redesenha (ficava marcada na linha errada) -->
            <td class="mark"><input type="checkbox" aria-label={t('marks.tip')} checked={marks.has(row)} onchange={({ currentTarget: box }) => ((box.checked = !box.checked), marks.toggle(row))} /></td>
          {/if}
          {#each columns as col, c (c)}
            {@const value = row[col.name]}
            {@const isSelected = selected?.row === row && selected.col === col.name}
            <!-- como nas outras stacks: NULL mostra nullText ("NULL" ou vazio), DOUBLE inteiro sem ".0" (o JSON 2.0 chega
                 como 2); copiar continua com o valor real (NULL vazio) -->
            <td data-c={c} class:num={isNumeric(col.type)} class:selected={isSelected} style={sized(col.name)}>{cellText(value, nullText)}</td>
          {/each}
        </tr>
      {/each}
    </tbody>
  </table>
  <!-- fora da tabela, como o Go: a frase nao alarga as colunas nem ganha as linhas de uma celula -->
  {#if !rows.length && emptyText}<p class="none">{emptyText}</p>{/if}
</div>

{#if menu?.header}
  <!-- como o menu do cabecalho do Dear ImGui (versao Zig): ajustar largura, ocultar/mostrar, em toda grade. A lista
       marca as colunas visiveis, o clique alterna e fecha o menu, como nas outras 3; a ultima visivel nao sai -->
  <div class="menu" role="menu" aria-label={t('grid.columnMenu', { name: menu.header })} style="left: {menu.x}px; top: {menu.y}px" use:keepInside use:onKeys={menuKeys}>
    <button type="button" role="menuitem" use:focusNow onclick={() => fit(menu.header)}>{t('grid.fitColumn')}</button>
    <button type="button" role="menuitem" onclick={() => fit(null)}>{t('grid.fitAll')}</button>
    {#if actions}
      <div class="separator" role="separator"></div>
      <button type="button" role="menuitem" disabled={last} onclick={() => act('hide', menu.header)}>{t('grid.hideColumn')}</button>
      <button type="button" role="menuitem" onclick={() => act('columns')}>{t('grid.columns')}</button>
      <button type="button" role="menuitem" disabled={!actions.hidden.size} onclick={() => act('showAll')}>{t('grid.showAll')}</button>
      <div class="separator" role="separator"></div>
      <div class="list">
        {#each actions.all as col (col.name)}
          {@const shown = !actions.hidden.has(col.name)}
          <button
            type="button"
            role="menuitemcheckbox"
            aria-checked={shown}
            disabled={shown && last}
            onclick={() => actions.hide(col.name)}><span class="check">{shown ? '✓' : ''}</span>{col.name}</button
          >
        {/each}
      </div>
    {/if}
  </div>
{:else if menu}
  <!-- como o menu da celula do Go: na aba Data primeiro os filtros por valor, depois copiar (foco em Copiar valor) -->
  <div class="menu" role="menu" aria-label={t('grid.cell')} style="left: {menu.x}px; top: {menu.y}px" use:keepInside use:onKeys={menuKeys}>
    {#if actions?.filter}
      <button type="button" role="menuitem" onclick={() => act('filter', selected.col, selected.row[selected.col])}>
        {t('grid.filterValue')}
      </button>
      <button type="button" role="menuitem" disabled={!actions.filtered} onclick={() => act('clearFilters')}>{t('grid.clearFilters')}</button>
      <div class="separator" role="separator"></div>
    {/if}
    <button type="button" role="menuitem" use:focusNow onclick={() => copy('value')}>
      {t('grid.copyValue')} <kbd>{t('grid.copyKey')}</kbd>
    </button>
    <button type="button" role="menuitem" onclick={() => copy('row')}>{t('grid.copyRow')}</button>
    <button type="button" role="menuitem" onclick={() => copy('row-header')}>{t('grid.copyRowHeader')}</button>
    <!-- itens de quem usa a grade (aba Dados: linhas marcadas; aba Termos: copiar os acertos, marcar e o relatorio); item com
         `items` abre um submenu ao lado -->
    {#if extra.length}<div class="separator" role="separator"></div>{/if}
    {#each extra as entry, i}
      {#if entry === '-'}
        <div class="separator" role="separator"></div>
      {:else if entry.items}
        <div class="sub-root" role="none" onmouseenter={() => (openSub = i)} onmouseleave={() => (openSub = -1)}>
          <button
            type="button"
            role="menuitem"
            aria-haspopup="menu"
            aria-expanded={openSub === i}
            disabled={entry.off}
            onclick={(e) => {
              e.stopPropagation(); // o clique abre o submenu, nao fecha o menu
              openSub = i;
            }}>{entry.label} <span class="arrow">▸</span></button
          >
          {#if openSub === i && !entry.off}
            <div class="menu sub" role="menu" aria-label={entry.label} use:beside>
              {#each entry.items as item}
                <button
                  type="button"
                  role="menuitem"
                  onclick={() => {
                    menu = null;
                    item.run();
                  }}>{item.label}</button
                >
              {/each}
            </div>
          {/if}
        </div>
      {:else}
        <button
          type="button"
          role="menuitem"
          disabled={entry.off}
          onclick={() => {
            menu = null;
            entry.run(selected.row);
          }}>{entry.label}</button
        >
      {/if}
    {/each}
  </div>
{/if}

<svelte:window
  onclick={() => (menu = null)}
  onkeydown={(event) => event.key === 'Escape' && (menu = null)}
/>

<style>
  /* o nome da coluna que ordena: parece o titulo, com o foco visivel do teclado */
  .sort-head {
    padding: 0;
    border: 0;
    background: none;
    color: inherit;
    font: inherit;
    cursor: pointer;
  }

  /* a caixa de marcar da linha tambem (1.5.3: sem a aparencia nativa; o anel de foco e o do Go) */
  .mark input:focus-visible,
  .sort-head:focus-visible {
    outline: 2px solid var(--mark);
    outline-offset: 1px;
  }

  /* o mesmo padrao da lista de tabelas (dono 05/12): moldura, base e listra, linha tenue nas duas direcoes */
  .grid {
    flex: 1;
    min-height: 0;
    overflow-x: scroll; /* a barra sempre ali: a grade fica da mesma altura em qualquer tabela (dono 09/12) */
    overflow-y: auto;
    background: var(--list);
    border: 1px solid var(--border);
    border-radius: 4px;
  }

  .grid:focus-visible {
    outline: 2px solid var(--mark);
    outline-offset: 1px;
  }

  /* texto da grade na fonte do app (Segoe UI 14 px, a do Go/Wails), cabecalho, tipo e menus tambem */
  table {
    min-width: 100%;
    border-collapse: separate;
    border-spacing: 0;
    font-variant-numeric: tabular-nums;
  }

  /* cada coluna da largura do conteudo; a sobra fica numa celula vazia depois da ultima (tr::after; antes a sobra
     esticava as colunas) */
  th,
  td {
    width: 1px;
    padding: 3px var(--cell-x, 5px); /* --cell-x: espaco de cada lado (5 px, dono 10/12); a grade do Schema passa mais */
    line-height: 20px; /* 27 px a linha com a borda (28 o cabecalho), como Go e Zig */
  }

  /* a seta no respiro da direita de todo titulo da aba Dados (dono 10/12): 14 px, a seta (0,7 da letra) a 3 px da linha,
     sem cobrir o nome; na coluna nao ordenada o lugar fica, ordenar nao muda largura (dono 07/12) */
  th:has(.sort-head) {
    padding-right: 14px;
  }

  .arrow-place {
    position: absolute;
    right: 3px;
    transform: scale(0.7);
    transform-origin: right;
  }

  .arrow-place.off {
    visibility: hidden;
  }

  /* a tabela termina na ultima coluna (dono 14/12: nada de coluna sem nome): a celula vazia depois dela tem o fundo da
     lista, sem listra, linha nem titulo; fica so a linha que fecha a ultima coluna */
  tr::after {
    content: '';
    display: table-cell;
    border-left: 1px solid var(--line);
    background: var(--list);
  }

  td + td,
  th + th {
    border-left: 1px solid var(--line);
  }

  /* z-index: o cabecalho fixo fica sempre por cima das celulas que rolam por baixo dele */
  th {
    position: sticky;
    top: 0;
    z-index: 1;
    background: var(--surface);
    border-bottom: 2px solid var(--border);
    text-align: left;
    font-weight: 400; /* titulos em texto normal (dono 10/12) */
    white-space: nowrap;
  }

  /* borda direita do cabecalho: arrastar muda a largura da coluna (so o cursor muda, nada desenhado) */
  .grip {
    position: absolute;
    top: 0;
    right: 0;
    width: 6px;
    height: 100%;
    cursor: col-resize;
  }

  /* sem largura maxima: a coluna abre com o valor mais largo da tela */
  td {
    border-bottom: 1px solid var(--line);
    white-space: nowrap;
  }

  tbody tr:nth-child(even) {
    background: var(--row-alt);
  }

  tbody tr:hover {
    background: var(--row-hover);
  }

  td.selected {
    background: var(--accent);
    color: var(--accent-text);
  }

  td.num {
    text-align: right; /* so a celula: todo titulo fica a esquerda (dono 10/12) */
  }

  /* sem linhas: a frase embaixo do titulo, com a margem e a cor apagada das outras versoes */
  .none {
    margin: 0;
    padding: 16px;
    color: var(--muted);
  }

  /* menu alto (tabela com muitas colunas): cabe na janela e so a lista de colunas rola */
  .menu {
    position: fixed;
    z-index: 10;
    display: flex;
    flex-direction: column;
    max-height: calc(100vh - 8px);
    box-sizing: border-box;
    min-width: 200px;
    padding: 4px;
    background: var(--surface);
    border: 1px solid var(--border);
    border-radius: 4px; /* 1.5.3: o canto de 4 px de toda caixa de menu (revisao 30/11), como as outras 3 */
    box-shadow: 0 6px 18px rgb(0 0 0 / 0.3);
  }

  .menu button {
    display: flex;
    justify-content: space-between;
    gap: 16px;
    font: inherit;
    padding: 6px 10px;
    border-radius: 4px;
    background: none;
    border: 1px solid transparent;
    color: var(--text);
    text-align: left;
    cursor: pointer;
  }

  .menu button:hover:not(:disabled),
  .menu button:focus-visible {
    background: var(--row-hover);
  }

  .menu button:disabled {
    opacity: 0.55;
    cursor: not-allowed;
  }

  .menu .separator {
    margin: 4px 0;
    border-top: 1px solid var(--border);
  }

  .menu .list {
    display: flex;
    flex-direction: column;
    min-height: 0;
    overflow-y: auto;
  }

  .menu button {
    flex-shrink: 0;
  }

  /* marca da coluna visivel a esquerda do nome, como os itens marcados dos menus do app */
  .menu .list button {
    justify-content: flex-start;
    gap: 0;
  }

  .check {
    display: inline-block;
    width: 1.4em;
    color: var(--mark);
  }

  .menu kbd,
  .menu .arrow {
    color: var(--muted);
    font: inherit;
  }

  /* submenu de um item do menu da celula: ao lado do item (a esquerda quando nao cabe a direita) */
  .sub-root {
    position: relative;
    display: flex;
    flex-direction: column;
  }

  .menu.sub {
    position: absolute;
    top: -5px;
    left: 100%;
    min-width: 160px;
  }

  .menu.sub:global(.left) {
    right: 100%;
    left: auto;
  }

  /* numero da linha: coluna estreita na cor do cabecalho, nao entra na selecao nem na copia */
  .n {
    width: 1px;
    background: var(--surface);
    font-size: var(--font-size-small);
    font-variant-numeric: tabular-nums;
    user-select: none;
  }

  /* caixa de marcar a linha: coluna estreita, sem titulo, a caixa no meio (como o Go) */
  .mark {
    width: 1px;
    padding: 0 6px;
    text-align: center;
  }

  .mark input {
    margin: 0;
    vertical-align: middle;
  }
</style>
