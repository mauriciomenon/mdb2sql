// Decisoes da tela sem Dear ImGui: o que um estado habilita e o que um clique ou uma tecla faz. main.zig desenha e
// chama estas funcoes; os testes daqui as executam (o desenho em si nao roda num teste).
// !T: Screen decisions without Dear ImGui: what a state enables and what a click or a key does. main.zig draws and
// calls these functions; the tests below run them (the drawing itself does not run in a test).

const std = @import("std");
const dbm = @import("db.zig");
const exporter = @import("exporter.zig");
const i18n = @import("i18n.zig");
const settings = @import("settings.zig");
const terms = @import("terms.zig");
const worker = @import("worker.zig");
const tr = i18n.tr;

// secao 22: os botoes da barra de cima e da Pesquisa Avancada com uma largura so (commonWidth), nunca a do proprio texto
pub const same_keys = [_][]const u8{ "open", "export_button", "terms_clear", "btn_back", "terms_search", "terms_preferences", "copy_rows", "btn_save", "copy", "templates", "run" };

// !T: Common width of a group of buttons: the widest of their texts in the 3 languages plus `pad`, at least `min`. No
// button changes size with the language or with its neighbour (owner, 26/11). `width` measures a text on the screen.
pub fn commonWidth(comptime keys: []const []const u8, comptime width: fn ([]const u8) f32, pad: f32, min: f32) f32 {
    var w: f32 = 0;
    inline for (i18n.catalogs) |C| inline for (keys) |k| {
        w = @max(w, width(@field(C, k)));
    };
    return @max(min, w + pad);
}

// !T: Dialog buttons (dialog standard, decision 2, the 4 stacks): every button of a dialog has one width, the widest of
// its texts in the 3 languages + `pad` (32 px), never narrower than the common width of the top bar (Open..., Export...).
pub fn dialogWidth(comptime keys: []const []const u8, comptime width: fn ([]const u8) f32, pad: f32) f32 {
    return @max(commonWidth(keys, width, pad, 0), commonWidth(&same_keys, width, pad, 0));
}

// !T: The export question: Whole table, Only the N rows found and Cancel with one width; the found text is measured as
// the screen shows it in each language, N with the thousands mark (decision 2; ZI-D3: it was measured without it).
pub fn exportScopeWidth(total: u64, comptime width: fn ([]const u8) f32, pad: f32) f32 {
    return partWidth("export_whole", "export_found", total, width, pad);
}

// The same for the marked rows of the Advanced Search: All found, Only the N marked and Cancel
pub fn markedScopeWidth(marked: u64, comptime width: fn ([]const u8) f32, pad: f32) f32 {
    return partWidth("terms_all_found", "terms_marked_rows", marked, width, pad);
}

fn partWidth(comptime all: []const u8, comptime part: []const u8, n: u64, comptime width: fn ([]const u8) f32, pad: f32) f32 {
    var w = dialogWidth(&.{ all, "cancel" }, width, pad);
    for (std.enums.values(i18n.Lang)) |l| {
        var b: [160]u8 = undefined;
        w = @max(w, width(i18n.fmtCountIn(l, &b, part, n, .{n})) + pad);
    }
    return w;
}

// !T: What went to the clipboard, as the status bar and the Log say it (the 5 versions)
pub const Copied = union(enum) { value, row, row_header, log, status, hits: u64, terms: u64 };

pub fn copiedText(buf: []u8, what: Copied) []const u8 {
    return switch (what) {
        .value => tr("copied_value"),
        .row => tr("copied_row"),
        .row_header => tr("copied_row_header"),
        .log => tr("copied_log"),
        .status => tr("copied_status"),
        .hits => |n| i18n.fmtCount(buf, "copied_hits", n, .{n}),
        .terms => |n| i18n.fmtCount(buf, "copied_terms", n, .{n}),
    };
}

// !T: The question of the integers that do not fit in SQLite (owner 28/12, the 5 versions): the sentence with the count of
// all columns, a blank line and, for each of the first columns, its name and "<value> → <what would be saved>" (no-break
// spaces: never broken in the middle), then how many columns are left.
pub fn wideText(buf: []u8, w: *const exporter.Wide) []const u8 {
    var cb: [160]u8 = undefined;
    var out: std.Io.Writer = .fixed(buf);
    out.print("{s}\n", .{i18n.fmtCount(&cb, "wide_ask", w.values, .{w.values})}) catch {};
    for (w.first[0..@intCast(@min(w.columns, w.first.len))]) |*c| {
        const value = std.mem.sliceTo(&c.value, 0);
        out.print("\n{s}\n{s}\u{a0}\u{2192}\u{a0}{s}", .{ std.mem.sliceTo(&c.name, 0), value, if (value[0] == '-') exporter.int64_min else exporter.int64_max }) catch {};
    }
    const left = w.columns -| w.first.len;
    if (left > 0) out.print("\n{s}", .{i18n.fmtCount(&cb, "wide_more", left, .{left})}) catch {};
    return out.buffered();
}

// !T: The Yes of the replace question is for the next start of that same export only, read once (review of the 1.4.1
// diff: it stayed armed after a start that stopped early, and the next folder export overwrote the old folder unasked)
pub fn takeAnswer(pending: *?worker.ExportKind, kind: worker.ExportKind) bool {
    defer pending.* = null;
    return pending.* == kind;
}

// !T: Exit (X, File > Exit, Ctrl+Q) stops the running job, but not the Rows column count when the Save / Back / Exit
// question of a converted Access opens: Back leaves the program as it was (review of the 1.4.1 diff: the count was
// canceled, "Canceled" stayed in red and the Rows column empty until the file was opened again)
pub fn exitCancels(unsaved: bool, counting: bool) bool {
    return !(unsaved and counting);
}

// !T: The X of the progress window. Dear ImGui's BeginPopupModal also sets *p_open = false when the popup is NOT open,
// so "closed" alone canceled every job without that window (an open, a row count, an SQL) at each frame drawn while it
// ran (1.4.1 and 1.4.2: "Canceled" in red). Only a window that was open before the call was closed by its X.
pub fn closedByX(was_open: bool, open: bool) bool {
    return was_open and !open;
}

// !T: A user request that waits for the worker: the Rows column count stops for it and comes back after it. `app`: the
// App (its want_ fields)
pub fn userWaits(app: anytype) bool {
    return app.want_select != null or app.want_reload or app.want_run or app.want_export != null or app.want_terms or
        app.want_save != null or app.want_global or app.want_filter != null or app.want_unfilter != null or app.want_clear_filters or
        app.want_mark != null or app.want_unmark_all or app.want_fav != null or app.want_terms_page != null or app.want_terms_copy or
        app.want_step != null or app.want_term_mark != null or app.want_term_unmark;
}

// !T: The jobs with a progress window (title, text, bar and Cancel), as Python: the Advanced Search, an export and File >
// Save, which says Save / "Saving to <file>" (decision 10; ZI-A3: the export had only the status bar). The status bar
// then keeps its message: no second bar nor Cancel behind the window (ZI-D1). `none`: the status bar has the wait.
pub const ProgressWindow = enum { none, terms, export_, save };

// Segundos de trabalho antes da espera aparecer. Dono 09/12 (padrao das 4): toda espera so depois de 1 s (07/12: nao
// piscar a cada pagina); abrir na hora, como as outras 3 (1.5.3: era aos 0,15 s); a janela de progresso de exportar e
// da pesquisa de termos aos 0,15 s
pub fn busyShowsAfter(job: worker.Kind) f64 {
    return switch (job) {
        .open => 0,
        .export_, .terms => 0.15,
        else => 1,
    };
}

pub fn progressWindow(job: worker.Kind, saving: bool) ProgressWindow {
    return switch (job) {
        .terms => .terms,
        .export_ => if (saving) .save else .export_,
        else => .none,
    };
}

// !T: Esc while a file opens (decision 5, the 4 stacks) asks "Cancel opening {name}?" before canceling; the Cancel of
// the status bar cancels at once. Only the open job asks, and only with no menu or dialog on the screen (their Esc
// closes them).
pub fn escAsksOpen(job: ?worker.Kind, popup_open: bool, esc: bool) bool {
    return job == .open and esc and !popup_open;
}

// !T: One frame of that question: Yes cancels the opening; No (the default: Enter, Esc and the X too) keeps it; the
// question goes away when the opening ends. `asking`: the question stays on the screen; `cancel`: cancel the job now.
pub const OpenAsk = struct { asking: bool, cancel: bool = false };

pub fn openAskStep(opening: bool, yes: bool, no: bool) OpenAsk {
    if (!opening or no) return .{ .asking = false };
    return .{ .asking = !yes, .cancel = yes };
}

// !T: A row of `n` dialog buttons that does not fit `avail` (the export question in the 720 px window): as many as fit
// stay on each line, right-aligned, and the rest go down; nothing is cut. Returns the buttons per line (at least 1).
pub fn buttonsPerLine(n: usize, bw: f32, gap: f32, avail: f32) usize {
    var k = n;
    while (k > 1 and @as(f32, @floatFromInt(k)) * (bw + gap) - gap > avail) k -= 1;
    return k;
}

// !T: Minimum width of the Preferences, px at 100% (decision 14, the 4 stacks): 340 the tab's, 460 Settings > Preferences
// (it was about 494 for both); both grow with the content.
pub fn prefsMinWidth(from_settings: bool) f32 {
    return if (from_settings) 460 else 340;
}

// !T: Preferences: OK applies on its click or on Enter (Esc and Cancel change nothing). With the keyboard focus on a
// button (Cancel, Choose...) in the previous frame, Enter belongs to that button, as in the other 3 (it used to apply
// OK; on Choose... it also closed the window, item 5).
pub fn prefsOk(ok_clicked: bool, enter: bool, button_focus: bool) bool {
    return ok_clicked or (enter and !button_focus);
}

// !T: The Advanced Search report (Export..., Copy Data, Save and File > Export > report) exists only with a table
// found: 0 tables used to write an empty .xlsx.
pub fn hasTermsReport(res: ?*const terms.Result) bool {
    const r = res orelse return false;
    return r.tables.len > 0;
}

// Termos sem nenhuma linha ("Nao encontrados (N)")
pub fn missingTerms(res: ?*const terms.Result) usize {
    const r = res orelse return 0;
    return r.terms.len - r.found;
}

// Dono 13/12: pesquisa, achou e nao achou dividem a altura livre da aba pelos pesos (partes iguais no comeco), cada uma
// com `min` px no minimo (abaixo disso a aba rola)
pub fn shareHeights(free: f32, weights: [3]f32, min: f32) [3]f32 {
    var h: [3]f32 = .{ min, min, min };
    var at_min = [3]bool{ false, false, false };
    for (0..3) |_| { // uma caixa que caiu abaixo do minimo fica nele e a sobra volta a ser dividida entre as outras
        var rest = free;
        var sum: f32 = 0;
        for (at_min, weights) |m, w| if (m) {
            rest -= min;
        } else {
            sum += w;
        };
        var changed = false;
        for (&h, weights, &at_min) |*x, w, *m| if (!m.*) {
            x.* = if (sum > 0) rest * w / sum else min;
            if (x.* < min) {
                x.* = min;
                m.* = true;
                changed = true;
            }
        };
        if (!changed) break;
    }
    return h;
}

// A divisoria `a` (0 ou 1) andou `dy`: passa altura de uma caixa para a vizinha, cada uma com `min` no minimo; as
// alturas novas sao os pesos (a janela as faz crescer e encolher juntas)
pub fn dragShare(h: [3]f32, a: usize, dy: f32, min: f32) [3]f32 {
    const d = @max(min - h[a], @min(dy, h[a + 1] - min));
    var out = h;
    out[a] += d;
    out[a + 1] -= d;
    return out;
}

