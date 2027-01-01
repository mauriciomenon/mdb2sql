// Exportacao: a lista Exportar (botao e Arquivo > Exportar), os formatos, a pergunta tabela inteira / linhas
// encontradas, a caixa de salvar ou a pasta e o pedido do trabalho

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const dialog = @import("../dialog.zig");
const query = dbm.query;
const worker = dbm.worker;
const settings = dbm.settings;
const i18n = dbm.i18n;
const tr = i18n.tr;
const ExportKind = worker.ExportKind;
const main = @import("../main.zig");
const Marks = dbm.marks.Marks;
const App = @import("app.zig").App;
const ExportScope = @import("app.zig").ExportScope;
const widgets = @import("widgets.zig");
const dialogs = @import("dialogs.zig");
const capture_on = @import("build_options").capture;
const geo = @import("capture_dialogs.zig"); // --capture: a geometria (x_dialogs)
const textSlice = widgets.textSlice;
const textWidth = widgets.textWidth;
const px = widgets.px;
const idLabel = widgets.idLabel;
const focusOnAppear = widgets.focusOnAppear;
const zstr = widgets.zstr;
const copyZ = widgets.copyZ;

// Dialogo de salvar (pasta do arquivo aberto; sem arquivo, a ultima usada) e dispara o trabalho
pub fn startExport(app: *App, kind_in: ExportKind) void {
    // as respostas das perguntas valem so para esta chamada, lidas antes de qualquer saida (um F5 ou outra exportacao
    // no meio nao deixa o Sim do substituir armado para a proxima pasta)
    const replace = dbm.screen.takeAnswer(&app.replace_for, kind_in);
    const scope = app.export_scope;
    app.export_scope = null;
    if (!app.db.isOpen()) return;
    // relatorio da Pesquisa Avancada com linhas marcadas: antes pergunta se vao todas as encontradas ou so elas
    var term_marks: ?*const Marks = null;
    if (kind_in.what() == .terms and app.term_marks.total() > 0) {
        const answer = scope orelse {
            app.ask_terms = .{ .report = kind_in };
            return;
        };
        if (answer == .marked) term_marks = &app.term_marks;
    }
    // tabela da aba Dados com busca ou filtro: antes pergunta se vai a tabela inteira ou so as linhas encontradas
    const narrowed = app.applied_search[0] != 0 or app.filters.items.len > 0;
    var whole = false;
    // Tabela atual e sempre a tabela da aba Dados (com a busca e os filtros dela), de qualquer aba
    if (worker.asksExportScope(kind_in, true, narrowed)) {
        const answer = scope orelse {
            app.ask_export = kind_in;
            return;
        };
        whole = answer == .whole;
    }
    const kind = kind_in;
    const r = &app.slot.req;
    const loaded = zstr(&app.loaded_path);
    // o nome sugerido (item 19 e: "<banco> - Pesquisa Avançada.xlsx"); sem tabela escolhida, a da tabela nao roda
    var file_buf: [600]u8 = undefined;
    const file = dbm.screen.exportFileName(&file_buf, kind, loaded, zstr(&app.opened_file), if (app.selected) |i| (if (i < app.db.table_names.len) app.db.table_names[i] else null) else null) orelse return;
    var sugg_buf: [settings.path_max]u8 = undefined;
    var dir = settings.defaultDir(loaded, app.prefs.lastDir());
    // pasta que nao existe mais (apagada, pendrive removido): o dialogo recusaria abrir
    if (dir.len > 0) std.Io.Dir.cwd().access(app.io, dir, .{}) catch {
        dir = "";
    };
    const initial = settings.suggest(&sugg_buf, dir, file);
    const dkind: dialog.Kind = switch (kind.format()) {
        .duckdb => .save_duckdb,
        .sqlite => .save_sqlite,
        .xlsx => .save_xlsx,
        .csv => .save_csv,
    };
    var path_buf: dialog.PathBuf = undefined;
    // um CSV por tabela ou por aba: o seletor de pasta nativo
    // o relatorio da Pesquisa Avancada com o titulo dele na caixa, como Python, Go e Tauri (revisao 1.4.1)
    const box_title = dbm.screen.saveBoxTitle(kind);
    const picked = if (kind.toFolder()) app.pickExportFolder(kind, dir, &path_buf, replace, term_marks) else dialog.pick(app.io, dkind, app.hwnd, box_title, initial, &path_buf);
    const dest = picked orelse {
        if (!kind.toFolder() and dialog.unavailable) app.status.set(true, "err_no_dialog", .{});
        return;
    };
    // nem o arquivo aberto nem o SQLite salvo que o substitui (Access reaproveitado)
    // (a regra de Salvar como: no Windows C:/x e C:\x sao o mesmo arquivo; no Linux o nome exato, revisao 16/12)
    if (app.isOpenFile(dest)) return app.status.set(true, "err_choose_other", .{});
    if (!kind.toFolder()) app.rememberDir(dest);
    copyZ(&app.save_dir, if (kind.toFolder()) dest else std.fs.path.dirname(dest) orelse ""); // onde "Salvar como..." comeca

    r.setDest(dest);
    r.total_hint = 0;
    switch (kind.what()) {
        .table => {
            // todas as linhas na ordem da tela: so as encontradas (busca e filtros aplicados) ou a tabela inteira
            const index = app.selected orelse return;
            r.table = index;
            r.columns = app.col_names;
            r.search = if (whole) @splat(0) else app.applied_search;
            r.filters = if (whole) &.{} else app.filters.items;
            r.sort_col = app.sort_col;
            r.sort_desc = app.sort_desc;
            r.key = app.data_key;
            // a tabela inteira com a contagem que falhou: total 0 (desconhecido, a caixa de andamento ja trata), nunca o da
            // pesquisa da tela (PR 36)
            r.total_hint = if (!whole or index >= app.counts.len) app.found else if (app.counts[index] != dbm.Db.uncounted) app.counts[index] else 0;
        },
        .schema, .dbschema => |what| {
            // o esquema da aba Esquema (coluna, tipo, aceita nulo e a chave, quando ela a mostra) ou o do banco (com a tabela
            // na frente): titulos e Sim/Nao no idioma da tela; vai como o resultado de um SQL
            const sql = (if (what == .schema) sql: {
                const g = app.schema orelse return;
                break :sql query.buildSchemaExport(app.gpa, app.db.table_names[app.selected orelse return], g.columns, g.rows, tr("yes"), tr("no"));
            } else query.buildDbSchemaExport(app.gpa, .{ tr("col_table"), tr("schema_column"), tr("schema_type"), tr("schema_null") }, tr("yes"), tr("no"))) catch "";
            defer app.gpa.free(sql);
            if (sql.len == 0 or sql.len >= r.sql.len) return app.status.set(true, "err_table_name_long", .{});
            @memcpy(r.sql[0..sql.len], sql);
            r.sql[sql.len] = 0;
        },
        .all, .db => r.total_hint = dbm.Db.countedRows(app.counts),
        .global => {
            // as tabelas da busca em todas as tabelas (copia: a UI troca a lista a cada busca; solta em apply)
            const g = app.global orelse return;
            r.hits = app.gpa.dupe(worker.Hit, g.hits) catch return;
            r.search = g.term;
            for (g.hits) |h| r.total_hint += h.rows;
        },
        .marked => {
            // as linhas marcadas da tabela atual: todas as colunas, na ordem da tabela, nome <tabela>_marcadas
            const index = app.selected orelse return;
            r.table = index;
            r.columns = app.col_names;
            r.key = app.data_key;
            r.marks = app.marksOf(index);
            // o pedido guarda a ordem e os filtros da ultima recarga, que pode ser de outra tabela: a coluna 9 dela numa de 3
            // derrubava o programa
            r.sort_col = null;
            r.sort_desc = false;
            r.filters = &.{};
            r.search = @splat(0);
            r.total_hint = r.marks.len;
        },
        .result => {
            r.sql = app.result_sql;
            if (app.result) |g| if (!g.truncated) {
                r.total_hint = g.rows.len;
            };
        },
        .terms => {
            // relatorio da pesquisa mostrada: uma aba por tabela com acerto (item 19 d), ou com marcadas
            const res = if (app.terms_res) |*x| x else return;
            r.terms_res = res;
            r.term_marks = term_marks;
            r.total_hint = if (term_marks) |m| m.total() else res.rows;
        },
    }
    r.export_kind = kind;
    app.start(.export_);
}

