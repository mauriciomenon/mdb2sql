// Barra de menus (Arquivo, Editar, Exibir, Configuracoes, Ajuda), o --menu das capturas e os atalhos de teclado

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const query = dbm.query;
const settings = dbm.settings;
const i18n = dbm.i18n;
const tr = i18n.tr;
const App = @import("app.zig").App;
const widgets = @import("widgets.zig");
const status = @import("status.zig");
const grid = @import("grid.zig");
const session_log = &status.session_log;
const px = widgets.px;
const idLabel = widgets.idLabel;
const zstr = widgets.zstr;
const setClipboard = widgets.setClipboard;
const menuItem = widgets.menuItem; // os itens e submenus no desenho do Tauri (dono 10/12)
const menuChoice = widgets.menuChoice;
const beginMenu = widgets.beginMenu;
const GridSel = grid.GridSel;
const copySelection = grid.copySelection;

// A grade da aba atual e a celula escolhida nela (Editar > Copiar); `skip`: a coluna Termo
const Current = struct { g: *const dbm.Grid, sel: *GridSel, skip: usize };
pub fn currentGrid(app: *App) ?Current {
    return switch (app.tab) {
        .data => if (app.data) |*g| .{ .g = g, .sel = &app.data_sel, .skip = 0 } else null,
        .schema => if (app.schema) |*g| .{ .g = g, .sel = &app.schema_sel, .skip = 0 } else null,
        .sql => if (app.result) |*g| .{ .g = g, .sel = &app.result_sel, .skip = 0 } else null,
        .terms => if (app.terms_grid) |*g| .{ .g = g, .sel = &app.terms_sel, .skip = 0 } else null,
    };
}

