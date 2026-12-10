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
// Titulo com o arquivo aberto (o do Python): "<arquivo> - mdb2sql 1.5.2 - Zig"; sem arquivo, window_title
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
// licenca, links. "Versão 1.5.2 - commit <40 digitos> - 2026-11-26"; fora do build oficial: "Versão 1.5.2 - dev"
pub const title_line = "MDB2SQL (Zig)";

pub fn versionText(buf: []u8, commit: []const u8, date: []const u8) []const u8 {
    if (commit.len == 0) return i18n.fmt(buf, "about_version_dev", .{version});
    return i18n.fmt(buf, "about_version", .{ version, commit, date });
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
pub fn linesFor(bufs: *[4][200]u8, build_commit: []const u8, date: []const u8, imgui: []const u8, glfw: [3]c_int, duckdb: []const u8) [7][]const u8 {
    return .{
        title_line,
        versionText(&bufs[0], build_commit, date),
        runtimeText(&bufs[1], imgui, glfw),
        toolsText(&bufs[2], duckdb),
        i18n.tr("about_odbc"),
        i18n.fmt(&bufs[3], "about_author_line", .{author}),
        i18n.tr("about_license_line"),
    };
}

// As linhas deste exe: o commit e a data do build oficial (build options; fora dele, "dev")
pub fn linesNow(bufs: *[4][200]u8, imgui: []const u8, glfw: [3]c_int, duckdb: []const u8) [7][]const u8 {
    return linesFor(bufs, options.commit, options.build_date, imgui, glfw, duckdb);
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
    try std.testing.expectEqualStrings("mdb2sql 1.5.2 - Zig", window_title); // muda junto com build.zig.zon
    // com arquivo aberto o nome vem antes; sem arquivo, so o titulo
    var b: [128]u8 = undefined;
    try std.testing.expectEqualStrings("mdb2sql_test.mdb - mdb2sql 1.5.2 - Zig", windowTitleFor(&b, "mdb2sql_test.mdb"));
    try std.testing.expectEqualStrings("mdb2sql 1.5.2 - Zig", windowTitleFor(&b, ""));
    var tiny: [8]u8 = undefined;
    try std.testing.expectEqualStrings("mdb2sql 1.5.2 - Zig", windowTitleFor(&tiny, "um nome longo demais.accdb"));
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
    try std.testing.expectEqualStrings("Versão " ++ version ++ " - dev", versionText(&bb, "", ""));
    const c40 = "5faa7b68d93a7e8eef8215a694be2857e4b720c3"; // 40 digitos
    try std.testing.expectEqualStrings("Versão " ++ version ++ " - commit " ++ c40 ++ " - 2026-11-26", versionText(&bb, c40, "2026-11-26"));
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
    const cases = [_]struct { lang: i18n.Lang, want: [7][]const u8 }{
        .{ .lang = .en, .want = .{ "MDB2SQL (Zig)", "Version " ++ version ++ " - commit " ++ c40 ++ " - 2026-11-30", runtime, "Tools: " ++ tools, "ODBC driver support, if installed.", "Author: Mauricio Menon", "License: GPLv2" } },
        .{ .lang = .pt_br, .want = .{ "MDB2SQL (Zig)", "Versão " ++ version ++ " - commit " ++ c40 ++ " - 2026-11-30", runtime, "Ferramentas: " ++ tools, "Suporte ao driver ODBC, caso instalado.", "Autor: Mauricio Menon", "Licença: GPLv2" } },
        .{ .lang = .es, .want = .{ "MDB2SQL (Zig)", "Versión " ++ version ++ " - commit " ++ c40 ++ " - 2026-11-30", runtime, "Herramientas: " ++ tools, "Soporte del controlador ODBC, si está instalado.", "Autor: Mauricio Menon", "Licencia: GPLv2" } },
    };
    for (cases) |c| {
        i18n.lang = c.lang;
        const got = linesFor(&bufs, c40, "2026-11-30", "1.93.0", .{ 3, 4, 0 }, "v2.0.0");
        for (c.want, got) |w, g| try std.testing.expectEqualStrings(w, g);
    }
    // fora do build oficial: "dev" no lugar do commit e da data
    i18n.lang = .pt_br;
    try std.testing.expectEqualStrings("Versão " ++ version ++ " - dev", linesFor(&bufs, "", "", "1.93.0", .{ 3, 4, 0 }, "2.0.0")[1]);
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

test "header menu as in Rust: fit, fit all, hide, Columns..., show all, then the column list" {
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
}

// auditoria 1.5.1: o F5 voltava a 1a tabela sem pesquisa; como no Python, o mesmo arquivo de novo mantem a tabela, a
// pesquisa, o escopo, os filtros de valor e as colunas ocultas (outro arquivo comeca limpo)
test "F5 keeps the open table, its search, value filters, hidden columns and the scope, as Python" {
    try expectOrder(".reopen => {", &.{ "app.keepView();", "app.closeFile();" });
    // dono 1.5.2 (o anterior fica): F5 de arquivo que sumiu so da o erro; abrir outro so descarta o convertido do Access
    // anterior quando o novo abre (db.attachAs fecha o anterior so depois do anexo de prova, teste em db.zig)
    try expectOrder(".reopen => {", &.{ "statFile(app.io, zstr(&app.loaded_path), .{})", "if (gone) app.status.set(true, \"err_file_not_found\"", "app.closeFile();" });
    try expectOrder("if (keep) |*k| {", &.{"if (app.selected) |i| if (std.ascii.eqlIgnoreCase(app.db.table_names[i], k.table)) {"});
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "if (app.converted != null) app.closeFile();") == null);
    try expectOrder("if (worker.keptPrevious(&out, &app.db)) {", &.{ "} else {", "app.dropConverted();", "app.converted = .{ .tmp = out.converted" });
    // 1.5.2 (cubic): so espacos na caixa nao e termo (a aba ficava vazia); o nome da tabela guardado inteiro (o de mais
    // de 256 bytes abria a 1a tabela); em Todas com termo a pagina recarregada fica com a pesquisa que a tabela ja tinha;
    // F5 e Fechar param a pesquisa em todas as tabelas em vez de esperar por ela
    try expectOrder("pub fn listsAll(", &.{"return dbm.screen.searchStep(app.scope, zstr(&app.search)) == .all_tables;"});
    try expectOrder("pub fn keepView(", &.{ "keep.sort_name = app.gpa.dupe(u8, app.col_names[c]) catch \"\";", "keep.table = app.gpa.dupe(u8, app.db.table_names[i]) catch \"\";" });
    try expectOrder(".reload => {", &.{"r.search = if (app.listsAll()) app.applied_search else app.search;"});
    try expectOrder("pub fn wantsGlobal(", &.{"!app.want_open and !app.want_refresh and !app.want_close"});
    try expectOrder(".open => {", &.{ "var keep = app.reopen;", "if (keep == null) {", "app.scope = app.prefs.search_scope;", "app.search = box;", "app.want_global = app.listsAll();", "for (k.hidden.items) |kept| for (app.col_names, 0..) |name, c| {", "if (std.mem.eql(u8, name, k.sort_name)) break c;", "app.want_reload = app.filters.items.len > 0 or app.sort_col != null;" });
}