test "Advanced Search (owner 13/12): search, found and not found in equal parts, 80 px each at least; a divider moves height between two" {
    try std.testing.expectEqual([3]f32{ 100, 100, 100 }, shareHeights(300, .{ 1, 1, 1 }, 80));
    try std.testing.expectEqual([3]f32{ 80, 80, 80 }, shareHeights(150, .{ 1, 1, 1 }, 80));
    try std.testing.expectEqual([3]f32{ 120, 80, 100 }, dragShare(.{ 100, 100, 100 }, 0, 50, 80));
    try std.testing.expectEqual([3]f32{ 100, 130, 70 }, dragShare(.{ 100, 100, 100 }, 1, 30, 70));
    try std.testing.expectEqual([3]f32{ 120, 80, 100 }, shareHeights(300, dragShare(.{ 100, 100, 100 }, 0, 50, 80), 0)); // os pesos novos
    const shrunk = shareHeights(400, .{ 320, 80, 200 }, 80); // arrastada e a janela encolhe: a soma cabe, nada rola
    try std.testing.expect(shrunk[1] == 80 and @abs(shrunk[0] + shrunk[1] + shrunk[2] - 400) < 0.01);
}

// O estado da aba Pesquisa Avancada que decide os botoes. A tela le de novo a cada botao: um clique no mesmo quadro
// (Limpar) ja vale para os botoes seguintes.
pub const TermsState = struct {
    busy: bool, // algum trabalho rodando
    searching: bool, // a Pesquisa Avancada rodando
    box_empty: bool,
    res: ?*const terms.Result,
    terms: usize, // termos da caixa, sem os repetidos e sem as linhas que as Preferencias ignoram
    scope: settings.SearchScope,
    table_open: bool, // uma tabela escolhida na lista (Tabela atual pesquisa nela)
    steps: usize = 0, // etapas ja pesquisadas
    can_back: bool = false, // ha uma etapa a desfazer (steps.canBack)
};

pub const TermsButtons = struct { clear: bool, search: bool, report: bool, copy_missing: bool, back: bool = false, in_results: bool = false };

// !T: Advanced Search buttons. Clear: something to clear (terms, a result or steps) and no job running. Search: some
// term, not already searching, and with Current table a table chosen. Export..., Copy Data and Save: a report
// (hasTermsReport) and no job running. Copy (not found): some term without rows. Back and In results: a step searched.
pub fn termsButtons(s: TermsState) TermsButtons {
    return .{
        .clear = !s.busy and !(s.box_empty and s.res == null and s.steps == 0),
        .search = !s.searching and s.terms > 0 and !(s.scope == .table and !s.table_open),
        .report = hasTermsReport(s.res) and !s.busy,
        .copy_missing = missingTerms(s.res) > 0,
        .back = !s.searching and s.can_back,
        .in_results = !s.searching and s.steps > 0,
    };
}

// !T: The screen at start, from the saved settings: the Log always starts closed (item 18 d), even if it was open at
// the end of the last run; the Data tab search in its saved scope; the Advanced Search with its own saved defaults
// (match, scope, ignored lines: items 17 and 22), never the Data tab scope; Rows from Preferences > General (1.5.4).
pub const Start = struct { scope: settings.SearchScope, terms_match: settings.TermMatch, terms_scope: settings.SearchScope, terms_ignore: terms.Ignore, rows: u32 };

pub fn start(p: *settings.Settings) Start {
    p.log_open = false;
    return .{
        .rows = p.rows,
        .scope = p.search_scope,
        .terms_match = p.term_match,
        .terms_scope = p.terms_scope,
        .terms_ignore = .{ .blank = !p.terms_keep_blank, .dash = !p.terms_keep_dash },
    };
}

// !T: The Data tab search (Enter, 300 ms after the last key, or a scope change with a text not applied in the new
// scope). Current table: reload from page 1 with the text. All tables: search the text in every table; a blank box only
// drops the list (the page is not touched).
pub const SearchStep = enum { first_page, all_tables, no_list };

pub fn searchStep(scope: settings.SearchScope, search: []const u8) SearchStep {
    if (scope == .table) return .first_page;
    return if (std.mem.indexOfNone(u8, search, &std.ascii.whitespace) != null) .all_tables else .no_list;
}

// !T: Scope selector (Current table | All tables, View > Search in, Settings): true when the box text is already the one
// applied in the new scope (the same table search, the same All tables list). Then nothing runs: the page and the grid
// stay (with an empty box the page never goes back to 1); else searchStep runs.
pub fn scopeApplied(to: settings.SearchScope, search: []const u8, applied: []const u8, global_term: ?[]const u8) bool {
    if (to == .table) return std.mem.eql(u8, applied, search);
    const g = global_term orelse return false;
    return std.mem.eql(u8, g, search);
}

// !T: The rows a request asks for: the Rows choice, or with Fit to window (query.fit_rows) the rows that fit its grid,
// `fit`, measured in the last frame it was drawn (never measured: 100).
pub fn rowsFor(limit: u32, fit: u32) u32 {
    if (limit != dbm.query.fit_rows) return limit;
    return if (fit > 0) fit else dbm.query.default_limit;
}

// !T: A failed reload of the table on screen (review 16/12, OC-2): Rows goes back to the choice of the
// rows on screen (`shown_limit`, kept when they arrived) and the page is the one of their first row with the rows the
// next request asks for; the new limit with the page of the old rows skipped rows (or repeated them).
pub const Restored = struct { limit: u32, page: u64 };

pub fn reloadFailed(shown_limit: u32, shown_offset: u64, fit: u32) Restored {
    return .{ .limit = shown_limit, .page = shown_offset / rowsFor(shown_limit, fit) };
}

// !T: ◀ ▶ of the Data tab (PR 35, the 4 stacks): the first row of the page next to the one on screen (`first`, with
// `first_rows` rows), the new page with the `rows` of its request: ▶ starts right after the last row on screen and ◀ ends
// right before the first one, never before row 1. The page number times `rows` skipped rows right after a resize in Fit
// to window, before its reload (the rows measured now against the rows on screen).
pub fn turnPage(first: u64, first_rows: u32, rows: u32, forward: bool) u64 {
    return if (forward) first + first_rows else first -| rows;
}

// !T: The way back to the All tables list (request 100, owner 16/12): it lasts while the table opened from that list is
// the one the Data tab shows or asks for, in Current table, with the term of the list in the box; another term, scope or
// table takes it away for good (another file, F5 and Close too, in the drawing code).
pub fn backStays(scope: settings.SearchScope, table_wanted: ?usize, search: []const u8, table: usize, term: []const u8) bool {
    return scope == .table and table_wanted == table and std.mem.eql(u8, search, term);
}

// !T: A comparison mode as the screen names it (owner 16/12, section 1 of A46: Whole value is Exact everywhere): the
// selector, the mode line, the end of the summary (request 98 b) and How the search compares.
pub fn matchName(m: settings.TermMatch) [:0]const u8 {
    return if (m == .contains) tr("match_contains") else tr("match_whole");
}

// !T: The mode of each step of the search that gave the result, in order: "Exact → Contains"
pub fn matchNames(buf: []u8, steps: []const terms.StepTerms) []const u8 {
    var out: std.Io.Writer = .fixed(buf);
    for (steps, 0..) |s, i| out.print("{s}{s}", .{ if (i > 0) " → " else "", matchName(s.match) }) catch break;
    return out.buffered();
}

// !T: The line of a step in the terms box: "2. first, second (+3 terms) · Exact" (the screen cuts it at its width)
const step_line_terms = 2;
const step_tip_terms = 30;

pub fn stepLine(buf: []u8, i: usize, step: *const terms.Step) []const u8 {
    var out: std.Io.Writer = .fixed(buf);
    writeStep(&out, i, step) catch {};
    return out.buffered();
}

fn writeStep(out: *std.Io.Writer, i: usize, step: *const terms.Step) std.Io.Writer.Error!void {
    const list = step.list.terms;
    try out.print("{d}. ", .{i + 1});
    for (list[0..@min(list.len, step_line_terms)], 0..) |term, n| try out.print("{s}{s}", .{ if (n > 0) ", " else "", term });
    try writeMore(out, " ", list.len -| step_line_terms);
    try out.print(" · {s}", .{matchName(step.match)});
}

// "(+3 termos)" depois de `before`; nenhum a mais: nada
fn writeMore(out: *std.Io.Writer, before: []const u8, more: usize) std.Io.Writer.Error!void {
    var mb: [64]u8 = undefined;
    if (more > 0) try out.print("{s}{s}", .{ before, i18n.fmtCount(&mb, "terms_more", more, .{more}) });
}

// !T: Its tip: the step, its mode and what a click does, then the first 30 terms, one per line
pub fn stepTip(buf: []u8, i: usize, step: *const terms.Step) []const u8 {
    var hb: [160]u8 = undefined;
    var out: std.Io.Writer = .fixed(buf);
    const list = step.list.terms;
    out.writeAll(i18n.fmt(&hb, "terms_step_tip", .{ i + 1, matchName(step.match) })) catch {};
    for (list[0..@min(list.len, step_tip_terms)]) |term| out.print("\n{s}", .{term}) catch break;
    writeMore(&out, "\n", list.len -| step_tip_terms) catch {};
    return out.buffered();
}

// !T: Height of the step lines at the top of the terms box of `box_h`, with the line under them: as many as fit in half
// of the box (one at least), the rest scrolls; 0 without steps. `line`: the height of each one.
pub fn stepsHeight(n: usize, box_h: f32, line: f32) f32 {
    if (n == 0) return 0;
    const half = @floor((box_h - 2) / 2); // sem a borda da caixa
    return @min(@as(f32, @floatFromInt(n)) * line + 1, @max(line + 1, half));
}

// !T: The rules of the empty box show under the step lines only with `room` of text height left (`pad`: above and below it)
pub fn rulesFit(box_h: f32, steps_h: f32, pad: f32, room: f32) bool {
    return steps_h == 0 or box_h - 2 - 2 * pad - steps_h >= room;
}

// !T: The rows the line under the grid of the Advanced Search counts: every row found or, with only the marked ones on
// the screen, these; a row just unmarked stays on the screen until the next query, so never less than the `shown` ones
pub fn termRows(found: u64, shown: u64, marked: usize, only_marked: bool) u64 {
    return if (only_marked) @max(shown, marked) else found;
}

// !T: The empty terms box shows the rule and examples of both modes side by side, the chosen one first, at the left
// (request 102; owner 16/12 ~14h10: never one under the other).
pub fn ruleOrder(chosen: settings.TermMatch) [2]settings.TermMatch {
    return if (chosen == .contains) .{ .contains, .whole } else .{ .whole, .contains };
}

// !T: The cell an example does not find, with "(text)" of the language when it is a text column cell (request 102).
pub fn missText(buf: []u8, e: terms.Example) []const u8 {
    return if (e.text) i18n.fmt(buf, "terms_text_cell", .{e.misses}) else e.misses;
}

// !T: F5 and File > Reopen (item 14): open the open file again; with no file open, the file box (never a default
// relative database).
pub const Refresh = enum { reopen, browse };

pub fn refresh(loaded: []const u8) Refresh {
    return if (loaded.len > 0) .reopen else .browse;
}

// !T: Name suggested in the save box of an export (no folder). `loaded`: the open file; `opened`: the file the database
// has open (the saved SQLite of a reused Access); `table`: the table of the Data tab (null: none chosen, the table
// exports do not run). Item 19 e: the Advanced Search report is "<database> - <tab name>" in the screen language, with
// .xlsx, .sqlite or .duckdb by the format, never _termos or .xls. A name equal to the open file is a "(copy)", as in Save.
pub fn exportFileName(buf: []u8, kind: worker.ExportKind, loaded: []const u8, opened: []const u8, table: ?[]const u8) ?[]const u8 {
    var name_buf: [512]u8 = undefined;
    const base: []const u8 = switch (kind.what()) {
        .db, .all => std.fs.path.stem(loaded),
        .table => table orelse return null,
        .schema => std.fmt.bufPrint(&name_buf, "{s}_schema", .{table orelse return null}) catch "schema",
        .dbschema => std.fmt.bufPrint(&name_buf, "{s}_schema", .{std.fs.path.stem(loaded)}) catch "schema",
        .result => "query",
        .marked => std.fmt.bufPrint(&name_buf, "{s}_marcadas", .{table orelse return null}) catch "marcadas",
        .terms => std.fmt.bufPrint(&name_buf, "{s} - {s}", .{ std.fs.path.stem(loaded), tr("tab_terms") }) catch tr("tab_terms"),
        .global => std.fmt.bufPrint(&name_buf, "{s}_busca", .{std.fs.path.stem(loaded)}) catch "busca",
    };
    const file = settings.fileName(buf, base, kind.ext());
    // DB4.duckdb exportado para .duckdb: o nome sugerido nao pode ser o do proprio arquivo aberto
    if (!std.ascii.eqlIgnoreCase(file, std.fs.path.basename(loaded)) and !std.ascii.eqlIgnoreCase(file, std.fs.path.basename(opened))) return file;
    var b2: [520]u8 = undefined;
    return settings.fileName(buf, i18n.fmt(&b2, "copy_name", .{base}), kind.ext());
}

