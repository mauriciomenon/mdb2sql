// --capture (auxiliar de teste): o framebuffer do tamanho de cada passo, a espera do estado assentar, as conferencias,
// o PNG de cada passo e o relatorio (capture_error.txt, capture_skipped.txt, capture_terms.txt)

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const i18n = dbm.i18n;
const tr = i18n.tr;
const glcc = @import("../platform.zig").glcc;
const main = @import("../main.zig");
const App = @import("app.zig").App;
const glProc = main.glProc;
const gl = &main.gl;
const steps = @import("capture_steps.zig");
const Capture = steps.Capture;
const shim_key = steps.shim_key;
const indexOf = Capture.indexOf;
const widgets = @import("widgets.zig");
const status = @import("status.zig");
const session_log = &status.session_log;
const alert = &status.alert;
const zstr = widgets.zstr;

// --capture (auxiliar de teste, fora da UI): a interface e desenhada num framebuffer proprio do tamanho de cada
// passo e lida com glReadPixels; a janela fica invisivel e o mouse desligado
pub const Fbo = struct {
    genFramebuffers: *const fn (c_int, *c_uint) callconv(glcc) void,
    bindFramebuffer: *const fn (c_uint, c_uint) callconv(glcc) void,
    genRenderbuffers: *const fn (c_int, *c_uint) callconv(glcc) void,
    bindRenderbuffer: *const fn (c_uint, c_uint) callconv(glcc) void,
    renderbufferStorage: *const fn (c_uint, c_uint, c_int, c_int) callconv(glcc) void,
    framebufferRenderbuffer: *const fn (c_uint, c_uint, c_uint, c_uint) callconv(glcc) void,
    checkFramebufferStatus: *const fn (c_uint) callconv(glcc) c_uint,
    deleteFramebuffers: *const fn (c_int, *const c_uint) callconv(glcc) void,
    deleteRenderbuffers: *const fn (c_int, *const c_uint) callconv(glcc) void,
    fb: c_uint = 0,
    rb: c_uint = 0,
    w: u32 = 0,
    h: u32 = 0,

    pub fn load() !Fbo {
        return .{
            .genFramebuffers = try glProc(@FieldType(Fbo, "genFramebuffers"), "glGenFramebuffers"),
            .bindFramebuffer = try glProc(@FieldType(Fbo, "bindFramebuffer"), "glBindFramebuffer"),
            .genRenderbuffers = try glProc(@FieldType(Fbo, "genRenderbuffers"), "glGenRenderbuffers"),
            .bindRenderbuffer = try glProc(@FieldType(Fbo, "bindRenderbuffer"), "glBindRenderbuffer"),
            .renderbufferStorage = try glProc(@FieldType(Fbo, "renderbufferStorage"), "glRenderbufferStorage"),
            .framebufferRenderbuffer = try glProc(@FieldType(Fbo, "framebufferRenderbuffer"), "glFramebufferRenderbuffer"),
            .checkFramebufferStatus = try glProc(@FieldType(Fbo, "checkFramebufferStatus"), "glCheckFramebufferStatus"),
            .deleteFramebuffers = try glProc(@FieldType(Fbo, "deleteFramebuffers"), "glDeleteFramebuffers"),
            .deleteRenderbuffers = try glProc(@FieldType(Fbo, "deleteRenderbuffers"), "glDeleteRenderbuffers"),
        };
    }

    // libera o framebuffer no fim da captura (antes ficava com o processo; revisao 30/11)
    pub fn deinit(f: *Fbo) void {
        if (f.fb != 0) f.deleteFramebuffers(1, &f.fb);
        if (f.rb != 0) f.deleteRenderbuffers(1, &f.rb);
        f.fb = 0;
        f.rb = 0;
    }

    // Deixa ligado um framebuffer RGBA8 de w x h (refeito quando o tamanho muda)
    pub fn use(f: *Fbo, w: u32, h: u32) !void {
        const framebuffer = 0x8D40;
        const renderbuffer = 0x8D41;
        if (f.fb == 0) {
            f.genFramebuffers(1, &f.fb);
            f.genRenderbuffers(1, &f.rb);
        }
        f.bindFramebuffer(framebuffer, f.fb);
        if (f.w == w and f.h == h) return;
        f.bindRenderbuffer(renderbuffer, f.rb);
        f.renderbufferStorage(renderbuffer, 0x8058, @intCast(w), @intCast(h)); // GL_RGBA8
        f.framebufferRenderbuffer(framebuffer, 0x8CE0, renderbuffer, f.rb); // GL_COLOR_ATTACHMENT0
        if (f.checkFramebufferStatus(framebuffer) != 0x8CD5) return error.APIUnavailable; // GL_FRAMEBUFFER_COMPLETE
        f.w = w;
        f.h = h;
    }
};