test "Data tab below the search (standard 24): filters line, grid, then the count line with the pages (item 13 h)" {
    try expectOrder("fn drawData(", &.{ "tr(\"rows_label\")", "tr(\"columns_button\")", "tr(\"filters_label\")", "drawGrid(\"##data\"", "\"rows_page_found\"", "\"rows_page\"", "tr(\"page_prev\")", "tr(\"page_next\")" });
    // item 7: Colunas... vai para a direita so na mesma linha; quebrado, fica a esquerda, como nas outras 3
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
    try std.testing.expect(n > 5);
    // os segmentos tem a altura do quadro; o preenchimento so muda (1.4.1 c, mockup v8) no vertical da barra de menu
    // (30 px) e das abas (33 px), tirado logo depois de cada Begin: nunca chega a um botao (a caixa de marcar da grade,
    // que tirava o preenchimento, e desenhada desde a 1.5.2: smallCheckbox)
    try std.testing.expect(std.mem.indexOf(u8, ui, ".y = ig.igGetFrameHeight() }, ig.ImGuiButtonFlags_EnableNav)) clicked = i;") != null);
    try std.testing.expectEqual(3, std.mem.count(u8, ui, "ImGuiStyleVar_FramePadding"));
    try std.testing.expectEqual(3, std.mem.count(u8, ui, "igPushStyleVarY(ig.ImGuiStyleVar_FramePadding,"));
    try expectOrder("fn drawMenu(", &.{ "igPushStyleVarY(ig.ImGuiStyleVar_FramePadding, (px(30)", "ig.igBeginMainMenuBar();", "ig.igPopStyleVar(1);", "if (!bar) return;" });
    try expectOrder("fn drawContent(", &.{ "igPushStyleVarY(ig.ImGuiStyleVar_FramePadding, tab_pad);", "ig.igBeginTabBar(\"##tabs\", 0);", "ig.igPopStyleVar(1);", "if (!bar) return;" });
    try expectOrder("fn tabItem(", &.{ "igPushStyleVarY(ig.ImGuiStyleVar_FramePadding, pad_y);", "ig.igBeginTabItem(", "ig.igPopStyleVar(1);" });
}

test "item 18 e: one font only: the UI font at one size in tabs, boxes, grids, labels, the About and the Log" {
    const ui = ui_src;
    try std.testing.expect(std.mem.indexOf(u8, ui, "igPushFont") == null);
    try std.testing.expectEqual(2, std.mem.count(u8, ui, "shim_add_font(")); // a declaracao e a fonte da interface
    try std.testing.expect(std.mem.indexOf(u8, ui, "mono_font") == null);
}