// !T: The save box (or the folder picker) of an export is titled as its item of the Export list, without "...", as
// Python (ZI-A9; review 1.4.1: the Advanced Search report). File > Save has its own title (save_title).
pub fn saveBoxTitle(kind: worker.ExportKind) []const u8 {
    const item: []const u8 = switch (kind.what()) {
        .table => tr("export_table"),
        .marked => tr("export_marked"),
        .schema => tr("export_schema"),
        .dbschema => tr("export_dbschema"),
        .all => tr("export_all_csv"),
        .result => tr("export_result"),
        .global => tr("export_global"),
        .terms => tr("export_terms"),
        .db => tr("export_whole_db"),
    };
    return std.mem.trimEnd(u8, item, ".");
}

// !T: The last sentence of an export or of Save (the 5 versions): "N tables exported to <path>" or "N rows ...", with what
// Excel does not hold (`cells` texts cut, `cols` columns left out) in the same line
pub fn exportedText(buf: []u8, kind: worker.ExportKind, n: u64, dest: []const u8, cells: u64, cols: u64) []const u8 {
    var cells_buf: [96]u8 = undefined;
    var cols_buf: [96]u8 = undefined;
    const cells_s = if (cells > 0) i18n.fmt(&cells_buf, "export_cut_cells", .{cells}) else "";
    const cols_s = if (cols > 0) i18n.fmt(&cols_buf, "export_cut_cols", .{cols}) else "";
    const unit = if (kind.saysTables()) i18n.trCount("unit_tables", n) else i18n.trCount("unit_rows", n);
    return i18n.fmtCount(buf, "status_exported", n, .{ n, unit, dest, cells_s, cols_s });
}

// !T: A job error as the screen shows it: `short` in the status bar (or the Run line of the SQL tab), `full` in the
// Log. Engine errors: the translated prefix with the one-line summary, the whole engine text in the Log. The program's
// own messages, a writing command refused by the SQL tab included, go as the catalog says, without "SQL query error:"
// (as Python, Tauri and Go). `sql`: an error of the SQL tab, which leaves the bar when an SQL runs right (item 16).
// `engine`: the engine's last error; `open_path`: the file of a failed open (null: another job); `adv_search`: the Advanced
// Search. Dialog standard, the 4 stacks: opening (decision 6) puts "Could not open the file: " before every error but
// File not found and Canceled; a write error (decision 8) and the other system errors are catalog sentences, the
// system's error name only in the Log; a canceled Advanced Search is a warning, not an error (decision 9).
pub const ErrorLine = struct { short: []const u8, full: []const u8, sql: bool, warn: bool = false };

pub fn errorLine(short_buf: *[1024]u8, full_buf: *[1100]u8, err: anyerror, sql_tab: bool, engine: []const u8, open_path: ?[]const u8, adv_search: bool) ErrorLine {
    if (open_path) |p| switch (err) {
        // abrir um arquivo que nao existe (ou uma pasta): so "Arquivo nao encontrado: <caminho>"
        error.FileNotFound => return plain(i18n.fmt(short_buf, "err_file_not_found", .{p}), false),
        // a abertura cancelada e um aviso com o nome do arquivo, como nas outras 3 (decisao 5)
        error.Canceled => {
            var line = plain(i18n.fmt(short_buf, "open_canceled", .{std.fs.path.basename(p)}), false);
            line.warn = true;
            return line;
        },
        error.DuckDb, error.Failed => return engineLine(short_buf, full_buf, "err_open", engine, false),
        else => {
            var wb: [600]u8 = undefined;
            const ext = std.fs.path.extension(p);
            const why = if (err == error.UnsupportedExtension) i18n.fmt(&wb, "err_extension", .{if (ext.len > 0) ext else "-"}) else i18n.errText(err);
            return named(full_buf, i18n.fmt(short_buf, "err_open", .{why}), err, false);
        },
    };
    return switch (err) {
        error.DuckDb => if (sql_tab) engineLine(short_buf, full_buf, "err_sql", engine, true) else engineLine(short_buf, full_buf, "err_db", engine, false),
        error.Failed => engineLine(short_buf, full_buf, "err_plain", engine, sql_tab),
        error.Canceled => if (adv_search) .{ .short = i18n.fmt(short_buf, "terms_canceled", .{}), .full = i18n.fmt(full_buf, "terms_canceled", .{}), .sql = false, .warn = true } else plain(i18n.fmt(short_buf, "canceled", .{}), sql_tab),
        error.SqlReadOnly => plain(i18n.fmt(short_buf, "sql_read_only", .{}), sql_tab),
        error.AccessDenied, error.FileBusy, error.PermissionDenied => named(full_buf, i18n.fmt(short_buf, "err_cannot_write", .{}), err, sql_tab),
        else => named(full_buf, i18n.fmt(short_buf, "err_generic", .{i18n.errText(err)}), err, sql_tab),
    };
}

// !T: A canceled export or Save: a warning with the file name, the sentence of Python, Go and Tauri (it was "Canceled"
// in red, counted as an unread error)
pub fn exportCanceled(buf: *[1024]u8, dest: []const u8) []const u8 {
    return i18n.fmt(buf, "export_canceled", .{std.fs.path.basename(dest)});
}

fn plain(s: []const u8, sql: bool) ErrorLine {
    return .{ .short = s, .full = s, .sql = sql };
}

// a frase na tela; no Log, a mesma com o nome do erro do sistema
fn named(full_buf: *[1100]u8, short: []const u8, err: anyerror, sql: bool) ErrorLine {
    return .{ .short = short, .full = std.fmt.bufPrint(full_buf, "{s} ({t})", .{ short, err }) catch short, .sql = sql };
}

fn engineLine(short_buf: *[1024]u8, full_buf: *[1100]u8, comptime key: []const u8, engine: []const u8, sql: bool) ErrorLine {
    return .{ .short = i18n.fmt(short_buf, key, .{dbm.errorSummary(engine)}), .full = i18n.fmt(full_buf, key, .{engine}), .sql = sql };
}

// !T: The main loop at rest (no job, no --capture, 4 frames after the last event) waits for an event or 250 ms instead
// of drawing 60 frames a second (review 30/11); an event (the wait came back early) gives a few full frames again, so
// the screen settles. The blinking cursor and the texts with the time keep 4 frames a second.
pub const Idle = struct {
    frames: u32 = 0,

    pub fn waits(i: Idle, busy: bool, capture: bool) bool {
        return !capture and !busy and i.frames > 3;
    }

    // Fim do quadro; `waited`: os segundos da espera deste quadro (null: nao esperou)
    pub fn frame(i: *Idle, waited: ?f64) void {
        if (waited) |s| {
            if (s < 0.24) i.frames = 0;
        }
        i.frames +|= 1;
    }
};

// !T: Every dialog keeps its contents inside its box and the buttons of one row have the same width and height (owner
// 01/12: the Go export question had Cancel half out of the box, and comparing pixels only compares a version with
// itself). `window`: the program window (the box must fit in it, also at 720 px); `box`: the dialog window; `drawn`:
// the bounding box of what the dialog drew; `buttons`: the button rectangles (a row: tops within 3 px). Decision 15
// (owner 01/12, comfort margin): below the title bar (`title_h`) every text, field and button at least `m.edge` (20 px)
// from the 4 borders, the bottom right button exactly `m.edge` from the right and the bottom, `m.gap` (8 px) between
// neighbours of that row (a wider gap is a group apart, as Save | Back Exit). The problems go to `out`, one line each;
// none = right.
pub const Rect = struct { x0: f32, y0: f32, x1: f32, y1: f32 };
pub const Named = struct { name: []const u8, r: Rect };
pub const Margins = struct { title_h: f32, edge: f32, gap: f32 };

pub fn dialogProblems(a: std.mem.Allocator, out: *std.ArrayList(u8), dialog: []const u8, window: Rect, box: Rect, drawn: ?Rect, buttons: []const Named, m: Margins) std.mem.Allocator.Error!void {
    const inside = struct {
        fn f(r: Rect, b: Rect) bool {
            return r.x0 >= b.x0 - 0.5 and r.y0 >= b.y0 - 0.5 and r.x1 <= b.x1 + 0.5 and r.y1 <= b.y1 + 0.5;
        }
    }.f;
    const inner: Rect = .{ .x0 = box.x0 + m.edge, .y0 = box.y0 + m.title_h + m.edge, .x1 = box.x1 - m.edge, .y1 = box.y1 - m.edge };
    if (!inside(box, window))
        try out.print(a, "{s}: box ({d:.0},{d:.0})-({d:.0},{d:.0}) out of the window ({d:.0}x{d:.0})\n", .{ dialog, box.x0, box.y0, box.x1, box.y1, window.x1 - window.x0, window.y1 - window.y0 });
    if (drawn) |d| if (!inside(d, box)) {
        try out.print(a, "{s}: drawn ({d:.0},{d:.0})-({d:.0},{d:.0}) out of the box ({d:.0},{d:.0})-({d:.0},{d:.0})\n", .{ dialog, d.x0, d.y0, d.x1, d.y1, box.x0, box.y0, box.x1, box.y1 });
    } else if (d.x0 - inner.x0 < -2 or d.y0 - inner.y0 < -2 or inner.x1 - d.x1 < -2 or inner.y1 - d.y1 < -2) // 2 px: uma letra pode comecar antes do cursor
        try out.print(a, "{s}: drawn {d:.0} {d:.0} {d:.0} {d:.0} px from the borders (left top right bottom), under {d:.0}\n", .{ dialog, d.x0 - box.x0, d.y0 - box.y0 - m.title_h, box.x1 - d.x1, box.y1 - d.y1, m.edge });
    var corner: ?Rect = null; // o botao de baixo, mais a direita
    for (buttons) |b| {
        const c = corner orelse b.r;
        if (b.r.y1 > c.y1 + 3 or (b.r.y1 > c.y1 - 3 and b.r.x1 >= c.x1)) corner = b.r;
    }
    if (corner) |c| if (@abs(box.x1 - c.x1 - m.edge) > 0.5 or @abs(box.y1 - c.y1 - m.edge) > 0.5)
        try out.print(a, "{s}: bottom right button {d:.0} px from the right and {d:.0} from the bottom, not {d:.0}\n", .{ dialog, box.x1 - c.x1, box.y1 - c.y1, m.edge });
    for (buttons, 0..) |b, i| {
        if (!inside(b.r, box)) try out.print(a, "{s}: button '{s}' ({d:.0},{d:.0})-({d:.0},{d:.0}) out of the box\n", .{ dialog, b.name, b.r.x0, b.r.y0, b.r.x1, b.r.y1 });
        // o vizinho da direita na linha de baixo
        var next: ?Named = null;
        if (corner) |c| if (@abs(b.r.y1 - c.y1) <= 3) for (buttons) |o| {
            if (@abs(o.r.y1 - c.y1) <= 3 and o.r.x0 >= b.r.x1 and (next == null or o.r.x0 < next.?.r.x0)) next = o;
        };
        if (next) |o| if (o.r.x0 - b.r.x1 < 2 * m.edge and @abs(o.r.x0 - b.r.x1 - m.gap) > 0.5)
            try out.print(a, "{s}: {d:.0} px between '{s}' and '{s}', not {d:.0}\n", .{ dialog, o.r.x0 - b.r.x1, b.name, o.name, m.gap });
        for (buttons[i + 1 ..]) |o| {
            if (@abs(o.r.y0 - b.r.y0) > 3) continue;
            const bw = b.r.x1 - b.r.x0;
            const bh = b.r.y1 - b.r.y0;
            const ow = o.r.x1 - o.r.x0;
            const oh = o.r.y1 - o.r.y0;
            if (@abs(ow - bw) > 0.5 or @abs(oh - bh) > 0.5)
                try out.print(a, "{s}: buttons '{s}' {d:.0}x{d:.0} and '{s}' {d:.0}x{d:.0} in the same row\n", .{ dialog, b.name, bw, bh, o.name, ow, oh });
        }
    }
}