// Depois de desenhar no framebuffer: grava o quadro quando o estado assentou; true = terminou
pub fn after(c: *Capture, app: *App, io: std.Io) bool {
    if (c.failed == null and ig.igGetTime() > 900) c.failed = "timeout: the state did not settle in 15 minutes";
    if (c.failed != null or c.step == dbm.capture.plan.len) return true;
    // x_dialogs: a foto de cada dialogo no quadro conferido, "<passo>_<dialogo>_<idioma>.png" (pedido 108, dono 16/12:
    // a faixa de titulo de toda caixa nos 2 temas)
    const dlgs = @import("capture_dialogs.zig");
    if (dlgs.geo_on) if (dlgs.geo_seen) |d| {
        var nb: [96]u8 = undefined;
        const name = std.fmt.bufPrint(&nb, "{s}_{s}_{t}", .{ dbm.capture.plan[c.step].name, d, i18n.lang }) catch d;
        savePng(c, app.gpa, io, name) catch |e| {
            c.failed = @errorName(e);
            return true;
        };
    };
    if (c.applied and dbm.capture.plan[c.step].action == .exit_esc) {
        c.esc_frames += 1;
        if (c.esc_frames == 12) {
            if (app.exit_ask == null) c.failed = "the exit prompt did not open";
            shim_key(ig.ImGuiKey_Escape, true);
        }
        if (c.esc_frames == 13) shim_key(ig.ImGuiKey_Escape, false);
        if (c.esc_frames == 200 and app.exit_ask != null) c.failed = "Esc did not close the exit prompt";
        if (app.quit) c.failed = "Esc on the exit prompt closed the program";
    }
    if (!c.applied or !c.settled(app)) {
        c.settle = 0;
        return false;
    }
    c.settle += 1;
    if (c.settle == 1) c.since = ig.igGetTime();
    // popups, auto-ajuste das colunas e o escurecimento do fundo do modal levam alguns quadros e ~0,3 s
    if (c.settle < 8 or ig.igGetTime() - c.since < 0.5) return false;
    // Fechar: o temporario tem de ter sumido do disco; Salvar: o arquivo salvo e do tipo pedido
    if (c.deleted_tmp) |tmp| {
        if (std.Io.Dir.cwd().access(io, tmp.slice(), .{})) |_| {
            c.failed = "the temporary SQLite still exists after closing";
            return true;
        } else |_| {}
        c.deleted_tmp = null;
    }
    if (c.saved_path) |p| if (c.save_type) |ty| {
        var hb: [16]u8 = undefined;
        const head = std.Io.Dir.cwd().readFile(io, p, &hb) catch "";
        const ok = switch (ty) {
            .sqlite => std.mem.eql(u8, head, "SQLite format 3\x00"),
            .duckdb => head.len >= 12 and std.mem.eql(u8, head[8..12], "DUCK"),
            .xlsx => std.mem.startsWith(u8, head, &.{ 'P', 'K', 3, 4 }), // zip
        };
        if (!ok) {
            c.failed = "the saved file is missing or is not of the type saved";
            return true;
        }
    };
    c.check(app);
    c.save(app.gpa, io) catch |e| {
        c.failed = @errorName(e);
        return true;
    };
    c.step += 1;
    c.applied = false;
    c.settle = 0;
    return c.step == dbm.capture.plan.len;
}

