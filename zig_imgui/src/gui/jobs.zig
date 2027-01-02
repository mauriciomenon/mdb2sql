// Trabalhos fora da thread da UI: o pedido (start copia o estado da tela) e o resultado (apply, ja na thread da UI),
// com a linha de aberto, o titulo da janela, o modo de leitura e as colunas ocultas da barra de baixo

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const query = dbm.query;
const worker = dbm.worker;
const access = dbm.access;
const i18n = dbm.i18n;
const capture_on = @import("build_options").capture;
const App = @import("app.zig").App;
const widgets = @import("widgets.zig");
const status = @import("status.zig");
const grid = @import("grid.zig");
const alert = &status.alert;
const zstr = widgets.zstr;
const copyZ = widgets.copyZ;
const setClipboard = widgets.setClipboard;
const localizeSchema = grid.localizeSchema;
const hiddenText = grid.hiddenText;
const logLine = status.logLine;
const logEvent = status.logEvent;
const logStale = status.logStale;

// Copia o estado da UI para o pedido e dispara a thread
pub fn start(app: *App, kind: worker.Kind) void {
    const r = &app.slot.req;
    r.kind = kind;
    r.limit = app.pageRows(kind); // Ajustar a janela: as linhas que cabem na grade deste pedido (1.5.4)
    app.asked_limit = app.limit; // a escolha de Linhas do pedido: a das linhas que ele trouxer (OC-2)
    switch (kind) {
        .open => {
            r.path = app.path;
            app.open_request = app.path;
            // Access ja convertido e salvo (chave caminho + tamanho + data, gravada nas configuracoes) e sem mudanca
            // desde entao: abre o SQLite salvo, sem converter de novo nem perguntar ao fechar
            const access_file = if (query.sourceKind(zstr(&app.path))) |k| k == .access else |_| false;
            if (access_file) {
                // a ultima pasta possivel do convertido e a subpasta ao lado do original: as sobras dela saem aqui
                var bb: [1100]u8 = undefined;
                const beside = access.besideDir(&bb, zstr(&app.path)) catch "";
                logStale(access.cleanupStale(app.io, beside));
                // vazia, some; nao existir ou ainda ter arquivos (outra sessao aberta) e o normal
                std.Io.Dir.cwd().deleteDir(app.io, beside) catch |e| switch (e) {
                    error.FileNotFound, error.DirNotEmpty => {},
                    else => {
                        var eb: [128]u8 = undefined;
                        logEvent(.warn, i18n.fmt(&eb, "err_generic", .{i18n.errText(e)}));
                    },
                };
            }
            if (access_file) if (app.prefs.savedFor(app.io, zstr(&app.path))) |dest| {
                copyZ(&r.path, dest);
                var lb: [2200]u8 = undefined;
                // o formato real do salvo, lido do proprio arquivo: SQLite ou DuckDB
                const saved_as = dbm.fileFormat(app.io, dest) orelse .sqlite;
                logLine(i18n.fmt(&lb, "converted_reused", .{ std.fs.path.basename(zstr(&app.path)), saved_as.label(), dest }));
            };
            r.table_name = app.start_table;
            app.start_table = "";
            // F5: a tabela que estava aberta, com a pesquisa aplicada a ela
            r.search = if (app.reopen != null) app.applied_search else @splat(0);
            if (app.reopen) |*k| if (k.table.len > 0) {
                r.table_name = k.table;
            };
        },
        .counts => app.counts_due = false,
        .select => {
            r.table = app.want_select orelse return;
            app.page = 0; // outra tabela: pagina 1
            app.page_at = null;
            // dono 16/12 (A46 secao 8): o termo da caixa vale para a tabela nova, da lista de tabelas ou da de Todas as
            // tabelas, como Python e Go (antes so a escolha na lista de Todas as tabelas o levava)
            r.search = app.search;
            r.marks = app.marksOf(r.table); // as marcadas desta tabela vem no topo
        },
        .search_all => r.search = app.search,
        .reload => {
            r.table = app.selected orelse return;
            r.columns = app.col_names;
            // em Todas as tabelas com termo a caixa e da lista de tabelas: a pagina recarregada (F5 com ordem ou filtro
            // de valor) fica com a pesquisa que a tabela ja tinha
            r.search = if (app.listsAll()) app.applied_search else app.search;
            r.filters = app.filters.items;
            r.sort_col = app.sort_col;
            r.sort_desc = app.sort_desc;
            r.key = app.data_key;
            r.marks = app.marksOf(r.table);
            r.only_marked = app.only_marked and r.marks.len > 0;
            r.offset = app.page_at orelse app.page * r.limit; // ◀ ▶: a linha que a seta pediu (turnPage)
        },
        .sql => r.sql = app.sql,
        .export_ => { // o resto e preenchido em startExport e saveTo
            r.wide_choice = app.want_wide; // a resposta vale so para esta gravacao
            app.want_wide = null;
        },
        .terms => {
            // uma pesquisa nova (state.searchTerms) ou a de novo das etapas que ficaram (state.changeSteps)
            const new = app.steps.searching == .new;
            app.clearTerms();
            // nova: as marcas saem agora; no resultado, ficam as das linhas que continuarem achadas
            if (new) app.resetTermMarks();
            r.term_marks = if (new) null else &app.term_marks;
            r.only_marked = app.terms_only_marked;
            r.terms_steps = app.steps.wanted();
            // as outras etapas procuram na tabela da primeira (ou em todas), qualquer que seja o escopo agora
            r.terms_only = if (!new) app.steps.only else if (app.terms_scope == .table) app.selected else null;
        },
        .terms_page, .terms_copy => {
            const res = if (app.terms_res) |*res| res else return;
            r.terms_res = res;
            r.terms_hit = if (kind == .terms_page) (app.want_terms_page orelse return) else app.terms_hit;
            if (r.terms_hit >= res.tables.len) return;
            const marks = app.term_marks.of(res.tables[r.terms_hit].table);
            if (kind == .terms_page and marks.len == 0) app.terms_only_marked = false; // nesta tabela nao ha marcadas
            const only = if (kind == .terms_page) app.terms_only_marked else app.copy_scope == .marked;
            app.copy_scope = null;
            r.marks = if (only) marks else &.{};
        },
    }
    app.busy_since = ig.igGetTime();
    app.slot.start() catch |e| {
        if (kind == .terms) _ = app.steps.settle(app.gpa, false, null);
        app.status.set(true, "err_worker", .{i18n.errText(e)});
    };
}