// Exportacao para uma pasta (um CSV por tabela ou por aba): o seletor de pasta nativo; se algum dos arquivos ja
// existe nela, uma pergunta so (drawReplace); o Sim volta aqui com a pasta ja escolhida
pub fn pickExportFolder(app: *App, kind: ExportKind, initial: []const u8, buf: *dialog.PathBuf, replace: bool, term_marks: ?*const Marks) ?[]const u8 {
    if (replace) {
        const d = zstr(&app.replace_dir);
        @memcpy(buf[0..d.len], d);
        return buf[0..d.len];
    }
    const dir = dialog.pickFolder(app.io, app.hwnd, dbm.screen.saveBoxTitle(kind), initial, buf) orelse {
        if (dialog.unavailable) app.status.set(true, "err_no_dialog", .{});
        return null;
    };
    var arena: std.heap.ArenaAllocator = .init(app.gpa);
    defer arena.deinit();
    const names = dbm.exporter.csvNames(arena.allocator(), app.folderFiles(arena.allocator(), kind, term_marks) catch return null) catch return null;
    var existing: usize = 0;
    for (names) |n| {
        var pb: [settings.path_max]u8 = undefined;
        const p = dbm.exporter.csvPath(&pb, dir, n) catch continue;
        if (std.Io.Dir.cwd().access(app.io, p, .{})) |_| existing += 1 else |_| {}
    }
    if (existing > 0) {
        copyZ(&app.replace_dir, dir);
        app.ask_replace = .{ .kind = kind, .count = existing, .scope = if (term_marks != null) .marked else .whole };
        return null;
    }
    return dir;
}

