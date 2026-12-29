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
const App = @import("app.zig").App;
const widgets = @import("widgets.zig");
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
    const dkind: dialog.Kind = switch (kind) {
        .db_duckdb, .terms_duckdb => .save_duckdb,
        .db_sqlite, .terms_sqlite => .save_sqlite,
        .db_xlsx, .table_xlsx, .result_xlsx, .marked_xlsx, .terms_xlsx, .schema_xlsx, .dbschema_xlsx, .global_xlsx => .save_xlsx,
        .table_csv, .result_csv, .marked_csv, .terms_csv, .schema_csv, .dbschema_csv, .all_csv => .save_csv,
    };
    var path_buf: dialog.PathBuf = undefined;
    // um CSV por tabela ou por aba: o seletor de pasta nativo
    // o relatorio da Pesquisa Avancada com o titulo dele na caixa, como Python, Go e Tauri (revisao 1.4.1)
    const box_title = dbm.screen.saveBoxTitle(kind);
    const picked = if (kind.toFolder()) app.pickExportFolder(kind, dir, &path_buf, replace) else dialog.pick(app.io, dkind, app.hwnd, box_title, initial, &path_buf);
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
    if (kind == .table_csv or kind == .table_xlsx) {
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
        r.total_hint = if (!whole or index >= app.counts.len) app.total else if (app.counts[index] != dbm.Db.uncounted) app.counts[index] else 0;
    } else if (kind == .schema_csv or kind == .schema_xlsx or kind == .dbschema_csv or kind == .dbschema_xlsx) {
        // o esquema da aba Esquema (coluna, tipo, aceita nulo) ou o do banco (com a tabela na frente): titulos e
        // Sim/Nao no idioma da tela; vai como o resultado de um SQL
        const one = kind == .schema_csv or kind == .schema_xlsx;
        const sql = (if (one)
            query.buildSchemaExport(app.gpa, app.db.table_names[app.selected orelse return], .{ tr("schema_column"), tr("schema_type"), tr("schema_null") }, tr("yes"), tr("no"))
        else
            query.buildDbSchemaExport(app.gpa, .{ tr("col_table"), tr("schema_column"), tr("schema_type"), tr("schema_null") }, tr("yes"), tr("no"))) catch "";
        defer app.gpa.free(sql);
        if (sql.len == 0 or sql.len >= r.sql.len) return app.status.set(true, "err_table_name_long", .{});
        @memcpy(r.sql[0..sql.len], sql);
        r.sql[sql.len] = 0;
    } else if (kind == .all_csv) {
        r.total_hint = dbm.Db.countedRows(app.counts);
    } else if (kind == .global_xlsx) {
        // as tabelas da busca em todas as tabelas (copia: a UI troca a lista a cada busca; solta em apply)
        const g = app.global orelse return;
        r.hits = app.gpa.dupe(worker.Hit, g.hits) catch return;
        r.search = g.term;
        for (g.hits) |h| r.total_hint += h.rows;
    } else if (kind == .marked_csv or kind == .marked_xlsx) {
        // as linhas marcadas da tabela atual: todas as colunas, na ordem da tabela, nome <tabela>_marcadas
        const index = app.selected orelse return;
        r.table = index;
        r.columns = app.col_names;
        r.key = app.data_key;
        r.marks = app.marksOf(index);
        r.total_hint = r.marks.len;
    } else if (kind == .result_csv or kind == .result_xlsx) {
        r.sql = app.result_sql;
        if (app.result) |g| if (!g.truncated) {
            r.total_hint = g.rows.len;
        };
    } else if (kind == .db_xlsx) {
        r.total_hint = dbm.Db.countedRows(app.counts);
    } else if (kind == .terms_xlsx or kind == .terms_csv or kind == .terms_sqlite or kind == .terms_duckdb) {
        // relatorio da pesquisa mostrada: uma aba por tabela com acerto (item 19 d)
        const res = if (app.terms_res) |*x| x else return;
        r.terms_res = res;
        r.total_hint = res.rows;
    }
    r.export_kind = kind;
    app.start(.export_);
}

