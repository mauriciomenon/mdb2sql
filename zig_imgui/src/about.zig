// Dados da janela Sobre e titulo da janela. Versao de build.zig.zon (unica fonte); commit completo e data do build
// vem do scripts\build_w11.ps1 pelas build options (fora dele: "dev").
// !T: About data and window title; the version comes from build.zig.zon, build number and date from the build script

const std = @import("std");
const builtin = @import("builtin");
const options = @import("build_options");
const i18n = @import("i18n.zig");

pub const version: []const u8 = options.version;
pub const zig_version = builtin.zig_version_string;

pub const name = "mdb2sql";
// Titulo curto da janela e das caixas de mensagem; os detalhes ficam no Sobre
pub const window_title = name ++ " " ++ version ++ " - Zig";
// Titulo com o arquivo aberto (o do Python): "<arquivo> - mdb2sql 1.5.5 - Zig"; sem arquivo, window_title
pub fn windowTitleFor(buf: []u8, file_name: []const u8) [:0]const u8 {
    if (file_name.len == 0) return window_title;
    return std.fmt.bufPrintSentinel(buf, "{s} - " ++ window_title, .{file_name}, 0) catch window_title;
}

pub const author = "Mauricio Menon";
pub const mdbtools_version = options.mdbtools_version;

pub const Link = struct { label: [:0]const u8, url: [:0]const u8 };
pub const links = [_]Link{
    .{ .label = "GitHub", .url = "https://github.com/mauriciomenon/mdb2sql" },
    .{ .label = "GitLab", .url = "https://gitlab.com/mauricio.menon/mdb2sql" },
};

// So os links do Sobre podem ser abertos no navegador: devolve a URL fixa (nunca o texto recebido) ou null
pub fn allowedLink(url: []const u8) ?[:0]const u8 {
    for (links) |l| if (std.mem.eql(u8, l.url, url)) return l.url;
    return null;
}

pub const sqlite_version = options.sqlite_version;

// Sobre igual nas 4 (item 18 b), uma linha cada: "MDB2SQL (Zig)", versao, runtime, ferramentas, ODBC, autor,
// licenca, links. "Versão 1.5.5 - commit <40 digitos>" (dono 16/12: a data e a hora ficam so na 1a linha, ao lado do
// nome); fora do build oficial: "Versão 1.5.5 - dev"
pub const title_line = titleFor(options.build_time);

// 1.5.4 (dono 15/12): a hora do build ao lado do nome, para saber qual exe abriu ("MDB2SQL (Zig) - 2026-12-15T14:33");
// fora do build oficial, so o nome
pub fn titleFor(comptime built: []const u8) []const u8 {
    return if (built.len == 0) "MDB2SQL (Zig)" else "MDB2SQL (Zig) - " ++ built;
}

test "About: the build time beside the name, only in the official build" {
    try std.testing.expectEqualStrings("MDB2SQL (Zig) - 2026-12-15T14:33", titleFor("2026-12-15T14:33"));
    try std.testing.expectEqualStrings("MDB2SQL (Zig)", titleFor(""));
}

pub fn versionText(buf: []u8, commit: []const u8) []const u8 {
    if (commit.len == 0) return i18n.fmt(buf, "about_version_dev", .{version});
    return i18n.fmt(buf, "about_version", .{ version, commit });
}

// "Zig 0.17.1, Dear ImGui 1.93.0, GLFW 3.4.0, OpenGL 3.3": Dear ImGui e GLFW lidos pela UI em execucao
pub fn runtimeText(buf: []u8, imgui: []const u8, glfw: [3]c_int) []const u8 {
    return std.fmt.bufPrint(buf, "Zig {s}, Dear ImGui {s}, GLFW {d}.{d}.{d}, OpenGL 3.3", .{ zig_version, imgui, glfw[0], glfw[1], glfw[2] }) catch "Zig";
}

// "Ferramentas: SQLite 3.38.1, DuckDB 2.0.0, mdbtools 1.0.1" (a do DuckDB lida da biblioteca)
pub fn toolsText(buf: []u8, duckdb: []const u8) []const u8 {
    return i18n.fmt(buf, "about_tools", .{ sqlite_version, std.mem.trimStart(u8, duckdb, "v"), mdbtools_version });
}

// !T: The About lines (item 18 b), the same in the 4 versions and in this order, technical text only: name, version
// with the full commit (or dev), runtime, tools, ODBC (on every system, as the other 3), author, license. The GitHub /
// GitLab links come after, on their own line. `imgui`, `glfw`: read from the running UI; `duckdb`: from the library.
pub fn linesFor(bufs: *[4][200]u8, build_commit: []const u8, imgui: []const u8, glfw: [3]c_int, duckdb: []const u8) [7][]const u8 {
    return .{
        title_line,
        versionText(&bufs[0], build_commit),
        runtimeText(&bufs[1], imgui, glfw),
        toolsText(&bufs[2], duckdb),
        i18n.tr("about_odbc"),
        i18n.fmt(&bufs[3], "about_author_line", .{author}),
        i18n.tr("about_license_line"),
    };
}

// As linhas deste exe: o commit do build oficial (build options; fora dele, "dev")
pub fn linesNow(bufs: *[4][200]u8, imgui: []const u8, glfw: [3]c_int, duckdb: []const u8) [7][]const u8 {
    return linesFor(bufs, options.commit, imgui, glfw, duckdb);
}

// !T: The app icon in the About, as Python (AboutDialog): 72 x 72 px at the left, top aligned, 16 px to the text, at
// the screen scale; without the icon (Linux: the exe embeds none) the text stays at the margin as before
pub const Icon = struct { size: f32, gap: f32 };
pub fn icon(has_icon: bool, scale: f32) Icon {
    if (!has_icon) return .{ .size = 0, .gap = 0 };
    return .{ .size = 72 * scale, .gap = 16 * scale };
}

test "About: the app icon as Python, 72 px at the left and 16 px to the text at the screen scale; none on Linux" {
    try std.testing.expectEqual(Icon{ .size = 72, .gap = 16 }, icon(true, 1));
    try std.testing.expectEqual(Icon{ .size = 108, .gap = 24 }, icon(true, 1.5));
    try std.testing.expectEqual(Icon{ .size = 144, .gap = 32 }, icon(true, 2));
    try std.testing.expectEqual(Icon{ .size = 0, .gap = 0 }, icon(false, 1.5));
}

test "window title is short and carries the zon version" {
    _ = try std.SemanticVersion.parse(version);
    try std.testing.expectEqualStrings("mdb2sql 1.5.11 - Zig", window_title); // muda junto com build.zig.zon
    // com arquivo aberto o nome vem antes; sem arquivo, so o titulo
    var b: [128]u8 = undefined;
    try std.testing.expectEqualStrings("mdb2sql_test.mdb - mdb2sql 1.5.11 - Zig", windowTitleFor(&b, "mdb2sql_test.mdb"));
    try std.testing.expectEqualStrings("mdb2sql 1.5.11 - Zig", windowTitleFor(&b, ""));
    var tiny: [8]u8 = undefined;
    try std.testing.expectEqualStrings("mdb2sql 1.5.11 - Zig", windowTitleFor(&tiny, "um nome longo demais.accdb"));
}

test "only the two About links may be opened" {
    try std.testing.expectEqualStrings("https://github.com/mauriciomenon/mdb2sql", allowedLink("https://github.com/mauriciomenon/mdb2sql").?);
    try std.testing.expectEqualStrings("https://gitlab.com/mauricio.menon/mdb2sql", allowedLink("https://gitlab.com/mauricio.menon/mdb2sql").?);
    try std.testing.expectEqual(2, links.len);
    for ([_][]const u8{
        "",                                               "https://github.com/mauriciomenon/mdb2sql/",
        "https://github.com/mauriciomenon/mdb2sql?x=1",   "http://github.com/mauriciomenon/mdb2sql",
        "HTTPS://GITHUB.COM/mauriciomenon/mdb2sql",       "https://github.com/mauriciomenon/mdb2sql\x00calc.exe",
        "https://gitlab.com/mauricio.menon/mdb2sql.evil", "file:///C:/Windows/System32/calc.exe",
        "C:\\Windows\\System32\\calc.exe",                "https://example.com",
    }) |bad| try std.testing.expect(allowedLink(bad) == null);
}

test "item 18 b: About lines: version with the full commit (or dev), runtime, tools with versions, ODBC, author, GPLv2" {
    defer i18n.lang = .en;
    i18n.lang = .pt_br;
    var bb: [160]u8 = undefined;
    try std.testing.expectEqualStrings("Versão " ++ version ++ " - dev", versionText(&bb, ""));
    const c40 = "5faa7b68d93a7e8eef8215a694be2857e4b720c3"; // 40 digitos
    try std.testing.expectEqualStrings("Versão " ++ version ++ " - commit " ++ c40, versionText(&bb, c40)); // sem a data: ela fica na 1a linha (dono 16/12)
    try std.testing.expectEqualStrings("Ferramentas: SQLite " ++ sqlite_version ++ ", DuckDB 2.0.0, mdbtools " ++ mdbtools_version, toolsText(&bb, "v2.0.0"));
    try std.testing.expectEqualStrings("Suporte ao driver ODBC, caso instalado.", i18n.tr("about_odbc"));
    try std.testing.expectEqualStrings("Licença: GPLv2", i18n.tr("about_license_line"));
    i18n.lang = .en;
    try std.testing.expectEqualStrings("Tools: SQLite " ++ sqlite_version ++ ", DuckDB 2.0.0, mdbtools " ++ mdbtools_version, toolsText(&bb, "2.0.0"));
    try std.testing.expectEqualStrings("ODBC driver support, if installed.", i18n.tr("about_odbc"));
    try std.testing.expectEqualStrings("License: GPLv2", i18n.tr("about_license_line"));
    i18n.lang = .es;
    try std.testing.expectEqualStrings("Herramientas: SQLite " ++ sqlite_version ++ ", DuckDB 2.0.0, mdbtools " ++ mdbtools_version, toolsText(&bb, "2.0.0"));
    try std.testing.expectEqualStrings("Soporte del controlador ODBC, si está instalado.", i18n.tr("about_odbc"));
    var want: [96]u8 = undefined;
    try std.testing.expectEqualStrings(try std.fmt.bufPrint(&want, "Zig {s}, Dear ImGui 1.93.0, GLFW 3.4.0, OpenGL 3.3", .{zig_version}), runtimeText(&bb, "1.93.0", .{ 3, 4, 0 }));
    // a versao do SQLite e a gravada no sqlite_scanner que vai junto (o teste roda na pasta com a extensao)
    const ext = try std.Io.Dir.cwd().readFileAlloc(std.testing.io, "sqlite_scanner.duckdb_extension", std.testing.allocator, .unlimited);
    defer std.testing.allocator.free(ext);
    try std.testing.expect(std.mem.indexOf(u8, ext, "\x00" ++ sqlite_version ++ "\x00") != null);
}

test "item 18 b: the About shows these 7 lines in this order in the 3 languages, nothing else; ODBC on every system" {
    defer i18n.lang = .en;
    var bufs: [4][200]u8 = undefined;
    const c40 = "40be0d326ee2987ca673a65e0117331dcbe19fec";
    const runtime = "Zig " ++ zig_version ++ ", Dear ImGui 1.93.0, GLFW 3.4.0, OpenGL 3.3";
    const tools = "SQLite " ++ sqlite_version ++ ", DuckDB 2.0.0, mdbtools " ++ mdbtools_version;
    // a 1a linha comeca pelo nome; a hora do build depois dele e testada acima (titleFor): zig build test
    // -Dbuild_time=... tambem passa (revisao 15/12; a 1a linha comparada com ela mesma nao provava nada, revisao 16/12)
    const cases = [_]struct { lang: i18n.Lang, want: [7][]const u8 }{
        .{ .lang = .en, .want = .{ "MDB2SQL (Zig)", "Version " ++ version ++ " - commit " ++ c40, runtime, "Tools: " ++ tools, "ODBC driver support, if installed.", "Author: Mauricio Menon", "License: GPLv2" } },
        .{ .lang = .pt_br, .want = .{ "MDB2SQL (Zig)", "Versão " ++ version ++ " - commit " ++ c40, runtime, "Ferramentas: " ++ tools, "Suporte ao driver ODBC, caso instalado.", "Autor: Mauricio Menon", "Licença: GPLv2" } },
        .{ .lang = .es, .want = .{ "MDB2SQL (Zig)", "Versión " ++ version ++ " - commit " ++ c40, runtime, "Herramientas: " ++ tools, "Soporte del controlador ODBC, si está instalado.", "Autor: Mauricio Menon", "Licencia: GPLv2" } },
    };
    for (cases) |c| {
        i18n.lang = c.lang;
        const got = linesFor(&bufs, c40, "1.93.0", .{ 3, 4, 0 }, "v2.0.0");
        for (c.want, got, 0..) |w, g, i| if (i == 0) try std.testing.expect(std.mem.startsWith(u8, g, w)) else try std.testing.expectEqualStrings(w, g);
    }
    // fora do build oficial: "dev" no lugar do commit
    i18n.lang = .pt_br;
    try std.testing.expectEqualStrings("Versão " ++ version ++ " - dev", linesFor(&bufs, "", "1.93.0", .{ 3, 4, 0 }, "2.0.0")[1]);
    // os links por ultimo, numa linha propria: GitHub e GitLab
    try std.testing.expectEqualStrings("GitHub", links[0].label);
    try std.testing.expectEqualStrings("GitLab", links[1].label);
}

// A interface: main.zig e os arquivos de src/gui/ (divisao da 1.4.1 f), lidos como um texto so
const ui_src = @embedFile("main.zig") ++ @embedFile("gui/style.zig") ++ @embedFile("gui/widgets.zig") ++ @embedFile("gui/status.zig") ++ @embedFile("gui/grid.zig") ++ @embedFile("gui/menu.zig") ++ @embedFile("gui/dialogs.zig") ++ @embedFile("gui/exporting.zig") ++ @embedFile("gui/sidebar.zig") ++ @embedFile("gui/data_tab.zig") ++ @embedFile("gui/terms_tab.zig") ++ @embedFile("gui/jobs.zig") ++ @embedFile("gui/actions.zig") ++ @embedFile("gui/state.zig") ++ @embedFile("gui/capture_steps.zig") ++ @embedFile("gui/capture_frames.zig") ++ @embedFile("gui/capture_dialogs.zig") ++ @embedFile("gui/app.zig");

// ---- Estatica (le a interface de proposito). So o que nao roda sem a janela: a ordem em que menus e areas sao
// declarados (o Dear ImGui desenha nessa ordem), o estilo (paleta, padding, px do mockup v8) e textos ou chamadas que
// nao podem existir. O comportamento (o que um estado habilita, o que um clique ou uma tecla faz, o que abre ao
// iniciar) e testado executando src/screen.zig, que main.zig chama; o ultimo teste daqui so confere essas chamadas.

test "UI texts: one Export button, no copyright line, no lecturing hints" {
    const ui = ui_src;
    // o Exportar... da barra de cima e o da Pesquisa Avancada (o relatorio dela, secao 22)
    try std.testing.expectEqual(2, std.mem.count(u8, ui, "sizedButton(tr(\"export_button\"), bw, false)"));
    try std.testing.expectEqual(1, std.mem.count(u8, ui, "button(tr(\"columns_button\"))"));
    // o botao e o menu Arquivo > Exportar usam a mesma lista exportItems; o banco inteiro saiu dela (Arquivo > Salvar)
    try std.testing.expectEqual(2, std.mem.count(u8, ui, "app.exportItems()"));
    try std.testing.expect(std.mem.indexOf(u8, ui, "export_db_") == null);
    for ([_][]const u8{ "Copyright", "(C) 20", "read-only\")", "not available\")", "any order, ignores", "Remember", "Please ", "Make sure" }) |bad| {
        try std.testing.expect(std.mem.indexOf(u8, ui, bad) == null);
    }
}