// A pasta tem arquivos com os nomes da exportacao: "N arquivos ja existem nesta pasta. Substituir?" com Sim e Nao do
// catalogo e o titulo Exportar; Nao e o padrao (foco visivel), Esc e o X = Nao (padrao dos dialogos, decisoes 12 e 13;
// antes a caixa nativa Sim/Nao no idioma do Windows, sem Esc nem X)
pub fn drawReplace(app: *App) void {
    var tb: [96]u8 = undefined;
    const ask = app.ask_replace;
    if (!beginQuestion(idLabel(&tb, "menu_export", "replace"), ask != null)) {
        app.ask_replace = null;
        return;
    }
    defer dialogs.endModal("replace");
    const q = ask.?;
    var qb: [200]u8 = undefined;
    ig.igPushTextWrapPos(ig.igGetFontSize() * 30);
    textSlice(i18n.fmtCount(&qb, "overwrite_many", q.count, .{q.count}));
    ig.igPopTextWrapPos();
    const answer = dialogs.yesNoButtons();
    if (!answer.yes and !answer.no) return;
    if (answer.yes) {
        app.replace_for = q.kind;
        app.export_scope = q.scope; // a outra pergunta (so as marcadas) ja foi respondida
        app.want_export = q.kind;
    }
    app.ask_replace = null;
    ig.igCloseCurrentPopup();
}

