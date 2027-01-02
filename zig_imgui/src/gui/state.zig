// Estado: o que o App faz nos proprios campos, sem desenhar (favoritas, filtros por valor, marcadas, a caixa e o
// resultado da Pesquisa Avancada, busca e escopo da aba Dados, a linha de erro de um trabalho, o caminho digitado)

const std = @import("std");
const dbm = @import("db");
const query = dbm.query;
const settings = dbm.settings;
const access = dbm.access;
const Marks = dbm.marks.Marks;
const App = @import("app.zig").App;
const StepAsk = @import("app.zig").StepAsk;
const widgets = @import("widgets.zig");
const status = @import("status.zig");
const Msg = status.Msg;
const zstr = widgets.zstr;
const copyZ = widgets.copyZ;
const logEventShort = status.logEventShort;

// Favorita sai da lista ou entra nela (pelo nome); a lista rola ate a tabela aberta (que pode ter ido ao topo)
pub fn toggleFavorite(app: *App, table: usize) void {
    if (table >= app.db.table_names.len) return;
    const name = app.db.table_names[table];
    for (app.favorites.items, 0..) |f, i| if (std.mem.eql(u8, f, name)) {
        app.gpa.free(app.favorites.orderedRemove(i));
        app.reveal_selected = true;
        return;
    };
    const copy = app.gpa.dupe(u8, name) catch return;
    app.favorites.append(app.gpa, copy) catch return app.gpa.free(copy);
    app.reveal_selected = true;
}

pub fn deinit(app: *App) void {
    // fechar com trabalho em andamento: pede para parar e espera a thread antes de soltar o banco
    // (uma exportacao interrompida apaga o arquivo .part)
    app.slot.cancel();
    var late: access.TempPath = .{};
    if (app.slot.wait()) |o| {
        var out = o;
        late = out.converted;
        out.deinit(app.gpa);
    }
    app.slot.deinit();
    app.clearTable();
    if (app.reopen) |*k| k.deinit(app.gpa); // saiu no meio de um F5
    app.clearResult();
    app.clearGlobal();
    app.clearTerms();
    app.steps.deinit(app.gpa);
    app.term_marks.deinit(app.gpa);
    app.gpa.free(app.terms_text);
    app.gpa.free(app.slot.req.hits); // exportacao da busca global cortada pela saida
    app.gpa.free(app.counts);
    app.freeMarks();
    for (app.favorites.items) |f| app.gpa.free(f);
    app.favorites.deinit(app.gpa);
    app.table_order.deinit(app.gpa);
    app.filter_scratch.deinit(app.gpa);
    app.filters.deinit(app.gpa);
    app.applied_filters.deinit(app.gpa); // os valores sairam no clearTable acima
    app.db.close();
    // saida sem resposta (conversao terminada no Cancelar, erro ao iniciar): nada de temporario orfao
    if (late.len > 0) access.deleteTemp(app.io, late.slice(), zstr(&app.slot.req.path));
    if (app.converted) |cv| access.deleteTemp(app.io, cv.tmp.slice(), zstr(&cv.source));
}

// F5: guarda a tabela aberta, os filtros de valor, as colunas ocultas e a ordem dela (closeFile os limparia)
pub fn keepView(app: *App) void {
    if (app.reopen) |*k| k.deinit(app.gpa);
    var keep: App.Reopen = .{ .filters = app.filters, .sort_desc = app.sort_desc, .schema_hidden = app.schema_sel.hidden, .data_fresh = app.data_sel.fresh, .schema_fresh = app.schema_sel.fresh };
    for (app.col_names, 0..) |name, c| if (c < @TypeOf(app.data_sel.hidden).bit_length and app.data_sel.hidden.isSet(c)) {
        const own = app.gpa.dupe(u8, name) catch continue;
        keep.hidden.append(app.gpa, own) catch app.gpa.free(own);
    };
    if (app.sort_col) |c| if (c < app.col_names.len) {
        keep.sort_name = app.gpa.dupe(u8, app.col_names[c]) catch "";
    };
    app.filters = .empty;
    dbm.gridtools.ownColumns(app.gpa, &keep.filters); // os nomes apontavam para o schema, que closeFile solta
    if (app.selected) |i| keep.table = app.gpa.dupe(u8, app.db.table_names[i]) catch "";
    app.reopen = keep;
}