// Itens de menu (chaves do catalogo) na ordem em que aparecem em main.zig a partir de `start`
fn expectOrder(comptime start: []const u8, keys: []const []const u8) !void {
    const ui = ui_src;
    const from = std.mem.indexOf(u8, ui, start) orelse return error.MenuNotFound;
    var last: usize = from;
    for (keys) |k| {
        const at = std.mem.indexOfPos(u8, ui, last, k) orelse {
            std.debug.print("{s} not after {s}\n", .{ k, start });
            return error.WrongOrder;
        };
        last = at;
    }
}

test "cell menu as in Go: value filters, then copy value, row and row with header; no copy option" {
    try expectOrder("igBeginPopup(\"##copy\"", &.{ "tr(\"filter_by_value\")", "tr(\"clear_filters\")", "tr(\"copy_value\")", "tr(\"copy_row\")", "tr(\"copy_row_header\")" });
    // a caixa "Copiar linha com o cabecalho" e a opcao dela em Configuracoes sairam
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "copy_header") == null);
    // tecla Menu ou Shift+F10 na celula ou no titulo com o foco abre o menu dele (4b), como nas outras 3
    try expectOrder("pub fn menuKey()", &.{ "ig.ImGuiKey_Menu", "ig.ImGuiMod_Shift | ig.ImGuiKey_F10" });
    try expectOrder("pub fn columnHeader(", &.{"const menu = (hovered and ig.igIsMouseReleased_Nil(1)) or (ig.igIsItemFocused() and menuKey());"});
    try expectOrder("pub fn drawGrid(", &.{ "if (head.menu) {", "const menu_key = widgets.menuKey();", "} else if (menu_key and ig.igIsItemFocused()) {", "sel.popup = true;" });
}

test "header menu as in Rust: fit, fit all, hide, Columns, show all, then the column list" {
    try expectOrder("igBeginPopup(\"##header\"", &.{ "tr(\"fit_column\")", "tr(\"fit_all_columns\")", "tr(\"hide_column\")", "tr(\"columns_button\")", "tr(\"show_all_columns\")", "for (g.columns[0..n_cols]" });
    // marcar uma coluna fecha o menu, como nas outras 3 (item 6; ficava aberto)
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "ImGuiItemFlags_AutoClosePopups") == null);
}

test "All tables result: the count line and the list \"table (n)\" (Python and Rust), not a 2-column table" {
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "igBeginTable(\"##global\"") == null);
    try expectOrder("fn drawGlobal(", &.{ "\"global_found\"", "\"{s} ({d})\"" });
}

// 1.5.1: no escopo Todas as tabelas (o padrao) a aba Dados ficava vazia ao abrir um arquivo; como no Go, no Tauri e no
// Python, a lista de Todas as tabelas so toma o lugar da grade com um termo na busca
test "Data tab: the grid in All tables scope until a term is searched, as the other three" {
    try expectOrder("pub fn drawData(", &.{ "const global = app.listsAll();", "const tail_w = if (!global)", "if (global) return app.drawGlobal();", "drawGrid(\"##data\"" });
    // revisao 15/12: Exibir > Colunas com a lista na tela abre o dialogo na hora, como P, G e R (abria sozinho depois)
    try expectOrder("pub fn drawData(", &.{ "if (global) if (app.data) |*g| grid.columnsDialog(", "if (global) return app.drawGlobal();" });
}

// auditoria 1.5.1: o F5 voltava a 1a tabela sem pesquisa; como no Python, o mesmo arquivo de novo mantem a tabela, a
// pesquisa, o escopo, os filtros de valor e as colunas ocultas (outro arquivo comeca limpo)
test "F5 keeps the open table, its search, value filters, hidden columns and the scope, as Python" {
    // 1.5.4 (dono 15/12): o F5 e o mesmo arquivo aberto de novo passam por reopenLoaded (actions.zig)
    try expectOrder("fn reopenLoaded(app: *App) bool {", &.{ "app.keepView();", "app.setPath(zstr(&app.loaded_path));", "return true;" });
    // revisao 15/12 (A30): abre sem fechar antes; revisao 16/12: no mesmo quadro (o F5 passa pelo want_open)
    try expectOrder(".reopen => {", &.{ "app.setPath(zstr(&app.loaded_path));", "app.want_open = true;" });
    try expectOrder("} else if (app.want_open) {", &.{ "const again = app.reopen == null and app.db.isOpen() and dbm.settings.samePath(zstr(&app.path), zstr(&app.loaded_path));", "if (!again or reopenLoaded(app)) app.start(.open);" });
    // so no corpo de reopenLoaded (o expectOrder acha o texto em qualquer lugar depois): nunca fecha o arquivo antes
    const reopen_at = std.mem.indexOf(u8, ui_src, "fn reopenLoaded(app: *App) bool {").?;
    try std.testing.expect(std.mem.indexOf(u8, ui_src[reopen_at..std.mem.indexOfPos(u8, ui_src, reopen_at, "\n}\n").?], "closeFile") == null);
    // dono 1.5.2 (o anterior fica): F5 de arquivo que sumiu so da o erro; abrir outro so descarta o convertido do Access
    // anterior quando o novo abre (db.attachAs fecha o anterior so depois do anexo de prova, teste em db.zig)
    try expectOrder("fn reopenLoaded(app: *App) bool {", &.{ "statFile(app.io, zstr(&app.loaded_path), .{})", "app.status.set(true, \"err_file_not_found\"", "return false;", "app.keepView();" });
    try expectOrder("if (keep) |*k| {", &.{"if (app.selected) |i| if (std.ascii.eqlIgnoreCase(app.db.table_names[i], k.table)) {"});
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "if (app.converted != null) app.closeFile();") == null);
    try expectOrder("if (worker.keptPrevious(&out, &app.db)) {", &.{ "} else {", "app.dropConverted();", "app.converted = .{ .tmp = out.converted" });
    // 1.5.2: so espacos na caixa nao e termo (a aba ficava vazia); o nome da tabela guardado inteiro (o de mais
    // de 256 bytes abria a 1a tabela); em Todas com termo a pagina recarregada fica com a pesquisa que a tabela ja tinha;
    // F5 e Fechar param a pesquisa em todas as tabelas em vez de esperar por ela
    try expectOrder("pub fn listsAll(", &.{"return dbm.screen.searchStep(app.scope, zstr(&app.search)) == .all_tables;"});
    try expectOrder("pub fn keepView(", &.{ "keep.sort_name = app.gpa.dupe(u8, app.col_names[c]) catch \"\";", "keep.table = app.gpa.dupe(u8, app.db.table_names[i]) catch \"\";" });
    try expectOrder(".reload => {", &.{"r.search = if (app.listsAll()) app.applied_search else app.search;"});
    try expectOrder("pub fn wantsGlobal(", &.{"!app.want_open and !app.want_refresh and !app.want_close"});
    try expectOrder(".open => {", &.{ "var keep = app.reopen;", "if (keep == null) {", "app.scope = app.prefs.search_scope;", "app.search = box;", "app.want_global = app.listsAll();", "for (k.hidden.items) |kept| for (app.col_names, 0..) |name, c| {", "if (std.mem.eql(u8, name, k.sort_name)) break c;", "app.want_reload = app.filters.items.len > 0 or app.sort_col != null;" });
    // revisao 15/12 (A30): o F5 que falha devolve os filtros guardados e a contagem de linhas parada pela abertura
    try expectOrder("if (worker.keptPrevious(&out, &app.db)) {", &.{ "dbm.gridtools.takeKept(app.gpa, &k.filters, app.col_names, &app.filters);", "app.counts_due = app.db.isOpen() and app.counts.len != app.db.table_names.len;", "if (out.reattached) app.clearTerms();", "} else {" });
}

// revisao 15/12: Linhas trocado com a pesquisa de termos rodando vale para a grade; a pesquisa nova e o Fechar nao abrem
// a tabela pedida antes deles (abria a de mesmo numero na lista nova, ou dava erro sem arquivo aberto)
test "Rows during the terms search; a new search or Close drops the table asked for before it" {
    try expectOrder(".terms => {", &.{ "app.terms_grid = out.data;", "if (app.terms_grid != null and app.slot.req.limit != app.pageRows(.terms)) app.want_terms_page = app.terms_hit;" });
    try expectOrder("pub fn clearTerms(", &.{"app.want_terms_page = null;"});
    // revisao 16/12: A, B e A de novo antes de B chegar (B na fila ou que falhou) comeca A de novo, como P, G e R
    try expectOrder("if (selectable(\"##h\", app.terms_hit == i, 0) and i != app.termsHitWanted()) {", &.{ "app.want_terms_page = i;", "if (i != app.terms_hit) app.terms_left = true;" });
    try expectOrder(".terms_page => if (out.err == null) {", &.{ "if (app.slot.req.terms_hit == app.terms_hit and !app.terms_left) app.terms_sel.row = null else app.terms_sel = .{};", "app.terms_left = false;", "} else if (app.want_terms_page == null) {", "app.terms_left = false;" });
    try expectOrder("pub fn clearTerms(", &.{"app.terms_left = false;"});
    try expectOrder("pub fn closeFile(", &.{ "app.want_select = null;", "app.want_reload = false;", "app.want_terms = false;", "app.want_terms_copy = false;", "app.want_run = false;", "app.want_global = false;", "app.want_export = null;", "app.start_export = null;", "app.db.closeSource();" });
}

// 1.5.11: o clique na caixa com outra tabela ou pagina carregando marcava a linha de mesmo numero da grade que chegava; as
// copias do pedido (worker.Slot) deixam marcar com o trabalho rodando
test "a mark and Unmark all are for the grid of the click: they apply before the result of a job replaces it" {
    try expectOrder("pub fn update(", &.{ "app.editMarks();", "app.want_reload = true;", "app.editTermMarks();", "if (app.slot.poll()) |out| app.apply(out);" });
}

// 1.5.11: o texto cortado no Excel era um erro na barra e na conta de nao lidos; nas outras 4 e um aviso
test "the last sentence of an export is a warning when Excel cut something, never an error" {
    try expectOrder("} else if (out.err.? == error.WideIntegers) {", &.{"app.ask_wide = app.slot.progress.wide;"});
    const done = try between(".export_ => if (out.err == null) {", "} else if (out.err.? == error.WideIntegers) {");
    try lacks(done, &.{"app.status.setText("});
    try std.testing.expect(std.mem.indexOf(u8, done, "logEvent(if (p.cut_cells + p.cut_cols > 0) .warn else .info, app.status.text());") != null);
}

test "Log 1.5.11: Clear beside Copy all with its width and the text of Advanced Search; one line with the time of each SQL that worked" {
    try expectOrder("const copy_l = tr(\"copy_all\");", &.{ "const clear_l = tr(\"terms_clear\");", "sizedButton(copy_l, w, false)) copyLog();", "sizedButton(clear_l, w, false)) session_log.clear();" });
    try expectOrder("if (out.err == null) alert.clearSql();", &.{ "if (out.result) |g| {", "app.sql_msg.replace(false, sqlRowsCols(", "logLine(i18n.fmt(&lb, \"log_sql_done\", .{ app.sql_msg.text(), out.sql_ms }));", ".terms => {" });
}

test "Advanced Search 1.5.11: Unmark all at the right of Only marked, only with marked rows in the table shown" {
    try expectOrder("fn drawFound(", &.{ "const marked = app.term_marks.of(hit.table).len > 0;", "if (marked) marks_w + 2", "if (!marked) return;", "widgets.rightAlign(marks_w, 0);", "widgets.checkItem(only_l,", "sizedButton(unmark_l, widgets.buttonWidth(unmark_l), false)) app.want_term_unmark = true;" });
}

test "Data tab below the search (standard 24): filters line, grid, then the count line with the pages (item 13 h)" {
    try expectOrder("fn drawData(", &.{ "tr(\"rows_label\")", "tr(\"columns_button\")", "tr(\"filters_label\")", "\"rows_page_found\"", "\"rows_page\"", "drawGrid(\"##data\"", "tr(\"page_prev\")", "tr(\"page_next\")" });
    // item 7: Colunas vai para a direita so na mesma linha; quebrado, fica a esquerda, como nas outras 3
    try expectOrder("fn drawData(", &.{"if (sameLineIfFits(buttonWidth(tr(\"columns_button\")), -1)) widgets.rightAlign("});
    try expectOrder("pub fn sameLineIfFits(", &.{ "> right) return false;", "ig.igSameLine(0, spacing);", "return true;" });
    const ui = ui_src;
    for ([_][]const u8{ "tr(\"prev\")", "tr(\"next\")", "page_line" }) |gone| try std.testing.expect(std.mem.indexOf(u8, ui, gone) == null);
}

test "item 13 f: every button has the height of its line (none taller to show hierarchy) and the default padding" {
    const ui = ui_src;
    var it = std.mem.splitSequence(u8, ui, "ig.igButton(");
    _ = it.next();
    var n: usize = 0;
    while (it.next()) |rest| : (n += 1) {
        const line = rest[0 .. std.mem.indexOfScalar(u8, rest, '\n') orelse rest.len];
        try std.testing.expect(std.mem.indexOf(u8, line, ".y = 0 }") != null);
    }
    // dono 14/12: os botoes dos dialogos passam pelo sizedButton (o foco deles e a borda mais forte); o ig.igButton so
    // la, no widgets.button e no chip de filtro da aba Dados (texto por cima, fora de dialogo)
    try std.testing.expect(n == 3 and std.mem.count(u8, ui, "sizedButton(") > 5);
    // os segmentos tem a altura do quadro; o preenchimento so muda (1.4.1 c, mockup v8) no vertical da barra de menu
    // (30 px) e das abas (33 px), tirado logo depois de cada Begin: nunca chega a um botao (a caixa de marcar da grade,
    // que tirava o preenchimento, e desenhada desde a 1.5.2: smallCheckbox). Dono 10/12: e na linha de baixo da aba
    // Dados, a do texto + `tight`: as setas de pagina tem a altura dela e a largura das outras 3, a `tight` uma da outra
    try std.testing.expect(std.mem.indexOf(u8, ui, ".y = ig.igGetFrameHeight() }, ig.ImGuiButtonFlags_EnableNav)) clicked = i;") != null);
    try std.testing.expectEqual(5, std.mem.count(u8, ui, "ImGuiStyleVar_FramePadding")); // e o X do lugar da seta (columnHeader)
    try std.testing.expectEqual(4, std.mem.count(u8, ui, "igPushStyleVarY(ig.ImGuiStyleVar_FramePadding,"));
    try expectOrder("fn drawData(", &.{ "const line_pad = (px(style.text_line + style.tight) - ig.igGetFontSize()) / 2;", "drawGrid(\"##data\"", "ig.igGetCursorPosY() - st.*.ItemSpacing.y + px(style.tight));", "igPushStyleVarY(ig.ImGuiStyleVar_FramePadding, line_pad);", "defer ig.igPopStyleVar(1);", "widgets.sizedButton(prev_l, arrow_w, false)", "ig.igSameLine(0, px(style.tight));", "widgets.sizedButton(next_l, arrow_w, false)" });
    try expectOrder("fn drawMenu(", &.{ "igPushStyleVarY(ig.ImGuiStyleVar_FramePadding, (px(30)", "ig.igBeginMainMenuBar();", "ig.igPopStyleVar(1);", "if (!bar) return;" });
    try expectOrder("fn drawContent(", &.{ "SeparatorSize + px(3));", "igPushStyleVarY(ig.ImGuiStyleVar_FramePadding, tab_pad);", "ig.igBeginTabBar(\"##tabs\", 0);", "ig.igPopStyleVar(1);", "if (!bar) return;" });
    try expectOrder("fn tabItem(", &.{ "igPushStyleVarY(ig.ImGuiStyleVar_FramePadding, pad_y);", "ig.igBeginTabItem(", "ig.igPopStyleVar(1);" });
}