// Exportacao para uma pasta (um CSV por tabela ou por aba): o seletor de pasta nativo; se algum dos arquivos ja
// existe nela, uma pergunta so (drawReplace); o Sim volta aqui com a pasta ja escolhida
pub fn pickExportFolder(app: *App, kind: ExportKind, initial: []const u8, buf: *dialog.PathBuf, replace: bool) ?[]const u8 {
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
    const names = dbm.exporter.csvNames(arena.allocator(), app.folderFiles(arena.allocator(), kind) catch return null) catch return null;
    var existing: usize = 0;
    for (names) |n| {
        var pb: [settings.path_max]u8 = undefined;
        const p = dbm.exporter.csvPath(&pb, dir, n) catch continue;
        if (std.Io.Dir.cwd().access(app.io, p, .{})) |_| existing += 1 else |_| {}
    }
    if (existing > 0) {
        copyZ(&app.replace_dir, dir);
        app.ask_replace = .{ .kind = kind, .count = existing };
        return null;
    }
    return dir;
}

// A pasta tem arquivos com os nomes da exportacao: "N arquivos ja existem nesta pasta. Substituir?" com Sim e Nao do
// catalogo e o titulo Exportar; Nao e o padrao (foco visivel), Esc e o X = Nao (padrao dos dialogos, decisoes 12 e 13;
// antes a caixa nativa Sim/Nao no idioma do Windows, sem Esc nem X)
pub fn drawReplace(app: *App) void {
    var tb: [96]u8 = undefined;
    const title = idLabel(&tb, "menu_export", "replace");
    const ask = app.ask_replace;
    if (ask != null and !ig.igIsPopupOpen_Str(title, 0)) _ = ig.igOpenPopup_Str(title, 0);
    var open = true;
    if (!widgets.beginDialog(title, &open, ig.ImGuiWindowFlags_AlwaysAutoResize)) {
        if (!open) app.ask_replace = null;
        return;
    }
    defer widgets.endDialog();
    if (capture_on) geo.geoBegin();
    defer if (capture_on) geo.geoEnd("replace");
    const q = ask orelse return ig.igCloseCurrentPopup();
    if (!open or ig.igIsKeyPressed_Bool(ig.ImGuiKey_Escape, false)) {
        app.ask_replace = null;
        return ig.igCloseCurrentPopup();
    }
    var qb: [200]u8 = undefined;
    ig.igPushTextWrapPos(ig.igGetFontSize() * 30);
    textSlice(i18n.fmtCount(&qb, "overwrite_many", q.count, .{q.count}));
    ig.igPopTextWrapPos();
    const answer = @import("dialogs.zig").yesNoButtons();
    if (!answer.yes and !answer.no) return;
    if (answer.yes) {
        app.replace_for = q.kind;
        app.want_export = q.kind;
    }
    app.ask_replace = null;
    ig.igCloseCurrentPopup();
}

// Nomes (sem o .csv) dos arquivos de uma exportacao para pasta
pub fn folderFiles(app: *App, a: std.mem.Allocator, kind: ExportKind) ![]const []const u8 {
    if (kind == .all_csv) return app.db.table_names;
    if (kind != .terms_csv) return &.{};
    const res = if (app.terms_res) |*x| x else return &.{};
    const items = try dbm.terms.reportItems(a, app.db.table_names, res);
    const names = try a.alloc([]const u8, items.len);
    for (names, items) |*n, item| n.* = item.sheet;
    return names;
}