// o escopo e o nome sugerido do relatorio rodam em screen.zig ("start: ...", "item 19 e: ...")
test "item 17: This table says where it searched (layout); no Data tab scope code writes the Advanced Search scope" {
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
    try expectOrder("if (ig.igBeginMenu(file_l", &.{ "tr(\"menu_open\"), \"Ctrl+O\"", "tr(\"menu_open_typed\")", "tr(\"menu_reopen\"), \"F5\"", "igSeparator", "tr(\"menu_save\"), \"Ctrl+S\"", "tr(\"menu_save_as\"), \"Ctrl+Shift+S\"", "igBeginMenu(export_l", "igSeparator", "tr(\"menu_close\"), \"Ctrl+W\"", "igSeparator", "tr(\"menu_exit\"), \"Ctrl+Q\"" });
    try expectOrder("const chord = ig.igIsKeyChordPressed_Nil;", &.{ "ImGuiKey_O)", "ImGuiKey_L)", "ImGuiKey_Q)", "ImGuiKey_S)", "ImGuiMod_Shift | ig.ImGuiKey_S)", "ImGuiKey_W)", "ImGuiKey_F)", "ImGuiKey_F5,", "ImGuiKey_1)", "ImGuiKey_2)", "ImGuiKey_3)", "ImGuiKey_Enter)" });
    // item 5: com dialogo ou menu aberto nenhum atalho dispara atras dele
    try expectOrder("pub fn drawMenu(", &.{ "if (ig.igIsPopupOpen_Str(\"\", ig.ImGuiPopupFlags_AnyPopup)) return;", "const chord = ig.igIsKeyChordPressed_Nil;" });
}

test "exit question (item 27): Save on the left, Back and Exit on the right; no Remember for this session" {
    try expectOrder("fn drawExit(", &.{ "\"exit_text\", .{std.fs.path.stem(source)}", "tr(\"btn_save\")", "tr(\"btn_back\")", "tr(\"btn_exit\")", "sizedButton(save_l, bw, false)", "sizedButton(back_l, bw, false)", "igButton(exit_l", "if (kind == .unsaved) focusOnAppear();" }); // dono 09/12: Enter = Sair
    const ui = ui_src;
    for ([_][]const u8{ "converted_remember", "session_choice", "requestLeave" }) |gone| try std.testing.expect(std.mem.indexOf(u8, ui, gone) == null);
}

test "item 18 b: About, the same in the 4: title, version, runtime, tools, ODBC, author, license, links; nothing else" {
    try std.testing.expectEqualStrings("Sobre o mdb2sql", i18n.catalogs[1].about_title);
    // as linhas e a ordem rodam acima ("item 18 b: the About shows these 7 lines ..."); aqui o desenho: as linhas, os
    // links, Fechar
    try expectOrder("fn drawAbout(", &.{ "for (about.linesNow(", "textSlice(line);", "about.links", "tr(\"close\")" });
    const ui = ui_src;
    for ([_][]const u8{ "about_tagline", "about_build", "about_stack", "about_window", "about_database", "about_access", "about_write" }) |gone|
        try std.testing.expect(std.mem.indexOf(u8, ui, gone) == null);
}

test "section 22: Advanced Search layout v8: label, box; input lines | Clear Search; faint line; result; Preferences... | Export... Copy Data Save; faint line; not found with Copy under it" {
    try expectOrder("fn drawTerms(", &.{
        "\"##terms_page\"",                                  "tr(\"terms_label\")",                           "\"##terms\"",
        "tr(\"terms_hint\")",                                "ImGuiInputTextFlags_CtrlEnterForNewLine",       "\"terms_lines\"",
        "sizedButton(tr(\"terms_clear\"), bw, false)",       "app.clearTerms();",                             "sizedButton(tr(\"terms_search\"), bw, true)",
        "faintLine();",                                      "\"##terms_result\"",                            "app.drawTermsResult()",
        "sizedButton(tr(\"terms_preferences\"), bw, false)", "sizedButton(tr(\"export_button\"), bw, false)", "sizedButton(tr(\"copy_rows\"), bw, false)",
        "app.want_terms_copy = true",                        "sizedButton(tr(\"btn_save\"), bw, true)",       "app.want_export = .terms_xlsx",
        "termsReportFormats()",                              "faintLine();",                                  "\"not_found_title\"",
        "\"##notfound\"",                                    "sizedButton(tr(\"copy\"), bw, true)",
    });
    try expectOrder("fn drawTermsResult(", &.{ "\"terms_summary\"", "\"terms_only_in\"", "\"##terms_tables\"", "drawGrid(\"##termsgrid\"", "\"rows_showing\"" });
    const ui = ui_src;
    // sai "N termos", a caixa do resumo na linha dos controles e o botao "Pesquisar termos" da aba (fica no menu)
    // e saem da aba os seletores em caixa (vao para as Preferencias) e a moldura do resultado (secao 22)
    for ([_][]const u8{ "\"terms_count\"", "\"terms_repeated\"", "frameText(", "button(run_l)", "segmented(1, &match_l", "segmented(2, &scope_l" }) |gone| try std.testing.expect(std.mem.indexOf(u8, ui, gone) == null);
    try expectOrder("if (ig.igBeginMenu(view_l", &.{"tr(\"terms_run\"), \"Enter\""}); // na caixa o Enter pesquisa e o Ctrl+Enter quebra a linha (1.5.1)
    // a aba nova vem depois da SQL; Ctrl+4 a abre
    try expectOrder("fn drawContent(", &.{ "\"tab_data\"", "\"tab_schema\"", "\"tab_sql\"", "\"tab_terms\"" });
    try expectOrder("const chord = ig.igIsKeyChordPressed_Nil;", &.{ "ImGuiKey_3)", "ImGuiKey_4)" });
}