pub fn clearFilters(app: *App) void {
    for (app.filters.items) |f| app.gpa.free(f.value);
    app.filters.clearRetainingCapacity();
    if (app.want_filter) |f| if (f.value) |v| app.gpa.free(v);
    app.want_filter = null;
    app.want_unfilter = null;
    app.want_clear_filters = false;
}

// A pagina da tela chegou: guarda os filtros e a ordem dela (a recarga que falhar volta a eles; PR 35)
pub fn keepApplied(app: *App, sort_col: ?usize, sort_desc: bool) void {
    copyFilters(app.gpa, &app.applied_filters, app.filters.items);
    app.applied_sort_col = sort_col;
    app.applied_sort_desc = sort_desc;
}

// A recarga da tabela da tela falhou: filtros, ordem, Linhas, pagina, "So as marcadas" e a busca voltam ao que as linhas
// da tela tem, como Python, Go e Rust (PR 35). Com outro pedido na fila vale o mais novo
pub fn restoreApplied(app: *App) void {
    if (reloadQueued(app)) return;
    copyFilters(app.gpa, &app.filters, app.applied_filters.items);
    app.sort_col = app.applied_sort_col;
    app.sort_desc = app.applied_sort_desc;
    // revisao 16/12 (OC-2): Linhas volta a escolha das linhas da tela e a pagina e a da 1a linha delas
    // com as linhas que o proximo pedido usa (o limite novo com a pagina das linhas antigas pulava linhas)
    const back = dbm.screen.reloadFailed(app.shown_limit, app.shown_offset, app.fit_data);
    app.limit = back.limit;
    app.page = back.page;
    app.page_at = app.shown_offset; // a 1a linha da tela exata: depois de ▶ ◀ ela pode nao ser um multiplo das linhas (PR 35)
    app.only_marked = app.shown_only;
    // em Todas as tabelas a caixa e da lista; com outra tabela na fila (revisao 16/12, R4-3), a caixa e do pedido dela
    if (!app.listsAll() and app.want_select == null) {
        app.failed_search = app.slot.req.search;
        app.search = app.applied_search;
        app.search_wait.due = null;
    }
}

// Outra recarga da tabela da tela (ou um filtro que a pede) na fila: o resultado que chega agora nao e o mais novo
fn reloadQueued(app: *const App) bool {
    return app.want_reload or app.want_filter != null or app.want_unfilter != null or app.want_clear_filters;
}

// `to` passa a ter os filtros de `from` (valores copiados; as colunas apontam para col_names)
fn copyFilters(gpa: std.mem.Allocator, to: *std.ArrayList(query.Criterion), from: []const query.Criterion) void {
    for (to.items) |f| gpa.free(f.value);
    to.clearRetainingCapacity();
    for (from) |f| {
        const v = gpa.dupe(u8, f.value) catch continue;
        to.append(gpa, .{ .column = f.column, .op = f.op, .value = v }) catch gpa.free(v);
    }
}

// Aplica os pedidos de filtro da UI (so chamado sem trabalho rodando)
pub fn editFilters(app: *App) void {
    const add = app.want_filter;
    app.want_filter = null; // clearFilters nao pode soltar o valor que vai entrar na lista
    if (app.want_clear_filters) app.clearFilters();
    if (app.want_unfilter) |i| if (i < app.filters.items.len) app.gpa.free(app.filters.orderedRemove(i).value);
    app.want_unfilter = null;
    const f = add orelse return;
    if (f.col < app.col_names.len) return dbm.gridtools.addFilter(app.gpa, &app.filters, app.col_names[f.col], f.value);
    if (f.value) |v| app.gpa.free(v);
}