// Resultado de um trabalho, ja na thread da UI
pub fn apply(app: *App, result: worker.Out) void {
    var out = result;
    defer out.deinit(app.gpa); // libera o que nao foi aproveitado abaixo
    switch (out.kind) {
        // o arquivo anterior nao foi fechado (caminho que nao existe, tipo nao suportado, sem leitor de Access): a tela
        // fica com ele, o nome e a contagem dele; so o erro aparece (antes ela ficava com o nome do arquivo que falhou)
        .open => {
            var keep = app.reopen; // F5: o que fica da tela (o que sobrar dele e solto aqui)
            app.reopen = null;
            defer if (keep) |*k| k.deinit(app.gpa);
            if (worker.keptPrevious(&out, &app.db)) {
                app.start_sql = false;
                // o F5 que falhou: a tabela ficou na tela e os filtros de valor dela voltam (keepView os guardou)
                if (keep) |*k| dbm.gridtools.takeKept(app.gpa, &k.filters, app.col_names, &app.filters);
                // a contagem de linhas que a abertura parou (leaving) volta (revisao 15/12)
                app.counts_due = app.db.isOpen() and app.counts.len != app.db.table_names.len;
                // o anterior anexado de novo (worker .open): a tabela dos termos da Pesquisa Avancada saiu com ele
                if (out.reattached) app.clearTerms();
                if (out.relisted) { // as tabelas mudaram no disco: nada guardado pelo indice delas vale
                    app.clearTable();
                    app.clearGlobal();
                    app.dropSteps();
                    app.list_pick = null;
                    app.want_select = null;
                    app.want_reload = false;
                    app.gpa.free(app.counts);
                    app.counts = &.{};
                    app.resetMarks(app.db.table_names.len);
                    app.counts_due = true;
                }
            } else {
                app.page = 0; // so quando a abertura troca o arquivo (antes no pedido: o anterior mantido voltava a pagina)
                app.page_at = null;
                app.dropConverted(); // o convertido do anterior (o ATTACH dele saiu na troca, db.attachAs)
                app.dropQuestions();
                app.clearTable();
                app.clearResult();
                app.clearGlobal();
                app.dropSteps();
                app.clearTerms();
                app.list_pick = null; // a lista de Todas as tabelas era do arquivo de antes: a seta de voltar sai (pedido 100)
                // arquivo novo comeca sem o filtro da lista de tabelas e sem a busca da aba Data, no escopo de Settings
                // (o F5 mantem os tres, como no Python)
                if (keep == null) {
                    app.table_filter = @splat(0);
                    app.table_filter_applied = @splat(0);
                    app.table_filter_wait.due = null;
                    app.search = @splat(0);
                    app.search_wait.due = null;
                    app.scope = app.prefs.search_scope;
                }
                app.sql_msg.len = 0;
                app.tables_w = 0;
                app.opened +%= 1;
                app.want_select = null;
                app.want_reload = false;
                app.gpa.free(app.counts);
                app.counts = out.counts;
                out.counts = &.{};
                app.resetMarks(if (app.db.isOpen()) app.db.table_names.len else 0);
                app.source = if (app.db.isOpen()) out.source else null;
                app.loaded_path = if (app.db.isOpen()) app.open_request else @splat(0);
                app.opened_file = if (app.db.isOpen()) app.slot.req.path else @splat(0);
                app.updateTitle();
                // o SQLite convertido existe mesmo se a contagem foi cancelada: a UI fica com ele
                if (out.converted.len > 0) app.converted = .{ .tmp = out.converted, .source = app.slot.req.path };
                // a coluna Linhas vem depois, pelo trabalho .counts (update o dispara quando nada mais foi pedido), tambem com a
                // 1a tabela da lista sem abrir (a view sobre tabela apagada): as outras ficavam sem a contagem
                app.counts_due = app.db.isOpen();
                if (app.db.isOpen()) { // com a 1a tabela que nao abre tambem: o erro dela vem depois, no fail do fim
                    app.setLoadedStatus(true);
                    app.rememberDir(zstr(&app.slot.req.path));
                    // capturas de tela: so o nome do arquivo na caixa (a pasta tem o nome do usuario)
                    if (capture_on and app.capture_mode) copyZ(&app.path, std.fs.path.basename(zstr(&app.open_request)));
                    if (app.start_sql) {
                        app.want_run = true;
                        app.want_tab = .sql;
                    }
                }
                app.start_sql = false;
                if (out.err == null) {
                    const box = app.search;
                    const applied = app.applied_search;
                    app.takeTable(&out, if (keep != null) zstr(&applied) else "");
                    if (keep) |*k| {
                        app.search = box; // a caixa como estava (no escopo Todas, a pesquisa nao filtrava a tabela)
                        app.want_global = app.listsAll(); // a lista de Todas as tabelas de novo
                        // sem diferenciar maiusculas, como o worker escolhe a tabela (PR 32)
                        if (app.selected) |i| if (std.ascii.eqlIgnoreCase(app.db.table_names[i], k.table)) {
                            // a mesma tabela no F5: as larguras ficam (decisao D3), como no Go e no Rust, e as do Schema com
                            // as ocultas dele (15/12, as 4); uma medida ainda pendente continua pendente (revisao)
                            app.data_sel.fresh = k.data_fresh;
                            app.schema_sel.fresh = k.schema_fresh;
                            app.schema_sel.hidden = k.schema_hidden;
                            app.data_sel.hidden = .empty; // pelo nome, como a ordem: a coluna pode ter mudado de lugar
                            for (k.hidden.items) |kept| for (app.col_names, 0..) |name, c| {
                                if (c < @TypeOf(app.data_sel.hidden).bit_length and std.mem.eql(u8, name, kept)) app.data_sel.hidden.set(c);
                            };
                            dbm.gridtools.takeKept(app.gpa, &k.filters, app.col_names, &app.filters);
                            // pela coluna de mesmo nome (PR 32): sem ela no disco agora, a pagina vem sem ordem
                            app.sort_col = for (app.col_names, 0..) |name, c| {
                                if (std.mem.eql(u8, name, k.sort_name)) break c;
                            } else null;
                            app.sort_desc = k.sort_desc;
                            app.want_reload = app.filters.items.len > 0 or app.sort_col != null; // a pagina com os filtros e a ordem
                        };
                    }
                }
            }
        },
        .counts => {
            if (out.err == null and out.counts.len == app.db.table_names.len) {
                app.gpa.free(app.counts);
                app.counts = out.counts;
                out.counts = &.{};
                app.counts_due = false; // inteira, mesmo parada no fim por um pedido do usuario: nao roda de novo
            }
            // parada (outro arquivo, Fechar, o Cancelar do usuario): nunca um erro na barra (a pergunta de sair nao para
            // mais a contagem: screen.exitCancels)
            if (out.err) |e| if (e == error.Canceled) return;
        },
        .select => if (out.err == null) {
            app.clearTable();
            app.takeTable(&out, zstr(&app.slot.req.search));
        },
        .search_all => {
            // termo apagado ou trocado, outro escopo, tabela ou arquivo: resultado velho (ou o Cancelar dele) some
            if (!app.wantsGlobal(&app.slot.req.search)) return;
            app.clearGlobal(); // falha: lista vazia e o erro na barra de status
            if (out.err == null) {
                app.global = .{ .term = app.slot.req.search, .hits = out.hits };
                out.hits = &.{};
            }
        },
        .reload => if (out.err == null) {
            app.failed_search = @splat(0);
            app.found = out.found;
            if (app.data) |*old| old.deinit();
            app.data = out.data;
            out.data = null;
            app.shown_offset = app.slot.req.offset; // a pagina que chegou (a linha de baixo so muda agora)
            app.shown_only = app.slot.req.only_marked;
            app.shown_rows = app.slot.req.limit;
            app.shown_limit = app.asked_limit;
            app.data_sel.row = null; // as colunas ocultas continuam valendo na mesma tabela
            app.marked_top = out.marked;
            app.total = out.total;
            app.applied_search = app.slot.req.search;
            app.keepApplied(app.slot.req.sort_col, app.slot.req.sort_desc);
            // a pagina passou do fim (linhas que sairam dela foram marcadas): a ultima que existe. Pela 1a linha da tela: a
            // pagina de ◀ ▶ (page_at) pode nao comecar num multiplo das linhas dela (PR 35)
            const listed = app.total -| app.marked_top;
            if (app.shown_offset > 0 and !app.only_marked and app.shown_offset >= listed) {
                app.page = if (listed == 0) 0 else (listed - 1) / app.shown_rows;
                app.page_at = null;
                app.want_reload = true;
            }
        } else app.restoreApplied(), // falhou ou foi cancelada: os controles voltam as linhas da tela (PR 35)
        .sql => {
            // erro: a grade velha some; certo: o erro anterior sai da linha do botao e da barra de baixo
            app.clearResult();
            if (out.err == null) alert.clearSql();
            if (out.result) |g| {
                app.result = g;
                out.result = null;
                app.result_sql = app.slot.req.sql;
                app.sql_msg.replace(false, sqlRowsCols(&app.sql_msg.buf, g.rows.len, g.columns.len, g.truncated));
                var lb: [160]u8 = undefined;
                logLine(i18n.fmt(&lb, "log_sql_done", .{ app.sql_msg.text(), out.sql_ms }));
            }
        },
        .terms => {
            app.slot.req.terms_steps = &.{};
            if (app.steps.settle(app.gpa, out.err == null, app.slot.req.terms_only)) {
                app.terms_text[0] = 0; // a lista da caixa virou a linha de uma etapa
                app.boxChanged();
            }
            app.terms_seconds = ig.igGetTime() - app.busy_since;
            if (out.err == null) {
                if (out.term_marks) |kept| {
                    app.term_marks.deinit(app.gpa);
                    app.term_marks = kept;
                    out.term_marks = null;
                }
                app.terms_res = out.terms;
                app.terms_grid = out.data;
                app.terms_rows = app.slot.req.limit;
                out.terms = null;
                out.data = null;
                app.terms_only_marked = app.terms_only_marked and app.term_marks.of(app.termsTable()).len > 0;
                app.terms_shown_only = app.terms_only_marked;
                // Linhas trocado com a pesquisa rodando: a grade vem de novo com as linhas de agora (revisao 15/12; 1.5.4:
                // em Ajustar a janela, as que cabem nela) (sem tabela achada nao ha grade: o pedido daria "tabela nao
                // encontrada")
                if (app.terms_grid != null and app.slot.req.limit != app.pageRows(.terms)) app.want_terms_page = app.terms_hit;
            }
        },
        .terms_page => if (out.err == null) {
            if (app.terms_grid) |*g| g.deinit();
            app.terms_grid = out.data;
            app.terms_rows = app.slot.req.limit;
            app.terms_shown_only = app.slot.req.marks.len > 0;
            out.data = null;
            // a mesma tabela de novo (outro Linhas): ficam as ocultas e as larguras, como nas outras 3 (auditoria 15/12);
            // A, B e A de novo antes de B chegar (ou com B que falhou) comeca de novo, como nas outras 3 (revisao 16/12)
            if (app.slot.req.terms_hit == app.terms_hit and !app.terms_left) app.terms_sel.row = null else app.terms_sel = .{};
            app.terms_hit = app.slot.req.terms_hit;
            app.terms_left = false;
        } else if (app.want_terms_page == null) {
            app.terms_left = false; // a que falhou nao deixa a grade da tela comecar de novo no proximo Linhas
        },
        .terms_copy => if (out.copied) |text| {
            setClipboard(text);
            status.copied = .{ .hits = app.slot.progress.done.load(.monotonic) };
        },
        .export_ => if (out.err == null) {
            const r = &app.slot.req;
            // Salvar em DuckDB, Excel (ou SQLite de um banco que nao e Access): o arquivo aberto conta como salvo
            if (app.saving) app.saved(r.destPath(), switch (r.export_kind.format()) {
                .sqlite => .sqlite,
                .duckdb => .duckdb,
                .xlsx, .csv => .xlsx,
            });
            // .xlsx: o que o Excel nao comporta aparece na mesma linha e a faz um aviso (nada some calado)
            const p = &app.slot.progress;
            app.status.replace(false, dbm.screen.exportedText(&app.status.buf, r.export_kind, out.exported, r.destPath(), p.cut_cells, p.cut_cols));
            logEvent(if (p.cut_cells + p.cut_cols > 0) .warn else .info, app.status.text());
        } else if (out.err.? == error.WideIntegers) {
            app.ask_wide = app.slot.progress.wide;
            return; // ainda nao acabou: `saving` e `exit_save` esperam a resposta (drawWide)
        },
    }
    if (out.kind == .export_) {
        app.gpa.free(app.slot.req.hits);
        app.slot.req.hits = &.{};
        app.saving = false;
        if (out.err) |e| {
            app.exit_save = false; // nao salvou: o programa fica aberto
            // com a pergunta "Sair cancela a exportacao" na tela: fica aberto, para o erro ser visto
            if (e != error.Canceled and app.exit_ask == .export_running) app.exit_ask = null;
        }
    }
    // o arquivo abriu e a 1a tabela nao: o erro e o dela, e nao "Nao foi possivel abrir o arquivo"
    if (out.kind == .open and out.source != null and app.db.isOpen()) app.slot.req.kind = .select;
    // a tabela pedida pela lista de Todas as tabelas chegou ou falhou (R4-3; depois do restoreApplied da recarga)
    if (out.kind == .select or out.kind == .reload) app.pickDone(out.err == null);
    if (out.err) |e| return app.fail(if (out.kind == .sql) &app.sql_msg else &app.status, e);

    // Estado inicial pedido na linha de comando (--search, --cell), quando os dados dele chegam
    if (out.kind == .open) {
        if (app.start_search.len > 0 and app.selected != null) {
            copyZ(&app.search, app.start_search);
            app.runSearch(); // no escopo de Settings: esta tabela ou todas
        }
        app.start_search = "";
    }
    if (app.start_cell) |cell| if (!app.want_run and !app.want_reload) {
        const sel = if (out.kind == .sql) &app.result_sel else &app.data_sel;
        sel.* = .{ .row = cell[0], .col = cell[1], .popup = true };
        app.start_cell = null;
    };
}