test "item 18 e + owner 10/12: one UI font; only the tab titles (one size up, normal weight) and row numbers (one down) differ" {
    const ui = ui_src;
    try std.testing.expectEqual(1, std.mem.count(u8, ui, "igPushFont(")); // so em widgets.pushFont, com os tamanhos dele
    try std.testing.expectEqual(2, std.mem.count(u8, ui, "shim_add_font(")); // a declaracao e a da interface (sem semibold)
    try std.testing.expect(std.mem.indexOf(u8, ui, "mono_font") == null and std.mem.indexOf(u8, ui, "font_bold") == null);
    // dono 10/12: as abas todas na cor do texto (sem o TextDisabled das nao escolhidas); a escolhida so pelo traco
    try expectOrder("pub fn tabItem(", &.{ "pushFont(font_tab_ratio);", "ig.igBeginTabItem(", "ig.igPopStyleColor(4);" });
}

// o escopo e o nome sugerido do relatorio rodam em screen.zig ("start: ...", "item 19 e: ...")
test "item 17: Current table says where it searched (layout); no Data tab scope code writes the Advanced Search scope" {
    const ui = ui_src;
    try std.testing.expect(std.mem.indexOf(u8, ui, "terms_scope = app.prefs.search_scope") == null);
    try std.testing.expect(std.mem.indexOf(u8, ui, "app.terms_scope = s;") == null);
    try expectOrder("fn drawTermsResult(", &.{ "\"terms_summary\"", "if (res.only) |ti|", "\"terms_only_in\"" });
}

// F5 sem arquivo (a caixa de escolher arquivo) roda em screen.zig ("F5 and File > Reopen: ..."); a regra do caminho
// digitado em query.zig ("typed path: ...")
test "item 14: top bar path | Open... | Export...; the typed path rule's 3 answers wired to browse, error and open; no Browse" {
    try expectOrder("// Barra superior (item 14)", &.{ "\"##path\"", "app.openTyped();", "if (sizedButton(tr(\"open\"), bw, false)) app.want_browse = true;", "tr(\"export_button\")" });
    try expectOrder("fn openTyped(", &.{ ".pick => app.want_browse = true", ".not_found => app.status.set(true, \"err_file_not_found\"", ".open => {", "app.want_open = true" });
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "tr(\"browse\")") == null);
    // o item Reabrir (F5) fica habilitado sem arquivo aberto
    try expectOrder("tr(\"menu_reopen\"), \"F5\", false, !app.opening())", &.{"app.want_refresh = true;"});
}

test "File menu (item 28: Open..., Open the typed path, Reopen, Save, Save as..., Export, Close, Exit) and the shortcuts" {
    try expectOrder("if (ig.igBeginMenu(file_l", &.{ "tr(\"menu_open\"), \"Ctrl+O\"", "tr(\"menu_open_typed\")", "tr(\"menu_reopen\"), \"F5\"", "widgets.menuSeparator()", "tr(\"menu_save\"), \"Ctrl+S\"", "tr(\"menu_save_as\"), \"Ctrl+Shift+S\"", "beginMenu(export_l", "widgets.menuSeparator()", "tr(\"menu_close\"), \"Ctrl+W\"", "widgets.menuSeparator()", "tr(\"menu_exit\"), \"Ctrl+Q\"" });
    try expectOrder("const chord = ig.igIsKeyChordPressed_Nil;", &.{ "ImGuiKey_O)", "ImGuiKey_Q)", "ImGuiKey_S)", "ImGuiMod_Shift | ig.ImGuiKey_S)", "ImGuiKey_W)", "ImGuiKey_D)", "ImGuiKey_F)", "ImGuiKey_F5," });
    // dono 10/12: sem Ctrl+1 a 4, Ctrl+T, Ctrl+L e Ctrl+Shift+C; o Ctrl+Enter so na caixa do SQL (o InputText dela)
    for ([_][]const u8{ "chord(ctrl | ig.ImGuiKey_1)", "chord(ctrl | ig.ImGuiKey_2)", "chord(ctrl | ig.ImGuiKey_3)", "chord(ctrl | ig.ImGuiKey_4)", "chord(ctrl | ig.ImGuiKey_T)", "chord(ctrl | ig.ImGuiKey_L)", "chord(ctrl | ig.ImGuiKey_Enter)", "ig.ImGuiMod_Shift | ig.ImGuiKey_C)" }) |gone| try std.testing.expect(std.mem.indexOf(u8, ui_src, gone) == null);
    // item 5: com dialogo ou menu aberto nenhum atalho dispara atras dele
    try expectOrder("pub fn drawMenu(", &.{ "if (ig.igIsPopupOpen_Str(\"\", ig.ImGuiPopupFlags_AnyPopup)) return;", "const chord = ig.igIsKeyChordPressed_Nil;" });
}

test "exit question (item 27): Save on the left, Back and Exit on the right; no Remember for this session" {
    try expectOrder("fn drawExit(", &.{ "\"exit_text\", .{std.fs.path.stem(source)}", "tr(\"btn_save\")", "tr(\"btn_back\")", "tr(\"btn_exit\")", "sizedButton(save_l, bw, false)", "sizedButton(back_l, bw, false)", "sizedButton(exit_l, bw, false)", "if (kind == .unsaved) focusOnAppear();" }); // dono 09/12: Enter = Sair
    const ui = ui_src;
    for ([_][]const u8{ "converted_remember", "session_choice", "requestLeave" }) |gone| try std.testing.expect(std.mem.indexOf(u8, ui, gone) == null);
}

test "item 18 b: About, the same in the 4: title, version, runtime, tools, ODBC, author, license, links; nothing else" {
    try std.testing.expectEqualStrings("Sobre o mdb2sql", i18n.catalogs[1].about_title);
    // as linhas e a ordem rodam acima ("item 18 b: the About shows these 7 lines ..."); aqui o desenho: as linhas, os
    // links, Fechar
    try expectOrder("fn drawAbout(", &.{ "about.linesNow(", "textSlice(line);", "about.links", "tr(\"close\")" });
    // dono 16/12 16h55: o passo das linhas e as margens do Sobre das outras 3 (Rust: 19,6 + 4 px; o ImGui dava 25)
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "const about_line_step: f32 = 19.6 + 4;") != null and std.mem.indexOf(u8, ui_src, "const about_line_margin: f32 = 4;") != null);
    try expectOrder("pub fn drawAbout(", &.{ "const top = ig.igGetCursorPosY() + px(about_line_margin);", "const lines = about.linesNow(", "ig.igSetCursorPosY(top + @as(f32, @floatFromInt(i)) * px(about_line_step));", "ig.igSetCursorPosY(top + @as(f32, @floatFromInt(lines.len)) * px(about_line_step));", "ig.igEndGroup();", "px(16 + about_line_margin) - 2 * ig.igGetStyle().*.ItemSpacing.y" });
    const ui = ui_src;
    for ([_][]const u8{ "about_tagline", "about_build", "about_stack", "about_window", "about_database", "about_access", "about_write" }) |gone|
        try std.testing.expect(std.mem.indexOf(u8, ui, gone) == null);
}

test "section 22: Advanced Search layout v8: label, box; input lines | Clear Search; faint line; result; Preferences... | Export... Copy Data Save; faint line; not found with Copy under it" {
    try expectOrder("fn drawTerms(", &.{
        // dono 16/12 (pedido 102): a caixa sem texto de fundo (null); as regras dos dois modos vao por baixo dela
        "\"##terms_page\"",                                  "segmented(1, &match_l",                         "\"##terms\"",
        "\"##terms\", null, app.terms_text.ptr",             "ImGuiInputTextFlags_CtrlEnterForNewLine",       "textSlice(mode);",
        "sizedButton(tr(\"terms_clear\"), bw, false)",       "app.clearTerms();",                             "sizedButton(tr(\"terms_search\"), bw, true)",
        "widgets.dividerLine(\"##terms_div0\")",             "\"##terms_result\"",                            "app.drawTermsResult()",
        "sizedButton(tr(\"terms_preferences\"), bw, false)", "sizedButton(tr(\"export_button\"), bw, false)", "sizedButton(tr(\"copy_rows\"), bw, false)",
        "app.want_terms_copy = true",                        "sizedButton(tr(\"btn_save\"), bw, true)",       "app.want_export = .terms_xlsx",
        "termsReportFormats()",                              "widgets.dividerLine(\"##terms_div1\")",         "\"not_found_title\"",
        "\"##notfound\"",                                    "sizedButton(tr(\"copy\"), bw, true)",
    });
    try expectOrder("fn drawTermsResult(", &.{ "\"terms_summary\"", "\"terms_only_in\"", "\"##terms_tables\"", "drawGrid(\"##termsgrid\"", "\"rows_showing\"" });
    const ui = ui_src;
    // sai "N termos", a caixa do resumo na linha dos controles e o botao "Pesquisar termos" da aba (fica no menu)
    // e saem da aba o seletor de escopo em caixa (vai para as Preferencias) e a moldura do resultado (secao 22); o de
    // Exato | Contem volta a linha do Exato | Contem (dono 16/12, pedido 102: teste "A46 ...")
    for ([_][]const u8{ "\"terms_count\"", "\"terms_repeated\"", "frameText(", "button(run_l)", "segmented(2, &scope_l" }) |gone| try std.testing.expect(std.mem.indexOf(u8, ui, gone) == null);
    try expectOrder("if (ig.igBeginMenu(view_l", &.{"tr(\"terms_run\"), \"Enter\""}); // na caixa o Enter pesquisa e o Ctrl+Enter quebra a linha (1.5.1)
    // a aba nova vem depois da SQL; Exibir > Pesquisa Avancada a abre (sem Ctrl+4, dono 10/12)
    try expectOrder("fn drawContent(", &.{ "\"tab_data\"", "\"tab_schema\"", "\"tab_sql\"", "\"tab_terms\"" });
    try expectOrder("if (ig.igBeginMenu(view_l", &.{"tr(\"tab_terms\"), null, false, has_db)) app.want_tab = .terms;"});
}

// dono 16/12, A46 (pedidos 98 b, 100 e 102): o que so a janela mostra. O que decide (a ordem dos blocos, o nome do modo,
// o "(texto)", a seta que fica) roda em screen.zig; os exemplos, no motor (terms.zig)
test "A46: label line Exact | Contains with help and ?; rules in the empty box; summary mode; How dialog; back arrow; Rows back on a failed reload" {
    // o par do modo (o mesmo estado das Preferencias desta pesquisa), a ajuda e o ?, o circulo com o "?", da altura da linha;
    // dono 29/12: sem o rotulo "Termos para pesquisa", a linha comeca no par
    try expectOrder("fn drawTerms(", &.{ "segmented(1, &match_l, @intFromBool(app.terms_match == .contains), null)", "app.terms_match = if (i == 0) .whole else .contains;", "itemTooltip(tr(\"match_tip\"));", "tr(\"terms_help\")", "const mark_w = ig.igGetTextLineHeight();", "_ = widgets.sameLineIfFits(help_w, -1);", "ig.igTextColored(style.hint, \"%s\", help.ptr);", "widgets.iconButton(\"##terms_how\", tr(\"terms_how\"), widgets.helpMark, mark_w, style.hint)) app.want_how = true;", "\"##terms\"" });
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "labelBox(") == null);
    try expectOrder("pub fn helpMark(", &.{ "ig.ImDrawList_AddCircle(dl, c, ig.igGetTextLineHeight() / 2", "const q = \"?\";" });
    try expectOrder("pub fn drawPrefs(", &.{".match = app.terms_match"});
    try expectOrder("pub fn applyPrefs(", &.{"app.terms_match = w.match;"});
    // a caixa vazia: sem fundo e as regras por baixo dela; somem com o texto
    try expectOrder("fn drawTerms(", &.{ "const empty = app.terms_text[0] == 0;", "if (empty) ig.igPushStyleColor_U32(ig.ImGuiCol_FrameBg, 0);", "\"##terms\", null,", "if (empty) ig.igPopStyleColor(1);", "if (empty) drawRules(app, ig.igGetItemRectMin(), ig.igGetItemRectMax());" });
    try expectOrder("fn drawRules(", &.{ "if (app.terms_text[0] != 0) return;", "dbm.terms.examples", "ig.igGetColorU32_Vec4(style.hint)", "ImDrawList_PushClipRect(dl, min, max, true)", "dbm.screen.ruleOrder(app.terms_match)" }); // dono 17/12: o cinza da dica
    // dono 16/12 ~14h58: o espacamento padrao (o respiro das caixas de texto, 12 px entre as colunas, 8 entre as molduras),
    // nunca encolhido para caber; os dois blocos so quando os dois cabem inteiros, senao so o escolhido
    try expectOrder("fn drawRules(", &.{ "const pad = st.*.FramePadding;", "const gap = px(style.rule_column);", "const between = st.*.ItemSpacing.x;", "const shown: usize = if (need <= (room - between) / 2) 2 else 1;", "for (order[0..shown]) |m| {" });
    // dono 17/12 ("se couber"): o terceiro exemplo so quando cabe inteiro, os 2 primeiros sempre
    try expectOrder("const hint_rows_min: usize = 2;", &.{ "fn drawRules(", "var drawn: usize = 0;", "if (drawn >= hint_rows_min and ty + line > max.y - 2 * pad.y) break;", "drawn += 1;" });
    try lacks(try between("fn drawRules(", "fn ruleText("), &.{ "clamp", "indent" });
    // dono 17/12: sem moldura em cada modo; a unica AddRect e a borda da caixa, por cima do fundo, antes das regras (as 3
    // caixas da aba com a mesma borda; o fundo cobria a do InputText)
    try lacks(try between("if (app.terms_text[0] != 0) return;", "fn ruleText("), &.{"ImDrawList_AddRect("});
    try expectOrder("fn drawRules(", &.{ "ig.ImGuiCol_FrameBg, 1), st.*.FrameRounding, 0);", "ig.ImDrawList_AddRect(dl, min, max, ig.igGetColorU32_Col(ig.ImGuiCol_Border, 1), st.*.FrameRounding, st.*.FrameBorderSize, 0);", "if (app.terms_text[0] != 0) return;" });
    try std.testing.expectEqual(6, @import("terms.zig").examples.len); // 2 por modo; 3 desde 17/12 (U9A, U9)
    // o resumo termina com o modo da pesquisa que deu o resultado
    try expectOrder("pub fn drawTermsResult(", &.{ "\"terms_only_in\"", "\"terms_in_mode\", .{dbm.screen.matchNames(&modes, res.steps)}" });
    // o ? abre o dialogo (desenhado com os outros, a geometria no x_dialogs); Fechar, Enter e Esc fecham
    try expectOrder("app.drawAbout();", &.{"app.drawHow();"});
    try expectOrder("pub fn drawHow(", &.{ "if (app.want_how) {", "widgets.beginDialog(title, &app.how_open,", "geo.geoEnd(\"how\")", "tr(\"match_tip\")", "dbm.terms.examples", "tr(\"terms_how_lines\")", "tr(\"terms_how_where\")", "sizedButton(tr(\"close\"), bw, false) or dialogKeyClose()", "geo.geoButton(\"close\")", "focusOnAppear();" });
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "const State = enum { lang, about, how,") != null);
    // a seta de voltar: na caixa da busca, por cima dela (AllowOverlap), so com a tabela aberta pela lista
    try expectOrder("pub fn drawData(", &.{ "const back = app.list_pick != null;", "ig.igBeginGroup();", "if (back) ig.igSetNextItemAllowOverlap();", "\"##search\"", "if (back) backButton(app);", "ig.igEndGroup();", "app.scopeSelector();" });
    try expectOrder("fn backButton(", &.{"widgets.iconButton(\"##search_back\", tr(\"search_back\"), widgets.backArrow, px(style.icon_box), null)) app.backToList();"});
    try expectOrder("pub fn pickGlobal(", &.{ "app.list_pick = .{ .table = table, .term = term.*, .scope = app.scope, .box = app.search };", "app.scope = .table;" });
    try expectOrder("pub fn update(", &.{ "app.apply(out);", "app.keepBack();" });
    try expectOrder("pub fn closeFile(", &.{"app.list_pick = null;"});
    // secao 8: o termo da caixa vale para a tabela nova (da lista de tabelas tambem); R4-3 (a falha do pedido da lista
    // volta escopo e caixa; a recarga que falha com outra tabela na fila nao troca a caixa) e OC-2 (Linhas volta)
    try expectOrder(".select => {", &.{"r.search = app.search;"});
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "select_search") == null);
    try expectOrder("if (out.kind == .export_) {", &.{"if (out.kind == .select or out.kind == .reload) app.pickDone(out.err == null);"});
    try expectOrder("pub fn restoreApplied(", &.{ "if (reloadQueued(app)) return;", "dbm.screen.reloadFailed(app.shown_limit, app.shown_offset, app.fit_data);", "app.limit = back.limit;", "app.page = back.page;", "app.page_at = app.shown_offset;", "if (!app.listsAll() and app.want_select == null) {" });
    try expectOrder("pub fn pageRows(", &.{"return dbm.screen.rowsFor(app.limit, switch (kind) {"});
    try expectOrder("pub fn takeTable(", &.{ "app.shown_rows = app.slot.req.limit;", "app.shown_limit = app.asked_limit;" });
    try expectOrder(".reload => if (out.err == null) {", &.{ "app.shown_rows = app.slot.req.limit;", "app.shown_limit = app.asked_limit;" });
}

