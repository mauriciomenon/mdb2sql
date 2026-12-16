// NIVEL BASICO: Estado gravado e Preferencias: tema, idioma, escopo e comparacao padrao, Exibir NULL, largura da
// lateral (antes no App.svelte). attach(s) poe as funcoes no estado s (AppState); o corpo de cada uma e o de antes,
// com "s." no que e do estado
import { invoke } from '@tauri-apps/api/core';
import { getCurrentWindow } from '@tauri-apps/api/window';
import { tick } from 'svelte';
import { enterIsOk, kept, TABLES_LIST_PAD, TABLES_ROWS_SAMPLE, tablesDragWidth, tablesListWidth } from './grid.js';
import { FIT_ROWS, THEMES } from './menus.js';

export function attachSettings(s) {
  // a borda da lista de tabelas: TABLES_DRAG_MIN a TABLES_DRAG_MAX da janela, ate abrir outro arquivo (nada gravado)
  function startNavResize(e) {
    const x0 = e.clientX;
    const w0 = s.navWidth;
    // um soltar fora da janela pode nao chegar a pagina: o primeiro movimento sem o botao acaba o arraste (como o Go)
    const move = (ev) => (ev.buttons ? (s.navWidth = tablesDragWidth(w0 + ev.clientX - x0, window.innerWidth)) : up());
    const up = () => {
      window.removeEventListener('pointermove', move);
      window.removeEventListener('pointerup', up);
    };
    window.addEventListener('pointermove', move);
    window.addEventListener('pointerup', up);
  }

  // ao abrir um arquivo: a largura do nome mais longo (com a estrela da favorita) e da coluna Linhas, na letra do app
  function fitTables() {
    const ctx = document.createElement('canvas').getContext?.('2d');
    if (ctx) ctx.font = getComputedStyle(document.body).font;
    const text = (t) => ctx?.measureText(t).width ?? 0;
    const longest = Math.max(0, ...s.tables.map((n) => text(s.favorites.has(n) ? `★ ${n}` : n)));
    const rows = Math.max(text(TABLES_ROWS_SAMPLE), text(s.t('tables.rows')));
    s.navWidth = tablesListWidth(Math.ceil(longest + rows) + TABLES_LIST_PAD, window.innerWidth);
  }

  async function setTheme(index) {
    s.openMenu = null;
    try {
      await getCurrentWindow().setTheme(THEMES[index][1]);
      s.themeIndex = index;
      s.saveSetting(s.THEME_KEY, THEMES[index][1]);
    } catch (err) {
      s.showError(err);
    }
  }

  function setLang(code) {
    s.openMenu = null;
    // outro idioma comeca o Schema de novo, como no Python e no Zig: de volta ao primeiro, ele as mostrava de novo (revisao)
    if (code !== s.lang) {
      const { schema: _, ...others } = s.hiddenOf;
      s.hiddenOf = others;
      delete kept.schema;
    }
    s.lang = code;
    s.saveSetting(s.LANG_KEY, code);
  }

  // Settings > Escopo padrao da busca: gravado, e passa a valer tambem na pesquisa aberta (a Pesquisa Avancada nao muda)
  function setDefaultScope(next) {
    s.openMenu = null;
    s.defaultScope = next;
    s.saveSetting(s.SCOPE_KEY, next === 'table' ? 'table' : null);
    s.setScope(next);
  }

  // Preferencias > Geral > Linhas padrao (1.5.4): gravada, e as Linhas de agora mudam junto (como Python e Go)
  function setDefaultRows(rows) {
    s.defaultRows = rows;
    s.saveSetting(s.ROWS_KEY, rows === FIT_ROWS ? 'fit' : String(rows));
    s.setLimit(rows);
  }

  // Settings > Comparacao dos termos: gravada, e passa a valer tambem na pesquisa da aba
  function setDefaultMatch(next) {
    s.openMenu = null;
    s.defaultMatch = s.match = next;
    s.saveSetting(s.MATCH_KEY, next === 'contains' ? 'contains' : null);
    s.savedPrefs = { ...s.savedPrefs, match: next };
  }

  function applyTermPrefs(p) {
    s.match = p.match;
    s.termsScope = p.scope;
    s.ignore = { blank: p.ignoreBlank, dash: p.ignoreDash };
  }

  let shownDir = ''; // a pasta que as Preferencias mostraram ao abrir: OK so grava a pasta padrao se o texto mudou
  async function openPrefs(settings) {
    s.openMenu = null;
    const terms = settings ? s.savedPrefs : { match: s.match, scope: s.termsScope, ignoreBlank: s.ignore.blank, ignoreDash: s.ignore.dash };
    if (settings) shownDir = (await invoke('open_dir')) || ''; // a pasta em uso: a escolhida, senao Downloads
    const general = settings ? { theme: s.themeIndex, lang: s.lang, scope: s.defaultScope, rows: s.defaultRows, showNull: s.showNull, defaultDir: shownDir } : null;
    s.prefs = { general, terms, tab: settings && s.tab !== 'terms' ? 'general' : 'terms' };
    tick().then(() => {
      s.prefsDialog.showModal();
      s.prefsDialog.querySelector('button.default')?.focus(); // Enter = OK
    });
  }

  // Enter nas Preferencias (revisao 30/11): OK, salvo com o foco num botao de acao (que faz a sua)
  function prefsKey(e) {
    const b = e.target.closest('button');
    if (!enterIsOk(e.key, b && { role: b.getAttribute('role') })) return;
    e.preventDefault();
    s.savePrefs();
  }

  function savePrefs() {
    const { general, terms } = s.prefs;
    s.prefsDialog.close();
    s.prefs = null;
    s.applyTermPrefs(terms);
    if (!general) return; // Preferencias... da aba: so esta execucao
    s.savedPrefs = terms;
    if (terms.match !== s.defaultMatch) s.setDefaultMatch(terms.match);
    s.saveSetting(s.TERMS_SCOPE_KEY, terms.scope === 'table' ? 'table' : null);
    s.saveSetting(s.TERMS_KEEP_KEY, [!terms.ignoreBlank && 'blank', !terms.ignoreDash && 'dash'].filter(Boolean).join(','));
    if (general.theme !== s.themeIndex) s.setTheme(general.theme);
    if (general.scope !== s.defaultScope) s.setDefaultScope(general.scope);
    if (general.rows !== s.defaultRows) s.setDefaultRows(general.rows);
    if (general.showNull !== s.showNull) s.setShowNull(general.showNull);
    // so a troca grava (vazio volta a Downloads): sem ela a pasta padrao segue a do sistema
    if (general.defaultDir.trim() !== shownDir) s.saveSetting(s.DEFAULT_DIR_KEY, general.defaultDir.trim());
    if (general.lang !== s.lang) s.setLang(general.lang);
  }

  function setShowNull(show) {
    s.openMenu = null;
    s.showNull = show;
    s.saveSetting(s.NULL_KEY, show ? 'on' : 'off');
  }

  Object.assign(s, { setTheme, setLang, setDefaultScope, setDefaultRows, setDefaultMatch, applyTermPrefs, openPrefs, prefsKey, savePrefs, setShowNull, startNavResize, fitTables });
}