// A caixa de uma pergunta, aberta enquanto `asking`. true: esta na tela (quem chamou a desenha e chama dialogs.endModal);
// false: a pergunta saiu, tambem pelo Esc e pelo X, que a cancelam
fn beginQuestion(title: [:0]const u8, asking: bool) bool {
    if (asking and !ig.igIsPopupOpen_Str(title, 0)) _ = ig.igOpenPopup_Str(title, 0);
    var open = true;
    if (!dialogs.beginModal(title, &open)) return false;
    if (asking and open and !ig.igIsKeyPressed_Bool(ig.ImGuiKey_Escape, false)) return true;
    ig.igCloseCurrentPopup();
    widgets.endDialog();
    return false;
}

// Nomes (sem o .csv) dos arquivos de uma exportacao para pasta
pub fn folderFiles(app: *App, a: std.mem.Allocator, kind: ExportKind, term_marks: ?*const Marks) ![]const []const u8 {
    if (kind == .all_csv) return app.db.table_names;
    if (kind != .terms_csv) return &.{};
    const res = if (app.terms_res) |*x| x else return &.{};
    const items = try dbm.terms.reportItems(a, &app.db, res, term_marks);
    const names = try a.alloc([]const u8, items.len);
    for (names, items) |*n, item| n.* = item.sheet;
    return names;
}

// Exportar (Arquivo > Exportar e o botao Exportar...): a lista fixa do item 28, igual nas 5 versoes; o que nao se
// aplica fica desabilitado. No fim o banco inteiro: uma copia, que nao conta como Arquivo > Salvar (1.5.11)
pub fn exportItems(app: *App) void {
    const has_db = !app.opening() and app.db.isOpen();
    const has_table = has_db and app.selected != null;
    if (formatMenu(tr("export_table"), .table, &all_formats, has_table)) |k| app.want_export = k;
    if (formatMenu(tr("export_marked"), .marked, &all_formats, has_table and app.marksOf(app.selected).len > 0)) |k| app.want_export = k;
    if (formatMenu(tr("export_schema"), .schema, all_formats[0..2], has_table)) |k| app.want_export = k;
    if (formatMenu(tr("export_dbschema"), .dbschema, all_formats[0..2], has_db)) |k| app.want_export = k;
    if (widgets.menuItem(tr("export_all_csv"), null, false, has_db)) app.want_export = .all_csv;
    if (formatMenu(tr("export_result"), .result, &all_formats, has_db and app.result != null)) |k| app.want_export = k;
    const has_global = if (app.global) |g| g.hits.len > 0 else false;
    if (widgets.menuItem(tr("export_global"), null, false, has_db and has_global)) app.want_export = .global_xlsx;
    if (termsReportMenu(has_db and app.hasTermsReport())) |k| app.want_export = k;
    widgets.menuSeparator();
    if (formatMenu(tr("export_whole_db"), .db, all_formats[1..], has_db)) |k| app.want_export = k;
}

// Exportar a tabela com busca ou filtro ativo: "Tabela inteira" / "So as <n> linhas encontradas" / Cancelar
// (Esc e o X cancelam); a resposta segue para o dialogo de salvar
pub fn drawExportScope(app: *App) void {
    var tb: [96]u8 = undefined;
    const kind = app.ask_export;
    if (!beginQuestion(idLabel(&tb, "menu_export", "export_scope"), kind != null and app.selected != null)) {
        app.ask_export = null;
        return;
    }
    defer dialogs.endModal("export_scope");
    var mb: [600]u8 = undefined;
    var fb: [160]u8 = undefined;
    const labels = [_][*:0]const u8{ tr("export_whole"), i18n.fmtCountZ(&fb, "export_found", app.found, .{app.found}), tr("cancel") };
    // "So as N linhas encontradas" tem o numero: a largura dele nos 3 idiomas, como a tela mostra (com o milhar)
    const bw = dbm.screen.exportScopeWidth(app.found, textWidth, px(32));
    const c = choiceBody(i18n.fmtCount(&mb, "export_ask", app.found, .{app.found}), &labels, &.{ "whole", "found", "cancel" }, bw) orelse return;
    if (c < 2) {
        app.export_scope = if (c == 0) .whole else .found;
        app.want_export = kind;
    }
    app.ask_export = null;
    ig.igCloseCurrentPopup();
}