// "Aberto: <arquivo> (<n> tabelas)" no idioma atual; log = false ao so traduzir a mesma mensagem. O leitor fica
// fixo a direita da barra de baixo (e vai para o log junto)
pub fn setLoadedStatus(app: *App, log: bool) void {
    if (app.source == null) return;
    var buf: [1024]u8 = undefined;
    const name = std.fs.path.basename(zstr(&app.loaded_path));
    const n = app.db.table_names.len;
    const s = i18n.fmtCount(&buf, "status_loaded", n, .{ name, n });
    if (log) {
        app.status.setText(false, s);
        var sb: [160]u8 = undefined;
        logLine(app.sourceText(&sb));
    } else app.status.replace(false, s);
    app.status.loaded = true;
}

// Titulo da janela: "<arquivo> - mdb2sql 1.5.5 - Zig" com arquivo aberto, senao "mdb2sql 1.5.5 - Zig"
pub fn updateTitle(app: *App) void {
    const w = app.window orelse return;
    var tb: [1100]u8 = undefined;
    w.setTitle(dbm.about.windowTitleFor(&tb, std.fs.path.basename(zstr(&app.loaded_path))));
}

// Modo de leitura do arquivo aberto (direita da barra de baixo): "Aberto via Access ODBC, convertido para
// SQLite", "Aberto via mdbtools, ...", "Aberto via SQLite" ou "Aberto via DuckDB"; vazio sem arquivo
pub fn sourceText(app: *const App, buf: []u8) []const u8 {
    const src = app.source orelse return "";
    if (app.opening() or !app.db.isOpen()) return "";
    return if (src.isAccess()) i18n.fmt(buf, "source_via_converted", .{src.label()}) else i18n.fmt(buf, "source_via", .{src.label()});
}