test "menus of item 28: the fixed Export list, Edit, View and Settings in the brief's order; menu bar File, Edit, View, Settings, Help" {
    try expectOrder("fn exportItems(", &.{ "tr(\"export_table\")", "tr(\"export_marked\")", "tr(\"export_schema\")", "tr(\"export_dbschema\")", "tr(\"export_all_csv\")", "tr(\"export_result\")", "tr(\"export_global\")", "termsReportMenu(" });
    try expectOrder("fn formatMenu(", &.{ "tr(\"fmt_csv\")", "tr(\"fmt_xlsx\")" });
    try expectOrder("fn termsReportMenu(", &.{ "tr(\"fmt_xlsx\")", "tr(\"fmt_csv\")", "tr(\"fmt_sqlite\")", "tr(\"fmt_duckdb\")" });
    try expectOrder("if (ig.igBeginMenu(edit_l", &.{ "tr(\"copy_value\"), \"Ctrl+C\"", "tr(\"copy_row\"), null", "tr(\"copy_row_header\")", "tr(\"menu_copy_log\")", "widgets.menuSeparator()", "tr(\"menu_search\"), \"Ctrl+F\"", "tr(\"filter_by_value\")", "tr(\"clear_filters\")", "widgets.menuSeparator()", "tr(\"menu_mark\"), tr(\"key_space\")", "tr(\"menu_unmark_all\")" });
    try expectOrder("if (ig.igBeginMenu(view_l", &.{ "tr(\"tab_data\"), null", "tr(\"tab_schema\"), null", "tr(\"tab_sql\"), null", "tr(\"tab_terms\"), null", "widgets.menuSeparator()", "\"rows_label\"", "tr(\"columns_button\")", "\"menu_search_in\"", "tr(\"menu_only_marked\")", "tr(\"menu_goto_tables\"), null", "tr(\"fav_toggle\"), \"Ctrl+D\"", "widgets.menuSeparator()", "tr(\"menu_run_sql\"), \"Ctrl+Enter\"", "tr(\"terms_run\"), \"Enter\"", "widgets.menuSeparator()", "tr(\"menu_log\"), null" });
    try expectOrder("if (ig.igBeginMenu(settings_l", &.{ "\"menu_theme\"", "beginMenu(lang_l", "\"menu_search_scope\"", "\"menu_term_match\"", "tr(\"menu_show_null\")" });
    try expectOrder("fn drawMenu(", &.{ "igBeginMenu(file_l", "igBeginMenu(edit_l", "igBeginMenu(view_l", "igBeginMenu(settings_l", "igBeginMenu(help_l" });
    // dono 10/12, os menus do Tauri: caixa e itens (29 px), a coluna da marca so em Exibir e Configuracoes, a bolinha nas
    // escolhas; o item do ImGui com o texto transparente e o texto, a seta (▸) e as marcas desenhados por cima
    try expectOrder("pub fn drawMenu(", &.{ "widgets.pushMenuBox();", "widgets.pushMenuItems(false, widgets.bar_menu);", "widgets.pushMenuItems(false, widgets.bar_menu);", "widgets.pushMenuItems(true, widgets.bar_menu);", "menuChoice(item, app.limit == n)", "menuChoice(tr(\"scope_table\"), app.scope == .table)", "widgets.pushMenuItems(true, widgets.bar_menu);", "menuChoice(tr(\"theme_system\"), cur == .system)", "widgets.pushMenuItems(false, widgets.bar_menu);" });
    // 1.5.3: a caixa com a largura minima da do Tauri (240 + margem e borda na barra, 120 + 10 nos submenus)
    try expectOrder("pub fn pushMenuItems(", &.{ "menu_kind = width;", "ig.ImGuiStyleVar_ItemSpacing, .{ .x = px(2 * menu_inset), .y = px(10) }", "ig.ImGuiStyleVar_MenuItemRounding, px(4)", "x + px(width.box) - 2 * (x - ig.igGetWindowPos().x)" });
    try expectOrder("pub const MenuWidth", &.{ "bar_menu: MenuWidth = .{ .box = 240 + 10, .sub = 120 + 10 }", "grid_menu: MenuWidth = .{ .box = 200, .sub = 160 }", "copy_menu: MenuWidth = .{ .box = 140 + 10, .sub = 140 + 10 }", "const menu_round: f32 = 4;" });
    try expectOrder("pub fn pushMenuBox(", &.{ "ig.ImGuiStyleVar_WindowPadding", "ig.ImGuiStyleVar_PopupRounding, px(menu_round)", "pub fn popMenuBox(", "ig.igPopStyleVar(2);" });
    // cada pushMenuBox (2 variaveis) desfeito pelo popMenuBox: uma conta errada e assert do ImGui
    try std.testing.expectEqual(std.mem.count(u8, ui_src, "widgets.pushMenuBox();") + 1, std.mem.count(u8, ui_src, "popMenuBox();"));
    // a largura e a da linha, nao as colunas do ImGui (1.5.3: a caixa do Arquivo tinha 310 px e a do Tauri 250); a janela
    // e pega antes do BeginMenu (com o submenu aberto ele e a janela atual)
    try expectOrder("fn menuEntry(", &.{ "const win = shim_current_window();", "const max_x = shim_window_max_x(win);", "ig.igPushStyleColor_U32(ig.ImGuiCol_Text, 0);", "ig.igBeginMenu(label, enabled) else ig.igMenuItem_Bool(label, null, false, enabled)", "shim_set_window_max_x(win, @max(max_x, row_end));", "ig.ImDrawList_AddTriangleFilled(", "ig.ImDrawList_AddCircleFilled(", "ig.igRenderCheckMark(" });
    // 1.5.3: a divisoria do Tauri (margin: 4px 0, na largura do realce), nao o igSeparator (5 + 5 px, a 18 px da borda)
    try expectOrder("pub fn menuSeparator(", &.{ "p.y - half + px(menu_sep_gap)", "p.x - px(menu_inset)", "y + 1 + px(menu_sep_gap) + half" });
    try std.testing.expect(std.mem.indexOf(u8, @embedFile("gui/menu.zig") ++ @embedFile("gui/grid.zig"), "igSeparator") == null);
}

// 1.5.3: os menus de clique direito e o Exportar da Pesquisa Avancada com a caixa e os itens de 29 px dos da barra, como
// os do Rust; o ✓ da lista de colunas na coluna da marca
test "Z context menus: the box and the 29 px items of the menu bar" {
    // 1.5.3: a largura minima da caixa do Tauri de cada um (Menu.svelte .dropdown, Grid.svelte .menu, App.svelte .context)
    inline for (.{
        .{ "igBeginPopup(\"##terms_save\"", "bar_menu" },
        .{ "igBeginPopup(\"##copy\"", "grid_menu" },
        .{ "igBeginPopup(\"##header\"", "grid_menu" },
        .{ "igBeginPopupContextItem(\"##tablemenu\"", "copy_menu" },
        .{ "igBeginPopupContextItem(\"##status_menu\"", "copy_menu" },
    }) |menu| {
        const at = std.mem.indexOf(u8, ui_src, menu[0]) orelse return error.MenuNotFound;
        try std.testing.expect(std.mem.indexOf(u8, ui_src[at - 200 .. at], "widgets.pushMenuBox();") != null);
        try std.testing.expect(std.mem.indexOf(u8, ui_src[at .. at + 400], "widgets.pushMenuItems(false, widgets." ++ menu[1] ++ ");") != null);
    }
    try expectOrder("igBeginPopup(\"##header\"", &.{ "widgets.menu_marks = true;", "widgets.menuItem(name.ptr, null, on," });
    // a linha do modo quebrada na janela estreita entra na altura fixa: a aba nao rola
    try expectOrder("fn drawTerms(", &.{ "\"terms_lines\"", "const mode_h = @max(frame,", "+ (mode_h - frame);", "\"##terms\"", "textSlice(mode);" });
    // dono 13/12: antes de pesquisar a lista e a grade aparecem vazias, com a moldura, como as outras duas caixas (as 4)
    try expectOrder("pub fn drawTermsResult(", &.{"if (app.terms_res) |*x| x else return emptyResult(app);"}); // 1.5.4: app mede Ajustar a janela
    // 1.5.3: o SQL antes de executar mostra a moldura vazia da grade, como as outras 3 (era so a divisoria)
    // revisao 14/12: no limite "100+ linhas, 3 colunas", o mesmo texto das outras 3 (era a frase "Mais de 100 linhas...")
    try expectOrder("fn sqlRowsCols(", &.{ "more: bool", "if (more) i18n.fmt(&rb, \"sql_more_rows\"", "\"sql_cols\"" });
    try std.testing.expectEqualStrings("{d}+ linhas", i18n.catalogs[1].sql_more_rows);
    try expectOrder("fn drawSql(", &.{ "const g = if (app.result) |*x| x else {", "widgets.emptyFrame(\"##result_empty\", .{ .x = 0, .y = -ig.igGetStyle().*.ItemSpacing.y });", "\"##result\"" });
    // 1.5.3: o painel de tabelas sem a moldura externa (a lista a x=16, como as outras 3) e 16 px ate o conteudo
    try expectOrder("const tables = ig.igBeginChild_Str(\"##tables\"", &.{ "ig.ImGuiChildFlags_ResizeX, 0);", "ig.igSameLine(0, px(16));", "\"##content\"" });
    // dono 13/12: os nao encontrados vazios nao sao entrada (sem cursor de texto nem clique), com termos selecionaveis
    try expectOrder("fn drawTerms(", &.{ "ig.igPushStyleVar_Float(ig.ImGuiStyleVar_DisabledAlpha, 1);", "ig.igBeginDisabled(nf.len == 0);", "\"##notfound\"", "ig.igEndDisabled();" });
    // dono 17/12: a lista e a grade numa moldura so (a borda de controle, cantos do tema), a linha tenue entre elas, a lista
    // com 220 px com a linha; antes de pesquisar, o titulo "Encontrados (0)"
    try expectOrder("fn emptyResult(", &.{ "textT(\"terms_found_title\", .{@as(usize, 0)});", "emptyFrames(app);", "fn emptyFrames(", "fitTerms(app, h);", "endFound(foundFrame(h));" });
    try expectOrder("const found_list_w: f32 = 220;", &.{ "const found_line: f32 = 1;", "fn foundFrame(", "const line_x = at.x + px(found_list_w);", "ig.ImGuiCol_TableRowBg", "ig.igGetColorU32_Col(ig.ImGuiCol_Border, 1), st.*.FrameRounding, found_line, 0);", "ig.ImGuiCol_TableBorderStrong" });
    try expectOrder("pub fn emptyFrame(", &.{ "ig.ImGuiCol_ChildBg", "pushPanelBorder();", "ig.ImGuiChildFlags_Borders", "ig.igPopStyleColor(2);" }); // uma so, para as 3 caixas vazias // 220 px e 8 ate a grade, as 4
    // 1.5.3: a lista com 220 px tambem com tabelas achadas e as molduras vazias numa pesquisa sem tabela, como as outras 3
    try expectOrder("pub fn drawTermsResult(", &.{ "if (res.tables.len == 0) return emptyFrames(app);", "const area = foundFrame(mid_h);", "\"##terms_tables\", area.list_size, 0, 0);", "\"##terms_grid\", area.grid_size, 0, 0)", "endFound(area);" });
    try expectOrder("pub fn drawGrid(", &.{ "const framed = mode != .terms;", "if (!framed) flags &= ~ig.ImGuiTableFlags_BordersOuter;", "defer under(strip, framed);" }); // a grade dentro da moldura dos encontrados
}

// 1.5.3, como Go, Rust e Python: a linha de baixo do cabecalho com 2 px (o ImGui desenha 1) e as linhas entre as colunas
// so ate a ultima linha (o ImGui desce ate o fim da area), na grade e na lista de tabelas
test "Z grids and table list: 2 px under the title, column lines end at the last row" {
    try expectOrder("pub fn drawGrid(", &.{ "ig.igTableNextRow(ig.ImGuiTableRowFlags_Headers", "widgets.headerBottom();", "ImGuiListClipper_Step(clipper)", "widgets.endRows();", "\"##copy\"" });
    try expectOrder("ig.igBeginTable(\"##tbl\"", &.{ "tr(\"col_rows\"), false, null);", "widgets.headerBottom();", "for (app.table_order.items) |i|", "widgets.endRows();" });
    const shim = @embedFile("shim.c");
    // dono 14/12: a tabela termina na ultima coluna (depois dela a base cobre o titulo, a listra e a linha de cada linha;
    // a linha em MaxX que fecha a coluna fica), no cabecalho e nas linhas
    for ([_][]const u8{ "void shim_table_header_bottom(ImU32 bg)", "table->RowPosY2 - 1", "void shim_table_end_rows(ImU32 bg)", "ImDrawListSplitter_SetCurrentChannel(table->DrawSplitter, dl, table->Bg2DrawChannelCurrent);", "Columns.Data[table->RightMostEnabledColumn].MaxX + 1", "(ImVec2){end, table->RowPosY1 + 1}, (ImVec2){table->BorderX2, table->RowPosY2 + 1}, bg);", "(ImVec2){table_end_x(table), clip.Min.y + 1}, (ImVec2){table->BorderX2, y + 1}, bg);" }) |k|
        try std.testing.expect(std.mem.indexOf(u8, shim, k) != null);
    // o TablePopBackgroundChannel pede uma coluna atual: depois do clipper (grade curta) dava o assert do ImSpan (14/12)
    try lacks(shim, &.{ "igTablePushBackgroundChannel", "igTablePopBackgroundChannel" });
    // no escuro a TableRowBg e transparente: o fundo cobre com o da janela (14/12: as linhas seguiam la embaixo)
    try expectOrder("fn tableBase()", &.{ "Colors[ig.ImGuiCol_TableRowBg].w > 0", "ig.ImGuiCol_WindowBg", "pub fn headerBottom()", "shim_table_header_bottom(tableBase());", "pub fn endRows()", "shim_table_end_rows(tableBase());" });
}