// Pesquisa Avancada com linhas marcadas (Copiar Dados: na tabela da tela; Salvar, Exportar e o relatorio: em qualquer uma):
// "Todas as encontradas" / "So as <n> marcadas" / Cancelar; o que foi pedido continua com a resposta
pub fn drawTermsMarked(app: *App) void {
    var tb: [96]u8 = undefined;
    const ask = app.ask_terms;
    const copies = if (ask) |q| q == .copy else false;
    const n = if (copies) app.term_marks.of(app.termsTable()).len else app.term_marks.total();
    const title = if (copies) idLabel(&tb, "copy", "terms_marked") else idLabel(&tb, "menu_export", "terms_marked");
    if (!beginQuestion(title, ask != null and n > 0 and app.terms_res != null)) {
        app.ask_terms = null;
        return;
    }
    defer dialogs.endModal(if (copies) "terms_copy" else "terms_export");
    var qb: [200]u8 = undefined;
    var mb: [160]u8 = undefined;
    const text = if (copies) i18n.fmtCount(&qb, "terms_ask_copy", n, .{n}) else i18n.fmtCount(&qb, "terms_ask_export", n, .{n});
    const labels = [_][*:0]const u8{ tr("terms_all_found"), i18n.fmtCountZ(&mb, "terms_marked_rows", n, .{n}), tr("cancel") };
    const c = choiceBody(text, &labels, &.{ "all_found", "marked", "cancel" }, dbm.screen.markedScopeWidth(n, textWidth, px(32))) orelse return;
    if (c < 2) {
        const scope: ExportScope = if (c == 0) .whole else .marked;
        switch (ask.?) {
            .copy => {
                app.copy_scope = scope;
                app.want_terms_copy = true;
            },
            .report => |kind| {
                app.export_scope = scope;
                app.want_export = kind;
            },
        }
    }
    app.ask_terms = null;
    ig.igCloseCurrentPopup();
}

// O texto e os botoes de uma pergunta com escolhas (a da tabela inteira, a das marcadas e a dos inteiros do SQLite), todos na
// largura `bw`, o primeiro o padrao; devolve o clicado. `names`: os botoes na geometria do --capture
fn choiceBody(text: []const u8, labels: []const [*:0]const u8, names: []const []const u8, bw: f32) ?usize {
    // a caixa nunca passa da janela (16 px de folga de cada lado): o texto quebra antes e a linha de botoes que nao
    // cabe desce, alinhada a direita (a janela de 720 px)
    const sp = ig.igGetStyle().*.ItemSpacing.x;
    const max_w = ig.igGetMainViewport().*.Size.x - 2 * px(16) - 2 * px(20); // a margem do dialogo (beginDialog)
    ig.igPushTextWrapPos(ig.igGetCursorPosX() + @min(ig.igGetFontSize() * 30, max_w));
    textSlice(text);
    ig.igPopTextWrapPos();
    widgets.buttonGap(); // 14 px ate os botoes, como Go e Rust
    const per_line = dbm.screen.buttonsPerLine(labels.len, bw, sp, max_w);
    var clicked: ?usize = null;
    for (labels, names, 0..) |label, name, i| {
        if (i % per_line == 0) {
            const n: f32 = @floatFromInt(@min(per_line, labels.len - i));
            ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - (n * bw + (n - 1) * sp)));
        } else ig.igSameLine(0, -1);
        if (widgets.sizedButton(label, bw, false)) clicked = i;
        if (capture_on) geo.geoButton(name);
        if (i == 0) focusOnAppear(); // o padrao, com o foco visivel
    }
    return clicked;
}