// !T: The X of a dialog (owner 16/12, spec_x_prefs, the approved sample of questionnaire 108): the ink `ink` of the ✕ has
// its right edge `s.right` px inside the inner right edge of `box` (inside its `border`) and its middle `s.middle` px
// under the outer top edge; the click area `hit` holds the ink and is at least `s.hit` px each way. The problems go to
// `out`, one line each; none = right.
pub const XSizes = struct { right: f32, middle: f32, hit: f32, border: f32 };

pub fn xProblems(a: std.mem.Allocator, out: *std.ArrayList(u8), dialog: []const u8, box: Rect, ink: Rect, hit: Rect, s: XSizes) std.mem.Allocator.Error!void {
    const gap = box.x1 - s.border - ink.x1;
    const middle = (ink.y0 + ink.y1) / 2 - box.y0;
    if (@abs(gap - s.right) > 0.25 or @abs(middle - s.middle) > 0.25)
        try out.print(a, "{s}: x {d:.0}x{d:.0}, {d:.1} px from the inner right edge, middle {d:.1} px under the top, not {d:.0} and {d:.0}\n", .{ dialog, ink.x1 - ink.x0, ink.y1 - ink.y0, gap, middle, s.right, s.middle });
    const holds = hit.x0 <= ink.x0 and hit.x1 >= ink.x1 and hit.y0 <= ink.y0 and hit.y1 >= ink.y1;
    if (!holds or hit.x1 - hit.x0 < s.hit - 0.25 or hit.y1 - hit.y0 < s.hit - 0.25)
        try out.print(a, "{s}: x click area {d:.0}x{d:.0}, under {d:.0} or off the ink\n", .{ dialog, hit.x1 - hit.x0, hit.y1 - hit.y0, s.hit });
}

// !T: A dialog of `size` fits the `page` (the area of the 1280 x 800 window, where the other 3 measure) with `edge` px
// around it (spec_x_prefs, owner 16/12: the Preferences passed it with the 5 Rows choices in a list).
pub fn fitsPage(a: std.mem.Allocator, out: *std.ArrayList(u8), dialog: []const u8, size: Point, page: Point, edge: f32) std.mem.Allocator.Error!void {
    if (size.x > page.x - 2 * edge or size.y > page.y - 2 * edge)
        try out.print(a, "{s}: box {d:.0}x{d:.0}, over the {d:.0}x{d:.0} page with {d:.0} px around\n", .{ dialog, size.x, size.y, page.x, page.y, edge });
}

// !T: A sentence `width` px wide stays on one line of `room` px (owner 16/12 16h30: the exit question in the 538 px of
// text of the 580 px box, in the 3 languages with a long file name).
pub fn oneLine(a: std.mem.Allocator, out: *std.ArrayList(u8), dialog: []const u8, width: f32, room: f32) std.mem.Allocator.Error!void {
    if (width > room) try out.print(a, "{s}: the sentence is {d:.0} px, over the {d:.0} px of one line\n", .{ dialog, width, room });
}

// !T: Request 108 (owner 16/12, option 1 of the questionnaire): the dialog box `box` looks like a window. A title strip
// `head` px high from border to border inside its `border`, its last px the bottom line; the title `edge` px from the
// left (where the body starts), in the middle of the strip above the line; the body `gap` px under the line. The x
// (spec_x_prefs, owner 16/12: the ✕ of the approved sample): its ink (`x_ink`, the size) `x_right` px inside the inner
// right edge and its middle `x_middle` px under the outer top edge, on whole pixels; the click area `x_hit` px high and
// `x_pad` px each side of the ink. Every own dialog has the strip: owner 16/12 16h30, the two exit questions too (the
// "no strip" of 15h was wrong). Screen px (the caller scales); `text_h`: the font.
pub const Point = struct { x: f32, y: f32 };
pub const HeadSizes = struct { head: f32, edge: f32, gap: f32, border: f32, x_right: f32, x_middle: f32, x_pad: f32, x_hit: f32 };
pub const DialogHead = struct { strip: Rect, title: Point, x: Rect, x_hit: Rect, body_top: f32 }; // strip: the fill, the line under it

pub fn dialogHead(box: Rect, s: HeadSizes, text_h: f32, x_ink: Point) DialogHead {
    const x_right = @round(box.x1 - s.border - s.x_right);
    const x_top = @round(box.y0 + s.x_middle - x_ink.y / 2);
    const x: Rect = .{ .x0 = x_right - x_ink.x, .y0 = x_top, .x1 = x_right, .y1 = x_top + x_ink.y };
    const x_mid = (x.y0 + x.y1) / 2;
    const hit: Rect = .{ .x0 = x.x0 - s.x_pad, .y0 = x_mid - s.x_hit / 2, .x1 = x.x1 + s.x_pad, .y1 = x_mid + s.x_hit / 2 };
    const top = box.y0 + s.border;
    const line = top + s.head - 1;
    const mid = (top + line) / 2;
    return .{
        .strip = .{ .x0 = box.x0 + s.border, .y0 = top, .x1 = box.x1 - s.border, .y1 = line },
        .title = .{ .x = box.x0 + s.edge, .y = mid - text_h / 2 },
        .x = x,
        .x_hit = hit,
        .body_top = line + 1 + s.gap,
    };
}

// -------------------------------------------------------------------- tests

const t = std.testing;

fn byteWidth(s: []const u8) f32 {
    return @floatFromInt(s.len);
}

test "same button width: the longest text of the group in the 3 languages + 32 px, whatever the screen language; at least min" {
    defer i18n.lang = .en;
    // os botoes da barra de cima e todos os da Pesquisa Avancada estao no grupo
    for ([_][]const u8{ "open", "export_button", "terms_clear", "terms_search", "terms_preferences", "copy_rows", "btn_save", "copy", "templates", "run" }) |k| {
        for (same_keys) |s| {
            if (std.mem.eql(u8, s, k)) break;
        } else return error.KeyNotInGroup;
    }
    var widths: [3]f32 = undefined;
    for ([_]i18n.Lang{ .en, .pt_br, .es }, &widths) |l, *w| {
        i18n.lang = l;
        w.* = commonWidth(&same_keys, byteWidth, 32, 0);
    }
    // o mesmo em qualquer idioma: nenhum botao muda de tamanho ao trocar o idioma
    try t.expect(widths[0] == widths[1] and widths[1] == widths[2]);
    // cabe o maior texto de qualquer idioma, sem folga: "Preferências..." (16 bytes, pt_br) com o idioma en na tela
    var longest: f32 = 0;
    inline for (i18n.catalogs) |C| inline for (same_keys) |k| {
        try t.expect(byteWidth(@field(C, k)) + 32 <= widths[0]);
        longest = @max(longest, byteWidth(@field(C, k)));
    };
    try t.expectEqual(@as(f32, 16 + 32), widths[0]);
    try t.expectEqual(longest + 32, widths[0]);
    // o minimo (min): textos curtos nao encolhem abaixo dele
    try t.expectEqual(@as(f32, 88), commonWidth(&.{ "ok", "cancel" }, byteWidth, 16, 88));
    try t.expectEqual(@as(f32, 300), commonWidth(&.{ "ok", "cancel" }, struct {
        fn w(s: []const u8) f32 {
            return if (std.mem.eql(u8, s, "Cancelar")) 284 else 10;
        }
    }.w, 16, 88));
}

test "dialog buttons (decision 2): the widest text in the 3 languages + 32, never narrower than the top bar; the export question measures N with the thousands mark" {
    // OK e Cancelar sao curtos: ficam na largura comum da barra de cima ("Preferências...", 16 bytes, + 32); antes 88
    try t.expectEqual(@as(f32, 16 + 32), dialogWidth(&.{ "ok", "cancel" }, byteWidth, 32));
    try t.expectEqual(commonWidth(&same_keys, byteWidth, 32, 0), dialogWidth(&.{"close"}, byteWidth, 32));
    // um texto mais largo que a barra manda: o texto + 32
    try t.expectEqual(@as(f32, 300 + 32), dialogWidth(&.{ "ok", "cancel" }, struct {
        fn w(s: []const u8) f32 {
            return if (std.mem.eql(u8, s, "Cancelar")) 300 else byteWidth(s);
        }
    }.w, 32));
    // a pergunta de exportar com 1.234.567: o texto mais largo e o do espanhol com o separador de milhar
    const widest = "Solo las 1.234.567 filas encontradas";
    try t.expect(widest.len > "Só as 1.234.567 linhas encontradas".len and widest.len > "Only the 1,234,567 rows found".len);
    try t.expectEqual(@as(f32, widest.len + 32), exportScopeWidth(1_234_567, byteWidth, 32));
    // 1 linha: o singular; poucas linhas: a largura comum da barra
    try t.expectEqual(@as(f32, "Solo la 1 fila encontrada".len + 32), exportScopeWidth(1, byteWidth, 32));
    // a das marcadas: "Todas las encontradas" ate o numero passar dela
    try t.expectEqual(@as(f32, "Todas las encontradas".len + 32), markedScopeWidth(3, byteWidth, 32));
    try t.expectEqual(@as(f32, "Solo las 1.234.567 marcadas".len + 32), markedScopeWidth(1_234_567, byteWidth, 32));
}

test "what was copied, in the status bar and the Log: the sentence in the 3 languages, one and many" {
    defer i18n.lang = .en;
    var b: [96]u8 = undefined;
    for ([_]i18n.Lang{ .en, .pt_br, .es }, [_][9][]const u8{
        .{ "Copied value", "Copied row", "Copied row with header", "Copied the log", "Copied the status text", "Copied 1 row", "Copied 1,234 rows", "Copied 1 term", "Copied 2 terms" },
        .{ "Valor copiado", "Linha copiada", "Linha com cabeçalho copiada", "Log copiado", "Texto da barra de status copiado", "1 linha copiada", "1.234 linhas copiadas", "1 termo copiado", "2 termos copiados" },
        .{ "Valor copiado", "Fila copiada", "Fila con encabezado copiada", "Log copiado", "Texto de la barra de estado copiado", "1 fila copiada", "1.234 filas copiadas", "1 término copiado", "2 términos copiados" },
    }) |l, want| {
        i18n.lang = l;
        for ([_]Copied{ .value, .row, .row_header, .log, .status, .{ .hits = 1 }, .{ .hits = 1234 }, .{ .terms = 1 }, .{ .terms = 2 } }, want) |what, text|
            try t.expectEqualStrings(text, copiedText(&b, what));
    }
}

test "integers past 64 bits: the question shows each value and what would be saved, 5 columns and how many are left" {
    defer i18n.lang = .en;
    var w: exporter.Wide = .{};
    w.add("medidores", "serial", 1, "18446744073709551615");
    var b: [4096]u8 = undefined;
    i18n.lang = .pt_br;
    try t.expectEqualStrings("O SQLite aceita inteiros de até 64 bits. 1 valor não cabe:\n\n" ++
        "medidores.serial\n18446744073709551615\u{a0}\u{2192}\u{a0}9223372036854775807", wideText(&b, &w));
    w.add("medidores", "acumulado", 1234, "-170141183460469231731687303715884105728");
    try t.expect(std.mem.endsWith(u8, wideText(&b, &w), "\nmedidores.acumulado\n-170141183460469231731687303715884105728\u{a0}\u{2192}\u{a0}-9223372036854775808"));
    for (0..3) |_| w.add("t", "c", 1, "18446744073709551615");
    try t.expect(std.mem.endsWith(u8, wideText(&b, &w), "9223372036854775807")); // 5 colunas: nada sobra
    w.add("t", "sexta", 1, "18446744073709551615");
    try t.expect(std.mem.endsWith(u8, wideText(&b, &w), "\u{a0}9223372036854775807\ne mais 1 coluna"));
    w.add("t", "setima", 1, "18446744073709551615");
    for ([_]i18n.Lang{ .en, .pt_br, .es }, [_][2][]const u8{
        .{ "SQLite holds integers of up to 64 bits. 1,240 values do not fit:\n\n", "\nand 2 more columns" },
        .{ "O SQLite aceita inteiros de até 64 bits. 1.240 valores não cabem:\n\n", "\ne mais 2 colunas" },
        .{ "SQLite acepta enteros de hasta 64 bits. 1.240 valores no caben:\n\n", "\ny 2 columnas más" },
    }) |l, want| {
        i18n.lang = l;
        const s = wideText(&b, &w);
        try t.expect(std.mem.startsWith(u8, s, want[0]) and std.mem.endsWith(u8, s, want[1]));
        try t.expectEqual(null, std.mem.indexOf(u8, s, "sexta"));
    }
    // o maior texto possivel cabe no buffer da tela (drawWide): nomes de 255 bytes e o valor de 40 caracteres
    w = .{};
    const long: [300]u8 = @splat('n');
    for (0..6) |_| w.add(&long, &long, std.math.maxInt(u32), "-170141183460469231731687303715884105728");
    try t.expect(std.mem.endsWith(u8, wideText(&b, &w), "\ny 1 columna más"));
}