test "license: GPLv2 in About (three languages, item 18 b), LICENSE file is the GPL v2 text" {
    try std.testing.expectEqualStrings("License: GPLv2", i18n.catalogs[0].about_license_line);
    try std.testing.expectEqualStrings("Licença: GPLv2", i18n.catalogs[1].about_license_line);
    try std.testing.expectEqualStrings("Licencia: GPLv2", i18n.catalogs[2].about_license_line);
    const text = @embedFile("LICENSE"); // o mesmo arquivo que vai no zip e no instalador
    var lines = std.mem.tokenizeAny(u8, text, "\r\n");
    try std.testing.expectEqualStrings("GNU GENERAL PUBLIC LICENSE", std.mem.trim(u8, lines.next().?, " "));
    try std.testing.expect(std.mem.startsWith(u8, std.mem.trim(u8, lines.next().?, " "), "Version 2,"));
}

test "parity 30/11: neutral buttons, v8 palette, underlined tabs, search progress window" {
    const ui = ui_src;
    // botao comum neutro e paleta escura do mockup v8; o azul so na acao principal (sizedButton primary)
    // 1.5.2 (dono 05/12): botao e caixa na cor do painel com borda fina; destaque cheio no azul escuro com letra clara
    try std.testing.expect(std.mem.indexOf(u8, ui, ".{ ig.ImGuiCol_Button, 0x22272E, 1 }") != null);
    try std.testing.expect(std.mem.indexOf(u8, ui, ".{ ig.ImGuiCol_FrameBg, 0x22272E, 1 }") != null);
    try std.testing.expect(std.mem.indexOf(u8, ui, ".{ ig.ImGuiCol_WindowBg, 0x1B1F24, 1 }") != null);
    try std.testing.expect(std.mem.indexOf(u8, ui, "const dark_accent = [4]u24{ 0x2F5D8F, 0x3A6CA3, 0x284F7A, 0xE6E9ED };") != null);
    try std.testing.expect(std.mem.indexOf(u8, ui, "const light_accent = [4]u24{ 0x1A5FB4, 0x2B6FC2, 0x164F96, 0xFFFFFF };") != null);
    // o tema claro com os valores das versoes Tauri e Go; a tabela escolhida no azul do destaque (era azul bem claro);
    // a barra de menus branca (--surface), como as outras 3 (item 7: era cinza 0xE9ECF0)
    for ([_][]const u8{ "ImGuiCol_Text, 0x1C2330, 1", "ImGuiCol_TextDisabled, 0x5D6778, 1", "ImGuiCol_WindowBg, 0xF6F7F9, 1", "light_panel_border: u24 = 0xD5D9E0", "ImGuiCol_Header, 0x1A5FB4, 1", "ImGuiCol_TableRowBg, 0xFFFFFF, 1", "ImGuiCol_TableRowBgAlt, 0xF2F4F7, 1", "ImGuiCol_TableHeaderBg, 0xFFFFFF, 1", "ImGuiCol_MenuBarBg, 0xFFFFFF, 1" }) |c|
        try std.testing.expect(std.mem.indexOf(u8, ui, c) != null);
    // item 7: as listas "tabela (n)" com listras e linha tenue entre as linhas, como a lista de tabelas
    try std.testing.expect(std.mem.indexOf(u8, ui, "pub const list_rows = ig.ImGuiTableFlags_RowBg | ig.ImGuiTableFlags_BordersInnerH;") != null);
    // dono 16/12 16h55: o fundo escurecido atras das caixas preto a 0,45 nos 2 temas, como Rust e Go (eram 0,55 e 0,35)
    try std.testing.expect(std.mem.indexOf(u8, ui, "const modal_dim: f32 = 0.45;") != null);
    try std.testing.expectEqual(2, std.mem.count(u8, ui, ".{ ig.ImGuiCol_ModalWindowDimBg, 0x000000, modal_dim }"));
    // item 7: sem foco a linha embaixo das abas era o azul do ImGui (TabDimmedSelected nao vinha do tema)
    for ([_][]const u8{ "ImGuiCol_TabDimmedSelected, 0x1B1F24, 1", "ImGuiCol_TabDimmedSelected, 0xF6F7F9, 1" }) |k| try std.testing.expect(std.mem.indexOf(u8, ui, k) != null);
    try expectOrder("pub fn drawGlobal(", &.{ "ig.igBeginTable(\"##global_rows\", 1, list_rows,", "ig.igTableNextRow(0, 0);", "selectable(\"##g\"" });
    try expectOrder("pub fn drawTermsResult(", &.{ "ig.igBeginTable(\"##terms_rows\", 1, list_rows,", "ig.igTableNextRow(0, 0);", "selectable(\"##h\"" });
    // coluna do numero da linha em todas as grades, como o Python; na aba Dados continua na pagina seguinte (101...)
    try std.testing.expect(std.mem.indexOf(u8, ui, "const off = @as(usize, 1) + @intFromBool(mark != null);") != null);
    try expectOrder("pub fn drawGrid(", &.{ "ig.igTableSetupColumn(\"##n\",", "ig.igTableSetupColumn(\"##mark\",", "std.fmt.bufPrint(&nb, \"{d}\", .{first + shown})" });
    try std.testing.expect(std.mem.indexOf(u8, ui, "count_h, marking, if (app.shown_only) 1 else app.shown_offset + 1)) |s| {") != null);
    // dono 10/12: a regra da linha inteira (C7 de 05/12) saiu: a grade ocupa a altura toda ate `bottom` (altura negativa:
    // o que resta da area menos isso), sem conta de linhas nem sobra embaixo da linha da contagem.
    // Dono 09/12: o lugar da barra sempre reservado; sem barra, a faixa vazia (`under`): a mesma altura em qualquer tabela
    // 1.5.4: os 5 px num nome so, que Ajustar a janela (fitRows) tambem desconta
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "const grid_bar_h: f32 = 5;") != null);
    try expectOrder("pub fn drawGrid(", &.{
        "const bar_h: f32 = grid_bar_h;",
        "const below = @max(bottom, ig.igGetStyle().*.ItemSpacing.y);",
        "const height = -(below + strip);",
        "ig.igPushStyleVar_Float(ig.ImGuiStyleVar_ScrollbarSize, bar_h);", // dono 09/12: barra de 5 px
        "ig.igBeginTable(id, @intCast(n_cols + off), flags, .{ .x = 0, .y = height }, 0)",
        "defer under(strip, framed);",
        "defer ig.igEndTable();",
    });
    inline for (.{ "@floor(room / line_h)", "const left: f32" }) |gone| try std.testing.expect(std.mem.indexOf(u8, ui_src, gone) == null);
    // item 19: barra de rolagem fina como a do Python (medida na foto): trilho de 12 px sem fundo, pegador de 2 px
    for ([_][]const u8{
        "st.*.ScrollbarSize = 12;",                           "st.*.ScrollbarPadding = 5;",
        ".{ ig.ImGuiCol_ScrollbarBg, 0x1B1F24, 0 },",         ".{ ig.ImGuiCol_ScrollbarGrab, 0x97999B, 1 }",
        ".{ ig.ImGuiCol_ScrollbarBg, 0xFFFFFF, 0 },",         ".{ ig.ImGuiCol_ScrollbarGrab, 0x8D8D8D, 1 }",
        ".{ ig.ImGuiCol_ScrollbarGrabHovered, 0x97999B, 1 }", ".{ ig.ImGuiCol_ScrollbarGrabActive, 0x97999B, 1 }",
        ".{ ig.ImGuiCol_ScrollbarGrabHovered, 0x8D8D8D, 1 }", ".{ ig.ImGuiCol_ScrollbarGrabActive, 0x8D8D8D, 1 }",
    }) |need| try std.testing.expect(std.mem.indexOf(u8, ui, need) != null);
    // traco fino (sublinhado da aba) no azul claro `mark`, nunca no tom cheio
    try std.testing.expect(std.mem.indexOf(u8, ui, "ig.igGetColorU32_Vec4(mark.*), 2, 0);") != null);
    // a linha escolhida (lista de tabelas, celula, lista da Pesquisa Avancada, Linhas) passa pelo `selectable`, que
    // mantem o azul sob o mouse e poe a letra do destaque; a lista de tabelas com moldura e linhas, como a grade
    try std.testing.expectEqual(1, std.mem.count(u8, ui, "ig.igSelectable_Bool("));
    try std.testing.expectEqual(4, std.mem.count(u8, ui, "selectable(\"##"));
    try std.testing.expect(std.mem.indexOf(u8, ui, "if (selectable(item, n == value, 0) and n != value) picked = n;") != null); // a caixa Linhas (rowsCombo, a mesma nas Preferencias)
    try std.testing.expect(std.mem.indexOf(u8, ui, "const flags = ig.ImGuiTableFlags_RowBg | ig.ImGuiTableFlags_ScrollY | ig.ImGuiTableFlags_ScrollX | ig.ImGuiTableFlags_Borders;") != null);
    try std.testing.expect(std.mem.indexOf(u8, ui, "dbm.screen.prefsOk(sizedButton(tr(\"ok\"), bw, false),") != null); // o OK sem destaque (decisao 3)
    // as 6 abas (4 da tela, 2 das Preferencias) pelo tabItem: sem fundo, a escolhida sublinhada
    try std.testing.expectEqual(6, std.mem.count(u8, ui, "if (tabItem(idLabel("));
    try std.testing.expectEqual(1, std.mem.count(u8, ui, "ig.igBeginTabItem("));
    // a busca com a janela de progresso e Cancelar, desenhada a cada quadro com as outras janelas
    try expectOrder("fn drawProgress(", &.{ "dbm.screen.progressWindow(app.slot.req.kind, app.saving)", "igOpenPopup_Str(title, 0)", "igProgressBar(", "app.slot.cancel()", "\"terms_progress\"" });
    // dono 17/12: a caixa de andamento de um tamanho so no trabalho todo (o texto mais largo que ele pode mostrar, entre
    // o minimo e o maximo com nome; a altura do mais alto), como Go, Rust e Python
    try expectOrder("const progress_text_min: f32 = 460;", &.{ "const progress_text_max: f32 = 640;", "pub fn drawProgress(", "const wide = widestProgress(app, &xb, kind);", "std.math.clamp(textWidth(wide), px(progress_text_min), px(progress_text_max));", "@max(wrappedHeight(now, bar_w), wrappedHeight(wide, bar_w));", "ig.igDummy(.{ .x = bar_w, .y = text_h });", "fn widestProgress(", "if (textWidth(n) > textWidth(wide)) wide = n;" });
    // checkout do Windows (core.autocrlf) traz CRLF no main.zig embutido
    try std.testing.expect(std.mem.indexOf(u8, ui, "app.drawPrefs();\n        app.drawProgress();") != null or
        std.mem.indexOf(u8, ui, "app.drawPrefs();\r\n        app.drawProgress();") != null);
    // decisao 5: o Cancelar da barra de baixo sem fundo nem borda; o Esc da abertura pergunta (Sim, depois Nao com o
    // foco) pelas decisoes de screen.zig, e a pergunta e desenhada a cada quadro
    try expectOrder("fn drawStatus(", &.{ "igPushStyleColor_U32(ig.ImGuiCol_Button, 0);", "igPushStyleColor_U32(ig.ImGuiCol_Border, 0);", "if (button(tr(\"cancel\"))) app.slot.cancel();" });
    // (o unico outro fundo de botao trocado alem do sizedButton primary: este, transparente; a seta do Log, item 21
    // do dono, nao tem caixa nenhuma: botao invisivel com a seta apagada; dono 10/12: a seta e a do Python nas 4, o "^"
    // de traco fino de widgets.chevron, para cima com o Log fechado; e o texto da barra apagado, como o do Go)
    try std.testing.expectEqual(1, std.mem.count(u8, ui, "igPushStyleColor_U32(ig.ImGuiCol_Button,"));
    // 1.5.3: o Cancelar da abertura depois da mensagem e da barra (drawWait), como as outras 3
    try expectOrder("fn drawStatus(", &.{ "ig.igInvisibleButton(\"##logtoggle\"", "ig.ImGuiCol_TextDisabled, 1);", "widgets.chevron(ig.igGetWindowDrawList(), ig.igGetItemRectMin(), ig.igGetItemRectMax(), !open, toggle_col);", "itemTooltip(if (open) tr(\"log_hide\")", "if (color) |c| pushTextColor(c) else pushMuted();", "igPushStyleColor_U32(ig.ImGuiCol_Button, 0);", "if (button(tr(\"cancel\"))) app.slot.cancel();" });
    try expectOrder("pub fn chevron(", &.{ "ig.ImDrawList_PathLineTo(dl, .{ .x = cx - px(4.4), .y = cy - tip });", "ig.ImDrawList_PathStroke(dl, col, px(1.25), 0);" });
    // item 9: a caixa Linhas sem a seta grande do ImGui (caixa propria), com a seta pequena por cima, a direita
    try expectOrder("fn drawData(", &.{ "ig.igBeginCombo(\"##limit\",", "ig.ImGuiComboFlags_NoArrowButton);", "widgets.smallArrow(dl, .{ .x = at.x + combo_w - fh, .y = at.y },", "if (rows_open) {", "defer ig.igEndCombo();" });
    // dono 07/12: o lugar da seta de ordenar em todo titulo (o do ImGui), ordenar nao muda largura; o nome da coluna
    // numerica com a margem dos valores e antes do lugar da seta (encostava na borda)
    // item 7: o nome cortado antes do lugar da seta (passava por cima dela ao estreitar a coluna). Dono 10/12: 5 px de
    // cada lado nas grades (o Schema fica com o dele) e o lugar da seta e o respiro da direita do titulo (14 px), a seta
    // a 3 px da linha; o TableHeader soma ao nome o mesmo lugar (o FramePadding.x vai a conta dele)
    try expectOrder("pub fn columnHeader(", &.{ "const pad = shim_table_cell_padding_x();", "const w_arrow: f32 = if (sortable) px(14) - pad else 0;", "ig.igPushStyleVarX(ig.ImGuiStyleVar_FramePadding, w_arrow - ig.igGetFontSize() * 0.65 + 0.5);", "ig.igTableHeader(label.ptr);", "if (arrow) |dir| smallArrow(", "cell_end - px(3)", "const end = cell_end - pad - w_arrow;", "ig.igPushClipRect(at, .{ .x = end, .y = bottom }, true);", "textSlice(label);", "ig.igPopClipRect();" });
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "ig.igPushStyleVar_Vec2(ig.ImGuiStyleVar_CellPadding, .{ .x = px(5 + 6), .y = pad.y });") != null); // Schema: + 6
    try expectOrder("pub fn drawGrid(", &.{ "if (mode != .plain) ig.igPushStyleVarX(ig.ImGuiStyleVar_CellPadding, px(5));", "ig.igBeginTable(", "const head = columnHeader(name, sort != null, arrow);" });
    inline for (.{ "ig.igSetCursorScreenPos(.{ .x = at.x - w_arrow", "if (new.col != cur.col) ig.igTableSetColumnWidthAutoSingle" }) |gone| try std.testing.expect(std.mem.indexOf(u8, ui_src, gone) == null);
    // as larguras da aba Dados sao do arquivo e da tabela (nome), nao da posicao na lista: outro arquivo mede de novo
    try expectOrder("pub fn drawData(", &.{ "ig.igPushID_Str(&app.loaded_path);", "ig.igPushID_StrStr(name.ptr, name.ptr + name.len);" });
    try std.testing.expect(std.mem.indexOf(u8, ui, "_ = columnHeader(tr(\"col_rows\"), false, null);") != null);
    // padrao 05/12: a base da lista de tabelas e das grades (branca no claro) ate embaixo, nao so atras das linhas
    inline for (.{ "pub fn drawGrid(", "pub fn drawTables(" }) |f| try expectOrder(f, &.{ "ig.igPushStyleColor_U32(ig.ImGuiCol_ChildBg, ig.igGetColorU32_Col(ig.ImGuiCol_TableRowBg, 1));", "ig.igBeginTable(", "ig.igPopStyleColor(1);" });
    // item 17: a caixa de marcar da grade pequena (13 px), como a do Rust e do Go (a do ImGui tem a altura da letra)
    try expectOrder("pub fn drawGrid(", &.{"if (widgets.smallCheckbox(\"##m\", &on)) sel.want_mark = r;"});
    try expectOrder("pub fn smallCheckbox(", &.{ "ig.igInvisibleButton(id,", "const box = px(13);", "choiceMark(ig.igGetWindowDrawList(),", "on.*, false);" });
    // 1.5.3: uma caixa so para a grade e os dialogos, com a borda de controle, como as outras 3
    try expectOrder("fn choiceMark(", &.{ "const box = px(13);", "ig.igGetColorU32_Col(ig.ImGuiCol_Border, 1);", "ig.ImDrawList_AddCircle(dl, c, box / 2, edge, 0, 1, 0);", "ig.ImDrawList_AddRect(dl, a, b, edge, px(2), 1, 0);", "if (on) ig.igRenderCheckMark(" });
    // relatorio 07/12, secao 4: caixas e opcoes com rotulo de 13 px (Preferencias, Colunas, "so as marcadas"), nenhuma
    // do ImGui (28 px); seta do Log aberto sem caixa, como a da barra; menu sem o anel de foco (no Rust e no Go so o
    // fundo muda); abas das Preferencias sem fundo (o fundo da aba e o da janela, nao o do dialogo): so o sublinhado
    try std.testing.expectEqual(0, std.mem.count(u8, ui, "ig.igCheckbox("));
    try std.testing.expectEqual(0, std.mem.count(u8, ui, "ig.igRadioButton_Bool("));
    try std.testing.expectEqual(0, std.mem.count(u8, ui, "igArrowButton("));
    // item 5: caixas, selecao de escopo e setas do Log no Tab (EnableNav); o InvisibleButton desenha o anel (um so)
    try expectOrder("fn choiceItem(", &.{ "const box = px(13);", "ig.igInvisibleButton(label,", "ig.ImGuiButtonFlags_EnableNav);", "choiceMark(dl, a, on, round);" });
    // dono 16/12: as opcoes das Preferencias na altura do texto, como as outras 3 (na do quadro a aba Geral passava dos
    // 800 px da janela e ganhava barra de rolagem; o x_dialogs confere a caixa); ao lado de botoes, a do quadro
    try expectOrder("pub fn radioItem(", &.{"return choiceItem(label, active, true, ig.igGetTextLineHeight());"});
    try expectOrder("fn prefsGeneral(", &.{"checkItem(tr(\"menu_show_null\"), &w.show_null, ig.igGetTextLineHeight());"});
    // spec_x_prefs (dono 16/12): Linhas e a caixa da aba Dados (rowsCombo) numa linha, nao 5 opcoes; o Enter da lista
    // aberta escolhe (nao e o OK); a caixa cabe na janela (o x_dialogs confere)
    try expectOrder("fn prefsGeneral(", &.{ "data_tab.rowsCombo(tr(\"prefs_rows\"), w.rows, &w.rows_open)", "faintLine();", "tr(\"menu_show_null\")" });
    try lacks(try between("fn prefsGeneral(", "fn prefsTerms("), &.{ "rowsLabel", "row_choices" });
    try expectOrder("pub fn drawPrefs(", &.{"ig.igIsKeyPressed_Bool(ig.ImGuiKey_KeypadEnter, false)) and !w.rows_open;"});
    try expectOrder("pub fn drawData(", &.{ "const limit_w = textWidth(rows_l) + gap + rowsComboWidth();", "if (rowsCombo(rows_l, app.limit, null)) |n| app.setLimit(n);" });
    try expectOrder("fn prefsTerms(", &.{ "checkItem(tr(\"terms_ignore_blank\"), &w.ignore.blank, ig.igGetTextLineHeight());", "checkItem(tr(\"terms_ignore_dash\"), &w.ignore.dash, ig.igGetTextLineHeight());" });
    try std.testing.expect(std.mem.indexOf(u8, ui, "igRenderNavCursor(") == null);
    try std.testing.expect(std.mem.indexOf(u8, ui, "\"##seg\", .{ .x = textWidth(label) + 2 * st.*.FramePadding.x, .y = ig.igGetFrameHeight() }, ig.ImGuiButtonFlags_EnableNav)") != null);
    for ([_][]const u8{ "\"##logtoggle\", .{ .x = fh, .y = fh }, ig.ImGuiButtonFlags_EnableNav)", "\"##logclose\", .{ .x = fh, .y = fh }, ig.ImGuiButtonFlags_EnableNav)" }) |k|
        try std.testing.expect(std.mem.indexOf(u8, ui, k) != null);
    try expectOrder("pub fn drawLogPanel(", &.{ "ig.igInvisibleButton(\"##logclose\",", "widgets.chevron(ig.igGetWindowDrawList(), ig.igGetItemRectMin(), ig.igGetItemRectMax(), false, close_col);", "app.setLogOpen(false);" });
    try expectOrder("pub fn drawMenu(", &.{ "ig.igPushStyleColor_U32(ig.ImGuiCol_NavCursor, 0);", "ig.igBeginMainMenuBar();" });
    // item 5: os 7 menus de clique direito e listas de botao tambem sem o anel (o item com o foco fica com o fundo); e os
    // dialogos (dono 10/12): o anel do ImGui fica a 2 px da borda (colado), o endDialog desenha um a 3 px
    try std.testing.expectEqual(9, std.mem.count(u8, ui, "ig.igPushStyleColor_U32(ig.ImGuiCol_NavCursor, 0);"));
    try std.testing.expectEqual(std.mem.count(u8, ui, "widgets.beginDialog("), std.mem.count(u8, ui, "defer widgets.endDialog();"));
    // 1.5.3: sem a faixa de titulo do ImGui; dono 16/12 (pedido 108, opcao 1): a nossa faixa (screen.dialogHead, que roda
    // em teste) no fundo da janela com a linha na borda de painel e o titulo nela; spec_x_prefs (dono 16/12): o x e o ✕
    // da amostra, posto pela tinta (shim_glyph_box) a 10 px da borda de dentro e com o meio 16 px abaixo do alto, o
    // clique de 24 px e 8 dos lados da tinta (o padding do botao do Rust); o x_dialogs confere na tela (xProblems)
    try expectOrder("pub fn beginDialog(", &.{ "ig.ImGuiStyleVar_WindowRounding, px(dialog_radius));", "ig.ImGuiWindowFlags_NoTitleBar", "ig.igPopStyleVar(2);", "if (shown) dialogHead(title, open);" }); // a caixa com o raio de 8 px das outras 3
    try expectOrder("fn dialogHead(", &.{ "shim_glyph_box(0x2715, &glyph);", ".x_right = px(dialog_x_right), .x_middle = px(dialog_x_middle), .x_pad = px(dialog_x_pad), .x_hit = px(dialog_x_hit) };", "dbm.screen.dialogHead(box, sizes, ig.igGetFontSize(), .{ .x = glyph[2] - glyph[0], .y = glyph[3] - glyph[1] });", "ig.ImGuiCol_WindowBg, 1), px(dialog_radius) - border, ig.ImDrawFlags_RoundTop);", "ig.igGetColorU32_Vec4(panel.*), 0, 0);", "ig.ImGuiCol_Text, 1), title, end);", "ig.igDummy(", "ig.igIsMouseHoveringRect(.{ .x = h.x_hit.x0, .y = h.x_hit.y0 }, .{ .x = h.x_hit.x1, .y = h.x_hit.y1 }, true)", "x_glyph, null);", "o.* = false;", "ig.igCloseCurrentPopup();" });
    try expectOrder("const x_glyph = ", &.{ "\"\\u{2715}\";", "const dialog_x_pad: f32 = 8;", "pub const dialog_x_right: f32 = 10;", "pub const dialog_x_middle: f32 = 16;", "pub const dialog_x_hit: f32 = 24;" });
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "0x2605, 0x2605, 0x2715, 0x2715, 0 };") != null); // o ✕ vem da fonte de simbolos
    try expectOrder("fn dialogHead(", &.{"dialog_x = .{ h.x, h.x_hit };"}); // o que o x_dialogs confere
    // o x sem SetCursorPos: com ele, a caixa que fecha no mesmo quadro (aviso de tela no --capture) dava o assert do ImGui
    try lacks(try between("fn dialogHead(", "pub const ring_gap"), &.{ "igSetCursorPos", "igInvisibleButton" });
    // dono 14/12: o botao com o foco (o padrao, Enter) sem anel, so a propria borda na TextDisabled; os outros itens, o anel
    // o botao com o foco tambem depois de um clique (o anel do ImGui so aparece pelo teclado), como o :focus de Go e Rust
    try expectOrder("pub fn endDialog(", &.{ "ig.igPopStyleColor(1);", "dialog_depth -|= 1;", "if (!dialog_button_focused and shim_nav_rect(&min, &max, &clip_min, &clip_max)) {", "const d = px(ring_gap + 2);", "ig.ImDrawList_AddRect(", "ig.igEndPopup();" });
    try expectOrder("pub fn sizedButton(", &.{ "const pressed = ig.igButton(label, .{ .x = w, .y = 0 });", "if (dialog_depth > 0 and ig.igIsItemFocused()) {", "ig.ImDrawList_AddRect(ig.igGetWindowDrawList(), ig.igGetItemRectMin(), ig.igGetItemRectMax(), ig.igGetColorU32_Col(ig.ImGuiCol_TextDisabled, 1), st.*.FrameRounding, st.*.FrameBorderSize, 0);", "dialog_button_focused = true;", "pub fn beginDialog(", "if (shown) dialog_depth += 1;", "dialog_button_focused = false;" });
    try expectOrder("pub fn tabItem(", &.{ "ig.ImGuiCol_TabSelected, ig.ImGuiCol_Tab, ig.ImGuiCol_TabDimmed, ig.ImGuiCol_TabDimmedSelected })", "ig.igPushStyleColor_U32(col, 0);", "ig.igBeginTabItem(", "ig.igPopStyleColor(4);" });
    // revisao 07/12 e dono 10/12: o Ctrl+Enter so vale na caixa do SQL; nos 3 campos de uma linha so o Enter sem Ctrl
    // age, como no Go e no Rust (abria o caminho, buscava ou filtrava e ainda rodava o SQL)
    try std.testing.expectEqual(3, std.mem.count(u8, ui, "if (plainEnter(ig.igInputTextWithHint(\"##"));
    try expectOrder("pub fn plainEnter(", &.{"return submitted and !ig.igIsKeyDown_Nil(ig.ImGuiMod_Ctrl);"});
    // a largura medida com todas as linhas da pagina nos quadros do ajuste (media so as da tela: clipper)
    try expectOrder("pub fn drawGrid(", &.{ "ig.ImGuiListClipper_Begin(clipper, count, -1);", "if (shim_table_fitting(table_id)) ig.ImGuiListClipper_IncludeItemsByIndex(clipper, 0, count);", "while (ig.ImGuiListClipper_Step(clipper))" });
    // Exibir > Ir para a lista de tabelas leva o foco a tabela escolhida (ou a primeira), como nas outras 3
    try expectOrder("pub fn drawTables(", &.{ "if (focus == i) {", "ig.igSetKeyboardFocusHere(0);", "if (selectable(\"##t\", chosen," });
    // o ImGuiIO e tipo opaco no cimgui: igGetIO_Nil().* nao compila no exe (o teste nao compila a interface)
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "igGetIO_Nil().*") == null);
    // dono 07/12: a espera da barra de baixo pela regra testada em screen.zig (tabela e pagina so depois de 1 s); 1.5.3,
    // como as outras 3: abrir na hora com a frase e o Cancelar, os outros so a barra (sem os segundos), a tabela que
    // carrega na linha embaixo da grade e o Enter na busca da caixa Colunas fecha
    try expectOrder("pub fn drawStatus(", &.{ "const opening = app.slot.busyWith(.open);", "ig.igGetTime() - app.busy_since > dbm.screen.busyShowsAfter(r.kind));", "if (waiting) drawWait(app, right_x - wait_w, gap, opening);" });
    // dono 17/12: a linha fina das outras 3 (trilha e indicador desenhados), nao a barra larga do ImGui
    try expectOrder("fn drawWait(", &.{ "const track = widgets.px(wait_track_h) / 2;", "ig.igGetColorU32_Vec4(style.mark), mark, 0);", "if (!opening) return;", "if (button(tr(\"cancel\"))) app.slot.cancel();" });
    // 17/12 (build 20): a trilha medida no <progress> nativo de Go e Rust: 6 px, o miolo e a borda dos 2 temas
    try expectOrder("const wait_track_h: f32 = 6;", &.{ "const wait_mark_h: f32 = 6;", "const wait_track_light: u24 = 0xEFEFEF;", "const wait_track_dark: u24 = 0x3B3B3B;", "const wait_edge_light: u24 = 0xD0D0D0;", "const wait_edge_dark: u24 = 0x5F5F5F;", "fn drawWait(", "ig.igGetColorU32_Vec4(style.rgb(edge_hex)), track, 1, 0);" });
    try lacks(try between("fn drawWait(", "pub fn loadingTable("), &.{"igProgressBar"});
    // dono 17/12: as caixas de Colunas no minimo da do Go (160 px e o vao de 12), do nome mais longo quando ele e maior
    try expectOrder("const column_cell_min: f32 = 160;", &.{ "const column_cell_gap: f32 = 12;", "px(column_cell_min + column_cell_gap));" });
    try expectOrder("fn drawData(", &.{ "const loading = app.loadingTable(false);", "i18n.fmt(&cb, \"busy_loading\", .{table})", "drawGrid(\"##data\"," });
    // 1.5.11: a grade sem linhas diz o motivo (depois do fundo do endRows, que o cobria) e o rodape "mostrando 0 de 0"
    try expectOrder("fn drawData(", &.{ "app.data_sel.empty_text = if (narrowed or app.shown_only) tr(\"empty_no_match\") else tr(\"empty_no_rows\");", "on_page == 0 and narrowed", "drawGrid(\"##data\"," });
    try expectOrder("pub fn drawGrid(", &.{ "widgets.endRows();", "widgets.emptyText(sel.empty_text);" });
    // toda grade (Dados, Schema, SQL, Pesquisa Avancada) mede de novo com outra tabela ou resultado: o GridSel volta a .{}
    try expectOrder("pub fn drawGrid(", &.{ "const table_id = ig.igGetID_Str(id);", "if (sel.fresh) shim_table_reset(table_id);", "sel.fresh = false;", "ig.igBeginTable(id," });
    try expectOrder(".select => if (out.err == null) {", &.{ "app.clearTable();", "app.takeTable(&out," });
    try expectOrder("pub fn clearTable(", &.{ "app.data_sel = .{};", "app.schema_sel = .{};" });
    try expectOrder("pub fn clearTerms(", &.{"app.terms_sel = .{};"});
    try expectOrder("pub fn clearResult(", &.{"app.result_sel = .{};"});
    // o F5 da mesma tabela mantem as larguras da aba Dados (decisao D3), como no Go e no Rust (revisao 15/12)
    // e as do Schema com as ocultas dele; uma medida pendente continua; outro idioma as zera, como nas outras 3 (15/12)
    try expectOrder("app.takeTable(&out, if (keep != null)", &.{ "std.ascii.eqlIgnoreCase(app.db.table_names[i], k.table)) {", "app.data_sel.fresh = k.data_fresh;", "app.schema_sel.fresh = k.schema_fresh;", "app.schema_sel.hidden = k.schema_hidden;" });
    try expectOrder("pub fn keepView(", &.{ ".schema_hidden = app.schema_sel.hidden", ".data_fresh = app.data_sel.fresh", ".schema_fresh = app.schema_sel.fresh" });
    try expectOrder("if (app.want_lang) |l| {", &.{ "if (l != i18n.lang) {", "app.schema_sel = .{};", "k.schema_hidden = .empty;", "k.schema_fresh = true;", "i18n.lang = l;" });
    try expectOrder(".terms_page => if (out.err == null) {", &.{"app.terms_sel = .{};"});
    try expectOrder("fn drawTermsResult(", &.{"if (app.loadingTable(true)) |table| i18n.fmt(&rlb, \"busy_loading\", .{table})"});
    try expectOrder("\"##colfilter\"", &.{ "ig.ImGuiInputTextFlags_EnterReturnsTrue", "or dialogKeyClose() or search_enter) ig.igCloseCurrentPopup();" });
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "busy_elapsed") == null);
    // item 11: Colunas encostado na borda da grade
    try expectOrder("fn drawData(", &.{ "const slack = @max(0, ig.igGetCursorScreenPos().x + ig.igGetContentRegionAvail().x - edge) + 1;", "widgets.rightAlign(buttonWidth(tr(\"columns_button\")), 0);", "columnsButton(&app.data_sel);" });
    try expectOrder("fn drawCancelOpen(", &.{ "dbm.screen.escAsksOpen(", "igOpenPopup_Str(title, 0)", "\"cancel_open_ask\"", "yesNoButtons();", "dbm.screen.openAskStep(asking, answer.yes, answer.no or esc or !open)", "if (step.cancel) app.slot.cancel();" });
    // 1.5.3: Sim e Nao num lugar so (cancelar a abertura e substituir arquivos), Nao com o foco
    try expectOrder("pub fn yesNoButtons(", &.{ "widgets.buttonGap();", "tr(\"yes\")", "tr(\"no\")", "focusOnAppear();" });
    try expectOrder("pub fn drawReplace(", &.{ "\"overwrite_many\"", "yesNoButtons();" });
    try std.testing.expect(std.mem.indexOf(u8, ui, "app.drawCancelOpen();") != null);
    // Preferencias aberta a partir da aba Pesquisa Avancada: no quadro em que a janela aparece a aba que o ImGui ainda
    // mostra nao troca a pedida (abria na Geral; o x_dialogs do --capture confere executando: prefs_terms)
    try std.testing.expectEqual(2, std.mem.count(u8, ui, "if (!first) w.tab = ."));
    // gemeas: abrindo um arquivo, Abrir... espera (botao, os 2 itens do menu, Ctrl+O, Enter no caminho), como nas
    // outras 3; a exportacao cancelada e o aviso com o nome do arquivo (screen.exportCanceled)
    try expectOrder("ig.igBeginDisabled(app.opening());", &.{ "if (sizedButton(tr(\"open\"), bw, false)) app.want_browse = true;", "ig.igEndDisabled();" });
    // 1.5.1 (auditoria): Abrir o caminho digitado tambem so com um caminho no campo, como no Python e no Tauri
    // 1.5.2: so aspas no campo e campo vazio (a mesma limpeza do Enter: query.cleanPath)
    try expectOrder("tr(\"menu_open\"), \"Ctrl+O\", false, !app.opening())", &.{ "const typed = query.cleanPath(zstr(&app.path)).len > 0;", "tr(\"menu_open_typed\"), null, false, !app.opening() and typed)", "if (chord(ctrl | ig.ImGuiKey_O) and !app.opening()) app.want_browse = true;" });
    try expectOrder("pub fn openTyped(", &.{ "if (app.opening()) return;", "query.typedPath(p)" });
    try expectOrder("pub fn fail(", &.{ "if (err == error.Canceled and app.slot.req.kind == .export_) {", "dbm.screen.exportCanceled(&sb, app.slot.req.destPath())", "logEventShort(.warn," });
}