// O que o estado assentado tem de mostrar; null = certo
pub fn check(c: *Capture, app: *const App) void {
    const cap = dbm.capture;
    switch (cap.plan[c.step].action) {
        .click_cell => if (app.data_sel.hiddenCount(app.col_names.len) != c.hidden_before) c.note(app.gpa, "clicking a cell showed the hidden columns again"),
        .global_late => {
            const g = app.global orelse return c.note(app.gpa, "no global search result");
            for (g.hits) |h| if (std.mem.eql(u8, app.db.table_names[h.table], cap.late_table)) return;
            c.note(app.gpa, "the table after the 10,000th catalog column is missing from the result");
        },
        .global_clear => if (!c.cleared) c.note(app.gpa, "the search ended before the term could be cleared") else if (app.global != null) c.note(app.gpa, "the old result came back after the term was cleared"),
        .open_hit => {
            if (app.filters.items.len > 0 or app.total != c.hit_rows) c.note(app.gpa, "the opened table does not show the row count listed");
            // pedido 100: a tabela aberta pela lista tem a seta de voltar a ela
            if (app.list_pick == null) c.note(app.gpa, "the table opened from the All tables list has no way back to it");
        },
        // dono 15/12: o mesmo arquivo aberto de novo e o F5, como Go, Rust e Python (a de 24/11 pedia comecar limpo)
        // as duas conferencias valem sozinhas, e o filtro da lista conta digitado e aplicado (PR 35)
        .reopen => {
            const filter_kept = std.mem.eql(u8, zstr(&app.table_filter), "SOX") and std.mem.eql(u8, zstr(&app.table_filter_applied), "SOX");
            if (!filter_kept or !std.mem.eql(u8, zstr(&app.search), cap.filter_value) or app.scope != .all)
                c.note(app.gpa, "the same file opened again did not keep the table filter, the search and the scope, as F5");
            if (c.reopen_closed) c.note(app.gpa, "the same file opened again was closed before it opened (an unsaved converted Access file was lost)");
        },
        .export_ask => if (app.ask_export == null) c.note(app.gpa, "the whole table / rows found question did not open"),
        .open_ask => if (!app.ask_cancel_open or !app.slot.busyWith(.open)) c.note(app.gpa, "Esc during the opening did not ask before canceling"),
        .key_ctrl_f => if (app.tab != .data or app.focus_search) c.note(app.gpa, "Ctrl+F did not focus the Data search"),
        .sql_error => if (alert.len == 0 or !app.sql_msg.is_err) c.note(app.gpa, "the SQL error is not on the status bar"),
        .sql_write => if (!std.mem.eql(u8, app.sql_msg.text(), tr("sql_read_only")) or indexOf(app.db.table_names, cap.first_table) == null)
            c.note(app.gpa, "the SQL tab ran a statement that writes"),
        .key_ctrl_enter => if (app.result == null or alert.len > 0 or app.sql_msg.is_err) c.note(app.gpa, "Ctrl+Enter with a SQL that works did not clear the previous error"),
        .key_f5 => if (!app.db.isOpen() or !app.status.loaded) c.note(app.gpa, "F5 did not open the file again"),
        .reopen_saved => {
            if (app.converted != null or (app.source != .sqlite and app.source != .duckdb)) c.note(app.gpa, "the saved file was not reused (the Access file was converted again)");
            // a linha do Log diz o formato real do salvo
            const saved_as: dbm.Source = if (c.save_type == .duckdb) .duckdb else .sqlite;
            var lb: [2200]u8 = undefined;
            const line = i18n.fmt(&lb, "converted_reused", .{ std.fs.path.basename(zstr(&c.source_path)), saved_as.label(), c.saved_path orelse "" });
            if (std.mem.indexOf(u8, session_log.slice(), line) == null) c.note(app.gpa, "the Log line of the reused file does not say its format");
        },
        .search_only => if (app.marked_top != 3) c.note(app.gpa, "the 3 marked rows are not on top during another search"),
        .only_marked => if (app.data == null or app.data.?.rows.len != app.marksOf(app.selected).len) c.note(app.gpa, "Only marked does not show just the marked rows"),
        .unmark_all => if (app.marksOf(app.selected).len != 0 or app.only_marked) c.note(app.gpa, "Unmark all rows left marks"),
        // pagina 2 da tabela: as linhas depois das primeiras `limit`
        .page_next => if (app.page != 1 or app.data == null or app.data.?.rows.len == 0) c.note(app.gpa, "the next page of the Data tab did not load"),
        // as favoritas no topo da lista, em ordem alfabetica
        .favorites => {
            const order = app.table_order.items;
            const want = [_][]const u8{ "RANGER_SOEQID", "RANGER_SOSTAT", "RANGER_SOTEXT" };
            for (want, 0..) |name, k| if (k >= order.len or !std.mem.eql(u8, app.db.table_names[order[k]], name))
                return c.note(app.gpa, "the favorite tables are not at the top in alphabetical order");
        },
        // 1.5.11: a lista da unica etapa vira a linha dela e a caixa fica vazia; outra pesquisa e mais uma etapa
        .terms_target => if (app.steps.shown().len != 1 or app.terms_text[0] != 0) c.note(app.gpa, "In results did not turn the list into the line of the first step"),
        .terms_more => {
            const n = if (app.terms_res) |*r| r.steps.len else 0;
            if (n != c.hidden_before + 1 or n != app.steps.shown().len or app.terms_text[0] != 0) c.note(app.gpa, "the search in the results is not one more step with an empty box");
        },
        .terms_back => if (app.steps.done().len + 1 != c.hidden_before or app.terms_text[0] == 0) c.note(app.gpa, "Back did not undo the last step and give its list back"),
        .terms_mark => if (app.term_marks.total() != 1) c.note(app.gpa, "the row found was not marked"),
        .terms_only => if (app.terms_grid == null or app.terms_grid.?.rows.len != app.term_marks.of(app.termsTable()).len) c.note(app.gpa, "Only marked does not show just the marked rows found"),
        .copied => {
            var lb: [64]u8 = undefined;
            const line = dbm.screen.copiedText(&lb, .{ .hits = 12 });
            if (!std.mem.eql(u8, app.status.text(), line) or std.mem.indexOf(u8, session_log.slice(), line) == null) c.note(app.gpa, "the copy was not said in the status bar and in the Log");
        },
        .terms_ask => if (app.ask_terms == null) c.note(app.gpa, "the all found / only marked question did not open"),
        // o que a tela mostra, para conferir de fora: linhas de entrada, termos e linhas achadas. Vai para
        // capture_terms.txt: em capture_error.txt essa linha de informacao contava como erro (auditoria 15/12: exit 2 sempre)
        .terms_keep => {
            const res = app.terms_res orelse return c.note(app.gpa, "keep: no result");
            const rep = &c.terms_report; // texto do --capture (auxiliar de teste), como recordTerms
            rep.print(app.gpa, "[keep] {d} input lines, {d} of {d} terms found, {d} rows in {d} tables, {d} not found\r\n", .{
                app.terms_lines, res.found, res.terms.len, res.rows, res.tables.len, res.terms.len - res.found,
            }) catch {
                c.failed = "out of memory"; // sem a linha a captura nao pode dar certo (PR 35)
            };
        },
        .terms => {
            c.recordTerms(app, cap.plan[c.step].arg);
            const res = app.terms_res orelse return;
            // so no banco que tem a tabela (como o sql_write): o banco gerado das fotos extras nao tem RANGER_SOSTAT e a
            // captura saia 2 com a foto certa (17/12)
            if (indexOf(app.db.table_names, cap.first_table) != null) {
                for (res.tables) |hit| {
                    if (std.mem.eql(u8, app.db.table_names[hit.table], cap.first_table)) break;
                } else c.note(app.gpa, "the term search did not find " ++ cap.first_table);
            }
            // a grade da tabela escolhida mostra as linhas contadas (ate as linhas pedidas: Linhas ou as que cabem nela)
            const shown = if (app.terms_grid) |g| g.rows.len else 0;
            if (app.terms_hit < res.tables.len and shown != @min(res.tables[app.terms_hit].rows, app.terms_rows))
                c.note(app.gpa, "the grid of the chosen table does not show the rows counted");
            if (res.only != null) c.note(app.gpa, "the Advanced Search did not start in All tables");
        },
        // Fechar nao pergunta: o convertido nao salvo e descartado com a linha do Log
        .prompt_delete => {
            var lb: [1200]u8 = undefined;
            const line = i18n.fmt(&lb, "log_discarded", .{std.fs.path.basename(zstr(&c.source_path))});
            const log_now = session_log.slice();
            const logged = std.mem.indexOf(u8, log_now[@min(c.log_mark, log_now.len)..], line) != null;
            if (logged == (c.save_type != null)) c.note(app.gpa, "closing logged the discard wrongly (missing, or after saving)");
        },
        // a pergunta respondida: o arquivo gravado ou, no Cancelar, nenhum e o erro na barra
        .wide_save => {
            if (c.dlg_frame < 12) return c.note(app.gpa, "the question of the integers past 64 bits did not open");
            const p = c.widePath(app) catch return c.note(app.gpa, "out of memory");
            defer app.gpa.free(p);
            const canceled = std.mem.eql(u8, cap.plan[c.step].arg, "cancel");
            const written = if (std.Io.Dir.cwd().access(app.io, p, .{})) |_| true else |_| false;
            if (written == canceled or app.status.is_err != canceled) c.note(app.gpa, "the answer did not write the file, or canceling did not say it as an error");
        },
        // x_dialogs: o que a geometria dos dialogos achou (capture_dialogs.zig), uma nota por linha
        .dialogs => {
            const dlgs = @import("capture_dialogs.zig");
            var it = std.mem.tokenizeScalar(u8, dlgs.geo_problems.items, '\n');
            while (it.next()) |line| c.note(app.gpa, line);
            dlgs.geo_problems.clearAndFree(std.heap.page_allocator);
            if (dlgs.geo_lost) c.failed = "out of memory";
        },
        else => {},
    }
}