// Colunas ocultas da grade da aba atual (direita da barra de baixo): "1 coluna oculta", "3 colunas ocultas" ou vazio
pub fn hiddenNow(app: *const App, buf: []u8) []const u8 {
    if (app.opening() or !app.db.isOpen()) return "";
    return switch (app.tab) {
        .data => hiddenText(buf, &app.data_sel, if (app.data) |g| g.columns.len else 0),
        .sql => hiddenText(buf, &app.result_sel, if (app.result) |g| g.columns.len else 0),
        .terms => hiddenText(buf, &app.terms_sel, if (app.terms_grid) |g| g.columns.len else 0),
        .schema => hiddenText(buf, &app.schema_sel, if (app.schema) |g| g.columns.len else 0),
    };
}

// Tabela recem-carregada (schema + primeira pagina): comeca sem ordenacao, com a busca do pedido (a da caixa; no F5, a
// que a tabela tinha)
pub fn takeTable(app: *App, out: *worker.Out, search: []const u8) void {
    app.selected = out.table orelse return;
    app.reveal_selected = true;
    app.schema = out.schema;
    if (app.schema) |*g| localizeSchema(g);
    app.col_names = out.columns;
    app.data = out.data;
    app.shown_offset = 0; // a 1a pagina da tabela que chegou
    // e a pedida: o F5 (a mesma tabela) volta para a pagina 1, como o Python; sem isto a recarga seguinte (ordem, filtro)
    // pedia a pagina de antes do F5 (page) ou a linha de ◀ ▶ (page_at; PR 36)
    app.page = 0;
    app.page_at = null;
    app.shown_only = false;
    app.only_marked = false; // a caixa "So as marcadas" desliga com a tabela nova, como Python e Rust (revisao final 16/12)
    app.shown_rows = app.slot.req.limit;
    app.shown_limit = app.asked_limit;
    out.schema = null;
    out.data = null;
    app.data_key = out.key;
    app.marked_top = out.marked;
    app.total = out.total;
    app.found = out.found;
    app.failed_search = @splat(0);
    copyZ(&app.search, search);
    copyZ(&app.applied_search, search);
    app.search_wait.due = null; // tecla pendente da tabela anterior nao busca nesta
    app.sort_col = null;
    app.sort_desc = false;
    app.keepApplied(null, false); // a tabela nova chega sem filtros nem ordem
}

// Resultado do SQL: "3 linhas, 1 coluna" (cada contagem com o seu plural)
fn sqlRowsCols(buf: []u8, rows: usize, cols: usize, more: bool) []const u8 {
    var rb: [48]u8 = undefined;
    var cb: [48]u8 = undefined;
    // no limite de linhas: "100+ linhas, 3 colunas", como nas outras 3 (1.5.3)
    const rows_text = if (more) i18n.fmt(&rb, "sql_more_rows", .{rows}) else i18n.fmtCount(&rb, "sql_rows", rows, .{rows});
    return std.fmt.bufPrint(buf, "{s}, {s}", .{ rows_text, i18n.fmtCount(&cb, "sql_cols", cols, .{cols}) }) catch "";
}