// a espera parada (review 30/11) e o +32 px dos botoes rodam em screen.zig ("idle: ...", "same button width: ...")
test "review 30/11: 200 px measured against the 18.6 font (14 px letter), not 14" {
    const ui = ui_src;
    try std.testing.expect(std.mem.indexOf(u8, ui, "app.terms_share, px(80))") != null); // dono 13/12: 80 px nas 3 caixas
    try std.testing.expect(std.mem.indexOf(u8, ui, "igGetFontSize() / 14") == null);
    try std.testing.expectEqual(2, std.mem.count(u8, ui, "font_size_100 * scale")); // interface e simbolos
}

test "owner 13/12: search, found and not found share the height (dividers, 80 px each at least), the same in the 4" {
    try expectOrder("fn drawTerms(", &.{ "dbm.screen.shareHeights(", "app.terms_share, px(80));", "const box_h = h[0];", "\"##terms\"", "dragShare(h, 0, dy0, px(80))", "const nf_box_h = h[2];", "const area_h = h[1] +", "dragShare(h, 1, dy1, px(80))", "\"##notfound\"" });
}

// qual exportacao tem o titulo roda em screen.zig ("review 1.4.1: the save box ..."); aqui a caixa do sistema (Win32,
// modal: nao abre num teste) que o recebe
test "review 1.4.1: the save box of the Advanced Search report has its title, as Python, Go and Tauri" {
    const ui = ui_src;
    try std.testing.expect(std.mem.indexOf(u8, ui, "dialog.pick(app.io, dkind, app.hwnd, box_title, initial, &path_buf)") != null);
    const dlg = @embedFile("dialog.zig");
    try std.testing.expect(std.mem.indexOf(u8, dlg, ".lpstrTitle = if (tn > 0) &title_w else null,") != null);
    try std.testing.expectEqual(2, std.mem.count(u8, dlg, ".lpstrTitle = if (tn > 0) &title_w else null,")); // pick e pickSave
}