pub fn freeMarks(app: *App) void {
    app.marks.deinit(app.gpa);
    app.only_marked = false;
}

// Arquivo novo: nenhuma linha marcada, uma lista por tabela
pub fn resetMarks(app: *App, n: usize) void {
    app.freeMarks();
    app.marks = Marks.init(app.gpa, n) catch .{};
}

pub fn marksOf(app: *const App, table: ?usize) []const []const u8 {
    return app.marks.of(table);
}

// Marca ou desmarca a linha pedida da grade de Dados, ou desmarca todas (tambem com um trabalho rodando: worker.Slot)
pub fn editMarks(app: *App) void {
    const row = app.want_mark;
    const all = app.want_unmark_all;
    app.want_mark = null;
    app.want_unmark_all = false;
    const index = app.selected orelse return;
    changeMarks(app, &app.marks, index, if (app.data) |*g| g else null, row, all);
    if (app.marksOf(index).len == 0) app.only_marked = false;
}

fn changeMarks(app: *App, marks: *Marks, table: usize, grid: ?*const dbm.Grid, row: ?usize, all: bool) void {
    if (all) marks.clear(app.gpa, table);
    if (row) |r| if (grid) |g| if (r < g.keys.len) marks.toggle(app.gpa, table, g.keys[r]) catch {}; // sem memoria: nao marca
}

// O mesmo na grade das linhas achadas da Pesquisa Avancada. Nenhuma linha sai dela agora (so na proxima consulta); sem
// marcadas, "So as marcadas" desliga e a grade volta a ter todas as achadas
pub fn editTermMarks(app: *App) void {
    const row = app.want_term_mark;
    const all = app.want_term_unmark;
    app.want_term_mark = null;
    app.want_term_unmark = false;
    const table = app.termsTable() orelse return;
    changeMarks(app, &app.term_marks, table, if (app.terms_grid) |*g| g else null, row, all);
    if (app.terms_only_marked and app.term_marks.of(table).len == 0) {
        app.terms_only_marked = false;
        app.want_terms_page = app.termsHitWanted();
    }
}

// Nenhuma linha marcada entre as achadas (pesquisa nova, Limpar, outro arquivo)
pub fn resetTermMarks(app: *App) void {
    app.term_marks.deinit(app.gpa);
    app.term_marks = Marks.init(app.gpa, if (app.db.isOpen()) app.db.table_names.len else 0) catch .{};
    app.terms_only_marked = false;
    app.terms_shown_only = false;
    app.ask_terms = null; // nem a pergunta delas, nem a resposta que esperava a vez
    app.copy_scope = null;
}

// A tabela da grade da Pesquisa Avancada (indice em db.table_names)
pub fn termsTable(app: *const App) ?usize {
    const res = app.terms_res orelse return null;
    return if (app.terms_hit < res.tables.len) res.tables[app.terms_hit].table else null;
}

// Nenhuma etapa: o alvo volta a Nova pesquisa e as marcas das linhas achadas saem
pub fn clearSteps(app: *App) void {
    app.steps.clear(app.gpa);
    app.resetTermMarks();
}

// O arquivo sai (F5, outro, Fechar): a lista que so estava na primeira etapa volta para a caixa vazia
pub fn dropSteps(app: *App) void {
    if (app.steps.giveBack(app.terms_text)) app.boxChanged();
    app.clearSteps();
}

// O programa trocou o texto da caixa dos termos
pub fn boxChanged(app: *App) void {
    app.terms_box +%= 1;
    app.countTerms();
}