// Conferencia que falhou: listada em capture_error.txt, a captura continua
pub fn note(c: *Capture, gpa: std.mem.Allocator, why: []const u8) void {
    c.wrong.print(gpa, "{s}: {s}\n", .{ dbm.capture.plan[c.step].name, why }) catch {
        c.failed = "out of memory";
    };
}

pub fn save(c: *Capture, gpa: std.mem.Allocator, io: std.Io) !void {
    return savePng(c, gpa, io, dbm.capture.plan[c.step].name);
}

// O quadro do framebuffer em <pasta>/<name>.png
pub fn savePng(c: *Capture, gpa: std.mem.Allocator, io: std.Io, name_base: []const u8) !void {
    const w = c.fbo.w;
    const h = c.fbo.h;
    const pixels = try gpa.alloc(u8, @as(usize, w) * h * 4);
    defer gpa.free(pixels);
    gl.readPixels(0, 0, @intCast(w), @intCast(h), 0x1908, 0x1401, pixels.ptr); // GL_RGBA, GL_UNSIGNED_BYTE
    const png = try dbm.capture.encodePng(gpa, w, h, pixels);
    defer gpa.free(png);
    var name_buf: [128]u8 = undefined;
    const name = try std.fmt.bufPrint(&name_buf, "{s}.png", .{name_base});
    const path = try std.fs.path.join(gpa, &.{ c.out_dir, name });
    defer gpa.free(path);
    try std.Io.Dir.cwd().writeFile(io, .{ .sub_path = path, .data = png });
}