// o relatorio com 0 tabelas (2.3) e o Enter com o foco no Cancelar (2.2) rodam em screen.zig; aqui os botoes que o
// estado do relatorio liga (os 3, dentro do mesmo BeginDisabled) e o resto, estatico
test "review 1.4.1: the report state covers Export..., Copy Data and Save; SQL tab without the result filter, neutral buttons" {
    const ui = ui_src;
    try std.testing.expect(std.mem.indexOf(u8, ui, "termsReportMenu(has_db and app.terms_res != null)") == null);
    try expectOrder("fn drawTerms(", &.{ "const has_res = app.termsButtons().report;", "ig.igBeginDisabled(!has_res);", "sizedButton(tr(\"export_button\"), bw, false)", "sizedButton(tr(\"copy_rows\"), bw, false)", "sizedButton(tr(\"btn_save\"), bw, true)", "ig.igEndDisabled();" });
    // 1.4.1 b: a aba SQL como a do Python: SQL, Executar com a mensagem, o resultado; sem o filtro do resultado
    // (##rfilter, rows_match) e sem Colunas na aba (antes: o filtro descontava Colunas e a contagem)
    try expectOrder("fn drawSql(", &.{ "\"##sql\"", ".{ .x = -1, .y = px(app.sql_box_h) }", "sizedButton(tr(\"run\"), sameWidth(), false)", "app.sql_msg.draw()", "widgets.dividerLine(\"##sql_div\")", "drawGrid(\"##result\", g, null, &app.result_sel, null," });
    const sql_at = std.mem.indexOf(u8, ui, "fn drawSql(").?;
    const sql_fn = ui[sql_at .. std.mem.indexOfPos(u8, ui, sql_at + 1, "\n    fn ") orelse ui.len];
    for ([_][]const u8{ "##rfilter", "rows_match", "search_rows", "columnsButton(", "columns_button" }) |gone| try std.testing.expect(std.mem.indexOf(u8, sql_fn, gone) == null);
    for ([_][]const u8{ "result_filter", "result_rows", "refilter(" }) |gone| try std.testing.expect(std.mem.indexOf(u8, ui, gone) == null);
    // Colunas, setas de pagina, chips de filtro e Executar: botao comum (neutro); o azul so no sizedButton primary
    try std.testing.expectEqual(1, std.mem.count(u8, ui, "igPushStyleColor_Vec4(ig.ImGuiCol_Button,"));
    // 1.5.1 (auditoria): Executar desligado com a caixa vazia, como nas outras 3
    try expectOrder("fn drawSql(", &.{ "ig.igBeginDisabled(running or !app.hasSql());", "if ((sizedButton(tr(\"run\"), sameWidth(), false) or enter) and app.hasSql())" });
    // 1.5.2: Exibir > Executar SQL desligado na aba Pesquisa Avancada, como no Python
    try expectOrder("if (ig.igBeginMenu(view_l", &.{"tr(\"menu_run_sql\"), \"Ctrl+Enter\", false, has_db and app.hasSql() and app.tab != .terms)"});
    // 1.5.0: Modelos... a esquerda do Executar, na largura comum; o menu so poe o modelo na caixa (nunca executa)
    try expectOrder("fn drawSql(", &.{ "\"##sql\"", "sizedButton(tr(\"templates\"), sameWidth(), false)", "\"##sql_templates\"", "app.insertTemplate(tp[1])", "sizedButton(tr(\"run\"), sameWidth(), false)" });
    try expectOrder("fn insertTemplate(", &.{ "query.withTemplate(", "app.focus_sql = true;" });
    try expectOrder("fn drawTerms(", &.{ "\"terms_mode\"", "\"terms_lines\"", "dbm.screen.matchName(app.terms_match)", "tr(\"scope_all\")", "sizedButton(tr(\"terms_clear\"), bw, false)" }); // o nome do modo num lugar so (A46)
    // setas de pagina na largura delas, neutras (false = sem o azul do primary; dono 10/12: altura da linha de baixo)
    // o chip de filtro: botao comum sem rotulo e o texto por cima (um "##" do valor nao corta o texto, 1.5.3)
    for ([_][]const u8{ "if (ig.igButton(\"##filter\", .{ .x = chip_w, .y = 0 }))", "chip.ptr, chip.ptr + chip.len);", "widgets.sizedButton(prev_l, arrow_w, false)", "widgets.sizedButton(next_l, arrow_w, false)", "if (button(tr(\"columns_button\")))" }) |s|
        try std.testing.expect(std.mem.indexOf(u8, ui, s) != null);
}

// Liga o desenho as decisoes: o que cada uma faz e testado rodando screen.zig (e terms.zig, log.zig); aqui so que
// main.zig chama a funcao testada em vez de ter a sua propria copia da regra
test "static: the drawing calls the decisions that screen.zig tests by running them" {
    const ui = ui_src;
    for ([_][]const u8{
        "return dbm.screen.commonWidth(&dbm.screen.same_keys, textWidth, px(32), 0);",
        "return dbm.screen.dialogWidth(keys, textWidth, px(32));",
        "const bw = dbm.screen.exportScopeWidth(app.total, textWidth, px(32));",
        "return dbm.screen.hasTermsReport(if (app.terms_res) |*r| r else null);",
        "termsReportMenu(has_db and app.hasTermsReport())",
        "ig.igBeginDisabled(!app.termsButtons().clear);",
        "ig.igBeginDisabled(!app.termsButtons().search);",
        "ig.igBeginDisabled(!app.termsButtons().copy_missing);",
        "app.terms_counted = dbm.terms.countBox(app.gpa, text, app.terms_ignore) catch return;",
        "const at_start = dbm.screen.start(&app.prefs);",
        "app.terms_scope = at_start.terms_scope;",
        "switch (dbm.screen.searchStep(app.scope, zstr(&app.search))) {",
        "if (!dbm.screen.scopeApplied(s, zstr(&app.search), zstr(&app.applied_search),",
        "switch (dbm.screen.refresh(zstr(&app.loaded_path))) {",
        "const file = dbm.screen.exportFileName(&file_buf, kind, loaded, zstr(&app.opened_file),",
        "const box_title = dbm.screen.saveBoxTitle(kind);",
        "const line = dbm.screen.errorLine(&sb, &fb, err, msg == &app.sql_msg, app.db.lastError(), open_path, app.slot.req.kind == .terms);",
        "logEventShort(if (line.warn) .warn else .err, line.full, msg.text(), line.sql);",
        "if (out.err == null) alert.clearSql();",
        "if (idle.waits(app.slot.busy(), capture != null)) {",
        "idle.frame(waited);",
        "const icon = about.icon(app.about_icon != 0, widgets.ui_scale);",
        "app.about_icon = aboutIcon(init.gpa, @intFromFloat(dbm.about.icon(true, scale).size));",
        "const h = dbm.screen.dialogHead(box, sizes,", // pedido 108: a faixa de titulo dos dialogos
    }) |call| if (std.mem.indexOf(u8, ui, call) == null) {
        std.debug.print("main.zig does not call: {s}\n", .{call});
        return error.NotCalled;
    };
    // Preferencias: o Enter aceita antes das caixas (marcava a caixa com o foco e fechava)
    try expectOrder("fn drawPrefs(", &.{ "if (dbm.screen.prefsOk(false, enter, w.button_focus)) {", "app.applyPrefs(w.*);", "if (tab == .general) prefsGeneral(app, w) else prefsTerms(w);" });
    // Preferencias: o foco do Cancelar neste quadro decide o Enter do proximo (prefsOk)
    try expectOrder("fn drawPrefs(", &.{ "dbm.screen.prefsOk(sizedButton(tr(\"ok\"), bw, false), enter, w.button_focus)", "const cancel = sizedButton(tr(\"cancel\"), bw, false);", "w.button_focus = ig.igIsItemFocused() or w.choose_focus;", "w.choose_focus = false;" });
    // item 5: Enter com o foco no Escolher... e do botao (abria a pasta e fechava as Preferencias)
    try expectOrder("fn prefsGeneral(", &.{ "if (sizedButton(tr(\"prefs_choose\"), bw, false)) app.want_pick_default_dir = true;", "w.choose_focus = ig.igIsItemFocused();" });
    // 1.5.3 (dono 14/12): o que cada comparacao faz, na dica das duas opcoes, como Python, Go e Rust
    try expectOrder("fn prefsTerms(", &.{ "tr(\"match_whole\")", "itemTooltip(tr(\"match_tip\"));", "tr(\"match_contains\")", "itemTooltip(tr(\"match_tip\"));" });
}

test "no database open: only the no_db text, disabled, in the middle of the area; not while a file opens" {
    try expectOrder("if (!app.opening() and app.db.isOpen()) {", &.{ "app.drawContent();", "} else {", "if (!app.opening()) {", "const text = tr(\"no_db\");", "(ig.igGetWindowWidth() - textWidth(text)) / 2", "(content_h - ig.igGetTextLineHeight()) / 2", "ig.igTextDisabled(\"%s\", text.ptr);", "ig.igDummy(.{ .x = 1, .y = content_h });", "if (app.prefs.log_open) {" });
}