// Exportar (Arquivo > Exportar e o botao Exportar...): a lista fixa do item 28, igual nas 4 versoes; o que nao se
// aplica fica desabilitado. O banco inteiro e Arquivo > Salvar.
pub fn exportItems(app: *App) void {
    const has_db = !app.opening() and app.db.isOpen();
    const has_table = has_db and app.selected != null;
    if (formatMenu(tr("export_table"), has_table)) |csv| app.want_export = if (csv) .table_csv else .table_xlsx;
    if (formatMenu(tr("export_marked"), has_table and app.marksOf(app.selected).len > 0)) |csv| app.want_export = if (csv) .marked_csv else .marked_xlsx;
    if (formatMenu(tr("export_schema"), has_table)) |csv| app.want_export = if (csv) .schema_csv else .schema_xlsx;
    if (formatMenu(tr("export_dbschema"), has_db)) |csv| app.want_export = if (csv) .dbschema_csv else .dbschema_xlsx;
    if (widgets.menuItem(tr("export_all_csv"), null, false, has_db)) app.want_export = .all_csv;
    if (formatMenu(tr("export_result"), has_db and app.result != null)) |csv| app.want_export = if (csv) .result_csv else .result_xlsx;
    const has_global = if (app.global) |g| g.hits.len > 0 else false;
    if (widgets.menuItem(tr("export_global"), null, false, has_db and has_global)) app.want_export = .global_xlsx;
    if (termsReportMenu(has_db and app.hasTermsReport())) |k| app.want_export = k;
}

// Exportar a tabela com busca ou filtro ativo: "Tabela inteira" / "So as <n> linhas encontradas" / Cancelar
// (Esc e o X cancelam); a resposta segue para o dialogo de salvar
pub fn drawExportScope(app: *App) void {
    var tb: [96]u8 = undefined;
    const title = idLabel(&tb, "menu_export", "export_scope");
    const kind = app.ask_export;
    if (kind != null and !ig.igIsPopupOpen_Str(title, 0)) _ = ig.igOpenPopup_Str(title, 0);
    var open = true;
    if (!widgets.beginDialog(title, &open, ig.ImGuiWindowFlags_AlwaysAutoResize)) {
        if (!open) app.ask_export = null;
        return;
    }
    defer widgets.endDialog();
    if (capture_on) geo.geoBegin();
    defer if (capture_on) geo.geoEnd("export_scope");
    if (kind == null) return ig.igCloseCurrentPopup();
    if (!open or ig.igIsKeyPressed_Bool(ig.ImGuiKey_Escape, false)) {
        app.ask_export = null;
        return ig.igCloseCurrentPopup();
    }
    if (app.selected == null) {
        app.ask_export = null;
        return ig.igCloseCurrentPopup();
    }
    var mb: [600]u8 = undefined;
    var fb: [160]u8 = undefined;
    const labels = [_][*:0]const u8{ tr("export_whole"), i18n.fmtCountZ(&fb, "export_found", app.total, .{app.total}), tr("cancel") };
    // "So as N linhas encontradas" tem o numero: a largura dele nos 3 idiomas, como a tela mostra (com o milhar)
    const bw = dbm.screen.exportScopeWidth(app.total, textWidth, px(32));
    const c = choiceBody(i18n.fmtCount(&mb, "export_ask", app.total, .{app.total}), &labels, &.{ "whole", "found", "cancel" }, bw) orelse return;
    if (c < 2) {
        app.export_scope = if (c == 0) .whole else .found;
        app.want_export = kind;
    }
    app.ask_export = null;
    ig.igCloseCurrentPopup();
}

// O texto e os botoes de uma pergunta com escolhas (a da tabela inteira e a dos inteiros do SQLite), todos na largura
// `bw`, o primeiro o padrao; devolve o clicado. `names`: os botoes na geometria do --capture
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
// maior valor" (o padrao) / "Gravar como texto" recomecam a gravacao (update); Cancelar, Esc e o X a cancelam, como erro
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
        app.status.set(true, "export_canceled", .{std.fs.path.basename(app.slot.req.destPath())});
    }
    app.ask_wide = null;
    ig.igCloseCurrentPopup();
}

// Submenu "CSV... / Excel (.xlsx)..." da lista Exportar: true = CSV, false = Excel, null = nada escolhido
fn formatMenu(label: [:0]const u8, enabled: bool) ?bool {
    if (!widgets.beginMenu(label, enabled)) return null;
    defer widgets.endMenu();
    if (widgets.menuItem(tr("fmt_csv"), null, false, true)) return true;
    if (widgets.menuItem(tr("fmt_xlsx"), null, false, true)) return false;
    return null;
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
