// NIVEL BASICO: Arvore dos menus, a mesma nas 4 versoes do app e nesta ordem: todo botao da tela tem o seu item.
// Item = [id, texto, atalho] ou [id, texto, [subitens]]; '-' = separador. O App.svelte diz o que cada id faz e quando
// fica desabilitado ou marcado; aqui fica so a arvore, que menus.test.js confere contra a lista combinada.
// NIVEL TECNICO: plain module so `node --test` can check the tree without a browser. A text that is not a catalog
// key (100, the name of a language, Ctrl+O) is shown as it is.
import { LANGS } from './i18n.js';

// Linhas (dono 15/12, 1.5.4): 50 / 100 / 500 / 1000 / Ajustar a janela, nesta ordem na lista Linhas, em Exibir > Linhas
// e em Preferencias > Geral; 100 sem nada gravado. FIT_ROWS (as linhas que cabem inteiras na grade) nunca vai ao
// backend (grid.js pageRows)
export const LIMITS = [50, 100, 500, 1000];
export const FIT_ROWS = 0;
export const ROW_CHOICES = [...LIMITS, FIT_ROWS];
export const DEFAULT_ROWS = 100;
// gravadas como o Go: '50' ... '1000' ou 'fit'; outro valor (ou nada) e o padrao
export const rowsChoice = (saved) => (saved === 'fit' ? FIT_ROWS : LIMITS.includes(Number(saved)) ? Number(saved) : DEFAULT_ROWS);
// null devolve a janela (barra de titulo e webview) ao tema do sistema
export const THEMES = [
  ['theme.system', null],
  ['theme.light', 'light'],
  ['theme.dark', 'dark'],
];
// escopo da pesquisa: seletor junto ao campo (abas Dados e Termos) e Configuracoes > Escopo padrao da busca
export const SCOPES = [
  ['table', 'scope.table'],
  ['all', 'scope.all'],
];
// comparacao da pesquisa de termos: seletor da aba Termos e Configuracoes > Comparacao dos termos
export const MATCHES = [
  ['whole', 'match.whole'],
  ['contains', 'match.contains'],
];
// Pesquisa Avancada (1.5.11, como o Python): a pesquisa comeca de novo ou filtra as linhas ja achadas (mais uma etapa)
export const TARGETS = [
  ['new', 'terms.newSearch'],
  ['results', 'terms.inResults'],
];

// subitens "<id>.<formato>" com o texto do formato (CSV..., Excel (.xlsx)...)
const formats = (id, ...list) => list.map((format) => [`${id}.${format}`, `format.${format}`]);

// Exportar: lista fixa (o que nao se aplica fica desabilitado), a mesma no menu Arquivo e no botao Exportar...
export const EXPORT_MENU = [
  ['export.table', 'export.table', formats('export.table', 'csv', 'xlsx', 'sqlite', 'duckdb')],
  ['export.marked', 'export.marked', formats('export.marked', 'csv', 'xlsx', 'sqlite', 'duckdb')],
  ['export.tableSchema', 'export.tableSchema', formats('export.tableSchema', 'csv', 'xlsx')],
  ['export.dbSchema', 'export.dbSchema', formats('export.dbSchema', 'csv', 'xlsx')],
  ['export.tables.csv', 'export.tablesCsv'],
  ['export.sql', 'export.sql', formats('export.sql', 'csv', 'xlsx', 'sqlite', 'duckdb')],
  ['export.found.xlsx', 'export.found'],
  ['export.terms', 'export.terms', formats('export.terms', 'xlsx', 'csv', 'sqlite', 'duckdb')],
  '-',
  ['export.database', 'export.database', formats('export.database', 'xlsx', 'sqlite', 'duckdb')], // uma copia: nao e o Salvar
];

export const MENUS = [
  [
    'file',
    'menu.file',
    [
      ['open', 'file.open', 'Ctrl+O'],
      ['openPath', 'file.openPath'],
      ['reopen', 'file.reopen', 'F5'],
      '-',
      ['save', 'file.save', 'Ctrl+S'],
      ['saveAs', 'file.saveAs', 'Ctrl+Shift+S'],
      ['export', 'file.export', EXPORT_MENU],
      '-',
      ['close', 'file.close', 'Ctrl+W'],
      '-',
      ['exit', 'file.exit', 'Ctrl+Q'],
    ],
  ],
  [
    'edit',
    'menu.edit',
    [
      ['copyValue', 'grid.copyValue', 'Ctrl+C'],
      ['copyRow', 'grid.copyRow'],
      ['copyRowHeader', 'grid.copyRowHeader'],
      ['copyLog', 'edit.copyLog'],
      '-',
      ['find', 'edit.find', 'Ctrl+F'],
      ['filterValue', 'grid.filterValue'],
      ['clearFilters', 'grid.clearFilters'],
      '-',
      ['mark', 'edit.mark', 'key.space'],
      ['unmarkAll', 'edit.unmarkAll'],
    ],
  ],
  [
    'view',
    'menu.view',
    [
      ['tab.data', 'tabs.data'],
      ['tab.schema', 'tabs.schema'],
      ['tab.sql', 'tabs.sql'],
      ['tab.terms', 'tabs.terms'],
      '-',
      ['limit', 'limit.label', ROW_CHOICES.map((n) => [`limit.${n}`, n === FIT_ROWS ? 'limit.fit' : String(n)])],
      ['columns', 'columns.button'],
      ['scope', 'scope.label', SCOPES.map(([id, key]) => [`scope.${id}`, key])],
      ['onlyMarked', 'view.onlyMarked'],
      ['goTables', 'view.goTables'],
      ['favorite', 'view.favorite', 'Ctrl+D'],
      '-',
      ['runSql', 'view.runSql', 'Ctrl+Enter'], // o da caixa do SQL (dono 10/12: fora dela nao roda)
      ['templates', 'sql.templates'],
      ['runTerms', 'terms.run', 'Enter'], // o da caixa dos termos (nela o Ctrl+Enter quebra a linha)
      '-',
      ['log', 'view.log'],
    ],
  ],
  [
    'settings',
    'menu.settings',
    [
      ['theme', 'settings.theme', THEMES.map(([key], i) => [`theme.${i}`, key])],
      ['lang', 'settings.language', LANGS.map(([code, name]) => [`lang.${code}`, name])],
      ['defaultScope', 'settings.searchScope', SCOPES.map(([id, key]) => [`defaultScope.${id}`, key])],
      ['match', 'settings.match', MATCHES.map(([id, key]) => [`match.${id}`, key])],
      ['showNull', 'settings.showNull'],
      '-',
      ['preferences', 'settings.preferences'],
    ],
  ],
  ['help', 'menu.help', [['about', 'help.about']]],
];

// a arvore em texto, um item por linha com dois espacos por nivel ("Abrir...  Ctrl+O", "--" no separador): o teste
// compara com a lista combinada
export function menuLines(items, t, depth = 0) {
  return items.flatMap((item) => {
    const pad = '  '.repeat(depth);
    if (item === '-') return [`${pad}--`];
    const [, text, extra] = item;
    if (Array.isArray(extra)) return [`${pad}${t(text)} >`, ...menuLines(extra, t, depth + 1)];
    return [`${pad}${t(text)}${extra ? `  ${t(extra)}` : ''}`];
  });
}