test "row counts: a user request stops the count and it starts again last, after the request; a count that ended whole is not due again" {
    try expectOrder("if (dbm.screen.userWaits(app) and app.slot.busyWith(.counts)) {", &.{ "app.slot.stopCounts();", "app.counts_due = true;", "} else if (app.counts_due) {", "app.start(.counts);" });
    try expectOrder("if (out.err == null and out.counts.len == app.db.table_names.len) {", &.{ "app.counts_due = false;", "if (out.err) |e| if (e == error.Canceled) return;" });
}

test "owner 10/12: control border on buttons and text boxes, panel border on frames, menus, tips and dialogs; 16 px sides" {
    // a borda de controle e a do tema (ImGuiCol_Border: a mais fraca com contraste 3 nos 2 fundos); a de painel, a de antes
    for ([_][]const u8{ "const dark_control_border: u24 = 0x677080;", "const light_control_border: u24 = 0x8690A0;", "const dark_panel_border: u24 = 0x3A414B;", "const light_panel_border: u24 = 0xD5D9E0;", ".{ ig.ImGuiCol_Border, dark_control_border, 1 }", ".{ ig.ImGuiCol_Border, light_control_border, 1 }" }) |need|
        try std.testing.expect(std.mem.indexOf(u8, ui_src, need) != null);
    // o ImGui desenha a borda de uma janela dentro do Begin dela: todo Begin de janela com borda (filho com moldura, popup,
    // dialogo, barra de menus, janela principal, lista do Linhas, dica, menu padrao do cabecalho) tem a de painel posta
    // ate 3 linhas antes; os submenus (BeginMenu) abrem dentro de um destes, que ainda a tem
    const begins = [_][]const u8{ "igBeginPopup", "igBeginMainMenuBar(", "igBegin(\"", "igBeginCombo(", "igSetTooltip(", "igSetItemTooltip(", "igTableGetColumnCount(" };
    var prev = [3][]const u8{ "", "", "" };
    var sites: usize = 0;
    var lines = std.mem.splitScalar(u8, ui_src, '\n');
    while (lines.next()) |line| : (prev = .{ prev[1], prev[2], line }) {
        if (std.mem.startsWith(u8, std.mem.trimStart(u8, line, " "), "//")) continue;
        var window = std.mem.indexOf(u8, line, "igBeginChild_Str(") != null and std.mem.indexOf(u8, line, "ChildFlags_Borders") != null;
        for (begins) |b| window = window or std.mem.indexOf(u8, line, b) != null;
        if (!window) continue;
        sites += 1;
        const pushed = for (prev) |p| {
            if (std.mem.indexOf(u8, p, "pushPanelBorder();") != null) break true;
        } else false;
        if (!pushed) std.debug.print("no panel border before: {s}\n", .{line});
        try std.testing.expect(pushed);
    }
    try std.testing.expectEqual(18, sites); // dono 17/12: - a lista dos encontrados (dentro da moldura so deles); 1.5.3: - a moldura externa do painel de tabelas, + widgets.emptyFrame (as caixas vazias da Pesquisa e do SQL), - o menu padrao do ImGui no Schema (dono 14/12: o nosso menu em toda grade)
    // a caixa do Linhas e um controle: sem a borda do ImGui (a de painel, posta para a lista), com a de controle por cima
    try expectOrder("fn drawData(", &.{ "ig.igPushStyleVar_Float(ig.ImGuiStyleVar_FrameBorderSize, 0);", "ig.igBeginCombo(\"##limit\",", "ig.ImDrawList_AddRect(dl, at, .{ .x = at.x + combo_w, .y = at.y + fh }, ig.igGetColorU32_Col(ig.ImGuiCol_Border, 1)," });
    // dono 10/12: 16 px dos lados nas 4 (painel das tabelas, grade, barra de cima, caixa da barra de status): a margem da
    // janela principal; as janelas dentro dela ficam com a de sempre
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "pub const side: f32 = 16;") != null);
    try expectOrder("pub fn draw(app: *App)", &.{ "ig.igPushStyleVar_Vec2(ig.ImGuiStyleVar_WindowPadding, .{ .x = px(style.side), .y = ig.igGetStyle().*.WindowPadding.y });", "ig.igBegin(\"##main\"", "ig.igPopStyleVar(1);" });
}

// O texto de ui_src de `start` ate `end` (null: o fim de ui_src)
fn between(start: []const u8, end: ?[]const u8) ![]const u8 {
    const from = std.mem.indexOf(u8, ui_src, start) orelse return error.NotFound;
    return ui_src[from..if (end) |e| std.mem.indexOfPos(u8, ui_src, from, e) orelse return error.NotFound else ui_src.len];
}

fn lacks(text: []const u8, gone: []const []const u8) !void {
    for (gone) |g| if (std.mem.indexOf(u8, text, g) != null) {
        std.debug.print("still there: {s}\n", .{g});
        return error.Present;
    };
}

// matriz F05/F56/F53 (Z): a linha de baixo e o numero das linhas leem o que a grade mostra (so muda quando a pagina ou a
// tabela chega), nao o pedido em andamento; o nome longo sem espaco quebra a linha, nunca "…", e a grade encolhe
test "Z F05 F56 F53: the line under the grid follows the page that arrived and wraps a long name" {
    const data = try between("pub fn drawData(", "// Escopo da busca ao lado da caixa");
    try lacks(data, &.{ "app.page * app.limit", "if (app.only_marked) 0", "fitLine(", "tooltip(count_line" });
    try expectOrder("pub fn drawData(", &.{ "app.marked_top;", "app.shown_offset + 1", "ig.igCalcTextSize(count_line.ptr", "const count_h = ", "drawGrid(\"##data\"", "ig.igPushTextWrapPos(ig.igGetCursorPosX() + wrap_w);", "textSlice(count_line);" });
    try expectOrder("pub fn apply(app: *App, result: worker.Out)", &.{ ".reload => if (out.err == null) {", "app.shown_offset = app.slot.req.offset;", "app.shown_only = app.slot.req.only_marked;" });
    try expectOrder("pub fn takeTable(", &.{ "app.data = out.data;", "app.shown_offset = 0;", "app.page = 0;", "app.page_at = null;", "app.shown_only = false;" }); // o F5 na pagina 1, como o Python (PR 36)
}

// matriz F28 F31 F10 F22 F57 F64 (Z): titulos sempre a esquerda (so a celula numerica vai a direita), o par colado com uma
// borda so, a ultima coluna na largura do conteudo, "Linhas" no texto normal, o Schema (so ele) com 6 px a mais, as
// abas Schema, SQL e Pesquisa Avancada sem barra de rolagem por fora
test "Z F28 F31 F10 F22 F57 F64: headers on the left, joined pair with one border, last column not stretched" {
    try lacks(try between("pub fn columnHeader(", "pub fn chevron("), &.{ "right", "end - textWidth(label)" });
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "columnHeader(name, c < g.num_cols") == null);
    try expectOrder("pub fn segmented(", &.{ "ig.igSameLine(0, 0);", "ig.igSetCursorPosX(ig.igGetCursorPosX() - 1);", "ImDrawFlags_RoundLeft", "ImDrawFlags_RoundRight", "ImDrawFlags_RoundNone" });
    try lacks(try between("pub fn drawGrid(", "const clipper ="), &.{ "WidthStretch", "SizingStretch" });
    try expectOrder("pub fn drawGrid(", &.{ "ImGuiTableFlags_Resizable", "ImGuiTableFlags_SizingFixedFit", "NoResize" });
    try lacks(try between("ig.igAlignTextToFramePadding();\n    textSlice(rows_l);", "ig.igBeginCombo(\"##limit\""), &.{ "StyleColor", "TextDisabled" });
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "return @max(ig.igTableGetHeaderRowHeight(), px(header_px));") != null); // F27: titulo de 28 px
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "pub const header_px: f32 = 28;") != null); // 1.5.4: num nome so (fitRows)
    try std.testing.expectEqual(2, std.mem.count(u8, ui_src, "widgets.headerHeight()")); // grade (o Schema tambem, dono 14/12) e lista de tabelas
    try std.testing.expectEqual(1, std.mem.count(u8, ui_src, "px(5 + 6)"));
    // Schema e SQL: bottom 0; a da Pesquisa Avancada tambem, com a coluna das marcas desde a 1.5.11
    try std.testing.expectEqual(2, std.mem.count(u8, ui_src, ", 0, null, 1);"));
    try std.testing.expectEqual(1, std.mem.count(u8, ui_src, ", 0, .{ .marks = &app.term_marks, .table = hit.table }, 1);"));
    try expectOrder("pub fn drawGrid(", &.{ "const below = @max(bottom, ig.igGetStyle().*.ItemSpacing.y);", "const height = -(below + strip);" });
}

// matriz F12 F45 F46 F47 F48 F61 (Z): a lista abre larga o bastante, o teclado do ImGui ligado (setas, Tab ate o titulo,
// Enter ou Espaco), a celula do Schema escolhida/copiada/menu pelo mesmo drawGrid, a largura arrastada vale ate trocar de tabela
test "Z F12 F45 F46 F47 F48 F61: panel width by gridtools, keyboard navigation on, Schema grid shares the cell code" {
    // 1.5.3 (dono 14/12): a regra unica das 4 (gridtools.tablesListWidth), refeita quando a janela muda de largura
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "app.tables_w = gt.tablesListWidth(gt.tablesListNeeded(") != null);
    try expectOrder("if (vp.*.WorkSize.x != app.tables_win_w) {", &.{ "const fit = gt.tablesListWidth(ig.igGetWindowWidth(), vp.*.WorkSize.x);", "widgets.shim_set_window_width(widgets.currentWindow(), fit);" });
    try std.testing.expect(std.mem.indexOf(u8, @embedFile("shim.c"), "ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;") != null);
    try expectOrder("pub fn columnHeader(", &.{ "ig.igTableHeader(label.ptr);", "ig.igIsItemFocused() and menuKey()" }); // titulo: item com foco, Enter ou Espaco o aciona
    try expectOrder("pub fn drawGrid(", &.{ "ImGuiTableFlags_Sortable", "selectable(\"##cell\", selected, 0)", "igIsKeyChordPressed_Nil(ig.ImGuiMod_Ctrl | ig.ImGuiKey_C)", "igBeginPopup(\"##copy\"" });
    try expectOrder("fn drawContent(", &.{ "\"tab_schema\"", "drawGrid(\"##schema\", g, null, &app.schema_sel, null, .plain, &app.prefs, table," });
    // dono 14/12: o menu do cabecalho (Ajustar, Ocultar, Colunas..., Mostrar todas, a lista) em toda grade, o Schema tambem
    try lacks(try between("pub fn drawGrid(", "\"Colunas de <tabela>\""), &.{ "can_hide", "igTableHeadersRow", "igTableGetColumnName_Int" });
    try expectOrder("pub fn hiddenNow(", &.{".schema => hiddenText(buf, &app.schema_sel,"});
    try expectOrder("pub fn drawData(", &.{ "ig.igPushID_Str(&app.loaded_path);", "ig.igPushID_StrStr(name.ptr, name.ptr + name.len);" }); // o ID da tabela guarda a largura arrastada
}

// matriz F39 F41 (Z): o filtro da lista diz "Filtrar N tabelas" (sem titulo) e o Access convertido "Aberto via X, convertido
// para SQLite", nos 3 idiomas com o texto do Go; a barra escolhe a frase pelo leitor
test "Z F39 F41: filter hint and Access converted status, as the Go catalog" {
    inline for (.{ .{ i18n.catalogs[0], "Filter {d} tables", "Opened via {s}, converted to SQLite" }, .{ i18n.catalogs[1], "Filtrar {d} tabelas", "Aberto via {s}, convertido para SQLite" }, .{ i18n.catalogs[2], "Filtrar {d} tablas", "Abierto con {s}, convertido a SQLite" } }) |c| {
        try std.testing.expectEqualStrings(c[1], c[0].filter_tables);
        try std.testing.expectEqualStrings(c[2], c[0].source_via_converted);
    }
    try expectOrder("pub fn sourceText(", &.{ "src.isAccess()) i18n.fmt(buf, \"source_via_converted\"", "i18n.fmt(buf, \"source_via\"" });
    try lacks(try between("pub fn drawTables(", "\n}\n"), &.{"TextDisabled"});
}

// a gravacao e o texto rodam em exporter.zig, worker.zig e screen.zig; os 3 caminhos na tela, com teclas de verdade, nos
// passos x_wide_* do --capture
test "owner 28/12: integers past 64 bits: the question, its 3 answers and the save that starts again with the same request" {
    try expectOrder(".export_ => { // o resto", &.{ "r.wide_choice = app.want_wide;", "app.want_wide = null;" });
    try expectOrder("else if (out.err.? == error.WideIntegers) {", &.{ "app.ask_wide = app.slot.progress.wide;", "return;", "app.saving = false;" });
    try expectOrder("pub fn drawWide(", &.{ "if (app.exit_ask != null) null", "tr(\"wide_limit\"), tr(\"wide_text\"), tr(\"cancel\")", "dbm.screen.wideText(&mb, w)", "app.want_wide = if (c == 0) .limit else .text;", "app.saving = false;", "app.exit_save = false;", "app.fail(&app.status, error.Canceled);", "app.ask_wide = null;" });
    try expectOrder("fn choiceBody(", &.{"if (i == 0) focusOnAppear();"}); // o maior valor: Enter
    try expectOrder("if (app.slot.busy() or app.db.conn == null) return;", &.{ "if (app.ask_wide != null) return;", "if (app.want_wide != null) return app.start(.export_);", "if (app.want_close) {" });
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "app.drawWide();") != null);
}

// pergunta de sair com o Access convertido nao salvo: a caixa de 580 px com o texto em 538 (1 linha em en/es, dono 13/12)
test "Z exit question: 580 px box, text breaks at 538, height by content" {
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "pub const exit_box_w: f32 = 580;") != null and std.mem.indexOf(u8, ui_src, "pub const exit_text_w: f32 = 538;") != null);
    // janela estreita: a caixa a 16 px das bordas e o texto quebra antes
    try expectOrder("pub fn drawExit(", &.{ "const box_w = @min(px(exit_box_w), ig.igGetMainViewport().*.Size.x - 2 * px(16));", "ig.igSetNextWindowSize(.{ .x = box_w, .y = 0 }, ig.ImGuiCond_Always);", "widgets.beginDialog(title, &open, 0)", "ig.igPushTextWrapPos(@min(px(20 + exit_text_w), box_w - px(22)));", "ig.igPopTextWrapPos();", "widgets.buttonGap();", "sizedButton(back_l, bw, false)" });
    try lacks(try between("pub fn drawExit(", "\n}\n"), &.{ "AlwaysAutoResize", "igGetFontSize() * 30" });
    // dono 16/12 16h30: as duas perguntas ao sair com a faixa de titulo, como toda caixa (o "sem faixa" das 15h saiu); a
    // do Access nao salvo: "Banco nao salvo" e a pergunta curta (i18n.zig), com o nome longo na captura (x_dialogs confere
    // a frase numa linha: screen.oneLine)
    try lacks(ui_src, &.{"headless"});
    try expectOrder("pub fn drawExit(", &.{ "if (!widgets.beginDialog(title, &open, 0)) {", "else if (capture_on) dbm.capture.exit_source", "\"exit_text\", .{std.fs.path.stem(source)}" });
}