test "replace question: its Yes is for the next start of the same export only, once" {
    var pending: ?worker.ExportKind = .all_csv;
    try t.expect(!takeAnswer(&pending, .terms_csv)); // outra exportacao: nao vale e some
    try t.expect(!takeAnswer(&pending, .all_csv));
    pending = .all_csv;
    try t.expect(takeAnswer(&pending, .all_csv));
    try t.expect(!takeAnswer(&pending, .all_csv)); // uma vez so
}

test "Exit with a converted Access not saved keeps the row count running; the other cases stop the job" {
    try t.expect(!exitCancels(true, true)); // a pergunta abre: Voltar acha a contagem rodando
    try t.expect(exitCancels(false, true) and exitCancels(true, false) and exitCancels(false, false));
}

test "only the X of an open progress window cancels the job; a window that is not open never does" {
    try t.expect(closedByX(true, false)); // aberta e voltou fechada: o X
    try t.expect(!closedByX(false, false)); // nao estava aberta: o BeginPopupModal zera p_open sozinho
    try t.expect(!closedByX(true, true) and !closedByX(false, true));
}

test "the row count gives way to every user request that waits for the worker, not only another table" {
    const Wants = struct {
        want_select: ?u8 = null,
        want_reload: bool = false,
        want_run: bool = false,
        want_export: ?u8 = null,
        want_terms: bool = false,
        want_save: ?u8 = null,
        want_global: bool = false,
        want_filter: ?u8 = null,
        want_unfilter: ?u8 = null,
        want_clear_filters: bool = false,
        want_mark: ?u8 = null,
        want_unmark_all: bool = false,
        want_fav: ?u8 = null,
        want_terms_page: ?u8 = null,
        want_terms_copy: bool = false,
        want_step: ?u8 = null,
        want_term_mark: ?u8 = null,
        want_term_unmark: bool = false,
    };
    try t.expect(!userWaits(Wants{}));
    const info = @typeInfo(Wants).@"struct";
    inline for (info.field_names, info.field_types) |name, ft| {
        var w: Wants = .{};
        @field(w, name) = if (ft == bool) true else 0;
        errdefer std.debug.print("{s} does not stop the count\n", .{name});
        try t.expect(userWaits(w));
    }
}

test "progress window: Advanced Search, export and File > Save (titled Save); the other jobs only in the status bar" {
    try t.expectEqual(ProgressWindow.terms, progressWindow(.terms, false));
    try t.expectEqual(ProgressWindow.export_, progressWindow(.export_, false));
    try t.expectEqual(ProgressWindow.save, progressWindow(.export_, true));
    for ([_]worker.Kind{ .open, .counts, .select, .sql, .search_all }) |k| try t.expectEqual(ProgressWindow.none, progressWindow(k, false));
}

test "owner 09/12: every wait shows only after 1 s; opening at once, as the other 3; the progress windows at 0.15 s" {
    for ([_]worker.Kind{ .select, .reload, .terms_page, .counts, .sql, .search_all, .terms_copy }) |k| try t.expectEqual(@as(f64, 1), busyShowsAfter(k));
    for ([_]worker.Kind{ .export_, .terms }) |k| try t.expectEqual(@as(f64, 0.15), busyShowsAfter(k));
    try t.expectEqual(@as(f64, 0), busyShowsAfter(.open)); // 1.5.3: era aos 0,15 s
}

test "Preferences: Enter applies OK unless Cancel had the focus; a click on OK always applies" {
    try t.expect(prefsOk(false, true, false)); // Enter: OK
    try t.expect(!prefsOk(false, true, true)); // Enter com o foco no Cancelar ou no Escolher...: e dele, nao do OK
    try t.expect(prefsOk(true, false, true)); // clique no OK
    try t.expect(prefsOk(true, true, false));
    try t.expect(!prefsOk(false, false, false)); // nada
    try t.expect(!prefsOk(false, false, true));
    // minimos da decisao 14: 340 px as da aba, 460 as de Configuracoes
    try t.expectEqual(@as(f32, 340), prefsMinWidth(false));
    try t.expectEqual(@as(f32, 460), prefsMinWidth(true));
}

// Abre o banco de teste (people, big, strict) pelo trabalho .open, como a tela
fn openSample(slot: *worker.Slot, path: [:0]const u8) !void {
    slot.req = .{ .kind = .open };
    @memcpy(slot.req.path[0..path.len], path);
    slot.req.path[path.len] = 0;
    try slot.start();
    var out = slot.wait().?;
    defer out.deinit(t.allocator);
    if (out.err) |e| return e;
}

// A Pesquisa Avancada pelo trabalho .terms, como a tela; o resultado fica com quem chamou
fn searchTerms(slot: *worker.Slot, text: []const u8, only: ?usize) !terms.Result {
    const step = try terms.Step.init(t.allocator, text, .whole, .{});
    defer step.deinit(t.allocator);
    slot.req = .{ .kind = .terms, .terms_steps = &.{step}, .terms_only = only, .limit = 100 };
    try slot.start();
    var out = slot.wait().?;
    defer out.deinit(t.allocator);
    if (out.err) |e| return e;
    const res = out.terms.?;
    out.terms = null;
    return res;
}

test "Advanced Search: the report and its buttons only with a table found, never while a job runs; Clear, Search and Copy by the state" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const sample = try dbm.startedSample(&tmp, &buf);
    var db = sample.db;
    defer db.close();
    const path = sample.path;
    var slot: worker.Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io } };
    try openSample(&slot, path);

    // antes de pesquisar: sem relatorio; a caixa vazia nao tem o que limpar nem pesquisar
    try t.expect(!hasTermsReport(null));
    const idle: TermsState = .{ .busy = false, .searching = false, .box_empty = true, .res = null, .terms = 0, .scope = .all, .table_open = false };
    try t.expectEqual(TermsButtons{ .clear = false, .search = false, .report = false, .copy_missing = false }, termsButtons(idle));

    // um termo achado (people) e um nao: relatorio ligado; Copiar (nao encontrados) ligado
    var found = try searchTerms(&slot, "Bruno\nnada", null);
    defer found.deinit();
    try t.expectEqual(1, found.tables.len);
    try t.expect(hasTermsReport(&found));
    try t.expectEqual(1, missingTerms(&found));
    var s = idle;
    s.box_empty = false;
    s.terms = 2;
    s.res = &found;
    try t.expectEqual(TermsButtons{ .clear = true, .search = true, .report = true, .copy_missing = true }, termsButtons(s));
    // com um trabalho rodando: nem Limpar nem o relatorio; pesquisando: nem Pesquisar
    s.busy = true;
    try t.expectEqual(TermsButtons{ .clear = false, .search = true, .report = false, .copy_missing = true }, termsButtons(s));
    s.searching = true;
    try t.expect(!termsButtons(s).search);

    // relatorio 2.3: 0 tabelas achadas = sem relatorio (antes gravava um .xlsx vazio); todos os termos faltam
    var none = try searchTerms(&slot, "nada\nnenhum", null);
    defer none.deinit();
    try t.expectEqual(0, none.tables.len);
    try t.expect(!hasTermsReport(&none));
    s = idle;
    s.res = &none;
    s.terms = 2;
    const b = termsButtons(s);
    try t.expect(!b.report and b.copy_missing and b.clear and b.search);
    // todos achados: Copiar (nao encontrados) apagado
    var all = try searchTerms(&slot, "Bruno", null);
    defer all.deinit();
    s.res = &all;
    try t.expect(!termsButtons(s).copy_missing and termsButtons(s).report);

    // Tabela atual sem tabela escolhida: sem Pesquisar; com a tabela, pesquisa so nela
    s = idle;
    s.box_empty = false;
    s.terms = 1;
    s.scope = .table;
    try t.expect(!termsButtons(s).search);
    s.table_open = true;
    try t.expect(termsButtons(s).search);
    // a caixa vazia com um resultado na tela: Limpar ainda limpa o resultado
    s = idle;
    s.res = &none;
    try t.expect(termsButtons(s).clear);
    // etapas (1.5.11): a caixa vazia em No resultado ainda tem o que limpar; Voltar e No resultado apagados sem etapa e
    // enquanto pesquisa
    s = idle;
    s.steps = 1;
    try t.expectEqual(TermsButtons{ .clear = true, .search = false, .report = false, .copy_missing = false, .back = false, .in_results = true }, termsButtons(s));
    s.can_back = true;
    try t.expect(termsButtons(s).back);
    s.searching = true;
    try t.expect(!termsButtons(s).back and !termsButtons(s).in_results);
}

test "steps of the Advanced Search on the screen: the line, its tip, the modes of the summary and the height in the box" {
    defer i18n.lang = .en;
    i18n.lang = .pt_br;
    var b: [512]u8 = undefined;
    const two = try terms.Step.init(t.allocator, "PT-0001\nPT-0002", .whole, .{});
    defer two.deinit(t.allocator);
    try t.expectEqualStrings("1. PT-0001, PT-0002 · Exato", stepLine(&b, 0, &two));
    try t.expectEqualStrings("Etapa 1 (Exato) — clique para editar\nPT-0001\nPT-0002", stepTip(&b, 0, &two));
    const four = try terms.Step.init(t.allocator, "a\nb\nc\nd\nd", .contains, .{});
    defer four.deinit(t.allocator);
    try t.expectEqualStrings("2. a, b (+2 termos) · Contém", stepLine(&b, 1, &four));
    var long: std.ArrayList(u8) = .empty;
    defer long.deinit(t.allocator);
    for (0..31) |i| try long.print(t.allocator, "t{d}\n", .{i});
    const many = try terms.Step.init(t.allocator, long.items, .contains, .{});
    defer many.deinit(t.allocator);
    try t.expect(std.mem.endsWith(u8, stepTip(&b, 2, &many), "\nt28\nt29\n(+1 termo)"));
    // um termo maior que o lugar: cortado, sem erro
    var small: [12]u8 = undefined;
    try t.expectEqualStrings("1. PT-0001, ", stepLine(&small, 0, &two));
    const modes = [_]terms.StepTerms{ .{ .match = .whole }, .{ .match = .contains }, .{ .match = .contains } };
    try t.expectEqualStrings("Exato → Contém → Contém", matchNames(&b, &modes));
    try t.expectEqualStrings("Exato", matchNames(&b, modes[0..1]));
    // as medidas do Python (110 px: 1 etapa 25, 3 etapas 54; 80 px: 39) e as regras da caixa vazia embaixo das etapas
    try t.expectEqual(@as(f32, 0), stepsHeight(0, 110, 24));
    try t.expectEqual(@as(f32, 25), stepsHeight(1, 110, 24));
    try t.expectEqual(@as(f32, 54), stepsHeight(3, 110, 24));
    try t.expectEqual(@as(f32, 39), stepsHeight(3, 80, 24));
    try t.expect(rulesFit(60, 0, 5, 54) and rulesFit(110, 25, 5, 54) and !rulesFit(110, 54, 5, 54) and !rulesFit(80, 25, 5, 54));
    // "mostrando X de Y": so as marcadas conta as marcadas, e a recem-desmarcada que ainda esta na tela
    try t.expectEqual(90, termRows(90, 50, 3, false));
    try t.expectEqual(3, termRows(90, 3, 3, true));
    try t.expectEqual(3, termRows(90, 3, 2, true));
}