pub fn drawMenu(app: *App) void {
    // mockup v8: barra de 30 px (a fonte + 2 x FramePadding.y), linha e barra de cima a partir de y 31; so a barra,
    // os menus abertos ficam com o FramePadding de sempre
    ig.igPushStyleVarY(ig.ImGuiStyleVar_FramePadding, (px(30) - ig.igGetFontSize()) / 2);
    // sem o anel de foco nos itens (cruzava os vizinhos) e aba aberta no tom neutro, como nas outras 3
    ig.igPushStyleColor_U32(ig.ImGuiCol_NavCursor, 0);
    ig.igPushStyleColor_U32(ig.ImGuiCol_Header, ig.igGetColorU32_Col(ig.ImGuiCol_HeaderHovered, 1));
    widgets.pushPanelBorder(); // a barra e os menus que abrem dela (so itens, nenhum botao nem caixa)
    defer ig.igPopStyleColor(3);
    const bar = ig.igBeginMainMenuBar();
    ig.igPopStyleVar(1);
    if (!bar) return;
    defer ig.igEndMainMenuBar();
    widgets.pushMenuBox(); // as caixas dos menus que abrem daqui
    defer widgets.popMenuBox();
    defer widgets.menu_marks = false; // os outros menus do quadro (grade, Exportar...) sem a coluna da marca
    var lb: [7][96]u8 = undefined;
    const file_l = idLabel(&lb[0], "menu_file", "file");
    const view_l = idLabel(&lb[1], "menu_view", "view");
    const settings_l = idLabel(&lb[2], "menu_settings", "settings");
    const help_l = idLabel(&lb[3], "menu_help", "help");
    const export_l = idLabel(&lb[4], "menu_export", "export");
    const lang_l = idLabel(&lb[5], "menu_language", "language");
    const edit_l = idLabel(&lb[6], "menu_edit", "edit");
    // --menu: abre o menu (e o submenu Exportar / Idioma) no mesmo quadro, para as capturas de tela
    const open_file = app.takeStartMenu(.File);
    const open_settings = app.takeStartMenu(.Settings);
    if (app.takeStartMenu(.Edit)) _ = ig.igOpenPopup_Str(edit_l, 0);
    if (open_file) _ = ig.igOpenPopup_Str(file_l, 0);
    if (open_settings) _ = ig.igOpenPopup_Str(settings_l, 0);
    if (app.takeStartMenu(.View)) _ = ig.igOpenPopup_Str(view_l, 0);
    if (app.takeStartMenu(.Help)) _ = ig.igOpenPopup_Str(help_l, 0);
    const has_db = !app.opening() and app.db.isOpen();
    if (ig.igBeginMenu(file_l, true)) {
        defer widgets.endMenu();
        widgets.pushMenuItems(false, widgets.bar_menu);
        if (menuItem(tr("menu_open"), "Ctrl+O", false, !app.opening())) app.want_browse = true;
        // so com um caminho no campo, como no Python e no Tauri (vazio: o Enter no campo abre a caixa de escolher)
        const typed = query.cleanPath(zstr(&app.path)).len > 0;
        if (menuItem(tr("menu_open_typed"), null, false, !app.opening() and typed)) app.openTyped();
        if (menuItem(tr("menu_reopen"), "F5", false, !app.opening())) app.want_refresh = true;
        widgets.menuSeparator();
        if (menuItem(tr("menu_save"), "Ctrl+S", false, has_db)) app.want_save = .save;
        if (menuItem(tr("menu_save_as"), "Ctrl+Shift+S", false, has_db)) app.want_save = .save_as;
        if (open_file) _ = ig.igOpenPopup_Str(export_l, 0);
        if (beginMenu(export_l, has_db)) {
            defer widgets.endMenu();
            app.exportItems();
        }
        widgets.menuSeparator();
        if (menuItem(tr("menu_close"), "Ctrl+W", false, has_db)) app.want_close = true;
        widgets.menuSeparator();
        if (menuItem(tr("menu_exit"), "Ctrl+Q", false, true)) app.requestExit();
    }
    // Editar: o que os menus das grades fazem, na grade da aba atual
    if (ig.igBeginMenu(edit_l, true)) {
        defer widgets.endMenu();
        widgets.pushMenuItems(false, widgets.bar_menu);
        const cur = app.currentGrid();
        const cell = if (cur) |c| c.sel.row != null else false;
        if (menuItem(tr("copy_value"), "Ctrl+C", false, cell)) copySelection(cur.?.g, cur.?.sel, false, false, 0);
        if (menuItem(tr("copy_row"), null, false, cell)) copySelection(cur.?.g, cur.?.sel, true, false, cur.?.skip);
        if (menuItem(tr("copy_row_header"), null, false, cell)) copySelection(cur.?.g, cur.?.sel, true, true, cur.?.skip);
        if (menuItem(tr("menu_copy_log"), null, false, session_log.text.items.len > 0)) setClipboard(session_log.slice());
        widgets.menuSeparator();
        if (menuItem(tr("menu_search"), "Ctrl+F", false, has_db)) {
            app.want_tab = .data;
            app.focus_search = true;
        }
        const data_cell = has_db and app.tab == .data and app.data_sel.row != null;
        if (menuItem(tr("filter_by_value"), null, false, data_cell)) app.data_sel.want_filter = true;
        if (menuItem(tr("clear_filters"), null, false, has_db and app.filters.items.len > 0)) app.want_clear_filters = true;
        widgets.menuSeparator();
        const keyed = if (app.data) |g| g.keys.len == g.rows.len else false;
        if (menuItem(tr("menu_mark"), tr("key_space"), false, data_cell and keyed)) app.want_mark = app.data_sel.row;
        if (menuItem(tr("menu_unmark_all"), null, false, has_db and app.marksOf(app.selected).len > 0)) app.want_unmark_all = true;
    }
    if (ig.igBeginMenu(view_l, true)) {
        defer widgets.endMenu();
        widgets.pushMenuItems(true, widgets.bar_menu); // Linhas, Pesquisar em, So as marcadas e Log tem marca
        if (menuItem(tr("tab_data"), null, false, has_db)) app.want_tab = .data;
        if (menuItem(tr("tab_schema"), null, false, has_db)) app.want_tab = .schema;
        if (menuItem(tr("tab_sql"), null, false, has_db)) app.want_tab = .sql;
        if (menuItem(tr("tab_terms"), null, false, has_db)) app.want_tab = .terms;
        widgets.menuSeparator();
        // Linhas > 100 / 500 / 1000 (a lista da aba Dados)
        var rb: [96]u8 = undefined;
        if (beginMenu(idLabel(&rb, "rows_label", "rows"), has_db)) {
            defer widgets.endMenu();
            for (query.row_limits) |n| {
                var nb: [16]u8 = undefined;
                const item = std.fmt.bufPrintSentinel(&nb, "{d}", .{n}, 0) catch continue;
                if (menuChoice(item, app.limit == n) and n != app.limit) {
                    app.limit = n;
                    app.reloadFirstPage();
                }
            }
        }
        // Colunas da grade da aba atual (o Esquema nao tem)
        const cols_sel: ?*GridSel = switch (app.tab) {
            .data => if (app.data != null) &app.data_sel else null,
            .sql => if (app.result != null) &app.result_sel else null,
            .terms => if (app.terms_grid != null) &app.terms_sel else null,
            .schema => null,
        };
        if (menuItem(tr("columns_button"), null, false, has_db and cols_sel != null)) cols_sel.?.open_columns = true;
        var sb: [96]u8 = undefined;
        if (beginMenu(idLabel(&sb, "menu_search_in", "search_in"), has_db)) {
            defer widgets.endMenu();
            const pick: ?settings.SearchScope = if (menuChoice(tr("scope_table"), app.scope == .table))
                .table
            else if (menuChoice(tr("scope_all"), app.scope == .all)) .all else null;
            if (pick) |s| {
                app.want_tab = .data; // a busca e a da aba Dados
                app.setScope(s);
            }
        }
        if (menuItem(tr("menu_only_marked"), null, app.only_marked, has_db and app.marksOf(app.selected).len > 0)) {
            app.only_marked = !app.only_marked;
            app.reloadFirstPage();
        }
        if (menuItem(tr("menu_goto_tables"), null, false, has_db)) app.focus_tables = true;
        if (menuItem(tr("fav_toggle"), "Ctrl+D", false, has_db and app.selected != null)) app.want_fav = app.selected;
        widgets.menuSeparator();
        // desligado na Pesquisa Avancada, como no Python; o Ctrl+Enter e o da caixa do SQL (dono 10/12)
        if (menuItem(tr("menu_run_sql"), "Ctrl+Enter", false, has_db and app.hasSql() and app.tab != .terms)) {
            app.want_tab = .sql;
            app.want_run = true;
        }
        if (menuItem(tr("templates"), null, false, has_db)) {
            app.want_tab = .sql;
            app.open_templates = true; // a aba SQL abre a lista do Modelos... ao ser desenhada
        }
        if (menuItem(tr("terms_run"), "Enter", false, has_db and app.terms_counted[0] > 0)) {
            app.want_tab = .terms;
            app.want_terms = true;
        }
        widgets.menuSeparator();
        if (menuItem(tr("menu_log"), null, app.prefs.log_open, true)) app.setLogOpen(!app.prefs.log_open);
    }
    if (ig.igBeginMenu(settings_l, true)) {
        defer widgets.endMenu();
        widgets.pushMenuItems(true, widgets.bar_menu); // as escolhas e Exibir NULL tem marca
        var tb: [96]u8 = undefined;
        const theme_l = idLabel(&tb, "menu_theme", "theme");
        if (beginMenu(theme_l, true)) {
            defer widgets.endMenu();
            const cur = app.prefs.theme;
            if (menuChoice(tr("theme_system"), cur == .system)) app.want_theme = .system;
            if (menuChoice(tr("theme_light"), cur == .light)) app.want_theme = .light;
            if (menuChoice(tr("theme_dark"), cur == .dark)) app.want_theme = .dark;
        }
        if (open_settings) _ = ig.igOpenPopup_Str(lang_l, 0);
        if (beginMenu(lang_l, true)) {
            defer widgets.endMenu();
            for (i18n.names, 0..) |n, i| {
                const l: i18n.Lang = @fromBackingInt(@intCast(i));
                if (menuChoice(n, i18n.lang == l)) app.want_lang = l;
            }
        }
        // as opcoes da tela, com o padrao gravado: escopo da busca e NULL (sem separador: como nas outras 3)
        var sb: [96]u8 = undefined;
        if (beginMenu(idLabel(&sb, "menu_search_scope", "scope"), true)) {
            defer widgets.endMenu();
            const cur = app.prefs.search_scope;
            const pick: ?settings.SearchScope = if (menuChoice(tr("scope_table"), cur == .table))
                .table
            else if (menuChoice(tr("scope_all"), cur == .all)) .all else null;
            if (pick) |s| {
                app.prefs.search_scope = s;
                app.savePrefs();
                app.setScope(s);
            }
        }
        // padrao da aba Termos: Valor inteiro ou Contem
        var mb: [96]u8 = undefined;
        if (beginMenu(idLabel(&mb, "menu_term_match", "term_match"), true)) {
            defer widgets.endMenu();
            const cur = app.prefs.term_match;
            const pick: ?settings.TermMatch = if (menuChoice(tr("match_whole"), cur == .whole))
                .whole
            else if (menuChoice(tr("match_contains"), cur == .contains)) .contains else null;
            if (pick) |m| {
                app.prefs.term_match = m;
                app.savePrefs();
                app.terms_match = m;
            }
        }
        if (menuItem(tr("menu_show_null"), null, app.prefs.show_null, true)) {
            app.prefs.show_null = !app.prefs.show_null;
            app.savePrefs();
        }
        widgets.menuSeparator();
        if (menuItem(tr("menu_preferences"), null, false, true)) app.want_prefs = .settings;
    }
    if (ig.igBeginMenu(help_l, true)) {
        defer widgets.endMenu();
        widgets.pushMenuItems(false, widgets.bar_menu);
        if (menuItem(tr("menu_about"), null, false, true)) app.want_about = true;
    }
    // atalhos (os mesmos nas 4, dono 10/12): Ctrl+O, Ctrl+F (busca), F5 (abrir de novo), Ctrl+Q, Ctrl+S, Ctrl+Shift+S,
    // Ctrl+W, Ctrl+D; Ctrl+C fica na grade e o Ctrl+Enter na caixa do SQL (app.zig)
    // com dialogo ou menu aberto nenhum dispara atras dele, como nas outras 3 (item 5)
    if (ig.igIsPopupOpen_Str("", ig.ImGuiPopupFlags_AnyPopup)) return;
    const chord = ig.igIsKeyChordPressed_Nil;
    const ctrl = ig.ImGuiMod_Ctrl;
    if (chord(ctrl | ig.ImGuiKey_O) and !app.opening()) app.want_browse = true;
    if (chord(ctrl | ig.ImGuiKey_Q)) app.requestExit();
    if (has_db) {
        if (chord(ctrl | ig.ImGuiKey_S)) app.want_save = .save;
        if (chord(ctrl | ig.ImGuiMod_Shift | ig.ImGuiKey_S)) app.want_save = .save_as;
        if (chord(ctrl | ig.ImGuiKey_W)) app.want_close = true;
        if (chord(ctrl | ig.ImGuiKey_D)) app.want_fav = app.selected; // favoritar a tabela aberta
        if (chord(ctrl | ig.ImGuiKey_F)) {
            app.want_tab = .data;
            app.focus_search = true;
        }
        if (ig.igIsKeyPressed_Bool(ig.ImGuiKey_F5, false)) app.want_refresh = true;
        // Espaco na aba Dados (fora de uma caixa de texto): marca ou desmarca a linha da celula selecionada
        if (app.tab == .data and !ig.igIsAnyItemActive() and ig.igIsKeyPressed_Bool(ig.ImGuiKey_Space, false)) if (app.data_sel.row) |r| {
            app.want_mark = r;
        };
    }
}

// O menu de --menu, uma vez, so depois que o banco abriu e nada esta rodando
pub fn takeStartMenu(app: *App, which: @typeInfo(@FieldType(App, "start_menu")).optional.child) bool {
    if (app.start_menu != which or app.slot.busy() or app.want_open or app.want_reload or app.want_run) return false;
    app.start_menu = null;
    return true;
}
