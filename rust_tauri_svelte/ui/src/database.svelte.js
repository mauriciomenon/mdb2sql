// NIVEL BASICO: O arquivo: abrir, contar linhas, fechar, escolher, reabrir, Salvar e Sair (antes no App.svelte).
// attach(s) poe as funcoes no estado s (AppState); o corpo de cada uma e o de antes, com "s." no que e do estado
import { invoke } from '@tauri-apps/api/core';
import { kept, resolveContext } from './grid.js';
import { SAVE_FORMATS, baseName, dirOf, joinPath, samePath, savedEntry, savedFormat, stem, suggestedName, typedPath, withSaved } from './paths.js';

export function attachDatabase(s) {
  // NIVEL BASICO: Sair do programa (Arquivo > Sair, Ctrl+Q, X da janela, Alt+F4). Exportacao em andamento: pergunta
  // antes de tudo, e Sair cancela a exportacao (sem arquivo pela metade). Access convertido e nao salvo: Salvar /
  // Voltar / Sair (Salvar abre a caixa de salvar; cancelada, a pergunta volta). So aqui se pergunta: fechar o arquivo,
  // abrir outro e reabrir apagam o convertido nao salvo sem perguntar. Pesquisa em andamento (a janela de progresso da
  // Pesquisa Avancada): cancelada sem perguntar, como o Python
  async function quit() {
    s.openMenu = null;
    if (s.question) return; // uma pergunta ja esta aberta
    if (s.progress?.terms) {
      await invoke('cancel_terms');
    } else if (s.progress) {
      const choice = await s.ask({
        title: s.t('exportRun.title'),
        text: s.t('exportRun.text', { name: baseName(s.progress.path) }),
        x: 'common.back', exit: true,
        buttons: [
          { id: 'back', key: 'common.back', right: true, primary: true },
          { id: 'exit', key: 'file.exit', right: true },
        ],
      });
      if (choice !== 'exit') return;
      await invoke('cancel_export');
      await s.exportEnd;
    }
    // a abertura em andamento para aqui, sem perguntar (como no Go): a pergunta abaixo e o Salvar dela valem para o
    // banco aberto, que a abertura trocaria no meio
    if (s.opening) {
      await s.cancelOpen();
      await s.openEnd; // o Cancelar pode chegar tarde: a pergunta vale para o banco que o backend ficou (1.5.1)
    }
    if (s.quitting) return; // era o Salvar desta pergunta: cancelado, ela volta no quit que a abriu
    s.quitting = true;
    try {
      while (s.converted) {
        const choice = await s.ask({
          title: s.t('convert.title'),
          text: s.t('exit.text', { name: stem(s.openedPath) }),
          x: 'common.back', exit: true,
          buttons: [
            { id: 'save', key: 'file.save' },
            { id: 'back', key: 'common.back', right: true },
            { id: 'exit', key: 'file.exit', right: true, primary: true }, // dono 09/12: o padrao (Enter) e Sair sem salvar
          ],
        });
        if (choice === 'exit') break; // o backend apaga o temporario ao sair
        if (choice !== 'save') return; // Voltar, Esc ou X da caixa
        await s.save(false, true);
      }
      await invoke('exit_app');
    } finally {
      s.quitting = false;
    }
  }

  // NIVEL BASICO: Arquivo salvo de cada Access (entre execucoes, como o Go): chave do Access -> { dest, destKey }
  // o arquivo salvo deste Access, se nenhum dos dois mudou (caminho, tamanho e data); senao null e o Access e convertido
  async function savedSqlite(key) {
    const entry = savedEntry(s.loadJson(s.SAVED_KEY, {}), key);
    if (!entry) return null;
    return (await invoke('file_key', { path: entry.dest })) === entry.destKey ? entry.dest : null;
  }

  // lembra o arquivo salvo do Access aberto; uma versao antiga do mesmo Access sai da lista
  async function rememberSaved(key, dest) {
    const destKey = key && (await invoke('file_key', { path: dest }));
    if (destKey) s.saveSetting(s.SAVED_KEY, JSON.stringify(withSaved(s.loadJson(s.SAVED_KEY, {}), key, dest, destKey, s.SAVED_MAX)));
  }

  // o nome sugerido que seria o do proprio arquivo aberto (suggestedName), no Salvar e no Exportar
  const copyName = (name) => s.t('save.copyName', { name });

  // NIVEL BASICO: Arquivo > Salvar (Ctrl+S) e Salvar como... (Ctrl+Shift+S), com qualquer banco aberto: a caixa de
  // salvar nativa com SQLite, DuckDB e Excel, ja marcado o tipo do arquivo aberto (Access e SQLite: SQLite; DuckDB:
  // DuckDB). Salvar comeca na pasta do arquivo original; Salvar como, na ultima pasta em que o usuario salvou ou
  // exportou (sem ela, a do original). Devolve true se salvou. exiting: pedido pela pergunta de sair, que vale mesmo
  // com uma pesquisa ou consulta rodando (sair cancela a pesquisa)
  async function save(asLast, exiting = false) {
    s.openMenu = null;
    if ((s.busy && !exiting) || !s.openedPath) return false;
    const access = s.isAccess(s.openedPath);
    const selected = !access && s.source === 'DuckDB' ? 1 : 0;
    const dir = (asLast && s.loadSetting(s.SAVE_DIR_KEY)) || dirOf(s.openedPath);
    // o nome do original; se for o proprio arquivo aberto (mesma pasta e mesmo nome), "<nome> (copia)"
    const sameDir = dir.toLowerCase() === dirOf(s.readFile).toLowerCase();
    const name = suggestedName(stem(s.openedPath), SAVE_FORMATS[selected], sameDir ? s.readFile : '', s.copyName);
    try {
      const picked = await invoke('save_dialog', {
        title: s.t('save.title'),
        path: joinPath(dir, name),
        types: SAVE_FORMATS.map((format) => [s.t(`save.${format}`), format]),
        selected,
      });
      if (!picked) return false; // cancelada
      const { path, format } = savedFormat(...picked);
      s.saveSetting(s.SAVE_DIR_KEY, dirOf(path));
      // Access convertido para SQLite: copia o temporario; os outros, o banco inteiro. Os dois com a barra de progresso
      // (sair durante a copia pergunta antes, como numa exportacao)
      const copy = s.converted && format === 'sqlite';
      if (!(await s.runExport({ scope: copy ? 'converted' : 'database', format, path }, copy ? null : 'Tables', true))) {
        return false;
      }
      if (access) {
        // SQLite ou DuckDB: abrir de novo o mesmo Access, sem mudanca, abre o arquivo salvo. Salvo (tambem em Excel),
        // sair nao pergunta mais
        if (format !== 'xlsx') await s.rememberSaved(s.accessKey, path);
        if (s.converted) await invoke('discard_converted');
        s.converted = false;
      }
      return true;
    } catch (err) {
      s.showError(err);
      return false;
    }
  }

  // outro arquivo (ou nenhum): tabela, pesquisa, filtros, marcas e pesquisa de termos zerados, escopo de volta ao padrao
  function resetTable() {
    s.selectedTable = '';
    s.hidden = new Set();
    // as ocultas e as larguras do SQL e da Pesquisa Avancada (o resultado velho sai); as do Schema saem com outra tabela
    // (openTable: outro arquivo comeca sem tabela) e ficam no F5, como as da aba Dados
    s.hiddenOf = s.hiddenOf.schema ? { schema: s.hiddenOf.schema } : {};
    for (const grid of ['sql', 'terms']) delete kept[grid];
    s.filters = [];
    s.search = '';
    s.scope = s.defaultScope;
    s.dropFound();
    s.backTo = null; // a lista de Todas as tabelas era deste arquivo: a seta de voltar a ela sai (dono 16/12, pedido 100)
    s.columns = [];
    s.columnsOf = s.waiting = ''; // a tabela de mesmo nome do outro arquivo mede as larguras de novo
    s.rows = [];
    s.rowCount = 0;
    s.matchCount = 0;
    s.offset = s.shownOffset = 0;
    s.marks = new Map();
    s.onlyMarked = false;
    s.dropTerms();
  }

  // NIVEL BASICO: Abre o banco; caminho vazio (Enter no campo vazio): a caixa de escolher arquivo
  // chosen: arquivo do dialogo Abrir ou arrastado para a janela. O Access convertido e nao salvo que estava aberto e
  // apagado sem pergunta quando o outro abre (linha no Log)
  let loading = false; // load_database ja foi chamado nesta abertura: so entao o Cancelar chega ao backend
  let cancelled = false; // Cancelar pedido antes disso (a tela ainda conferia o arquivo salvo): nada e carregado
  let openId = Date.now(); // o numero de cada abertura, que o Cancelar dela leva (nunca repete o de outra execucao da tela)
  async function openDatabase(event, chosen) {
    event?.preventDefault();
    s.openMenu = null;
    if (event && s.busy) return; // ocupado: Enter no caminho espera, como o Abrir... (uma abertura so, um so Cancelar)
    const path = typedPath(chosen ?? s.dbPath);
    if (!path) return s.browse();
    s.dbPath = path;
    s.busy = true;
    let finish;
    s.openEnd = new Promise((resolve) => (finish = resolve));
    s.opening = baseName(path);
    const id = ++openId;
    s.openWork = null;
    loading = cancelled = false;
    const discarded = s.converted ? baseName(s.openedPath) : '';
    // F5 (o mesmo arquivo de novo): a tabela aberta, a pesquisa, os filtros de valor, as colunas ocultas, a ordem e o
    // escopo ficam, como no Python; outro arquivo comeca limpo
    // (as ocultas sao da grade na tela: com outra tabela ainda chegando, elas sao da anterior e nao passam a ela; revisao)
    const before = { path: s.openedPath, table: s.selectedTable, search: s.search, filters: s.filters, hidden: s.columnsOf === s.selectedTable ? s.hidden : new Set(), sort: s.dataSort, scope: s.scope };
    s.showStatus('status.opening', { name: s.opening });
    try {
      // Access ja convertido e salvo, sem mudanca: abre o arquivo salvo (nada de converter de novo)
      const key = s.isAccess(path) ? await invoke('file_key', { path }) : null;
      const saved = await s.savedSqlite(key);
      if (cancelled) throw '[[err.openCancelled]]';
      loading = true;
      const opened = await invoke('load_database', { dbPath: path, saved, id });
      endOpening(); // abriu: nada mais a cancelar
      if (discarded) s.note('info', { key: 'status.discarded', values: { name: discarded } });
      s.tables = opened.tables;
      s.fitTables(); // a lista de tabelas na largura do nome mais longo (regra unica nas 4, grid.js)
      s.tableRows = new Map();
      s.rowsRun++;
      s.openedPath = opened.path;
      s.readFile = opened.file;
      s.source = opened.source;
      s.converted = s.readConverted = opened.converted;
      s.accessKey = key;
      if (opened.beside) s.saveSetting(s.TEMP_KEY, JSON.stringify([...new Set([...s.loadJson(s.TEMP_KEY, []), opened.beside])]));
      s.dbPath = opened.path;
      const same = !!before.path && samePath(opened.path, before.path);
      if (!same) {
        clearTimeout(s.tableTimer);
        s.tableText = s.tableFilter = '';
      }
      s.sqlResult = null;
      s.sqlError = '';
      s.log = resolveContext(s.log, 'err.sql'); // erro de SQL do arquivo anterior sai da barra de baixo tambem
      s.lastSql = '';
      s.saveSetting(s.LAST_DIR_KEY, dirOf(opened.path));
      s.showStatus('status.opened', { name: baseName(opened.path), count: s.fmt(s.tables.length) });
      // o formato vem do arquivo salvo como o backend o abriu (extensao e cabecalho): SQLite ou DuckDB, nunca fixo
      if (saved) s.note('info', { key: 'status.reused', values: { name: baseName(opened.path), format: s.source, path: saved } });
      s.note('info', { key: s.converted ? 'status.viaConverted' : 'status.via', values: { source: s.source } });
      const kept = same && s.tables.includes(before.table);
      // F5: a ordem, os filtros e as ocultas de uma coluna que sumiu do arquivo saem, sem erro (as 4); lidas antes do
      // resetTable: um await entre ele e o columnsOf deixava a grade ver '' e zerar as larguras
      const names = kept ? await invoke('get_table_schema', { tableName: before.table }).then((c) => c.map((x) => x.name), () => null) : [], has = (n) => !names || names.includes(n); // colunas que nao leem: nada sai
      s.resetTable();
      if (same) Object.assign(s, { scope: before.scope, search: before.search });
      // columnsOf de volta antes de a grade ver '': as larguras ficam no F5, como no Go (decisao D3 da sessao)
      if (kept) Object.assign(s, { selectedTable: before.table, columnsOf: before.table, filters: before.filters.filter((f) => has(f.column)), hidden: new Set([...before.hidden].filter(has)), dataSort: before.sort && has(before.sort.column) ? before.sort : null });
      // a lista e a 1a tabela (ou a que estava aberta, no F5) primeiro; a coluna Linhas se preenche depois
      if (s.tables.length > 0) {
        await s.openTable(kept ? before.table : s.tables[0]); // com a pesquisa de antes no F5 (acima), vazia noutro arquivo
        if (same && s.scope === 'all' && s.search.trim()) s.searchAll(); // F5: a lista de Todas as tabelas de novo
        s.countRows();
      }
    } catch (err) {
      // o Cancelar da abertura: aviso, nao erro, e o banco de antes continua aberto (decisao 5)
      if (String(err) === '[[err.openCancelled]]') s.showWarning('status.openCancelled', { name: baseName(path) });
      // arquivo que nao existe: so 'Arquivo nao encontrado: {caminho}' (secao 14), sem o 'Nao foi possivel abrir'
      else s.showError(err, String(err).startsWith('[[err.badPath]]') ? undefined : 'status.openFailed');
    } finally {
      s.busy = false;
      endOpening();
      finish();
    }
  }

  // a abertura acabou (abriu, falhou ou foi cancelada): o progresso e o Cancelar saem da barra de baixo e a pergunta
  // do Esc, se estiver na tela, some
  function endOpening() {
    s.opening = '';
    if (s.question?.forOpen) s.reply(null);
  }

  // NIVEL BASICO: Progresso da abertura do Access (evento open-progress): a frase da etapa na barra de baixo (e no Log,
  // na 1a tabela) e a barra de progresso, uma so para as duas etapas (ler o Access, gravar o SQLite). A frase e a de
  // Python e Go nas duas etapas (decisao do dono 03/12): a contagem de tabelas passa duas vezes, a barra uma so
  function openProgress(p) {
    if (!s.opening || p.id !== openId) return; // evento atrasado: a abertura ja terminou, foi cancelada ou e outra
    s.status = ['status.converting', { name: s.opening, done: p.done + 1, total: p.total, item: p.item }];
    if (p.done === 0 && p.step === 'read') s.note('info', { key: s.status[0], values: s.status[1] });
    s.openWork = { done: (p.step === 'convert' ? p.total : 0) + p.done, total: 2 * p.total };
  }

  // NIVEL BASICO: O Cancelar da barra de baixo, so durante a abertura: cancela na hora. O Esc pergunta antes
  // "Cancelar a abertura de <arquivo>?", Sim / Nao com o Nao por padrao (Enter, Esc e o X continuam abrindo)
  const cancelOpen = () => ((cancelled = true), loading ? invoke('cancel_open', { id: openId }) : undefined);
  async function askCancelOpen() {
    const buttons = [{ id: 'yes', key: 'common.yes', right: true }, { id: 'no', key: 'common.no', primary: true, right: true }];
    const choice = await s.ask({ title: s.t('open.title'), text: s.t('open.cancelAsk', { name: s.opening }), x: 'common.no', forOpen: true, buttons });
    if (choice === 'yes') await cancelOpen();
  }

  // NIVEL BASICO: Coluna Linhas da lista de tabelas, contada no backend depois que a lista e a 1a tabela aparecem.
  // Abrir outro arquivo ou fechar este para a contagem no backend (null) e a resposta atrasada e descartada
  async function countRows() {
    const run = s.rowsRun;
    try {
      const rows = await invoke('table_rows');
      if (rows && run === s.rowsRun) s.tableRows = new Map(s.tables.map((name, i) => [name, rows[i]]));
    } catch (err) {
      if (run === s.rowsRun) s.showError(err);
    }
  }

  // NIVEL BASICO: Arquivo > Fechar (Ctrl+W); o Access convertido e nao salvo e apagado sem pergunta (linha no Log)
  async function closeDatabase() {
    s.openMenu = null;
    if (!s.openedPath) return;
    try {
      await invoke('close_database');
    } catch (err) {
      s.showError(err);
      return;
    }
    const name = baseName(s.openedPath);
    if (s.converted) s.note('info', { key: 'status.discarded', values: { name } });
    s.tables = [];
    s.tableRows = new Map();
    s.rowsRun++;
    s.openedPath = '';
    s.readFile = '';
    s.source = '';
    s.converted = s.readConverted = false;
    s.accessKey = null;
    s.sqlResult = null;
    s.sqlError = '';
    s.log = resolveContext(s.log, 'err.sql');
    s.lastSql = '';
    s.resetTable();
    s.showStatus('status.closed', { name });
  }

  // NIVEL BASICO: Seletor de arquivo nativo; o arquivo escolhido e aberto em seguida
  // NIVEL TECNICO: calls the dialog plugin command directly, no npm package for one call
  async function browse() {
    s.openMenu = null;
    try {
      const picked = await invoke('plugin:dialog|open', {
        options: {
          title: s.t('open.title'),
          defaultPath: (await invoke('open_dir')) || undefined,
          filters: s.OPEN_FILTERS.map(([key, extensions]) => ({ name: s.t(key), extensions })),
        },
      });
      if (!picked) return; // cancelado
      await s.openDatabase(null, String(picked));
    } catch (err) {
      s.showError(err);
    }
  }

  // F5 e Arquivo > Reabrir: abre de novo o banco aberto (rele a lista de tabelas); sem banco aberto, a caixa de escolher
  // arquivo (secao 14: nunca um banco padrao relativo)
  function reload() {
    if (s.busy) return;
    if (!s.openedPath) return s.browse();
    s.dbPath = s.openedPath;
    s.openDatabase();
  }

  Object.assign(s, { quit, savedSqlite, rememberSaved, copyName, save, resetTable, openDatabase, openProgress, cancelOpen, askCancelOpen, countRows, closeDatabase, browse, reload });
}