// Pesquisar (botao, Enter, Exibir > Pesquisar termos): a caixa e mais uma etapa ou, em Nova pesquisa, a unica
pub fn searchTerms(app: *App) void {
    app.steps.begin(app.gpa, std.mem.sliceTo(app.terms_text, 0), app.terms_match, app.terms_ignore) catch |e|
        return app.status.set(true, "err_generic", .{dbm.i18n.errText(e)});
    app.start(.terms);
}

// Nova pesquisa | No resultado
pub fn pickTarget(app: *App, in_results: bool) void {
    app.steps.pickTarget(in_results, app.terms_text);
    app.boxChanged();
    app.focus_terms = true;
}

// Voltar, editar ou tirar uma etapa (so sem trabalho rodando): as que ficam sao pesquisadas de novo
pub fn changeSteps(app: *App, ask: StepAsk) void {
    const next = switch (ask) {
        .back => app.steps.back(app.gpa, app.terms_text, &app.terms_match),
        .edit => |i| app.steps.edit(app.gpa, i, app.terms_text, &app.terms_match),
        .remove => |i| app.steps.remove(app.gpa, i),
    };
    if (ask != .remove) app.boxChanged();
    if (ask == .edit) app.focus_terms = true;
    switch (next) {
        .none => {},
        .search => app.start(.terms),
        .clear => {
            app.clearSteps();
            app.clearTerms();
        },
    }
}

// Sem resultado de termos (pesquisa nova, outro arquivo): o velho nunca aparece
pub fn clearTerms(app: *App) void {
    if (app.terms_res) |*r| r.deinit();
    if (app.terms_grid) |*g| g.deinit();
    app.terms_res = null;
    app.terms_grid = null;
    app.terms_hit = 0;
    app.terms_sel = .{};
    app.terms_left = false;
    app.want_terms_page = null; // a tabela pedida na lista velha nao abre na nova (revisao 15/12)
}

// Contagem da caixa de termos ("8 termos, 1 repetido"): refeita quando o texto muda
pub fn countTerms(app: *App) void {
    const text = std.mem.sliceTo(app.terms_text, 0);
    app.terms_lines = dbm.terms.lineCount(text);
    app.terms_counted = dbm.terms.countBox(app.gpa, text, app.terms_ignore) catch return;
}

// Exportar, Copiar Dados e Salvar do relatorio: so com alguma tabela achada (aba, Arquivo > Exportar e o botao
// Exportar... do topo; antes o menu gravava um .xlsx vazio com 0 tabelas)
pub fn hasTermsReport(app: *const App) bool {
    return dbm.screen.hasTermsReport(if (app.terms_res) |*r| r else null);
}

// Os botoes da aba Pesquisa Avancada pelo estado de agora (dbm.screen.termsButtons)
pub fn termsButtons(app: *const App) dbm.screen.TermsButtons {
    return dbm.screen.termsButtons(.{
        .busy = app.slot.busy(),
        .searching = app.slot.busyWith(.terms),
        .box_empty = app.terms_text[0] == 0,
        .res = if (app.terms_res) |*r| r else null,
        .terms = app.terms_counted[0],
        .scope = app.terms_scope,
        .table_open = app.selected != null,
        .steps = app.steps.done().len,
        .can_back = app.steps.canBack(),
    });
}

pub fn clearTable(app: *App) void {
    app.clearFilters();
    copyFilters(app.gpa, &app.applied_filters, &.{});
    if (app.data) |*g| g.deinit();
    if (app.schema) |*g| g.deinit();
    app.data = null;
    app.schema = null;
    app.col_names = &.{};
    app.selected = null;
    app.data_sel = .{};
    app.schema_sel = .{};
}

pub fn clearGlobal(app: *App) void {
    if (app.global) |g| app.gpa.free(g.hits);
    app.global = null;
}

// A grade da aba Dados de novo, da pagina 1: a busca, os filtros, a ordenacao, Linhas ou So as marcadas mudou
pub fn reloadFirstPage(app: *App) void {
    app.page = 0;
    app.page_at = null;
    app.want_reload = true;
}