// Salvar ou o relatorio em SQLite achou inteiros que nao cabem em 64 bits (dono 28/12) e nada foi gravado: "Gravar o
// maior valor" (o padrao) / "Gravar como texto" recomecam a gravacao (update); Cancelar, Esc e o X a cancelam
pub fn drawWide(app: *App) void {
    var tb: [96]u8 = undefined;
    const title = idLabel(&tb, "wide_title", "wide");
    // a pergunta de sair com a exportacao rodando passa na frente (Voltar traz esta de volta), como a janela de progresso
    const ask = if (app.exit_ask != null) null else if (app.ask_wide) |*w| w else null;
    if (ask != null and !ig.igIsPopupOpen_Str(title, 0)) _ = ig.igOpenPopup_Str(title, 0);
    var open = true;
    if (!widgets.beginDialog(title, &open, ig.ImGuiWindowFlags_AlwaysAutoResize)) return;
    defer widgets.endDialog();
    if (capture_on) geo.geoBegin();
    defer if (capture_on) geo.geoEnd("wide");
    const w = ask orelse return ig.igCloseCurrentPopup();
    var mb: [4096]u8 = undefined;
    const labels = [_][*:0]const u8{ tr("wide_limit"), tr("wide_text"), tr("cancel") };
    const bw = widgets.dialogButtonWidth(&.{ "wide_limit", "wide_text", "cancel" });
    const clicked = choiceBody(dbm.screen.wideText(&mb, w), &labels, &.{ "limit", "text", "cancel" }, bw);
    const canceled = !open or ig.igIsKeyPressed_Bool(ig.ImGuiKey_Escape, false);
    const c = if (canceled) 2 else clicked orelse return;
    if (c < 2) {
        app.want_wide = if (c == 0) .limit else .text;
    } else {
        app.saving = false;
        app.exit_save = false; // nao salvou: o programa fica aberto
        app.fail(&app.status, error.Canceled); // o aviso de toda exportacao cancelada
    }
    app.ask_wide = null;
    ig.igCloseCurrentPopup();
}

pub const all_formats = [_]ExportKind.Format{ .csv, .xlsx, .sqlite, .duckdb };

// Submenu de uma exportacao com os `formats` dela, na ordem; a escolhida (lista Exportar e menu da celula da aba Dados)
pub fn formatMenu(label: [:0]const u8, what: ExportKind.What, formats: []const ExportKind.Format, enabled: bool) ?ExportKind {
    if (!widgets.beginMenu(label, enabled)) return null;
    defer widgets.endMenu();
    var pick: ?ExportKind = null;
    for (formats) |f| if (widgets.menuItem(switch (f) {
        .csv => tr("fmt_csv"),
        .xlsx => tr("fmt_xlsx"),
        .sqlite => tr("fmt_sqlite"),
        .duckdb => tr("fmt_duckdb"),
    }, null, false, true)) {
        pick = .of(what, f);
    };
    return pick;
}

// Relatorio da pesquisa de termos > Excel / CSV / SQLite / DuckDB (menu Exportar e menu da grade de Termos)
pub fn termsReportMenu(enabled: bool) ?ExportKind {
    if (!widgets.beginMenu(tr("export_terms"), enabled)) return null;
    defer widgets.endMenu();
    return termsReportFormats();
}

// Os 4 formatos do relatorio da Pesquisa Avançada: menu Exportar, menu da grade e Salvar/Exportar... da aba (item 21)
pub fn termsReportFormats() ?ExportKind {
    var pick: ?ExportKind = null;
    if (widgets.menuItem(tr("fmt_xlsx"), null, false, true)) pick = .terms_xlsx;
    if (widgets.menuItem(tr("fmt_csv"), null, false, true)) pick = .terms_csv;
    if (widgets.menuItem(tr("fmt_sqlite"), null, false, true)) pick = .terms_sqlite;
    if (widgets.menuItem(tr("fmt_duckdb"), null, false, true)) pick = .terms_duckdb;
    return pick;
}