test "Advanced Search box: input lines never change with the Preferences; ignored lines leave no term and Search off" {
    const text = "\n - \n\n-\n";
    // "4 linhas de entrada", nenhum termo com o padrao (em branco e "-" ignorados): Pesquisar apagado
    try t.expectEqual(4, terms.lineCount(text));
    const with_defaults = try terms.countBox(t.allocator, text, .{});
    try t.expectEqual([2]usize{ 0, 0 }, with_defaults);
    const s: TermsState = .{ .busy = false, .searching = false, .box_empty = false, .res = null, .terms = with_defaults[0], .scope = .all, .table_open = false };
    try t.expect(!termsButtons(s).search);
    // Preferencias sem ignorar: "", "-" (o 2o "-" e o 2o vazio sao repetidos) e Pesquisar ligado; as linhas, as mesmas
    const keep = try terms.countBox(t.allocator, text, .{ .blank = false, .dash = false });
    try t.expectEqual([2]usize{ 2, 2 }, keep);
    var s2 = s;
    s2.terms = keep[0];
    try t.expect(termsButtons(s2).search);
    try t.expectEqual(4, terms.lineCount(text));
    // "8 termos, 1 repetido": o repetido sem diferenciar maiusculas
    try t.expectEqual([2]usize{ 2, 1 }, try terms.countBox(t.allocator, "Bomba 1\r\nbomba 1\r\nZ\r\n", .{}));
}

test "start: the Log always closed, whatever was saved (item 18 d); Data tab and Advanced Search scopes each from its own default (item 17)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = dbm.tmpPath(&buf, &tmp, "zig-imgui.ini");
    // a execucao anterior terminou com o Log aberto, a aba Dados em Tabela atual e a Pesquisa Avancada em Todas
    const before: settings.Settings = .{ .log_open = true, .search_scope = .table, .terms_scope = .all, .term_match = .contains, .terms_keep_blank = true, .rows = dbm.query.fit_rows };
    try before.save(t.io, path);
    var p = settings.Settings.load(t.io, path);
    try t.expect(p.log_open);
    const st = start(&p);
    try t.expect(!p.log_open);
    try t.expectEqual(settings.SearchScope.table, st.scope);
    try t.expectEqual(settings.SearchScope.all, st.terms_scope); // nunca o escopo da aba Dados
    try t.expectEqual(settings.TermMatch.contains, st.terms_match);
    try t.expect(!st.terms_ignore.blank and st.terms_ignore.dash);
    try t.expectEqual(dbm.query.fit_rows, st.rows); // 1.5.4: as Linhas de Preferencias > Geral (Ajustar a janela)
    // o contrario: a Pesquisa Avancada gravada em Tabela atual fica, mesmo com a aba Dados em Todas
    p.search_scope = .all;
    p.terms_scope = .table;
    try t.expectEqual(settings.SearchScope.table, start(&p).terms_scope);
    // sem configuracoes (primeira execucao, --capture): Log fechado e a Pesquisa Avancada em Todas as tabelas
    var fresh: settings.Settings = .{};
    const f = start(&fresh);
    try t.expect(!fresh.log_open);
    try t.expectEqual(settings.SearchScope.all, f.terms_scope);
    try t.expectEqual(settings.TermMatch.whole, f.terms_match);
    try t.expect(f.terms_ignore.blank and f.terms_ignore.dash);
    try t.expectEqual(100, f.rows); // 1.5.4: sem nada gravado, 100 linhas
}

test "Data tab scope switch on page 2: with an empty box nothing reloads and the page stays; a text not applied there searches from page 1" {
    // pagina 2 da tabela, caixa vazia e nada aplicado: para Todas as tabelas so some a lista (a pagina fica);
    // de volta a Tabela atual, nada roda (a grade e a pagina 2 ficam). O Tauri voltava para a pagina 1 sem recarregar.
    try t.expect(!scopeApplied(.all, "", "", null));
    try t.expectEqual(SearchStep.no_list, searchStep(.all, ""));
    try t.expectEqual(SearchStep.no_list, searchStep(.all, " \t"));
    try t.expect(scopeApplied(.table, "", "", null));
    // com um termo: Todas as tabelas busca o termo; Tabela atual com o termo ainda nao aplicado volta a pagina 1
    try t.expect(!scopeApplied(.all, "bomba", "", null));
    try t.expectEqual(SearchStep.all_tables, searchStep(.all, "bomba"));
    try t.expect(!scopeApplied(.table, "bomba", "", "bomba"));
    try t.expectEqual(SearchStep.first_page, searchStep(.table, "bomba"));
    // o termo ja aplicado no escopo novo (a mesma busca da tabela, a mesma lista de Todas): nada roda
    try t.expect(scopeApplied(.table, "bomba", "bomba", null));
    try t.expect(scopeApplied(.all, "bomba", "", "bomba"));
    // a caixa apagada com a grade ainda filtrada pelo termo anterior: Tabela atual recarrega da pagina 1 (sem o termo)
    try t.expect(!scopeApplied(.table, "", "bomba", null));
}

test "OC-2 (review 16/12, cubic 4950205935): a failed reload after another Rows brings Rows back to the rows on screen; the next page follows them" {
    // 100 linhas na tela a partir da linha 201 (pagina 3); Linhas 500 pedido e a recarga falha
    const r = reloadFailed(100, 200, 0);
    try t.expectEqual(Restored{ .limit = 100, .page = 2 }, r);
    // a proxima pagina comeca logo depois das linhas da tela (com o limite novo, 3 x 500, pulava as linhas 301 a 1500)
    try t.expectEqual(@as(u64, 300), (r.page + 1) * rowsFor(r.limit, 0));
    // Ajustar a janela na tela: volta a ela, a pagina da 1a linha com as linhas que cabem agora
    try t.expectEqual(Restored{ .limit = dbm.query.fit_rows, .page = 1 }, reloadFailed(dbm.query.fit_rows, 46, 30));
    try t.expectEqual(@as(u32, 30), rowsFor(dbm.query.fit_rows, 30));
    try t.expectEqual(@as(u32, 100), rowsFor(dbm.query.fit_rows, 0)); // nunca medida
    try t.expectEqual(@as(u32, 500), rowsFor(500, 30)); // a escolha fixa nao olha a medida
}

test "PR 35: the pages turn from the page on screen, no row skipped right after a resize in Fit to window" {
    // 7 linhas na tela a partir da 1a e a grade maior (12 agora): ▶ comeca na 8a (a pagina 1 x 12 comecava na 13a)
    try t.expectEqual(@as(u64, 7), turnPage(0, 7, 12, true));
    // 12 linhas a partir da 25a e a grade menor (5 agora): ◀ termina na 24a (a pagina 1 x 5 mostrava a 6a a 10a)
    try t.expectEqual(@as(u64, 19), turnPage(24, 12, 5, false));
    // nunca antes da 1a linha; sem resize, a pagina seguinte e a anterior de sempre
    try t.expectEqual(@as(u64, 0), turnPage(5, 7, 12, false));
    try t.expectEqual(@as(u64, 200), turnPage(100, 100, 100, true));
    try t.expectEqual(@as(u64, 0), turnPage(100, 100, 100, false));
}

test "request 100: the way back to the All tables list lasts only with that table, in Current table, with the term of the list" {
    try t.expect(backStays(.table, 3, "ELSUL", 3, "ELSUL"));
    try t.expect(!backStays(.all, 3, "ELSUL", 3, "ELSUL")); // outro escopo
    try t.expect(!backStays(.table, 4, "ELSUL", 3, "ELSUL")); // outra tabela (na tela ou pedida)
    try t.expect(!backStays(.table, null, "ELSUL", 3, "ELSUL")); // nenhuma tabela (Fechar)
    try t.expect(!backStays(.table, 3, "ELSU", 3, "ELSUL")); // outro termo na caixa
    try t.expect(!backStays(.table, 3, "", 3, "ELSUL"));
}

test "request 102 and 98 b: Exact | Contains by name; the chosen mode on top of the empty box; the summary ends with the mode of its search" {
    defer i18n.lang = .en;
    try t.expectEqual([2]settings.TermMatch{ .whole, .contains }, ruleOrder(.whole));
    try t.expectEqual([2]settings.TermMatch{ .contains, .whole }, ruleOrder(.contains));
    var b: [5][160]u8 = undefined;
    for ([_]i18n.Lang{ .en, .pt_br, .es }, [_][]const u8{ "Exact", "Exato", "Exacto" }, [_][]const u8{ "1234, 1234.5 (text)", "1234, 1234.5 (texto)", "1234, 1234.5 (texto)" }) |l, exact, text_cell| {
        i18n.lang = l;
        try t.expectEqualStrings(exact, matchName(.whole));
        try t.expectEqualStrings(tr("match_contains"), matchName(.contains));
        // o "nao encontra" com a ultima celula de coluna de texto leva o (texto) do idioma; os outros sao o dado como esta
        for (terms.examples) |e| {
            const miss = missText(&b[0], e);
            try t.expectEqualStrings(if (e.text) text_cell else e.misses, miss);
        }
    }
    // dono 16/12 ~14h: "encontra", nunca "acha"; a regra da caixa nao repete o "um termo por linha" da ajuda
    inline for (.{ "terms_rule_whole", "terms_rule_contains", "terms_finds", "terms_misses", "terms_col_finds", "terms_col_misses", "terms_how_numbers" }) |k|
        try t.expect(std.ascii.findIgnoreCase(@field(i18n.catalogs[1], k), "acha") == null);
    inline for (i18n.catalogs) |C| {
        const per_line = C.terms_help[0 .. std.mem.indexOfScalar(u8, C.terms_help, ';') orelse C.terms_help.len];
        inline for (.{ "terms_rule_whole", "terms_rule_contains" }) |k| try t.expect(std.ascii.findIgnoreCase(@field(C, k), per_line) == null);
    }
    // o resumo como a tela o monta (drawTermsResult): "... (so em X) (Exato)", o modo da pesquisa que deu o resultado
    i18n.lang = .pt_br;
    const summary = i18n.fmt(&b[0], "terms_summary", .{ i18n.fmtCount(&b[1], "terms_found", 8, .{ 8, 8 }), i18n.fmtCount(&b[2], "terms_rows", 16, .{16}), i18n.fmtCount(&b[3], "terms_tables", 2, .{2}) });
    var line: [400]u8 = undefined;
    var ob: [96]u8 = undefined;
    var mb: [96]u8 = undefined;
    try t.expectEqualStrings("Encontrados (8 de 8 termos): 16 linhas em 2 tabelas (só em X) (Exato)", try std.fmt.bufPrint(&line, "{s}{s}{s}", .{ summary, i18n.fmt(&ob, "terms_only_in", .{"X"}), i18n.fmt(&mb, "terms_in_mode", .{matchName(.whole)}) }));
    i18n.lang = .en;
    try t.expectEqualStrings(" (Contains)", i18n.fmt(&mb, "terms_in_mode", .{matchName(.contains)}));
}

test "F5 and File > Reopen: the open file again; with no file open, the file box" {
    try t.expectEqual(Refresh.reopen, refresh("C:\\dados\\DB3.accdb"));
    try t.expectEqual(Refresh.browse, refresh(""));
}