// ◀ ▶ da aba Dados: a pagina ao lado da da tela, nenhuma linha pulada logo depois de um resize em Ajustar a janela
// (dbm.screen.turnPage; PR 35, como as outras 3); a 1a linha dela fica em page_at ate outra pagina ser pedida
pub fn turnPage(app: *App, forward: bool) void {
    app.page_at = dbm.screen.turnPage(app.shown_offset, app.shown_rows, app.pageRows(.reload), forward);
    app.page = if (forward) app.page + 1 else app.page -| 1;
    app.want_reload = true;
}

// Linhas (lista da aba Dados e Exibir > Linhas): a aba Dados da pagina 1 e a grade da Pesquisa Avancada com o novo
// limite, como nas outras 3 (README; auditoria 15/12: so a aba Dados mudava)
pub fn setLimit(app: *App, n: u32) void {
    app.limit = n;
    app.reloadFirstPage();
    if (app.terms_grid != null) app.want_terms_page = app.termsHitWanted();
}

// As linhas de um pedido: as de Linhas ou, em Ajustar a janela, as que cabem na grade dele, medidas no ultimo quadro em
// que ela apareceu (fora da tela ficam as de antes; nunca medida: 100)
pub fn pageRows(app: *const App, kind: dbm.worker.Kind) u32 {
    return dbm.screen.rowsFor(app.limit, switch (kind) {
        .sql => app.fit_sql,
        .terms, .terms_page => app.fit_terms,
        else => app.fit_data,
    });
}

// Ajustar a janela: a medida de uma grade neste quadro; outra que a anterior pede de novo quando a altura parar
pub fn fitSeen(app: *App, fit: *u32, rows: u32, now: f64) void {
    if (rows == fit.*) return;
    fit.* = rows;
    app.fit_wait.edited(now);
}

// Ajustar a janela (dono 15/12, 1.5.4): a grade de outra altura (janela, Log, linha dos filtros, aba, as divisorias da
// Pesquisa Avancada) pede as linhas que cabem agora: a aba Dados a partir da pagina que tem a 1a linha da tela, a grade
// da Pesquisa Avancada a mesma tabela (ficam as ocultas e as larguras); o resultado do SQL mede no Executar
pub fn fitToWindow(app: *App) void {
    if (app.limit != query.fit_rows) return;
    if (app.data != null and app.fit_data > 0 and app.fit_data != app.shown_rows and app.tableWanted() == app.selected) {
        app.page = app.shown_offset / app.fit_data;
        app.page_at = null;
        app.want_reload = true;
    }
    if (app.terms_grid != null and app.fit_terms > 0 and app.fit_terms != app.terms_rows) app.want_terms_page = app.termsHitWanted();
}

// A tabela que a tela vai mostrar: a pedida (na fila ou carregando) ou a da tela. O clique na lista compara com ela:
// A, B e A de novo antes de B chegar pede A (revisao 15/12: comparar com `selected` perdia o ultimo clique)
pub fn tableWanted(app: *const App) ?usize {
    if (app.want_select) |t| return t;
    if (app.slot.busyWith(.select)) return app.slot.req.table;
    return app.selected;
}

// O mesmo para a tabela da grade da Pesquisa Avancada (lista dos encontrados e Linhas)
pub fn termsHitWanted(app: *const App) usize {
    if (app.want_terms_page) |h| return h;
    if (app.slot.busyWith(.terms_page)) return app.slot.req.terms_hit;
    return app.terms_hit;
}

// Busca da caixa da aba Data no escopo atual (Enter ou 300 ms depois da ultima tecla). Todas as tabelas: a lista
// anterior some ate o resultado do termo novo chegar
pub fn runSearch(app: *App) void {
    app.search_wait.due = null;
    switch (dbm.screen.searchStep(app.scope, zstr(&app.search))) {
        .first_page => app.reloadFirstPage(),
        .all_tables, .no_list => |step| {
            app.clearGlobal();
            app.want_global = step == .all_tables;
        },
    }
}