test "menus of item 28: the fixed Export list, Edit, View and Settings in the brief's order; menu bar File, Edit, View, Settings, Help" {
    try expectOrder("fn exportItems(", &.{ "tr(\"export_table\")", "tr(\"export_marked\")", "tr(\"export_schema\")", "tr(\"export_dbschema\")", "tr(\"export_all_csv\")", "tr(\"export_result\")", "tr(\"export_global\")", "termsReportMenu(" });
    try expectOrder("fn formatMenu(", &.{ "tr(\"fmt_csv\")", "tr(\"fmt_xlsx\")" });
    try expectOrder("fn termsReportMenu(", &.{ "tr(\"fmt_xlsx\")", "tr(\"fmt_csv\")", "tr(\"fmt_sqlite\")", "tr(\"fmt_duckdb\")" });
    try expectOrder("if (ig.igBeginMenu(edit_l", &.{ "tr(\"copy_value\"), \"Ctrl+C\"", "tr(\"copy_row\"), \"Ctrl+Shift+C\"", "tr(\"copy_row_header\")", "tr(\"menu_copy_log\")", "igSeparator", "tr(\"menu_search\"), \"Ctrl+F\"", "tr(\"filter_by_value\")", "tr(\"clear_filters\")", "igSeparator", "tr(\"menu_mark\"), tr(\"key_space\")", "tr(\"menu_unmark_all\")" });
    try expectOrder("if (ig.igBeginMenu(view_l", &.{ "tr(\"tab_data\"), \"Ctrl+1\"", "tr(\"tab_schema\"), \"Ctrl+2\"", "tr(\"tab_sql\"), \"Ctrl+3\"", "tr(\"tab_terms\"), \"Ctrl+4\"", "igSeparator", "\"rows_label\"", "tr(\"columns_button\")", "\"menu_search_in\"", "tr(\"menu_only_marked\")", "tr(\"menu_goto_tables\"), \"Ctrl+T\"", "tr(\"fav_toggle\"), \"Ctrl+D\"", "igSeparator", "tr(\"menu_run_sql\"), \"Ctrl+Enter\"", "tr(\"terms_run\"), \"Enter\"", "igSeparator", "tr(\"menu_log\"), \"Ctrl+L\"" });
    try expectOrder("if (ig.igBeginMenu(settings_l", &.{ "\"menu_theme\"", "igBeginMenu(lang_l", "\"menu_search_scope\"", "\"menu_term_match\"", "tr(\"menu_show_null\")" });
    try expectOrder("fn drawMenu(", &.{ "igBeginMenu(file_l", "igBeginMenu(edit_l", "igBeginMenu(view_l", "igBeginMenu(settings_l", "igBeginMenu(help_l" });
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
    for ([_][]const u8{ "ImGuiCol_Text, 0x1C2330, 1", "ImGuiCol_TextDisabled, 0x5D6778, 1", "ImGuiCol_WindowBg, 0xF6F7F9, 1", "ImGuiCol_Border, 0xD5D9E0, 1", "ImGuiCol_Header, 0x1A5FB4, 1", "ImGuiCol_TableRowBg, 0xFFFFFF, 1", "ImGuiCol_TableRowBgAlt, 0xF2F4F7, 1", "ImGuiCol_TableHeaderBg, 0xFFFFFF, 1", "ImGuiCol_MenuBarBg, 0xFFFFFF, 1" }) |c|
        try std.testing.expect(std.mem.indexOf(u8, ui, c) != null);
    // item 7: as listas "tabela (n)" com listras e linha tenue entre as linhas, como a lista de tabelas
    try std.testing.expect(std.mem.indexOf(u8, ui, "pub const list_rows = ig.ImGuiTableFlags_RowBg | ig.ImGuiTableFlags_BordersInnerH;") != null);
    // item 7: sem foco a linha embaixo das abas era o azul do ImGui (TabDimmedSelected nao vinha do tema)
    for ([_][]const u8{ "ImGuiCol_TabDimmedSelected, 0x1B1F24, 1", "ImGuiCol_TabDimmedSelected, 0xF6F7F9, 1" }) |k| try std.testing.expect(std.mem.indexOf(u8, ui, k) != null);
    try expectOrder("pub fn drawGlobal(", &.{ "ig.igBeginTable(\"##global_rows\", 1, list_rows,", "ig.igTableNextRow(0, 0);", "selectable(\"##g\"" });
    try expectOrder("pub fn drawTermsResult(", &.{ "ig.igBeginTable(\"##terms_rows\", 1, list_rows,", "ig.igTableNextRow(0, 0);", "selectable(\"##h\"" });
    // coluna do numero da linha em todas as grades, como o Python; na aba Dados continua na pagina seguinte (101...)
    try std.testing.expect(std.mem.indexOf(u8, ui, "const off = @as(usize, 1) + @intFromBool(mark != null);") != null);
    try expectOrder("pub fn drawGrid(", &.{ "ig.igTableSetupColumn(\"##n\",", "ig.igTableSetupColumn(\"##mark\",", "std.fmt.bufPrint(&nb, \"{d}\", .{first + shown})" });
    try std.testing.expect(std.mem.indexOf(u8, ui, "count_h, marking, if (app.only_marked) 1 else app.page * app.limit + 1)) |s| {") != null);
    // C7 (dono 05/12): a grade termina numa linha inteira (N linhas + a barra horizontal); a sobra fica embaixo dela.
    // Dono 09/12: o lugar da barra sempre reservado; sem barra, a faixa vazia (`under`): a mesma altura em qualquer tabela
    try expectOrder("pub fn drawGrid(", &.{
        "const line_h = ig.igGetTextLineHeight() + 2 * ig.igGetStyle().*.CellPadding.y;",
        "const bar_h: f32 = 5;",
        "const below = @max(bottom, ig.igGetStyle().*.ItemSpacing.y);",
        "if (room >= line_h) @floor(room / line_h) * line_h + bar_h - strip else -below;", // PR 32: so o cabecalho
        "ig.igPushStyleVar_Float(ig.ImGuiStyleVar_ScrollbarSize, bar_h);", // dono 09/12: barra de 5 px
        "ig.igBeginTable(id, @intCast(n_cols + off), flags, .{ .x = 0, .y = height }, 0)",
        "defer under(if (height > 0) strip else 0, if (bottom > 0) 0 else left);",
        "defer ig.igEndTable();",
    });
    // item 19: barra de rolagem fina como a do Python (medida na foto): trilho de 12 px sem fundo, pegador de 2 px
    for ([_][]const u8{
        "st.*.ScrollbarSize = 12;",                   "st.*.ScrollbarPadding = 5;",
        ".{ ig.ImGuiCol_ScrollbarBg, 0x1B1F24, 0 },", ".{ ig.ImGuiCol_ScrollbarGrab, 0x97999B, 1 }",
        ".{ ig.ImGuiCol_ScrollbarBg, 0xFFFFFF, 0 },", ".{ ig.ImGuiCol_ScrollbarGrab, 0x8D8D8D, 1 }",
        ".{ ig.ImGuiCol_ScrollbarGrabHovered, 0x97999B, 1 }", ".{ ig.ImGuiCol_ScrollbarGrabActive, 0x97999B, 1 }",
        ".{ ig.ImGuiCol_ScrollbarGrabHovered, 0x8D8D8D, 1 }", ".{ ig.ImGuiCol_ScrollbarGrabActive, 0x8D8D8D, 1 }",
    }) |need| try std.testing.expect(std.mem.indexOf(u8, ui, need) != null);
    // traco fino (sublinhado da aba) no azul claro `mark`, nunca no tom cheio
    try std.testing.expect(std.mem.indexOf(u8, ui, "ig.igGetColorU32_Vec4(mark.*), 2, 0);") != null);
    // a linha escolhida (lista de tabelas, celula, lista da Pesquisa Avancada, Linhas) passa pelo `selectable`, que
    // mantem o azul sob o mouse e poe a letra do destaque; a lista de tabelas com moldura e linhas, como a grade
    try std.testing.expectEqual(1, std.mem.count(u8, ui, "ig.igSelectable_Bool("));
    try std.testing.expectEqual(4, std.mem.count(u8, ui, "selectable(\"##"));
    try std.testing.expect(std.mem.indexOf(u8, ui, "if (selectable(item, n == app.limit, 0) and n != app.limit) {") != null);
    try std.testing.expect(std.mem.indexOf(u8, ui, "const flags = ig.ImGuiTableFlags_RowBg | ig.ImGuiTableFlags_ScrollY | ig.ImGuiTableFlags_ScrollX | ig.ImGuiTableFlags_Borders;") != null);
    try std.testing.expect(std.mem.indexOf(u8, ui, "dbm.screen.prefsOk(sizedButton(tr(\"ok\"), bw, false),") != null); // o OK sem destaque (decisao 3)
    // as 6 abas (4 da tela, 2 das Preferencias) pelo tabItem: sem fundo, a escolhida sublinhada
    try std.testing.expectEqual(6, std.mem.count(u8, ui, "if (tabItem(idLabel("));
    try std.testing.expectEqual(1, std.mem.count(u8, ui, "ig.igBeginTabItem("));
    // a busca com a janela de progresso e Cancelar, desenhada a cada quadro com as outras janelas
    try expectOrder("fn drawProgress(", &.{ "dbm.screen.progressWindow(app.slot.req.kind, app.saving)", "igOpenPopup_Str(title, 0)", "igProgressBar(", "app.slot.cancel()", "\"terms_progress\"" });
    // checkout do Windows (core.autocrlf) traz CRLF no main.zig embutido
    try std.testing.expect(std.mem.indexOf(u8, ui, "app.drawPrefs();\n        app.drawProgress();") != null or
        std.mem.indexOf(u8, ui, "app.drawPrefs();\r\n        app.drawProgress();") != null);
    // decisao 5: o Cancelar da barra de baixo sem fundo nem borda; o Esc da abertura pergunta (Sim, depois Nao com o
    // foco) pelas decisoes de screen.zig, e a pergunta e desenhada a cada quadro
    try expectOrder("fn drawStatus(", &.{ "igPushStyleColor_U32(ig.ImGuiCol_Button, 0);", "igPushStyleColor_U32(ig.ImGuiCol_Border, 0);", "if (button(tr(\"cancel\"))) app.slot.cancel();" });
    // (o unico outro fundo de botao trocado alem do sizedButton primary: este, transparente; a seta do Log, item 21
    // do dono, nao tem caixa nenhuma: botao invisivel com a seta pequena e apagada, como o "▴" do Rust e do Go)
    try std.testing.expectEqual(1, std.mem.count(u8, ui, "igPushStyleColor_U32(ig.ImGuiCol_Button,"));
    try expectOrder("fn drawStatus(", &.{ "ig.igInvisibleButton(\"##logtoggle\"", "ig.ImGuiCol_TextDisabled, 1);", "widgets.smallArrow(ig.igGetWindowDrawList(), ig.igGetItemRectMin(), ig.igGetItemRectMax(),", "itemTooltip(if (open) tr(\"log_hide\")", "igPushStyleColor_U32(ig.ImGuiCol_Button, 0);", "if (button(tr(\"cancel\"))) app.slot.cancel();" });
    // item 9: a caixa Linhas sem a seta grande do ImGui (caixa propria), com a seta pequena por cima, a direita
    try expectOrder("fn drawData(", &.{ "ig.igBeginCombo(\"##limit\",", "ig.ImGuiComboFlags_NoArrowButton);", "widgets.smallArrow(dl, .{ .x = at.x + combo_w - fh, .y = at.y },", "if (rows_open) {", "defer ig.igEndCombo();" });
    // dono 07/12: o lugar da seta de ordenar em todo titulo (o do ImGui), ordenar nao muda largura; o nome da coluna
    // numerica com a margem dos valores e antes do lugar da seta (encostava na borda)
    // item 7: o nome cortado antes do lugar da seta (passava por cima dela ao estreitar a coluna)
    try expectOrder("pub fn columnHeader(", &.{ "@trunc(ig.igGetFontSize() * 0.65 + st.*.FramePadding.x)", "ig.igTableHeader(label.ptr);", "if (arrow) |dir| ig.igRenderArrow(", "const end = cell_end - st.*.CellPadding.x - w_arrow;", "ig.igPushClipRect(at, .{ .x = end, .y = bottom }, true);", "textSlice(label);", "ig.igPopClipRect();" });
    try expectOrder("pub fn drawGrid(", &.{"const head = columnHeader(name, c < g.num_cols.len and g.num_cols[c], sort != null, arrow);"});
    inline for (.{ "ig.igSetCursorScreenPos(.{ .x = at.x - w_arrow", "if (new.col != cur.col) ig.igTableSetColumnWidthAutoSingle" }) |gone| try std.testing.expect(std.mem.indexOf(u8, ui_src, gone) == null);
    // as larguras da aba Dados sao do arquivo e da tabela (nome), nao da posicao na lista: outro arquivo mede de novo
    try expectOrder("pub fn drawData(", &.{ "ig.igPushID_Str(&app.loaded_path);", "ig.igPushID_StrStr(name.ptr, name.ptr + name.len);" });
    try std.testing.expect(std.mem.indexOf(u8, ui, "_ = columnHeader(tr(\"col_rows\"), true, false, null);") != null);
    // padrao 05/12: a base da lista de tabelas e das grades (branca no claro) ate embaixo, nao so atras das linhas
    inline for (.{ "pub fn drawGrid(", "pub fn drawTables(" }) |f| try expectOrder(f, &.{ "ig.igPushStyleColor_U32(ig.ImGuiCol_ChildBg, ig.igGetColorU32_Col(ig.ImGuiCol_TableRowBg, 1));", "ig.igBeginTable(", "ig.igPopStyleColor(1);" });
    // item 17: a caixa de marcar da grade pequena (13 px), como a do Rust e do Go (a do ImGui tem a altura da letra)
    try expectOrder("pub fn drawGrid(", &.{"if (widgets.smallCheckbox(\"##m\", &on)) sel.want_mark = r;"});
    try expectOrder("pub fn smallCheckbox(", &.{ "ig.igInvisibleButton(id,", "const box = px(13);", "ig.ImGuiCol_TextDisabled, 1), px(2), 1, 0);", "if (on.*) ig.igRenderCheckMark(" });
    // relatorio 07/12, secao 4: caixas e opcoes com rotulo de 13 px (Preferencias, Colunas, "so as marcadas"), nenhuma
    // do ImGui (28 px); seta do Log aberto sem caixa, como a da barra; menu sem o anel de foco (no Rust e no Go so o
    // fundo muda); abas das Preferencias sem fundo (o fundo da aba e o da janela, nao o do dialogo): so o sublinhado
    try std.testing.expectEqual(0, std.mem.count(u8, ui, "ig.igCheckbox("));
    try std.testing.expectEqual(0, std.mem.count(u8, ui, "ig.igRadioButton_Bool("));
    try std.testing.expectEqual(0, std.mem.count(u8, ui, "igArrowButton("));
    // item 5: caixas, selecao de escopo e setas do Log no Tab (EnableNav); o InvisibleButton desenha o anel (um so)
    try expectOrder("fn choiceItem(", &.{ "const box = px(13);", "ig.igInvisibleButton(label,", "ig.ImGuiButtonFlags_EnableNav);" });
    try std.testing.expect(std.mem.indexOf(u8, ui, "igRenderNavCursor(") == null);
    try std.testing.expect(std.mem.indexOf(u8, ui, "\"##seg\", .{ .x = textWidth(label) + 2 * st.*.FramePadding.x, .y = ig.igGetFrameHeight() }, ig.ImGuiButtonFlags_EnableNav)") != null);
    for ([_][]const u8{ "\"##logtoggle\", .{ .x = fh, .y = fh }, ig.ImGuiButtonFlags_EnableNav)", "\"##logclose\", .{ .x = fh, .y = fh }, ig.ImGuiButtonFlags_EnableNav)" }) |k|
        try std.testing.expect(std.mem.indexOf(u8, ui, k) != null);
    try expectOrder("pub fn drawLogPanel(", &.{ "ig.igInvisibleButton(\"##logclose\",", "widgets.smallArrow(", "app.setLogOpen(false);" });
    try expectOrder("pub fn drawMenu(", &.{ "ig.igPushStyleColor_U32(ig.ImGuiCol_NavCursor, 0);", "ig.igBeginMainMenuBar();" });
    // item 5: os 7 menus de clique direito e listas de botao tambem sem o anel (o item com o foco fica com o fundo)
    try std.testing.expectEqual(8, std.mem.count(u8, ui, "ig.igPushStyleColor_U32(ig.ImGuiCol_NavCursor, 0);"));
    try expectOrder("pub fn tabItem(", &.{ "ig.ImGuiCol_TabSelected, ig.ImGuiCol_Tab, ig.ImGuiCol_TabDimmed, ig.ImGuiCol_TabDimmedSelected })", "ig.igPushStyleColor_U32(col, 0);", "ig.igBeginTabItem(", "ig.igPopStyleColor(5);" });
    // revisao 07/12: o Ctrl+Enter e so do SQL (atalho global); nos 3 campos de uma linha so o Enter sem Ctrl age, como
    // no Go e no Rust (abria o caminho, buscava ou filtrava e ainda rodava o SQL)
    try std.testing.expectEqual(3, std.mem.count(u8, ui, "if (plainEnter(ig.igInputTextWithHint(\"##"));
    try expectOrder("pub fn plainEnter(", &.{"return submitted and !ig.igIsKeyDown_Nil(ig.ImGuiMod_Ctrl);"});
    // a largura medida com todas as linhas da pagina nos quadros do ajuste (media so as da tela: clipper)
    try expectOrder("pub fn drawGrid(", &.{ "ig.ImGuiListClipper_Begin(clipper, count, -1);", "if (shim_table_fitting(table_id)) ig.ImGuiListClipper_IncludeItemsByIndex(clipper, 0, count);", "while (ig.ImGuiListClipper_Step(clipper))" });
    // Ctrl+T leva o foco a tabela escolhida da lista (ou a primeira), como nas outras 3 (ia para o filtro)
    try expectOrder("pub fn drawTables(", &.{ "if (focus == i) {", "ig.igSetKeyboardFocusHere(0);", "if (selectable(\"##t\", chosen," });
    // o ImGuiIO e tipo opaco no cimgui: igGetIO_Nil().* nao compila no exe (o teste nao compila a interface)
    try std.testing.expect(std.mem.indexOf(u8, ui_src, "igGetIO_Nil().*") == null);
    // dono 07/12: a espera da barra de baixo pela regra testada em screen.zig (tabela e pagina so depois de 1 s)
    try expectOrder("pub fn drawStatus(", &.{"if (app.slot.busy() and elapsed > dbm.screen.busyShowsAfter(app.slot.req.kind)) {"});
    // item 11: Colunas... encostado na borda da grade
    try expectOrder("fn drawData(", &.{ "const slack = @max(0, ig.igGetCursorScreenPos().x + ig.igGetContentRegionAvail().x - edge) + 1;", "widgets.rightAlign(buttonWidth(tr(\"columns_button\")), 0);", "columnsButton(&app.data_sel);" });
    try expectOrder("fn drawCancelOpen(", &.{ "dbm.screen.escAsksOpen(", "igOpenPopup_Str(title, 0)", "\"cancel_open_ask\"", "tr(\"yes\")", "tr(\"no\")", "focusOnAppear();", "dbm.screen.openAskStep(asking, yes, no or esc)", "if (step.cancel) app.slot.cancel();" });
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
    try std.testing.expect(std.mem.indexOf(u8, ui, "@max(px(80),") != null);
    try std.testing.expect(std.mem.indexOf(u8, ui, "igGetFontSize() / 14") == null);
    try std.testing.expectEqual(2, std.mem.count(u8, ui, "font_size_100 * scale"));
}