// Erro (ou as conferencias que falharam) vai para <pasta>/capture_error.txt (o exe de release do Windows nao tem
// console); pulados em capture_skipped.txt
pub fn report(c: *Capture, gpa: std.mem.Allocator, io: std.Io) void {
    defer c.skipped.deinit(gpa);
    defer c.wrong.deinit(gpa);
    defer c.terms_report.deinit(gpa);
    defer if (c.saved_path) |p| gpa.free(p);
    if (c.terms_report.items.len > 0) {
        const path = std.fs.path.join(gpa, &.{ c.out_dir, "capture_terms.txt" }) catch return;
        defer gpa.free(path);
        std.Io.Dir.cwd().writeFile(io, .{ .sub_path = path, .data = c.terms_report.items }) catch |e| reportLost(path, e);
    }
    if (c.skipped.items.len > 0) {
        const path = std.fs.path.join(gpa, &.{ c.out_dir, "capture_skipped.txt" }) catch return;
        defer gpa.free(path);
        std.Io.Dir.cwd().writeFile(io, .{ .sub_path = path, .data = c.skipped.items }) catch |e| reportLost(path, e);
    }
    const why = c.failed orelse if (c.wrong.items.len > 0) c.wrong.items else return;
    const path = std.fs.path.join(gpa, &.{ c.out_dir, "capture_error.txt" }) catch return;
    defer gpa.free(path);
    std.Io.Dir.cwd().writeFile(io, .{ .sub_path = path, .data = why }) catch |e| reportLost(path, e);
}

// o relatorio nao foi gravado: stderr e saida 2 (o programa ja esta fechando; o Log da tela nao seria visto)
fn reportLost(path: []const u8, e: anyerror) void {
    std.debug.print("{s}: {t}\n", .{ path, e });
    main.capture_failed = true;
}