// A busca global com este termo ainda e a que a tela pede: escopo Todas as tabelas, o mesmo texto na caixa e
// nenhum arquivo para abrir, reabrir (F5) ou fechar. Senao o resultado e descartado e a busca em andamento para.
pub fn wantsGlobal(app: *const App, term: *const [256:0]u8) bool {
    return app.scope == .all and !app.want_open and !app.want_refresh and !app.want_close and std.mem.eql(u8, zstr(term), zstr(&app.search));
}

// A grade da aba Dados mostra so uma parte da tabela: uma pesquisa (so espacos nao e uma) ou um filtro por valor
pub fn narrowed(app: *const App) bool {
    return std.mem.indexOfNone(u8, zstr(&app.applied_search), &std.ascii.whitespace) != null or app.filters.items.len > 0;
}

// A lista de Todas as tabelas toma o lugar da grade: nesse escopo e com um termo na caixa (so espacos nao e termo)
pub fn listsAll(app: *const App) bool {
    return dbm.screen.searchStep(app.scope, zstr(&app.search)) == .all_tables;
}

// Seletor da aba Data ou Configuracoes: o texto da caixa ainda nao aplicado neste escopo e buscado agora; o ja
// aplicado (a caixa vazia na pagina 2, por exemplo) deixa a pagina e a grade como estao
pub fn setScope(app: *App, s: settings.SearchScope) void {
    if (app.scope == s) return;
    app.scope = s;
    if (!dbm.screen.scopeApplied(s, zstr(&app.search), zstr(&app.applied_search), if (app.global) |*g| zstr(&g.term) else null)) app.runSearch();
}

// Tabela escolhida no resultado da busca global: abre na aba Data com a mesma busca e sem filtros por valor, para
// mostrar o numero listado (outra tabela ja abre sem eles); guarda o caminho de volta a lista (pedido 100) e o escopo e a
// caixa de antes, para o pedido que falhar (R4-3)
pub fn pickGlobal(app: *App, table: usize, term: *const [256:0]u8) void {
    app.list_pick = .{ .table = table, .term = term.*, .scope = app.scope, .box = app.search };
    app.scope = .table;
    app.search = term.*;
    app.search_wait.due = null;
    if (app.selected == table) {
        app.want_clear_filters = true; // update() limpa e recarrega da pagina 1
    } else {
        app.want_select = table; // o .select leva a caixa (jobs.start)
    }
}

// O pedido do clique na lista de Todas as tabelas chegou (o .select de outra tabela, o .reload da mesma). Falhou: o escopo e
// a caixa voltam ao que eram antes do clique e a seta de voltar sai, como Python, Go e Rust (revisao 16/12, R4-3). Com
// outro pedido na fila o que chegou nao era o dele: espera
pub fn pickDone(app: *App, ok: bool) void {
    const pick = if (app.list_pick) |*p| p else return;
    if (!pick.pending or app.want_select != null or reloadQueued(app)) return;
    if (ok) {
        pick.pending = false;
        return;
    }
    app.scope = pick.scope;
    app.search = pick.box;
    app.search_wait.due = null;
    app.list_pick = null;
}

// A seta de voltar (pedido 100) so vale enquanto a tabela aberta veio da lista, em Tabela atual e com o termo da lista na
// caixa (dbm.screen.backStays); outro termo, escopo ou tabela a tira de vez (chamado a cada quadro)
pub fn keepBack(app: *App) void {
    const pick = app.list_pick orelse return;
    if (!dbm.screen.backStays(app.scope, app.tableWanted(), zstr(&app.search), pick.table, zstr(&pick.term))) app.list_pick = null;
}