test "review 1.4.1: the Advanced Search boxes with the mockup v8 px, the same in the 4 (terms 170, not found 110)" {
    try expectOrder("fn drawTerms(", &.{ "const box_h = px(170);", "\"##terms\"", "const nf_box_h = px(110);", "@max(px(80),", "\"##notfound\"" });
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
    // (##rfilter, rows_match) e sem Colunas... na aba (antes: o filtro descontava Colunas... e a contagem)
    try expectOrder("fn drawSql(", &.{ "\"##sql\"", "sizedButton(tr(\"run\"), sameWidth(), false)", "app.sql_msg.draw()", "drawGrid(\"##result\", g, null, &app.result_sel, null," });
    const sql_at = std.mem.indexOf(u8, ui, "fn drawSql(").?;
    const sql_fn = ui[sql_at .. std.mem.indexOfPos(u8, ui, sql_at + 1, "\n    fn ") orelse ui.len];
    for ([_][]const u8{ "##rfilter", "rows_match", "search_rows", "columnsButton(", "columns_button" }) |gone| try std.testing.expect(std.mem.indexOf(u8, sql_fn, gone) == null);
    for ([_][]const u8{ "result_filter", "result_rows", "refilter(" }) |gone| try std.testing.expect(std.mem.indexOf(u8, ui, gone) == null);
    // Colunas..., setas de pagina, chips de filtro e Executar: botao comum (neutro); o azul so no sizedButton primary
    try std.testing.expectEqual(1, std.mem.count(u8, ui, "igPushStyleColor_Vec4(ig.ImGuiCol_Button,"));
    // 1.5.1 (auditoria): Executar desligado com a caixa vazia, como nas outras 3
    try expectOrder("fn drawSql(", &.{ "ig.igBeginDisabled(running or !app.hasSql());", "if ((sizedButton(tr(\"run\"), sameWidth(), false) or enter) and app.hasSql())" });
    // 1.5.2: Exibir > Executar SQL desligado na aba Pesquisa Avancada, como no Python (la o Ctrl+Enter e dos termos)
    try expectOrder("if (ig.igBeginMenu(view_l", &.{"tr(\"menu_run_sql\"), \"Ctrl+Enter\", false, has_db and app.hasSql() and app.tab != .terms)"});
    // 1.5.0: Modelos... a esquerda do Executar, na largura comum; o menu so poe o modelo na caixa (nunca executa)
    try expectOrder("fn drawSql(", &.{ "\"##sql\"", "sizedButton(tr(\"templates\"), sameWidth(), false)", "\"##sql_templates\"", "app.insertTemplate(tp[1])", "sizedButton(tr(\"run\"), sameWidth(), false)" });
    try expectOrder("fn insertTemplate(", &.{ "query.withTemplate(", "app.focus_sql = true;" });
    try expectOrder("fn drawTerms(", &.{ "\"terms_mode\"", "\"terms_lines\"", "tr(\"match_whole\")", "tr(\"scope_all\")", "sizedButton(tr(\"terms_clear\"), bw, false)" });
    for ([_][]const u8{ "if (button(chip))", "if (button(prev_l))", "if (button(next_l))", "if (button(tr(\"columns_button\")))" }) |s|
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
}

test "no database open: only the no_db text, disabled, in the middle of the area; not while a file opens" {
    try expectOrder("if (!app.opening() and app.db.isOpen()) {", &.{ "app.drawContent();", "} else {", "if (!app.opening()) {", "const text = tr(\"no_db\");", "(ig.igGetWindowWidth() - textWidth(text)) / 2", "(content_h - ig.igGetTextLineHeight()) / 2", "ig.igTextDisabled(\"%s\", text.ptr);", "ig.igDummy(.{ .x = 1, .y = content_h });", "if (app.prefs.log_open) {" });
}

test "row counts: a user request stops the count and it starts again last, after the request; a count that ended whole is not due again" {
    try expectOrder("if (dbm.screen.userWaits(app) and app.slot.busyWith(.counts)) {", &.{ "app.slot.stopCounts();", "app.counts_due = true;", "} else if (app.counts_due) {", "app.start(.counts);" });
    try expectOrder("if (out.err == null and out.counts.len == app.db.table_names.len) {", &.{ "app.counts_due = false;", "if (out.err) |e| if (e == error.Canceled) return;" });
}
