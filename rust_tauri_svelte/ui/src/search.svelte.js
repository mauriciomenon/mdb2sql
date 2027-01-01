// NIVEL BASICO: Aba SQL e Pesquisa Avancada: rodar o SQL, pesquisar os termos, a tabela achada, copiar (antes no
// App.svelte). attach(s) poe as funcoes no estado s (AppState); o corpo de cada uma e o de antes, com "s." no que e
// do estado
import { invoke } from '@tauri-apps/api/core';
import { tick } from 'svelte';
import { pageRows, resolveContext, ROW_ID, rowsArea, rowsToTsv, sqlTemplate, termsOutcome, uniqueTerms, withIds, withMarks, withTemplate } from './grid.js';
import { DEFAULT_ROWS, FIT_ROWS } from './menus.js';

export function attachSearch(s) {
  let termsSearch = 0; // numero da pesquisa de termos em andamento; a resposta de uma anterior e descartada
  let termsReq = 0; // numero da carga da grade da aba Termos que vale para a espera
  let termsRows = DEFAULT_ROWS; // as linhas pedidas na ultima carga da grade (Ajustar a janela: fora da tela ficam)
  // a grade da tabela pedida: outro Linhas fica com ela; outra tabela, ate A de novo antes de B chegar, ganha outra (Zig)
  let termsGridKey = {};
  // menu da celula da aba Termos, depois de copiar: todas as linhas achadas da tabela; marcar a linha, desmarcar todas; o
  // relatorio
  let termsExtra = $derived([
    { label: s.t('terms.copyHits'), run: s.copyTermHits },
    '-',
    { label: s.t('edit.mark'), run: s.toggleTermsMark },
    { label: s.t('edit.unmarkAll'), off: !s.termsMarked.length, run: s.unmarkTerms },
    '-',
    { label: s.t('export.terms'), off: !s.canExport('terms'), items: s.exportItems('terms', ['xlsx', 'csv', 'sqlite', 'duckdb']) },
  ]);

  // NIVEL BASICO: SQL da aba SQL (so comandos de leitura); mostra ate o limite de linhas. Sem erro: sai o erro anterior da
  // linha do botao e da barra de baixo. Com erro: sai a grade do SQL anterior (pareceria o resultado deste) e o erro fica
  // nos dois lugares
  async function runSql() {
    if (!s.sql.trim()) return;
    s.busy = true;
    try {
      // Ajustar a janela: as linhas que cabem na grade do SQL agora (Exibir > Executar SQL de outra aba: depois de desenhada)
      if (s.limit === FIT_ROWS && !rowsArea('sql')) await tick();
      const query = s.sql;
      s.sqlResult = await invoke('run_sql', { sql: query, limit: pageRows(s.limit, rowsArea('sql'), DEFAULT_ROWS) });
      s.lastSql = query;
      s.sqlError = '';
      s.log = resolveContext(s.log, 'err.sql');
      // o comando recusado (sem prefixo, logo sem contexto) tambem sai da barra de baixo (padrao item 16, revisao 1.4.1)
      s.log = s.log.map((e) => (!e.resolved && String(e.err ?? '').includes('[[err.sqlReadOnly]]') ? { ...e, resolved: true } : e));
      // dono 14/12: a barra de status fica no arquivo aberto, como Go e Zig (o erro anterior sai dela); o resultado fica
      // ao lado do Executar e no Log
      s.error = null;
      // no Log o mesmo texto do lado do Executar, como Python, Go e Zig: "3 rows, 3 columns" ("100+ rows" no limite)
      s.note('info', { key: 'sql.summary', values: { rows: s.fmt(s.sqlResult.rows.length) + (s.sqlResult.truncated ? '+' : ''), columns: s.sqlResult.columns.length } });
    } catch (err) {
      s.sqlResult = null;
      s.lastSql = '';
      s.sqlError = String(err);
      s.showError(err, s.sqlContext(err)); // erro do motor com o prefixo traduzido
    } finally {
      s.busy = false;
    }
  }

  // Modelos... da aba SQL (1.5.0): o modelo, com a tabela aberta e a 1a coluna dela, entra na caixa; nunca executa
  function insertTemplate(key) {
    s.sql = withTemplate(s.sql, sqlTemplate(key, s.selectedTable, s.columnsOf === s.selectedTable ? (s.columns[0]?.name ?? '') : '', s.t));
    s.focusSql();
  }

  // sai o resultado da tela: a carga da grade dele que estiver em andamento e descartada
  function dropResult() {
    s.termsRun++;
    s.termsResult = null;
    s.termsTable = '';
    s.termsPage = null;
    s.termsWaiting = ''; // a espera da tabela que estava carregando sai junto (09/12)
  }

  // esquece a pesquisa de termos (F5, outro arquivo, Fechar): a resposta da que estiver em andamento e descartada; em No
  // resultado a lista colada so esta na etapa 1 e volta para a caixa, como no Python
  function dropTerms() {
    termsSearch++;
    s.termsWork = null;
    if (s.termsSteps.length && !s.termsText) s.termsText = s.termsSteps[0].text;
    Object.assign(s, { termsSteps: [], termsOnly: null, termsTarget: 'new' });
    dropMarks();
    dropResult();
  }

  // NIVEL BASICO: Linhas marcadas da pesquisa (1.5.11, como o Python): de cada tabela, separadas das da aba Dados. Nova
  // pesquisa, Limpar, F5 e outro arquivo as apagam; No resultado, Voltar, editar e tirar guardam as que continuam (runSteps)
  const dropMarks = () => Object.assign(s, { termsMarks: new Map(), termsOnlyMarked: false });

  // a linha desmarcada fica na grade ate a proxima consulta; sem nenhuma, "So as marcadas" desliga e a tabela volta inteira
  function setTermsMarks(ids) {
    const { table } = s.termsPage;
    s.termsMarks = withMarks(s.termsMarks, table, ids);
    if (s.termsOnlyMarked && !ids.length && table === s.termsTable) s.setTermsOnlyMarked(false);
  }

  // a caixa da linha, Espaco e o menu da celula
  function toggleTermsMark({ [ROW_ID]: id }) {
    const marked = s.termsMarked;
    setTermsMarks(marked.includes(id) ? marked.filter((other) => other !== id) : [...marked, id]);
  }
  const unmarkTerms = () => setTermsMarks([]);

  function setTermsOnlyMarked(on) {
    s.termsOnlyMarked = on;
    s.openTermsTable(s.termsTable);
  }

  // Limpar (barra de saida da Pesquisa Avancada, secao 21): apaga os termos, as etapas e o resultado
  function clearTerms() {
    if (s.termsWork) invoke('cancel_terms');
    s.dropTerms();
    s.termsText = '';
  }

  // caixa dos termos (secao 21): Enter pesquisa; Ctrl+Enter quebra a linha onde esta o cursor (o colado do Excel ja vem
  // com as quebras). O Enter para aqui: o atalho da janela nao pesquisa uma segunda vez
  function termsKeydown(e) {
    if (e.key !== 'Enter' || e.shiftKey || e.altKey) return;
    e.preventDefault();
    e.stopPropagation();
    if (!e.ctrlKey) return s.runTerms();
    const box = e.currentTarget;
    box.setRangeText('\n', box.selectionStart, box.selectionEnd, 'end');
    s.termsText = box.value;
  }

  // NIVEL BASICO: Pesquisar termos (botao Pesquisar, Enter na caixa dos termos e Exibir > Pesquisar termos). Nova pesquisa
  // comeca de novo; No resultado poe a caixa como mais uma etapa, na mesma tabela das outras
  function runTerms() {
    if (!s.canRunTerms) return;
    const step = { text: s.termsText, terms: s.termList.terms, ignore: s.ignore, match: s.match };
    if (s.termsTarget === 'results') return runSteps([...s.termsSteps, step], s.termsOnly, true);
    dropMarks();
    return runSteps([step], s.termsScope === 'table' ? s.selectedTable : null);
  }

  // NIVEL BASICO: Pesquisa as etapas: o backend pesquisa no motor, em todas as colunas das tabelas do escopo, com progresso
  // e Cancelar. Mostra o resumo, as tabelas com acerto (a primeira ja escolhida) e os termos nao encontrados. Cancelada ou
  // com erro, o resultado e as etapas de antes ficam. typed: a caixa virou a ultima etapa e fica vazia
  async function runSteps(steps, table, typed = false) {
    const run = ++termsSearch;
    s.busy = true;
    s.termsWork = { done: 0, total: 0, item: '' };
    // durante a busca, a janela de progresso com Cancelar, como nas outras 3 (revisao 30/11): "Pesquisar termos", ja em
    // "tabela 1 de N (a primeira)" como o Python (as tabelas na ordem do backend), com o foco no Cancelar (TA-A6, TA-D6)
    const tables = table ? [table] : s.tables;
    s.progress = { title: 'terms.run', terms: true, path: '', done: 0, total: tables.length, item: tables[0] ?? '' };
    s.progressDialog.showModal();
    await tick();
    s.sameSize(s.progressDialog.querySelector('.actions'), [['common.cancel']]);
    s.progressDialog.querySelector('button.default')?.focus();
    try {
      const asked = steps.map(({ terms, ignore, match }) => ({ terms, ignore, whole: match === 'whole' }));
      const before = asked.length > 1 ? asked.slice(0, -1) : undefined;
      const marks = s.termsMarks.size ? Object.fromEntries(s.termsMarks) : undefined;
      const hits = await invoke('search_terms', { before, ...asked.at(-1), table, marks });
      const kept = marks ? await invoke('terms_marks') : {}; // as das linhas que continuam no resultado
      if (run !== termsSearch) return;
      dropResult();
      Object.assign(s, { termsSteps: steps, termsOnly: table, termsMarks: new Map(Object.entries(kept)) });
      if (typed) s.termsText = '';
      const terms = steps.flatMap((step) => step.terms);
      // modes: o resumo diz o modo de cada etapa desta pesquisa, nao o marcado depois (dono 16/12, pedido 98 b)
      s.termsResult = { terms: uniqueTerms(terms), only: table, modes: steps.map((step) => step.match), ...termsOutcome(terms, hits) };
      // 1.5.3: o resumo fica so na aba (a linha de status continua com o arquivo aberto), como Python, Go e Zig; o erro
      // antigo ja visto no Log sai dela, como o setError do Go
      s.error = null;
      if (s.termsResult.tables.length) await s.openTermsTable(s.termsResult.tables[0].table);
    } catch (err) {
      // o Cancelar da janela de progresso: aviso "Pesquisa cancelada", nao erro (decisao 9)
      if (run === termsSearch) {
        String(err) === '[[err.searchCancelled]]' ? s.showWarning('err.searchCancelled') : s.showError(err, 'status.error');
        // o resultado de antes fica, e a Nova pesquisa ja apagou as marcas: a grade so das marcadas volta inteira
        if (s.termsPage?.only && !s.termsOnlyMarked) s.openTermsTable(s.termsTable);
      }
    } finally {
      if (run === termsSearch) s.termsWork = null;
      if (s.progress?.terms) {
        s.progress = null;
        s.progressDialog.close();
      }
      s.busy = false;
    }
  }

  const focusBox = () => document.getElementById('terms-text')?.focus();

  // Nova pesquisa | No resultado: a etapa unica sai da caixa (vira faixa) ou volta para ela
  function setTermsTarget(target) {
    if (s.termsSteps.length === 1) {
      const [{ text }] = s.termsSteps;
      if (target === 'results' && s.termsText === text) s.termsText = '';
      if (target === 'new' && !s.termsText) s.termsText = text;
    }
    s.termsTarget = target;
    focusBox();
  }

  // Voltar, tirar e editar: as etapas mudam ja, e nao so no fim: Cancelar deixava a antiga junto da editada (como o
  // Python); o resultado sai com elas, porque e o das etapas de antes
  function rerun(steps, target) {
    dropResult();
    Object.assign(s, { termsSteps: steps, termsTarget: target });
    focusBox();
    return runSteps(steps, s.termsOnly);
  }

  // NIVEL BASICO: Voltar tira a ultima etapa: o resultado e a caixa da anterior. Com uma so, sai do No resultado
  function backTerms() {
    if (!s.canBackTerms) return;
    const left = s.termsSteps.slice(0, -1);
    const { match, text } = left.length === 1 ? left[0] : s.termsSteps.at(-1);
    Object.assign(s, { termsText: text, match }); // como a etapa foi pesquisada
    if (!left.length) return setTermsTarget('new');
    return rerun(left, left.length === 1 ? 'new' : 'results');
  }

  // o × de uma faixa tira a etapa; o clique na faixa (edit) tambem a poe na caixa. As outras sao pesquisadas de novo
  function takeStep(i, edit) {
    if (s.busy) return;
    const { match, text } = s.termsSteps[i];
    const left = s.termsSteps.filter((_, n) => n !== i);
    if (edit) Object.assign(s, { match, termsText: text });
    if (left.length) return rerun(left, 'results');
    s.termsSteps = left; // a unica: nada volta para a caixa
    s.dropTerms();
    focusBox();
  }

  const termsValues = (r) => ({ found: s.fmt(r.found), total: s.fmt(r.terms.length), rows: s.fmt(r.rows), tables: s.fmt(r.tables.length), table: r.only, mode: r.modes.map((mode) => s.t(`match.${mode}`)).join(' → ') });
  // pesquisa so na tabela escolhida: o resumo diz "(só em {tabela})", para nunca parecer que o termo nao existe no banco
  const termsKey = (r) => (r.only ? 'terms.summaryIn' : 'terms.summary');

  // linhas achadas da tabela escolhida, ate o limite de linhas; com "So as marcadas", a consulta traz so elas (a tabela sem
  // nenhuma a desliga)
  // a grade na tela fica ate as linhas chegarem; a espera so depois de 1 s, como na aba Dados, no Python e no Zig
  async function openTermsTable(table) {
    if (table !== s.termsTable) termsGridKey = {}; // revisao 15/12 (A35)
    s.termsTable = table;
    const marked = s.termsOnlyMarked ? s.termsMarks.get(table) : undefined;
    s.termsOnlyMarked = !!marked;
    const key = termsGridKey;
    const [run, req] = [s.termsRun, ++termsReq];
    if (s.termsWaiting) s.termsWaiting = table;
    const wait = setTimeout(() => req === termsReq && run === s.termsRun && (s.termsWaiting = table), 1000);
    const before = termsRows; // as linhas da grade na tela: a carga que falha volta a elas (PR 35)
    try {
      const page = await invoke('terms_rows', { table, limit: (termsRows = pageRows(s.limit, rowsArea('terms'), termsRows)), marked });
      // key: a mesma pesquisa e tabela de novo (outro Linhas) e a mesma grade: ficam as ocultas e as larguras (auditoria 15/12)
      // so a ultima carga vale: com Linhas trocado duas vezes, a resposta antiga chegando depois nao volta a grade
      // (revisao 15/12; Python, Go e Zig ja descartavam)
      if (req === termsReq && run === s.termsRun && table === s.termsTable) s.termsPage = { columns: page.columns, rows: withIds(page.rows, page.ids), table, run, key, only: !!marked };
    } catch (err) {
      if (req === termsReq && run === s.termsRun) {
        s.showError(err, 'status.error');
        termsRows = before; // Ajustar a janela compara com a grade na tela: na mesma altura tenta de novo
        // a lista volta para a tabela da grade (sem recarregar; outro Linhas fica com a grade dela) e o clique na que falhou
        // tenta de novo, como a aba Dados e o Zig (revisao 16/12)
        const shownPage = s.termsPage?.run === run ? s.termsPage : null;
        s.termsTable = shownPage?.table ?? '';
        s.termsOnlyMarked = !!shownPage?.only;
        if (shownPage) termsGridKey = shownPage.key;
      }
    } finally {
      clearTimeout(wait);
      if (req === termsReq) s.termsWaiting = '';
    }
  }

  // Ajustar a janela (data.svelte.js fitNow): a grade de outra altura pede as linhas que cabem agora; a mesma tabela e a
  // mesma grade, com as ocultas e as larguras
  function fitTerms() {
    if (s.termsTable && s.termsPage && pageRows(s.limit, rowsArea('terms'), termsRows) !== termsRows) s.openTermsTable(s.termsTable);
  }

  // NIVEL BASICO: Copiar as linhas encontradas desta tabela: todas (nao so as da tela) ou, com marcas nela, o que a pergunta
  // disser, com o cabecalho, separadas por TAB e sem a coluna Termo; colar no Excel da exatamente as linhas achadas
  async function copyTermHits() {
    const table = s.termsTable;
    const marks = s.termsMarks.get(table);
    const part = marks ? await s.askPart('status.copy', 'terms.askCopy', 'terms.allFound', 'terms.markedRows', marks.length) : false;
    if (part === null) return; // Cancelar ou Esc
    try {
      const all = await invoke('terms_rows', { table, limit: 0, marked: part ? marks : undefined });
      const names = all.columns.map((col) => col.name);
      if (await s.copyText(rowsToTsv(names, all.rows))) s.showStatus('terms.copied', { count: s.fmt(all.rows.length) });
    } catch (err) {
      s.showError(err, 'status.error');
    }
  }

  async function copyNotFound() {
    const list = s.termsResult.notFound;
    if (await s.copyText(list.join('\r\n'))) s.showStatus('terms.copiedTerms', { count: s.fmt(list.length) });
  }

  Object.assign(s, { runSql, insertTemplate, dropTerms, clearTerms, termsKeydown, runTerms, setTermsTarget, backTerms, takeStep, termsValues, termsKey, openTermsTable, fitTerms, toggleTermsMark, unmarkTerms, setTermsOnlyMarked, copyTermHits, copyNotFound });
  Object.defineProperty(s, 'termsExtra', { get: () => termsExtra });
}