// A seta de voltar: Todas as tabelas com o termo daquela lista, e a lista de antes (ou pesquisada de novo: o mesmo
// resultado); o foco fica na busca (a seta some)
pub fn backToList(app: *App) void {
    const pick = app.list_pick orelse return;
    app.list_pick = null;
    app.search = pick.term;
    app.search_wait.due = null;
    app.focus_search = true;
    app.setScope(.all);
}

pub fn clearResult(app: *App) void {
    if (app.result) |*g| g.deinit();
    app.result = null;
    app.result_sel = .{};
}

// Erro de um trabalho: a linha da tela (motor: uma linha com prefixo; o comando recusado da aba SQL e as mensagens
// do programa: o texto do catalogo) e o texto inteiro no log (dbm.screen.errorLine)
pub fn fail(app: *App, msg: *Msg, err: anyerror) void {
    var sb: [1024]u8 = undefined;
    var fb: [1100]u8 = undefined;
    // exportacao ou Salvar cancelado: um aviso com o nome do arquivo, como nas outras 3 (antes "Canceled" em vermelho)
    if (err == error.Canceled and app.slot.req.kind == .export_) {
        msg.replace(false, dbm.screen.exportCanceled(&sb, app.slot.req.destPath()));
        return logEventShort(.warn, msg.text(), msg.text(), false);
    }
    const open_path: ?[]const u8 = if (app.slot.req.kind == .open) zstr(&app.slot.req.path) else null;
    const line = dbm.screen.errorLine(&sb, &fb, err, msg == &app.sql_msg, app.db.lastError(), open_path, app.slot.req.kind == .terms);
    // exportacao em pasta cujo desfazer guardou a pasta temporaria: a linha embaixo do erro diz onde estao os arquivos
    // antigos (na tela e na linha seguinte do Log)
    const kept = if (app.slot.req.kind == .export_) app.slot.progress.kept() else "";
    var kb: [5120]u8 = undefined;
    var ks: [6400]u8 = undefined;
    const kept_line = if (kept.len > 0) dbm.i18n.fmt(&kb, "err_old_kept", .{kept}) else "";
    msg.replace(!line.warn, if (kept.len > 0) std.fmt.bufPrint(&ks, "{s}\n{s}", .{ line.short, kept_line }) catch line.short else line.short);
    logEventShort(if (line.warn) .warn else .err, line.full, msg.text(), line.sql);
    if (kept.len > 0) status.logLine(kept_line);
}

pub fn setPath(app: *App, p: []const u8) void {
    copyZ(&app.path, p);
}

// Enter na caixa do caminho e Arquivo > Abrir o caminho digitado (item 14): vazio = a caixa de escolher arquivo;
// caminho relativo = "Arquivo nao encontrado" (nunca resolvido contra a pasta do exe); sem as aspas de "Copiar como
// caminho" do Windows
pub fn openTyped(app: *App) void {
    if (app.opening()) return; // abrindo um arquivo: Abrir... espera, como nas outras 3 (so o Cancelar e o Esc valem)
    const p = query.cleanPath(zstr(&app.path));
    switch (query.typedPath(p)) {
        .pick => app.want_browse = true,
        .not_found => app.status.set(true, "err_file_not_found", .{p}),
        .open => {
            std.mem.copyForwards(u8, &app.path, p);
            app.path[p.len] = 0;
            app.want_open = true;
        },
    }
}

// Executar (botao, menu, Ctrl+Enter) so com SQL na caixa, como nas outras 3 (so espacos: desligado)
pub fn hasSql(app: *const App) bool {
    return std.mem.trim(u8, zstr(&app.sql), &std.ascii.whitespace).len > 0;
}

// Enquanto o banco esta sendo aberto a outra thread troca db.table_names: nao desenhar o banco
pub fn opening(app: *const App) bool {
    return app.slot.busyWith(.open);
}

// Outro arquivo vai abrir (Abrir, Reabrir) ou este fecha: as contagens do que sai param (Slot.stopCounts)
pub fn leaving(app: *const App) bool {
    return app.want_open or app.want_close or app.want_refresh;
}
