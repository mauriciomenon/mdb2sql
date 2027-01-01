// --capture (auxiliar de teste, so no exe de -Dcapture=true; o roteiro em src/capture.zig): o Capture e os passos (o
// estado que cada passo pede, as teclas e a espera ate assentar). O quadro, as conferencias e o PNG: capture_frames.zig

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const dialog = @import("../dialog.zig");
const settings = dbm.settings;
const access = dbm.access;
const i18n = dbm.i18n;
const App = @import("app.zig").App;
const widgets = @import("widgets.zig");
const status = @import("status.zig");
const frames = @import("capture_frames.zig");
const Fbo = frames.Fbo;
const session_log = &status.session_log;
const zstr = widgets.zstr;
const copyZ = widgets.copyZ;
const markLogRead = status.markLogRead;

pub extern fn shim_key(key: c_int, down: bool) void;

// Roteiro de --capture (dbm.capture.plan): cada passo pede um estado, espera o trabalho acabar e alguns quadros
// para o layout assentar, e grava o PNG. Passo sem o que precisa (coluna, tabela ou Access convertido que o
// banco nao tem) e pulado e listado em <pasta>/capture_skipped.txt.
pub const Capture = struct {
    out_dir: []const u8,
    fbo: Fbo,
    step: usize = 0,
    applied: bool = false,
    settle: u32 = 0,
    since: f64 = 0, // igGetTime() do 1o quadro ocioso do passo
    failed: ?[]const u8 = null,
    skipped: std.ArrayList(u8) = .empty,
    deleted_tmp: ?access.TempPath = null, // passo final: o temporario que tem de sumir
    // MDB2SQL_CAPTURE_SAVE=sqlite|duckdb|xlsx: o passo final salva (sem a caixa, na pasta das capturas) antes de fechar
    save_type: ?dialog.SaveType = null,
    saved_path: ?[]const u8 = null, // Salvar: o arquivo que tem de existir (do gpa)
    esc_frames: u32 = 0, // passo exit_esc: quadros desde o pedido de saida; Esc solto aos 12
    wrong: std.ArrayList(u8) = .empty, // conferencias que falharam (a captura segue; saida 2 no fim)
    hidden_before: usize = 0, // click_cell: colunas ocultas antes do clique
    cleared: bool = false, // global_clear: o termo foi apagado com a busca rodando
    hit_rows: u64 = 0, // open_hit: linhas que a busca global listou para a tabela
    reopen_closed: bool = false, // reopen: o arquivo ficou fechado enquanto abria de novo (A30)
    release_key: ?c_int = null, // passos key_*: tecla apertada, solta no quadro seguinte
    source_path: [1024:0]u8 = @splat(0), // prompt_delete: o Access de origem (reopen_saved abre de novo)
    pending_mark: bool = false, // search_mark: a busca rodou, falta marcar a 1a linha nao marcada
    terms_phase: u8 = 0, // terms: 1 = pesquisando; 2 = RANGER_SOSTAT escolhida na lista
    terms_file: []const u8 = "", // MDB2SQL_CAPTURE_TERMS: a lista colada na aba Termos
    terms_report: std.ArrayList(u8) = .empty, // capture_terms.txt
    dialog: bool = false, // MDB2SQL_CAPTURE_DIALOG=1: o passo save_dialog abre a caixa nativa
    log_mark: usize = 0, // prompt_delete: tamanho do Log antes de Fechar
    only: []const u8 = "", // MDB2SQL_CAPTURE_ONLY: comecos de nome dos passos que rodam (vazio = todos; x_ so pedido)
    dlg: usize = 0, // x_dialogs: o estado (idioma x dialogo) da vez (capture_dialogs.zig)
    dlg_frame: u32 = 0, // quadros no estado
    dlg_done: bool = false,
    dlg_open_at: f64 = 0, // cancel_open: igGetTime() do pedido de abertura do estado (0 = nao pedida)
    dlg_total: u64 = 0, // o total da aba Dados antes do 1.234.567 da pergunta de exportar

    // o quadro, as conferencias e o PNG (capture_frames.zig)
    pub const after = frames.after;
    pub const check = frames.check;
    pub const note = frames.note;
    pub const save = frames.save;
    pub const report = frames.report;

    // a geometria dos dialogos (capture_dialogs.zig)
    pub const dialogsStep = @import("capture_dialogs.zig").step;

    fn wanted(only: []const u8, name: []const u8) bool {
        var it = std.mem.tokenizeScalar(u8, only, ',');
        while (it.next()) |prefix| if (std.mem.startsWith(u8, name, prefix)) return true;
        return false;
    }

    pub fn size(c: *const Capture) [2]u32 {
        const s = dbm.capture.plan[@min(c.step, dbm.capture.plan.len - 1)];
        return .{ s.w, s.h };
    }

    // Nada rodando nem pedido, banco aberto com uma tabela: pronto para o proximo estado
    pub fn ready(app: *const App) bool {
        if (app.slot.busy() or app.want_open or app.want_reload or app.want_run or app.want_select != null or app.want_global or
            app.search_wait.due != null or app.want_filter != null or app.want_unfilter != null or app.want_clear_filters or
            app.want_close or app.want_save != null or app.want_mark != null or app.want_unmark_all or
            app.want_terms or app.want_terms_page != null or app.want_terms_copy or app.want_step != null or
            app.want_term_mark != null or app.want_term_unmark or app.counts_due) return false;
        return app.db.isOpen() and app.selected != null;
    }

    // O estado pedido pelo passo ja esta na tela (o passo Fechar termina sem banco aberto)
    pub fn settled(c: *const Capture, app: *const App) bool {
        switch (dbm.capture.plan[c.step].action) {
            // saida pedida, pergunta aberta, Esc: a pergunta fecha e o programa continua aberto
            .exit_esc => return c.esc_frames > 14 and app.exit_ask == null and !app.quit and ready(app),
            .prompt => return app.exit_ask == .unsaved and !app.slot.busy(),
            .prompt_delete => return !app.slot.busy() and !app.want_close and !app.db.isOpen() and app.converted == null,
            .search_mark => return !c.pending_mark and ready(app),
            .terms => return c.terms_phase == 2 and ready(app),
            .dialogs => return c.dlg_done and ready(app),
            .export_whole => return c.dlg_frame > submenu_keys and ready(app),
            .wide_save => return app.ask_wide == null and app.want_wide == null and ready(app),
            // a abertura rodando, com a barra de baixo na tela (aparece aos 0,15 s)
            // shortcut: um Access que converte em menos de 1 s nunca assenta (para no limite de 15 min); os da captura levam segundos
            .open_wait => return app.slot.busyWith(.open) and ig.igGetTime() - app.busy_since > 0.3,
            .open_ask => return app.ask_cancel_open or !app.slot.busy(),
            else => return ready(app),
        }
    }

    // Passos de duas fases: depois da busca, marca a 1a linha nao marcada; depois da pesquisa de termos, escolhe a
    // tabela RANGER_SOSTAT na lista
    fn secondPhase(c: *Capture, app: *App) void {
        if (!c.applied or !ready(app)) return;
        if (c.pending_mark) {
            c.pending_mark = false;
            const rows = if (app.data) |g| g.rows.len else 0;
            if (app.marked_top < rows) app.want_mark = app.marked_top else c.note(app.gpa, "the search found no row to mark");
        }
        if (c.terms_phase == 1) {
            c.terms_phase = 2;
            const res = app.terms_res orelse return c.note(app.gpa, "the term search gave no result");
            for (res.tables, 0..) |hit, i| if (std.mem.eql(u8, app.db.table_names[hit.table], dbm.capture.first_table)) {
                if (i != app.terms_hit) app.want_terms_page = i;
            };
        }
    }

    // wide_save: a pergunta dos inteiros na tela: a resposta do passo pelo teclado (dlg_frame conta os quadros dela)
    fn answerWide(c: *Capture, app: *const App) void {
        if (app.ask_wide == null) return;
        c.dlg_frame += 1;
        const arg = dbm.capture.plan[c.step].arg;
        if (c.dlg_frame == 8 and std.mem.eql(u8, arg, "text")) c.press(false, ig.ImGuiKey_RightArrow);
        if (c.dlg_frame == 12) c.press(false, if (std.mem.eql(u8, arg, "cancel")) ig.ImGuiKey_Escape else ig.ImGuiKey_Enter);
    }

    // export_whole: no menu Exportar... ja aberto, a seta para cima vai ao ultimo item e a da direita abre o submenu dele
    const submenu_keys = 16;
    fn openSubmenu(c: *Capture) void {
        c.dlg_frame += 1;
        if (c.dlg_frame == 8) c.press(false, ig.ImGuiKey_UpArrow);
        if (c.dlg_frame == submenu_keys) c.press(false, ig.ImGuiKey_RightArrow);
    }

    // o arquivo que o passo wide_save grava, na pasta das capturas (do gpa)
    pub fn widePath(c: *const Capture, app: *const App) ![]const u8 {
        const name = try std.fmt.allocPrint(app.gpa, "{s}.sqlite", .{dbm.capture.plan[c.step].name});
        defer app.gpa.free(name);
        return std.fs.path.join(app.gpa, &.{ c.out_dir, name });
    }

    // capture_terms.txt: o resumo, o tempo, as tabelas com acerto, os nao encontrados e as linhas de RANGER_SOSTAT
    pub fn recordTerms(c: *Capture, app: *const App, how: []const u8) void {
        const res = app.terms_res orelse return;
        const rep = &c.terms_report; // texto do --capture (auxiliar de teste)
        const a = app.gpa;
        var summary: [2200]u8 = undefined;
        rep.print(a, "[{s}] {s}\r\ntempo: {d:.2} s\r\ntabelas:", .{ how, @import("terms_tab.zig").summaryText(app, &summary, &res), app.terms_seconds }) catch return;
        for (res.tables) |hit| rep.print(a, " {s} ({d});", .{ app.db.table_names[hit.table], hit.rows }) catch return;
        rep.print(a, "\r\nnao encontrados: {s}\r\n", .{res.not_found}) catch return;
        const g = app.terms_grid orelse return;
        if (app.terms_hit >= res.tables.len) return;
        rep.print(a, "{s}:\r\n", .{app.db.table_names[res.tables[app.terms_hit].table]}) catch return;
        // as colunas que identificam o ponto (a grade so tem as colunas da tabela, item 19 d)
        var picks: [4]?usize = .{ null, null, null, null };
        for (g.columns, 0..) |col, i| for ([_][]const u8{ "PNTNAM", "RTUNO", "PNTNO", "SUBNAM" }, 0..) |want, k| {
            if (std.ascii.eqlIgnoreCase(col, want)) picks[k] = i;
        };
        for (g.rows) |row| {
            for (picks, 0..) |p, k| if (p) |i| rep.print(a, "{s}{s}", .{ if (k > 0) " | " else "  ", row[i] orelse "" }) catch return;
            rep.appendSlice(a, "\r\n") catch return;
        }
        rep.appendSlice(a, "\r\n") catch {
            c.failed = "out of memory";
        };
    }

    fn skip(c: *Capture, gpa: std.mem.Allocator, why: []const u8) void {
        c.skipped.print(gpa, "{s}: {s}\n", .{ dbm.capture.plan[c.step].name, why }) catch {
            c.failed = "out of memory";
        };
        c.step += 1;
        c.applied = false;
    }

    // Antes de app.update(): pede o estado do passo atual quando nada esta rodando
    pub fn before(c: *Capture, app: *App) void {
        // tecla do passo anterior: solta (o atalho ja foi visto no quadro em que foi apertado)
        if (c.release_key) |k| {
            shim_key(k, false);
            shim_key(ig.ImGuiMod_Ctrl, false);
            c.release_key = null;
        }
        c.secondPhase(app);
        if (c.applied and c.step < dbm.capture.plan.len and dbm.capture.plan[c.step].action == .dialogs and !c.dlg_done) c.dialogsStep(app);
        if (c.applied and c.step < dbm.capture.plan.len and dbm.capture.plan[c.step].action == .wide_save) c.answerWide(app);
        if (c.applied and c.step < dbm.capture.plan.len and dbm.capture.plan[c.step].action == .export_whole) c.openSubmenu();
        // reopen: o arquivo aberto fica aberto ate o mesmo abrir de novo (closeFile limpa loaded_path; o worker nao)
        if (c.applied and c.step < dbm.capture.plan.len and dbm.capture.plan[c.step].action == .reopen and app.loaded_path[0] == 0) c.reopen_closed = true;
        // global_clear: o termo e apagado com a busca rodando, como o usuario apagando a caixa
        if (c.applied and c.step < dbm.capture.plan.len and dbm.capture.plan[c.step].action == .global_clear and
            !c.cleared and app.slot.busyWith(.search_all))
        {
            c.cleared = true;
            app.search[0] = 0;
            app.search_wait.edited(ig.igGetTime());
        }
        while (true) {
            if (c.step == dbm.capture.plan.len or c.applied) return;
            // MDB2SQL_CAPTURE_ONLY=u_,v_: so os passos que comecam assim (medicao rapida); os outros nem rodam
            const name = dbm.capture.plan[c.step].name;
            if ((c.only.len > 0 and !wanted(c.only, name)) or (c.only.len == 0 and std.mem.startsWith(u8, name, "x_"))) {
                c.step += 1;
                continue;
            }
            // reopen_saved comeca com o arquivo fechado (depois do Salvar)
            if (dbm.capture.plan[c.step].action == .reopen_saved) {
                if (app.slot.busy() or app.exit_ask != null) return;
                if (c.apply(app)) return;
                continue;
            }
            // open_ask comeca com a abertura do passo anterior ainda rodando (o Esc pergunta)
            if (dbm.capture.plan[c.step].action == .open_ask) {
                if (c.apply(app)) return;
                continue;
            }
            if (!app.slot.busy() and !app.want_open and !app.db.isOpen()) {
                c.failed = if (app.db.lastError().len > 0) app.db.lastError() else "the database did not open";
                return;
            }
            if (!ready(app)) return;
            if (c.apply(app)) return;
        }
    }

    // Atalho de teclado de verdade: o ImGui ve a tecla no proximo quadro; before() solta no seguinte
    pub fn press(c: *Capture, ctrl: bool, key: c_int) void {
        if (ctrl) shim_key(ig.ImGuiMod_Ctrl, true);
        shim_key(key, true);
        c.release_key = key;
    }

    // true = estado pedido; false = passo pulado (o laco tenta o proximo)
    fn apply(c: *Capture, app: *App) bool {
        const cap = dbm.capture;
        const action = cap.plan[c.step].action;
        // cada passo comeca sem os dialogos e menus do passo anterior, na aba Dados (os de SQL na aba SQL; os de
        // atalho na aba em que estao)
        if (action != .about) app.about_open = false;
        if (action != .export_ask) app.ask_export = null;
        app.ask_terms = null;
        app.close_popups = true;
        switch (action) {
            .schema_tab => app.want_tab = .schema,
            .sql_tab, .sql_templates, .sql_template, .sql_error, .sql_write, .key_ctrl_enter => app.want_tab = .sql,
            .terms, .terms_show, .terms_empty, .prefs_terms, .terms_keep, .terms_save, .terms_target, .terms_more, .terms_mark, .terms_only, .terms_menu, .terms_ask, .terms_back, .copied => app.want_tab = .terms,
            .key_ctrl_f => {},
            else => app.want_tab = .data,
        }
        // so os passos de Log abrem o painel (a captura nao le nem grava as configuracoes)
        app.prefs.log_open = action == .log or action == .log_error_open;
        if (app.prefs.log_open) markLogRead();
        if (action != .prompt) app.exit_ask = null;
        if (action != .display_warning) app.display_dismiss = true;
        switch (action) {
            .exit_esc => {
                if (app.converted == null) {
                    c.skip(app.gpa, "not an Access file (no exit prompt)");
                    return false;
                }
                c.esc_frames = 0;
                c.press(true, ig.ImGuiKey_Q); // Sair pelo atalho Ctrl+Q
            },
            .export_ask => {
                if (app.applied_search[0] == 0 and app.filters.items.len == 0) {
                    c.skip(app.gpa, "no search or filter on the open table");
                    return false;
                }
                app.want_export = .table_csv;
            },
            .header_menu, .cell_menu => {
                if (app.col_names.len == 0 or app.data == null or app.data.?.rows.len == 0) {
                    c.skip(app.gpa, "the open table has no rows");
                    return false;
                }
                // a primeira coluna visivel (os passos de Colunas ocultam algumas)
                var col: usize = 0;
                while (col + 1 < app.col_names.len and app.data_sel.hidden.isSet(col)) col += 1;
                if (action == .header_menu) {
                    app.data_sel.header_col = col;
                    app.data_sel.popup_header = true;
                } else app.data_sel = .{ .row = 0, .col = col, .popup = true, .hidden = app.data_sel.hidden };
            },
            .file_menu => app.start_menu = .File,
            .export_menu => app.start_menu = .Export,
            .edit_menu => app.start_menu = .Edit,
            .view_menu => app.start_menu = .View,
            .table => {
                const i = indexOf(app.db.table_names, cap.plan[c.step].arg) orelse {
                    c.skip(app.gpa, "table not found");
                    return false;
                };
                if (app.selected != i) app.want_select = i;
            },
            .search_mark, .search_only => {
                // busca digitada na aba Dados (Tabela atual); search_mark marca depois a 1a linha nao marcada
                app.scope = .table;
                copyZ(&app.search, cap.plan[c.step].arg);
                app.runSearch();
                c.pending_mark = action == .search_mark;
            },
            .only_marked => {
                app.only_marked = true;
                app.reloadFirstPage();
            },
            .unmark_all => app.want_unmark_all = true,
            .page_next => app.turnPage(true), // o ▶ da aba Dados
            .favorites => {
                // as 3 favoritas (as que o arquivo tiver) e o menu do clique direito na tabela aberta
                for (cap.fav_tables) |name| if (indexOf(app.db.table_names, name)) |i| {
                    if (!dbm.gridtools.isFavorite(app.favorites.items, name)) app.toggleFavorite(i);
                };
                app.fav_menu = app.selected;
            },
            .terms, .terms_keep => {
                if (c.terms_file.len == 0) {
                    c.skip(app.gpa, "no term list (MDB2SQL_CAPTURE_TERMS=<file>)");
                    return false;
                }
                // a lista colada e a comparacao do passo; o escopo fica o de abertura da aba (Todas as tabelas, item 17)
                const text = std.Io.Dir.cwd().readFile(app.io, c.terms_file, app.terms_text[0 .. app.terms_text.len - 1]) catch {
                    c.skip(app.gpa, "the term list could not be read");
                    return false;
                };
                app.terms_text[text.len] = 0;
                // secao 22: as Preferencias desta pesquisa com as linhas em branco e so com "-" mantidas
                if (action == .terms_keep) app.terms_ignore = .{ .blank = false, .dash = false };
                app.steps.in_results = false; // uma pesquisa nova, tambem depois dos passos das etapas
                app.boxChanged();
                app.terms_match = if (std.mem.eql(u8, cap.plan[c.step].arg, "contains")) .contains else .whole;
                app.want_terms = true;
                c.terms_phase = 1;
            },
            .terms_target, .terms_more, .terms_back => {
                if (app.steps.done().len == 0) {
                    c.skip(app.gpa, "no step searched");
                    return false;
                }
                c.hidden_before = app.steps.done().len;
                const arg = cap.plan[c.step].arg;
                if (action == .terms_back) app.want_step = .back else if (action == .terms_target) app.pickTarget(true) else {
                    const cut = std.mem.indexOfScalar(u8, arg, ':').?;
                    const text = arg[cut + 1 ..];
                    @memcpy(app.terms_text[0..text.len], text);
                    app.terms_text[text.len] = 0;
                    app.boxChanged();
                    app.terms_match = if (std.mem.eql(u8, arg[0..cut], "contains")) .contains else .whole;
                    app.want_terms = true;
                }
            },
            .terms_mark, .terms_only, .terms_menu, .terms_ask => {
                if (app.terms_grid == null or app.terms_grid.?.rows.len == 0) {
                    c.skip(app.gpa, "no row found by the term search");
                    return false;
                }
                switch (action) {
                    .terms_mark => app.want_term_mark = 0,
                    .terms_only => {
                        app.terms_only_marked = true;
                        app.want_terms_page = app.terms_hit;
                    },
                    .terms_menu => app.terms_sel = .{ .row = 0, .col = 1, .popup = true, .hidden = app.terms_sel.hidden },
                    else => if (std.mem.eql(u8, cap.plan[c.step].arg, "copy")) {
                        app.want_terms_copy = true;
                    } else {
                        app.want_export = .terms_xlsx;
                    },
                }
            },
            .copied => status.copied = .{ .hits = 12 },
            .export_whole => {
                app.start_menu = .Export;
                c.dlg_frame = 0;
            },
            .terms_show => if (app.terms_res == null) {
                c.skip(app.gpa, "no term search result");
                return false;
            },
            .terms_save => {
                if (!c.dialog or app.terms_res == null) {
                    c.skip(app.gpa, "the native save box needs MDB2SQL_CAPTURE_DIALOG=1 and a term search result");
                    return false;
                }
                app.want_export = .terms_xlsx; // = o botao Salvar
            },
            .dialogs => {
                c.dlg = 0;
                c.dlg_frame = 0;
                c.dlg_done = false;
            },
            .wide_save => {
                c.dlg_frame = 0;
                const p = c.widePath(app) catch {
                    c.failed = "out of memory";
                    return true;
                };
                defer app.gpa.free(p);
                app.saveTo(p, .sqlite);
            },
            .save_dialog => {
                if (!c.dialog) {
                    c.skip(app.gpa, "the native save box blocks (MDB2SQL_CAPTURE_DIALOG=1 and a script that closes it)");
                    return false;
                }
                app.want_save = .save;
            },
            .sql_tab => {
                app.sql[0] = 0;
                app.clearResult();
                app.sql_msg.len = 0;
            },
            // 1.5.0: o menu do Modelos... aberto e o 2o modelo (Filtrar por texto) na caixa, sem executar
            .sql_templates => app.open_templates = true,
            .sql_template => {
                ig.igClearActiveID(); // como o clique no botao: a caixa do SQL deixa de ser o item ativo
                app.insertTemplate(dbm.query.sql_templates[1][1]);
            },
            .sql_error => {
                copyZ(&app.sql, "SELEC 1");
                app.want_run = true;
            },
            .sql_write => {
                copyZ(&app.sql, cap.plan[c.step].arg);
                app.want_run = true;
            },
            .key_ctrl_enter => {
                copyZ(&app.sql, "SELECT 42 AS n");
                app.focus_sql = true; // o Ctrl+Enter e so o da caixa do SQL (dono 10/12)
                c.press(true, ig.ImGuiKey_Enter);
            },
            .key_ctrl_f => c.press(true, ig.ImGuiKey_F),
            .key_f5 => c.press(false, ig.ImGuiKey_F5),
            .reopen_saved => {
                if (c.save_type == null or c.save_type == .xlsx or c.source_path[0] == 0) {
                    c.skip(app.gpa, "the converted SQLite was not saved as SQLite or DuckDB (MDB2SQL_CAPTURE_SAVE=sqlite|duckdb)");
                    return false;
                }
                app.setPath(zstr(&c.source_path));
                app.want_open = true;
            },
            .display_warning => if (app.display_warning == null) {
                c.skip(app.gpa, "no display warning (X11 in use)");
                return false;
            },
            .show, .schema_tab => {},
            .filter => {
                const col = indexOf(app.col_names, cap.filter_column) orelse {
                    c.skip(app.gpa, "column " ++ cap.filter_column ++ " not found");
                    return false;
                };
                const value = app.gpa.dupe(u8, cap.filter_value) catch {
                    c.failed = "out of memory";
                    return true;
                };
                app.want_filter = .{ .col = col, .value = value };
            },
            .columns => {
                // varias ocultas, como na captura (c)
                for ([_]usize{ 1, 4, 5, 6, 7 }) |i| if (i < app.col_names.len) app.data_sel.hidden.set(i);
                app.data_sel.open_columns = true;
            },
            .close_columns => app.data_sel.close_columns = true,
            .other_table => {
                const i = indexOf(app.db.table_names, cap.second_table) orelse {
                    c.skip(app.gpa, "table " ++ cap.second_table ++ " not found");
                    return false;
                };
                if (app.selected != i) app.want_select = i;
            },
            .about => app.want_about = true,
            .log, .log_error_open, .terms_empty => {},
            .prefs_terms => app.want_prefs = .terms,
            .prefs_settings => app.want_prefs = .settings,
            .log_error => {
                // erro de verdade (SQL errado) com o Log recolhido: a barra de status mostra o erro em destaque
                copyZ(&app.sql, "SELEC 1");
                app.want_run = true;
            },
            .settings_menu => app.start_menu = .Settings,
            .lang_en, .lang_pt_br, .lang_es => app.want_lang = switch (action) {
                .lang_pt_br => .pt_br,
                .lang_es => .es,
                else => .en,
            },
            .click_cell => {
                // o que o clique numa celula faz (a captura nao tem mouse)
                c.hidden_before = app.data_sel.hiddenCount(app.col_names.len);
                app.data_sel.pick(0, 0);
            },
            .global_late, .global_clear, .global => {
                if (action == .global_late and indexOf(app.db.table_names, cap.late_table) == null) {
                    c.skip(app.gpa, "table " ++ cap.late_table ++ " not found");
                    return false;
                }
                // termo digitado com o escopo Todas as tabelas
                app.scope = .all;
                copyZ(&app.search, if (action == .global_late) cap.late_term else cap.filter_value);
                app.runSearch();
                c.cleared = false;
            },
            .open_hit => {
                // o acerto da tabela aberta (que tem o filtro por valor do passo d_filter)
                const g = app.global orelse {
                    c.skip(app.gpa, "no global search result");
                    return false;
                };
                const hit = for (g.hits) |h| {
                    if (h.table == app.selected) break h;
                } else {
                    c.skip(app.gpa, "the open table is not in the global search result");
                    return false;
                };
                c.hit_rows = hit.rows;
                app.pickGlobal(hit.table, &g.term);
            },
            .reopen => {
                // (abrir de novo nao pergunta, nem com o Access convertido) filtro da lista de tabelas, busca e escopo
                // diferentes do padrao; depois abre de novo o mesmo arquivo: ficam os tres, como no F5 (dono 15/12)
                copyZ(&app.table_filter, "SOX");
                app.table_filter_applied = app.table_filter;
                copyZ(&app.search, cap.filter_value);
                app.scope = .all;
                app.setPath(zstr(&app.loaded_path));
                app.want_open = true;
            },
            .open_wait => {
                if (app.converted == null) {
                    c.skip(app.gpa, "not an Access file (the opening ends before the capture)");
                    return false;
                }
                app.setPath(zstr(&app.loaded_path));
                app.want_open = true;
            },
            .open_ask => {
                if (!app.slot.busyWith(.open)) {
                    c.skip(app.gpa, "no file opening to ask about");
                    return false;
                }
                c.press(false, ig.ImGuiKey_Escape);
            },
            .prompt, .prompt_delete => {
                const cv = app.converted orelse {
                    c.skip(app.gpa, "not an Access file (nothing was converted)");
                    return false;
                };
                c.source_path = cv.source;
                if (action == .prompt) {
                    // a pergunta ao sair (Ctrl+Q, X): Access convertido e nao salvo
                    app.requestExit();
                } else {
                    // Fechar: sem pergunta; o temporario some (descartado, ou salvo antes como na caixa de Salvar)
                    c.deleted_tmp = cv.tmp;
                    c.log_mark = session_log.slice().len; // a linha do descarte tem de vir depois daqui
                    if (c.save_type) |ty| {
                        var nb: [600]u8 = undefined;
                        const file = settings.fileName(&nb, std.fs.path.stem(zstr(&cv.source)), ty.ext());
                        c.saved_path = std.fs.path.join(app.gpa, &.{ c.out_dir, file }) catch null;
                        if (c.saved_path) |p| app.saveTo(p, ty);
                    }
                    app.want_close = true;
                }
            },
        }
        c.applied = true;
        return true;
    }

    pub fn indexOf(names: anytype, want: []const u8) ?usize {
        for (names, 0..) |n, i| if (std.mem.eql(u8, n, want)) return i;
        return null;
    }
};