test "item 19 e: the Advanced Search report is suggested as \"<database> - Pesquisa Avançada.xlsx\" (tab name, screen language), never _termos or .xls; the other names" {
    defer i18n.lang = .en;
    i18n.lang = .pt_br;
    var b: [600]u8 = undefined;
    const dir = if (@import("builtin").os.tag == .windows) "C:\\dados\\" else "/dados/";
    const loaded = dir ++ "DB3.accdb";
    try t.expectEqualStrings("DB3 - Pesquisa Avançada.xlsx", exportFileName(&b, .terms_xlsx, loaded, loaded, null).?);
    try t.expectEqualStrings("DB3 - Pesquisa Avançada.sqlite", exportFileName(&b, .terms_sqlite, loaded, loaded, null).?);
    try t.expectEqualStrings("DB3 - Pesquisa Avançada.duckdb", exportFileName(&b, .terms_duckdb, loaded, loaded, null).?);
    try t.expectEqualStrings("DB3 - Pesquisa Avançada.csv", exportFileName(&b, .terms_csv, loaded, loaded, null).?);
    i18n.lang = .en;
    try t.expectEqualStrings("DB3 - Advanced Search.xlsx", exportFileName(&b, .terms_xlsx, loaded, loaded, "people").?);
    i18n.lang = .es;
    try t.expectEqualStrings("DB3 - Búsqueda Avanzada.xlsx", exportFileName(&b, .terms_xlsx, loaded, loaded, null).?);
    for (std.enums.values(worker.ExportKind)) |k| {
        const name = exportFileName(&b, k, loaded, loaded, "people") orelse return error.NoName;
        try t.expect(std.mem.indexOf(u8, name, "_termos") == null);
        try t.expect(!std.mem.endsWith(u8, name, ".xls"));
    }
    // a tabela da aba Dados: sem tabela escolhida, as exportacoes dela nao rodam
    try t.expectEqualStrings("people.csv", exportFileName(&b, .table_csv, loaded, loaded, "people").?);
    try t.expectEqualStrings("people_schema.xlsx", exportFileName(&b, .schema_xlsx, loaded, loaded, "people").?);
    try t.expectEqualStrings("people_marcadas.csv", exportFileName(&b, .marked_csv, loaded, loaded, "people").?);
    for ([_]worker.ExportKind{ .table_csv, .table_xlsx, .schema_csv, .schema_xlsx, .marked_csv, .marked_xlsx }) |k|
        try t.expect(exportFileName(&b, k, loaded, loaded, null) == null);
    try t.expectEqualStrings("DB3_schema.csv", exportFileName(&b, .dbschema_csv, loaded, loaded, null).?);
    try t.expectEqualStrings("query.xlsx", exportFileName(&b, .result_xlsx, loaded, loaded, null).?);
    try t.expectEqualStrings("DB3_busca.xlsx", exportFileName(&b, .global_xlsx, loaded, loaded, null).?);
    // nome de tabela com caractere proibido em arquivo
    try t.expectEqualStrings("a_b.csv", exportFileName(&b, .table_csv, loaded, loaded, "a/b").?);
    // o nome igual ao do arquivo aberto (DB4.duckdb para .duckdb) ou ao SQLite salvo que o substitui: "(cópia)", como no
    // Salvar (1.5.11, as 5 iguais; era _export)
    try t.expectEqualStrings("DB4 (copia).duckdb", exportFileName(&b, .db_duckdb, dir ++ "DB4.duckdb", dir ++ "DB4.duckdb", null).?);
    try t.expectEqualStrings("DB3 (copia).sqlite", exportFileName(&b, .db_sqlite, loaded, dir ++ "db3.SQLITE", null).?);
    try t.expectEqualStrings("DB3.sqlite", exportFileName(&b, .db_sqlite, loaded, loaded, null).?);
    // SQLite e DuckDB de uma tabela, das marcadas e do SQL (1.5.11)
    try t.expectEqualStrings("people.sqlite", exportFileName(&b, .table_sqlite, loaded, loaded, "people").?);
    try t.expectEqualStrings("people_marcadas.duckdb", exportFileName(&b, .marked_duckdb, loaded, loaded, "people").?);
    try t.expectEqualStrings("query.duckdb", exportFileName(&b, .result_duckdb, loaded, loaded, null).?);
}

test "the last sentence of an export: tables of the whole database, rows of one table, the whole path and what Excel left out" {
    defer i18n.lang = .en;
    var b: [300]u8 = undefined;
    for ([_]i18n.Lang{ .en, .pt_br, .es }, [_][3][]const u8{
        .{ "Exported 3 tables to C:/x/DB3.xlsx", "Exported 1 row to C:/x/t.sqlite", "Exported 2 rows to C:/x/t.xlsx | 1 cells cut to 32,767 characters" },
        .{ "3 tabelas exportadas para C:/x/DB3.xlsx", "1 linha exportada para C:/x/t.sqlite", "2 linhas exportadas para C:/x/t.xlsx | 1 células cortadas em 32.767 caracteres" },
        .{ "3 tablas exportadas a C:/x/DB3.xlsx", "1 fila exportada a C:/x/t.sqlite", "2 filas exportadas a C:/x/t.xlsx | 1 celdas cortadas a 32.767 caracteres" },
    }) |l, want| {
        i18n.lang = l;
        try t.expectEqualStrings(want[0], exportedText(&b, .db_xlsx, 3, "C:/x/DB3.xlsx", 0, 0));
        try t.expectEqualStrings(want[1], exportedText(&b, .table_sqlite, 1, "C:/x/t.sqlite", 0, 0));
        try t.expectEqualStrings(want[2], exportedText(&b, .marked_xlsx, 2, "C:/x/t.xlsx", 1, 0));
    }
}

test "the save box of every export is titled as its Export item (review 1.4.1, ZI-A9)" {
    defer i18n.lang = .en;
    i18n.lang = .pt_br;
    for ([_]worker.ExportKind{ .terms_xlsx, .terms_sqlite, .terms_duckdb }) |k| try t.expectEqualStrings("Relatório da Pesquisa Avançada", saveBoxTitle(k));
    i18n.lang = .en;
    try t.expectEqualStrings("Advanced Search report", saveBoxTitle(.terms_xlsx));
    // as outras: o item da lista Exportar sem "..." (ZI-A9), tambem o seletor de pasta do CSV
    try t.expectEqualStrings("Advanced Search report", saveBoxTitle(.terms_csv));
    try t.expectEqualStrings("Current table", saveBoxTitle(.table_xlsx));
    try t.expectEqualStrings("All-tables search result (Excel)", saveBoxTitle(.global_xlsx));
    try t.expectEqualStrings("All tables to CSV (one file per table)", saveBoxTitle(.all_csv));
    try t.expectEqualStrings("Whole database", saveBoxTitle(.db_sqlite));
    for (std.enums.values(worker.ExportKind)) |k| try t.expect(saveBoxTitle(k).len > 0);
}

test "a refused SQL command shows only the catalog sentence (no SQL query error:) and a good run takes it off the bar and the unread count" {
    defer i18n.lang = .en;
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const sample = try dbm.startedSample(&tmp, &buf);
    var db = sample.db;
    defer db.close();
    const path = sample.path;
    var slot: worker.Slot = .{ .db = &db, .gpa = t.allocator, .env = .{ .io = t.io } };
    try openSample(&slot, path);

    // o trabalho .sql da tela com um comando que escreve: recusado antes de rodar
    const sqlJob = struct {
        fn run(s: *worker.Slot, sql: []const u8) !?anyerror {
            s.req = .{ .kind = .sql };
            @memcpy(s.req.sql[0..sql.len], sql);
            s.req.sql[sql.len] = 0;
            try s.start();
            var out = s.wait().?;
            defer out.deinit(t.allocator);
            return out.err;
        }
    }.run;
    const refused = (try sqlJob(&slot, "DELETE FROM people")).?;
    try t.expectEqual(error.SqlReadOnly, refused);
    var sb: [1024]u8 = undefined;
    var fb: [1100]u8 = undefined;
    for ([_]i18n.Lang{ .en, .pt_br, .es }) |l| {
        i18n.lang = l;
        const each = errorLine(&sb, &fb, refused, true, db.lastError(), null, false);
        // so a frase do catalogo, como Python (sql_tab.py), Tauri e Go: sem "SQL query error:"
        try t.expectEqualStrings(tr("sql_read_only"), each.short);
        try t.expectEqualStrings(tr("sql_read_only"), each.full);
        try t.expect(each.sql);
    }
    i18n.lang = .en;
    try t.expectEqualStrings("The SQL tab only reads the database: this command is not allowed", errorLine(&sb, &fb, refused, true, "", null, false).short);

    // a barra de baixo com o Log recolhido: o recusado e um erro da aba SQL, nao lido
    var alert: dbm.log.Alert = .{};
    const line = errorLine(&sb, &fb, refused, true, db.lastError(), null, false);
    alert.add(.err, line.short, line.sql);
    try t.expectEqualStrings(tr("sql_read_only"), alert.text());
    try t.expectEqual(1, alert.unread());
    // um aviso de outra origem continua depois
    alert.add(.warn, "aviso", false);
    // um SQL que roda certo (a tela chama alert.clearSql no resultado .sql sem erro): sai da barra e da contagem
    try t.expect(try sqlJob(&slot, "SELECT COUNT(*) FROM people") == null);
    alert.clearSql();
    try t.expectEqualStrings("", alert.text());
    try t.expectEqual(1, alert.unread()); // so o aviso

    // erro do motor na aba SQL: o prefixo com o resumo na barra, o texto inteiro no Log; sai do mesmo jeito
    const engine_err = (try sqlJob(&slot, "SELEC nonsense")).?;
    try t.expectEqual(error.DuckDb, engine_err);
    const eng = errorLine(&sb, &fb, engine_err, true, db.lastError(), null, false);
    try t.expect(std.mem.startsWith(u8, eng.short, "SQL query error: ") and std.mem.indexOf(u8, eng.short, "LINE") == null);
    try t.expect(std.mem.indexOf(u8, eng.full, db.lastError()) != null);
    try t.expect(eng.sql);
    // o mesmo erro do motor fora da aba SQL: "Database error:" e nao sai com um SQL certo
    const other = errorLine(&sb, &fb, engine_err, false, db.lastError(), null, false);
    try t.expect(std.mem.startsWith(u8, other.short, "Database error: ") and !other.sql);
    alert.add(.err, other.short, other.sql);
    alert.clearSql();
    try t.expect(std.mem.startsWith(u8, alert.text(), "Database error: "));
    // abrir um arquivo que nao existe: so o caminho, nunca o texto do sistema
    try t.expectEqualStrings("File not found: C:\\x\\no.accdb", errorLine(&sb, &fb, error.FileNotFound, false, "", "C:\\x\\no.accdb", false).short);
    // o erro do sistema e uma frase do catalogo na tela (ZI-D5); o nome dele so no Log
    const nf = errorLine(&sb, &fb, error.FileNotFound, false, "", null, false);
    try t.expectEqualStrings("Error: file not found", nf.short);
    try t.expectEqualStrings("Error: file not found (FileNotFound)", nf.full);
    try t.expectEqualStrings("Canceled", errorLine(&sb, &fb, error.Canceled, true, "", null, false).short);
    // decisao 5: a abertura cancelada e um aviso com o nome do arquivo (antes "Canceled" em vermelho)
    const oc = errorLine(&sb, &fb, error.Canceled, false, "", "C:/x/DB3.accdb", false); // barra normal: o nome sai igual no Windows e no Linux
    try t.expect(oc.warn and !oc.sql);
    try t.expectEqualStrings("Opening cancelled: DB3.accdb", oc.short);
    try t.expectEqualStrings("Opening cancelled: DB3.accdb", oc.full);
    try t.expectEqualStrings("Export cancelled: T1.xlsx not written", exportCanceled(&sb, "C:/x/T1.xlsx"));
    // decisao 8: arquivo aberto em outro programa ou pasta so leitura
    try t.expectEqualStrings("Cannot write the file: it is open in another program or the folder is read-only", errorLine(&sb, &fb, error.AccessDenied, false, "", null, false).short);
    // decisao 6: ao abrir, um prefixo so; o texto inteiro do motor no Log
    const bad = errorLine(&sb, &fb, error.DuckDb, false, "IO Error: not a database\nLINE 1", "C:\\x\\a.db", false);
    try t.expectEqualStrings("Could not open the file: not a database", bad.short);
    try t.expectEqualStrings("Could not open the file: IO Error: not a database\nLINE 1", bad.full);
    try t.expectEqualStrings("Could not open the file: Unsupported database format: .txt", errorLine(&sb, &fb, error.UnsupportedExtension, false, "", "C:\\x\\a.txt", false).short);
    // decisao 9: a Pesquisa Avancada cancelada e um aviso
    const tc = errorLine(&sb, &fb, error.Canceled, false, "", null, true);
    try t.expect(tc.warn);
    try t.expectEqualStrings("Search cancelled", tc.short);
}

