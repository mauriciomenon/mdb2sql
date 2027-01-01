// NIVEL BASICO: Exportacao: o que cada item precisa, o nome sugerido, a caixa de salvar e a barra de progresso (antes
// no App.svelte). attach(s) poe as funcoes no estado s (AppState); o corpo de cada uma e o de antes, com "s." no que
// e do estado
import { invoke } from '@tauri-apps/api/core';
import { tick } from 'svelte';
import { ROW_ID } from './grid.js';
import { EXPORT_MENU } from './menus.js';
import { baseName, defaultSaveDir, dirOf, joinPath, stem, suggestedName } from './paths.js';

const WIDE_ERROR = '[[wide.title]]\n'; // sqlite_io.rs export: a lista das colunas com inteiros que nao cabem vem depois, em JSON
const WIDE_SHOWN = 5; // colunas na pergunta; as outras viram "e mais N colunas"

export function attachExporting(s) {
  // NIVEL BASICO: O que cada exportacao precisa para estar habilitada (a lista e fixa; o que nao se aplica fica
  // desabilitado)
  function canExport(kind) {
    if (s.busy || !s.openedPath) return false;
    if (kind === 'table' || kind === 'tableSchema') return !!s.selectedTable;
    if (kind === 'marked') return s.markedRows.length > 0;
    if (kind === 'tables') return s.tables.length > 0;
    if (kind === 'sql') return !!s.sqlResult?.columns.length;
    if (kind === 'found') return s.everywhere && !!s.found?.tables?.length;
    if (kind === 'terms') return !!s.termsResult?.tables.length; // 0 tabelas achadas: nada a gravar (revisao 29/11)
    return true; // esquema do banco e banco inteiro
  }

  // nome sugerido, o que vai ao backend e a unidade da frase final de cada exportacao; a tabela vai na ordem da grade, e o
  // esquema dela com a Chave primaria quando a aba Schema a mostra
  const EXPORTS = {
    table: () => ({ name: s.selectedTable, unit: 'Rows', request: { scope: 'table', table: s.selectedTable, ...(s.dataSort && { sort: s.dataSort }) } }),
    marked: () => ({
      name: `${s.selectedTable}_marcadas`,
      unit: 'Rows',
      request: { scope: 'marked', table: s.selectedTable, ids: s.markedRows.map((row) => row[ROW_ID]) },
    }),
    tableSchema: () => ({
      name: `${s.selectedTable}_schema`,
      unit: 'Rows',
      request: { scope: 'schema', table: s.selectedTable, labels: [...s.schemaLabels(), ...s.schemaColumns.slice(3).map((c) => c.name)] },
    }),
    dbSchema: () => ({ name: `${stem(s.openedPath)}_schema`, unit: 'Rows', request: { scope: 'schema', labels: s.schemaLabels() } }),
    tables: () => ({ folder: true, unit: 'Tables', request: { scope: 'tables' } }),
    sql: () => ({ name: 'query', unit: 'Rows', request: { scope: 'sql', sql: s.lastSql } }),
    found: () => ({ name: `${stem(s.openedPath)}_busca`, unit: 'Tables', request: { scope: 'found', search: s.search.trim() } }),
    terms: (format) => ({
      name: `${stem(s.openedPath)} - ${s.t('tabs.terms')}`, // "sample - Pesquisa Avançada.xlsx"
      folder: format === 'csv',
      unit: 'Tables',
      request: { scope: 'terms', labels: [] },
    }),
    // o que Arquivo > Salvar grava, como uma exportacao: o arquivo aberto continua o mesmo e nada conta como salvo
    database: () => ({ name: stem(s.openedPath), unit: 'Tables', request: { scope: 'database' } }),
  };
  // titulos Tabela, Coluna, Tipo, Aceita nulo e os valores Sim e Nao do esquema exportado, no idioma da tela
  const schemaLabels = () => ['tables.name', 'schema.column', 'schema.type', 'schema.nullable', 'schema.yes', 'schema.no'].map((key) => s.t(key));

  // NIVEL BASICO: Um item de Exportar: pergunta onde salvar (pasta do arquivo aberto, senao a ultima usada) e exporta
  // fora da thread da interface, com barra de progresso e Cancelar. Exportacao para pasta (um CSV por tabela): seletor
  // de pasta e, se algum arquivo ja existe ali, uma pergunta so
  async function startExport(kind, format) {
    s.openMenu = null;
    if (!s.canExport(kind)) return;
    const item = EXPORT_MENU.find(([id]) => id.split('.')[1] === kind);
    // titulo das caixas do Windows: o item do menu sem o formato e sem "..." (um titulo por item, como o Python; TA-A13)
    const title = s.t(item[1]).replace(/\.\.\.$/, '');
    const { name, folder, unit, request } = s.EXPORTS[kind](format);
    // tabela com pesquisa ou filtro na grade (as 4 versoes): a tabela inteira ou so as linhas encontradas
    if (kind === 'table' && !s.everywhere && (s.search.trim() || s.filters.length)) {
      // a pesquisa digitada que ainda espera os 300 ms vale agora: o numero da pergunta e o das linhas exportadas
      clearTimeout(s.searchTimer);
      await s.openTable(s.selectedTable);
      const part = await s.askPart('file.export', 'export.ask', 'export.wholeTable', 'export.foundRows', s.matchCount);
      if (part === null) return; // Cancelar ou Esc
      if (part) Object.assign(request, { filters: s.filters, search: s.search.trim() });
    }
    // relatorio da Pesquisa Avancada com linhas marcadas (em qualquer tabela): todas as encontradas ou so as marcadas
    const marked = kind === 'terms' ? [...s.termsMarks.values()].flat().length : 0;
    if (marked) {
      const part = await s.askPart('file.export', 'terms.askExport', 'terms.allFound', 'terms.markedRows', marked);
      if (part === null) return;
      if (part) request.marks = Object.fromEntries(s.termsMarks);
    }
    const dir = defaultSaveDir(s.openedPath, s.loadSetting(s.LAST_DIR_KEY));
    try {
      const path = folder
        ? await invoke('plugin:dialog|open', { options: { title, directory: true, defaultPath: dir || undefined } })
        : await invoke('plugin:dialog|save', {
            options: {
              title,
              defaultPath: joinPath(dir, suggestedName(name, format, s.readFile, s.copyName)),
              filters: [{ name: s.t(`save.${format}`), extensions: [format] }],
            },
          });
      if (!path) return; // cancelado
      Object.assign(request, { format, path: String(path) });
      s.saveSetting(s.LAST_DIR_KEY, folder ? request.path : dirOf(request.path));
      s.saveSetting(s.SAVE_DIR_KEY, folder ? request.path : dirOf(request.path));
      if (folder) {
        const existing = await invoke('export_existing', { request });
        // padrao dos dialogos (01/12, decisoes 12 e 13): a pergunta do app, titulo Exportar, Sim e Nao do catalogo; Nao e o
        // padrao, Esc e o X tambem sao Nao (a caixa do Windows nao fechava com Esc e saia no idioma do sistema)
        const replace = existing && (await s.ask({
          title: s.t('file.export'),
          text: s.t('ask.overwriteMany', { count: s.fmt(existing) }),
          x: 'common.no',
          buttons: [
            { id: 'yes', key: 'common.yes', right: true },
            { id: 'no', key: 'common.no', primary: true, right: true },
          ],
        }));
        if (existing && replace !== 'yes') return;
      }
      await s.runExport(request, unit);
    } catch (err) {
      exportError(err);
    }
  }

  // a caixa de andamento: "Exportar" / "Exportando para <arquivo>"; Arquivo > Salvar (saving): "Salvar" / "Salvando em
  // <arquivo>", como o Python (decisao 10)
  async function openProgress(request, saving) {
    s.progress = { title: saving ? 'file.save' : 'file.export', saving, name: baseName(request.path), path: request.path, done: 0, total: 0, item: '' };
    s.progressDialog.showModal();
    await tick();
    s.sameSize(s.progressDialog.querySelector('.actions'), [['common.cancel']]);
    s.progressDialog.querySelector('button.default')?.focus();
  }

  // o erro da exportacao na tela; os inteiros que nao cabem no SQLite voltam para a pergunta (askWide). O Cancelar: aviso
  // "Exportacao cancelada: <arquivo> nao foi gravado", como o Python (TA-A12)
  function exportFailed(err, request) {
    const text = String(err);
    if (text.startsWith(WIDE_ERROR)) return JSON.parse(text.slice(WIDE_ERROR.length));
    if (text === '[[err.exportCancelled]]') s.showWarning('export.cancelled', { name: baseName(request.path) });
    else exportError(err);
    return null;
  }

  // NIVEL BASICO: Roda a exportacao (ou o Salvar do banco inteiro: saving) com a barra de progresso e Cancelar; no fim, a
  // frase com as tabelas ou linhas gravadas; unit null: a copia do SQLite convertido (frase de salvo). Texto cortado no limite
  // de uma celula do Excel: aviso, com quantos foram no fim da frase. Devolve true se gravou
  async function runExport(request, unit, saving = false) {
    let finish, wide;
    s.exportEnd = new Promise((resolve) => (finish = resolve));
    await openProgress(request, saving);
    try {
      const done = await invoke('export', { request });
      const values = { count: s.fmt(done.count), path: request.path };
      const phrase = unit ? `status.exported${unit}` : 'status.sqliteSaved';
      if (done.cut) s.showWarning(phrase, values, ['export.cut', { count: s.fmt(done.cut) }]);
      else s.showStatus(phrase, values);
      return true;
    } catch (err) {
      wide = exportFailed(err, request);
    } finally {
      s.progress = null;
      s.progressDialog.close();
      finish();
    }
    if (!wide) return false;
    const choice = await askWide(wide);
    if (choice === 'limit' || choice === 'text') return runExport({ ...request, wide: choice }, unit, saving);
    s.error = { key: 'export.cancelled', values: { name: baseName(request.path) } }; // Cancelar, Esc ou X: erro (dono 28/12)
    s.note('error', s.error);
    return false;
  }

  // NIVEL BASICO: Inteiros que nao cabem no SQLite (dono 28/12): nada foi gravado; a pergunta mostra cada coluna com o valor
  // e o que seria gravado. Devolve "limit" (o maior valor aceito, o padrao), "text" (o texto exato) ou outro = cancelar
  function askWide(columns) {
    const lines = columns.slice(0, WIDE_SHOWN).map((c) => `${c.column}\n${c.value}\u00a0→\u00a0${c.limit}`);
    if (columns.length > WIDE_SHOWN) lines.push(s.t('wide.more', { count: s.fmt(columns.length - WIDE_SHOWN) }));
    s.reply(null); // a pergunta de sair com a exportacao em andamento, se estiver na tela: vale Voltar
    return s.ask({
      title: s.t('wide.title'),
      text: [s.t('wide.ask', { count: s.fmt(columns.reduce((n, c) => n + c.count, 0)) }), '', ...lines].join('\n'),
      x: 'common.cancel', wide: true,
      buttons: [
        { id: 'limit', key: 'wide.limit', primary: true, right: true },
        { id: 'text', key: 'wide.text', right: true },
        { id: 'cancel', key: 'common.cancel', right: true },
      ],
    });
  }

  // "Falha na exportacao: <motor>" (o prefixo do Python, TA-D7); a frase inteira do catalogo (arquivo preso, o banco
  // aberto como destino) vai sem prefixo
  const exportError = (err) => s.showError(err, /^\[\[err\.(cannotWrite|sameFile)\]\]/.test(String(err)) ? undefined : 'export.failed');

  Object.assign(s, { canExport, EXPORTS, schemaLabels, startExport, runExport });
}