test "decision 5: Esc while a file opens asks first; No keeps opening, Yes cancels, the end of the opening closes it" {
    // so a abertura pergunta, e so sem menu nem dialogo na tela; sem Esc, nada
    try t.expect(escAsksOpen(.open, false, true));
    try t.expect(!escAsksOpen(.open, true, true));
    try t.expect(!escAsksOpen(.open, false, false));
    try t.expect(!escAsksOpen(.sql, false, true));
    try t.expect(!escAsksOpen(.counts, false, true));
    try t.expect(!escAsksOpen(null, false, true));
    // a pergunta na tela: nada clicado, ela fica e a abertura continua
    try t.expectEqual(OpenAsk{ .asking = true }, openAskStep(true, false, false));
    // Nao (o padrao: Enter, Esc e o X tambem): fecha e a abertura continua
    try t.expectEqual(OpenAsk{ .asking = false }, openAskStep(true, false, true));
    // Sim: fecha e cancela
    try t.expectEqual(OpenAsk{ .asking = false, .cancel = true }, openAskStep(true, true, false));
    // a abertura terminou com a pergunta na tela: ela some e nada e cancelado (nem com um Sim atrasado)
    try t.expectEqual(OpenAsk{ .asking = false }, openAskStep(false, false, false));
    try t.expectEqual(OpenAsk{ .asking = false }, openAskStep(false, true, false));
}

test "idle: after 4 quiet frames the loop waits for an event; a job, --capture or an event keep drawing" {
    var i: Idle = .{};
    // os primeiros quadros sempre cheios
    for (0..4) |_| {
        try t.expect(!i.waits(false, false));
        i.frame(null);
    }
    try t.expect(i.waits(false, false));
    try t.expect(!i.waits(true, false)); // trabalho rodando: a barra de progresso anda
    try t.expect(!i.waits(false, true)); // --capture: nunca espera
    // esperou os 250 ms inteiros (nada aconteceu): continua esperando
    i.frame(0.25);
    try t.expect(i.waits(false, false));
    // um evento (a espera voltou antes): alguns quadros cheios de novo
    i.frame(0.01);
    for (0..3) |_| {
        try t.expect(!i.waits(false, false));
        i.frame(null);
    }
    try t.expect(i.waits(false, false));
    // muitos quadros parados nao estouram a contagem
    i.frames = std.math.maxInt(u32);
    i.frame(null);
    try t.expect(i.waits(false, false));
}

test "dialog geometry: nothing out of the box and same-size buttons per row; the Go case (Cancel half out) is caught" {
    const a = t.allocator;
    var out: std.ArrayList(u8) = .empty;
    defer out.deinit(a);
    const box: Rect = .{ .x0 = 100, .y0 = 100, .x1 = 540, .y1 = 300 };
    const m: Margins = .{ .title_h = 30, .edge = 20, .gap = 8 };
    // certo: tudo a 20 px das bordas (abaixo do titulo); Tabela inteira | So as encontradas | Cancelar com a mesma
    // largura, 8 px entre eles, o Cancelar a 20 px do canto; Fechar sozinho acima
    const row = [_]Named{
        .{ .name = "whole", .r = .{ .x0 = 144, .y0 = 250, .x1 = 264, .y1 = 280 } },
        .{ .name = "found", .r = .{ .x0 = 272, .y0 = 251, .x1 = 392, .y1 = 281 } },
        .{ .name = "cancel", .r = .{ .x0 = 400, .y0 = 250, .x1 = 520, .y1 = 280 } },
        .{ .name = "close", .r = .{ .x0 = 400, .y0 = 200, .x1 = 520, .y1 = 230 } },
    };
    const window: Rect = .{ .x0 = 0, .y0 = 0, .x1 = 1280, .y1 = 800 };
    try dialogProblems(a, &out, "export", window, box, .{ .x0 = 120, .y0 = 150, .x1 = 520, .y1 = 280 }, &row, m);
    try t.expectEqualStrings("", out.items);
    // a janela de 720 px: a caixa passa da borda da janela (o ImGui corta o que sai)
    try dialogProblems(a, &out, "export", .{ .x0 = 0, .y0 = 0, .x1 = 450, .y1 = 800 }, box, null, &.{}, m);
    try t.expectEqualStrings("export: box (100,100)-(540,300) out of the window (450x800)\n", out.items);
    out.clearRetainingCapacity();
    // decisao 15: o conteudo a 10 px das bordas (a margem antiga) e o botao do canto a 10 px; 12 px entre botoes
    const ok10 = [_]Named{.{ .name = "ok", .r = .{ .x0 = 410, .y0 = 260, .x1 = 530, .y1 = 290 } }};
    try dialogProblems(a, &out, "old", window, box, .{ .x0 = 110, .y0 = 140, .x1 = 530, .y1 = 290 }, &ok10, m);
    try t.expectEqualStrings("old: drawn 10 10 10 10 px from the borders (left top right bottom), under 20\nold: bottom right button 10 px from the right and 10 from the bottom, not 20\n", out.items);
    out.clearRetainingCapacity();
    var apart = row;
    apart[0].r.x0 -= 4;
    apart[0].r.x1 -= 4;
    try dialogProblems(a, &out, "gap", window, box, null, &apart, m);
    try t.expectEqualStrings("gap: 12 px between 'whole' and 'found', not 8\n", out.items);
    out.clearRetainingCapacity();
    // a linha que nao cabe desce: 3 botoes de 287 px (1.234.567 em espanhol) em 640 px = 2 + 1; em 280, um por linha
    try t.expectEqual(3, buttonsPerLine(3, 287, 8, 1200));
    try t.expectEqual(2, buttonsPerLine(3, 287, 8, 640));
    try t.expectEqual(1, buttonsPerLine(3, 287, 8, 280));
    // o caso do Go: Cancelar metade fora da caixa (e o que foi desenhado tambem)
    var go = row;
    go[2].r = .{ .x0 = 440, .y0 = 250, .x1 = 560, .y1 = 280 };
    try dialogProblems(a, &out, "export", window, box, .{ .x0 = 100, .y0 = 100, .x1 = 560, .y1 = 300 }, &go, m);
    try t.expect(std.mem.indexOf(u8, out.items, "export: drawn (100,100)-(560,300) out of the box") != null);
    try t.expect(std.mem.indexOf(u8, out.items, "export: button 'cancel' (440,250)-(560,280) out of the box") != null);
    out.clearRetainingCapacity();
    // botoes da mesma linha com larguras ou alturas diferentes
    var uneven = row;
    uneven[1].r.x1 = 412;
    uneven[2].r.y1 = 284;
    try dialogProblems(a, &out, "exit", window, box, null, &uneven, m);
    try t.expect(std.mem.indexOf(u8, out.items, "exit: buttons 'whole' 120x30 and 'found' 140x30 in the same row") != null);
    try t.expect(std.mem.indexOf(u8, out.items, "exit: buttons 'whole' 120x30 and 'cancel' 120x34 in the same row") != null);
    // e found x cancel; o Cancelar mais alto desce do canto (16 px do fundo)
    try t.expect(std.mem.indexOf(u8, out.items, "exit: bottom right button 20 px from the right and 16 from the bottom, not 20") != null);
    try t.expectEqual(4, std.mem.count(u8, out.items, "\n"));
}

test "request 108 (owner 16/12, option 1): the title strip of a window; the two exit questions without it" {
    const box: Rect = .{ .x0 = 100, .y0 = 100, .x1 = 680, .y1 = 300 };
    const sizes: HeadSizes = .{ .head = 32, .edge = 20, .gap = 16, .border = 1, .x_right = 10, .x_middle = 16, .x_pad = 8, .x_hit = 24 };
    const x_size: Point = .{ .x = 11, .y = 10 }; // a tinta do ✕ da amostra (spec_x_prefs)
    const h = dialogHead(box, sizes, 19, x_size);
    // a faixa de borda a borda, dentro do contorno de 1 px, 32 px contando a linha de baixo (a linha e o ultimo px)
    const s = h.strip;
    try t.expectEqual(Rect{ .x0 = 101, .y0 = 101, .x1 = 679, .y1 = 132 }, s);
    try t.expectEqual(@as(f32, 32), s.y1 + 1 - s.y0);
    // o titulo a 20 px da esquerda (onde o corpo comeca), dentro da faixa e no meio da altura dela (sem a linha)
    try t.expectEqual(Point{ .x = 120, .y = 107 }, h.title);
    try t.expect(h.title.y >= s.y0 and h.title.y + 19 <= s.y1 and @abs(h.title.y + 9.5 - (s.y0 + s.y1) / 2) < 0.01);
    // o x dentro da faixa, no meio; o corpo 16 px abaixo da linha
    try t.expect(h.x.y0 >= s.y0 and h.x.y1 <= s.y1);
    try t.expectEqual(@as(f32, s.y1 + 1 + 16), h.body_top);
    // spec_x_prefs (dono 16/12): a tinta 11 x 10 a 10 px da borda de dentro (a caixa 680 com a borda de 1: 669) e o meio
    // 16 px abaixo da borda de cima (as linhas 111 a 120); o clique 27 x 24 em volta dela, sem passar da borda
    try t.expectEqual(Rect{ .x0 = 658, .y0 = 111, .x1 = 669, .y1 = 121 }, h.x);
    try t.expectEqual(Rect{ .x0 = 650, .y0 = 104, .x1 = 677, .y1 = 128 }, h.x_hit);
    var out: std.ArrayList(u8) = .empty;
    defer out.deinit(t.allocator);
    const xs: XSizes = .{ .right = 10, .middle = 16, .hit = 24, .border = 1 };
    try xProblems(t.allocator, &out, "x", box, h.x, h.x_hit, xs);
    try t.expectEqualStrings("", out.items);
    // o x de antes (o "×" de 1.5.3: a caixa do texto 10 x 19, a 18 px da borda, o clique 26 x 19) e acusado
    try xProblems(t.allocator, &out, "old", box, .{ .x0 = 651, .y0 = 107, .x1 = 661, .y1 = 126 }, .{ .x0 = 643, .y0 = 107, .x1 = 669, .y1 = 126 }, xs);
    try t.expectEqualStrings("old: x 10x19, 18.0 px from the inner right edge, middle 16.5 px under the top, not 10 and 16\nold: x click area 26x19, under 24 or off the ink\n", out.items);
    // spec_x_prefs: as Preferencias de 746 px (as 5 Linhas em lista) passavam da pagina de 1264 x 761 com 20 px em volta
    out.clearRetainingCapacity();
    try fitsPage(t.allocator, &out, "prefs", .{ .x = 460, .y = 721 }, .{ .x = 1264, .y = 761 }, 20);
    try t.expectEqualStrings("", out.items);
    try fitsPage(t.allocator, &out, "prefs", .{ .x = 460, .y = 746 }, .{ .x = 1264, .y = 761 }, 20);
    try t.expectEqualStrings("prefs: box 460x746, over the 1264x761 page with 20 px around\n", out.items);
    // dono 16/12 16h30: as perguntas ao sair tambem com a faixa (o "sem faixa" das 15h saiu; o nome do teste e o de
    // antes, a trava de remocao de testes nao deixa renomear): a caixa de sair de 580 px tem a mesma faixa, o corpo 16 px
    // abaixo da linha e o x a 10 px da borda de dentro
    const exit = dialogHead(.{ .x0 = 350, .y0 = 300, .x1 = 930, .y1 = 433 }, sizes, 19, x_size);
    try t.expectEqual(Rect{ .x0 = 351, .y0 = 301, .x1 = 929, .y1 = 332 }, exit.strip);
    try t.expectEqual(@as(f32, 349), exit.body_top);
    try t.expectEqual(@as(f32, 919), exit.x.x1);
    // a frase dela numa linha dos 538 px
    out.clearRetainingCapacity();
    try oneLine(t.allocator, &out, "exit", 420, 538);
    try t.expectEqualStrings("", out.items);
    try oneLine(t.allocator, &out, "exit", 560, 538);
    try t.expectEqualStrings("exit: the sentence is 560 px, over the 538 px of one line\n", out.items);
}
