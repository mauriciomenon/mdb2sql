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
const GridSel = grid.GridSel;
const copySelection = grid.copySelection;

// A grade da aba atual e a celula escolhida nela (Editar > Copiar, Ctrl+Shift+C); `skip`: a coluna Termo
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
    defer ig.igPopStyleColor(2);
    const bar = ig.igBeginMainMenuBar();
    ig.igPopStyleVar(1);
    if (!bar) return;
    defer ig.igEndMainMenuBar();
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
        defer ig.igEndMenu();
        if (ig.igMenuItem_Bool(tr("menu_open"), "Ctrl+O", false, !app.opening())) app.want_browse = true;
        // so com um caminho no campo, como no Python e no Tauri (vazio: o Enter no campo abre a caixa de escolher)
        const typed = query.cleanPath(zstr(&app.path)).len > 0;
        if (ig.igMenuItem_Bool(tr("menu_open_typed"), null, false, !app.opening() and typed)) app.openTyped();
        if (ig.igMenuItem_Bool(tr("menu_reopen"), "F5", false, !app.opening())) app.want_refresh = true;
        ig.igSeparator();
        if (ig.igMenuItem_Bool(tr("menu_save"), "Ctrl+S", false, has_db)) app.want_save = .save;
        if (ig.igMenuItem_Bool(tr("menu_save_as"), "Ctrl+Shift+S", false, has_db)) app.want_save = .save_as;
        if (open_file) _ = ig.igOpenPopup_Str(export_l, 0);
        if (ig.igBeginMenu(export_l, has_db)) {
            defer ig.igEndMenu();
            app.exportItems();
        }
        ig.igSeparator();
        if (ig.igMenuItem_Bool(tr("menu_close"), "Ctrl+W", false, has_db)) app.want_close = true;
        ig.igSeparator();
        if (ig.igMenuItem_Bool(tr("menu_exit"), "Ctrl+Q", false, true)) app.requestExit();
    }
    // Editar: o que os menus das grades fazem, na grade da aba atual
    if (ig.igBeginMenu(edit_l, true)) {
        defer ig.igEndMenu();
        const cur = app.currentGrid();
        const cell = if (cur) |c| c.sel.row != null else false;
        if (ig.igMenuItem_Bool(tr("copy_value"), "Ctrl+C", false, cell)) copySelection(cur.?.g, cur.?.sel, false, false, 0);
        if (ig.igMenuItem_Bool(tr("copy_row"), "Ctrl+Shift+C", false, cell)) copySelection(cur.?.g, cur.?.sel, true, false, cur.?.skip);
        if (ig.igMenuItem_Bool(tr("copy_row_header"), null, false, cell)) copySelection(cur.?.g, cur.?.sel, true, true, cur.?.skip);
        if (ig.igMenuItem_Bool(tr("menu_copy_log"), null, false, session_log.text.items.len > 0)) setClipboard(session_log.slice());
        ig.igSeparator();
        if (ig.igMenuItem_Bool(tr("menu_search"), "Ctrl+F", false, has_db)) {
            app.want_tab = .data;
            app.focus_search = true;
        }
        const data_cell = has_db and app.tab == .data and app.data_sel.row != null;
        if (ig.igMenuItem_Bool(tr("filter_by_value"), null, false, data_cell)) app.data_sel.want_filter = true;
        if (ig.igMenuItem_Bool(tr("clear_filters"), null, false, has_db and app.filters.items.len > 0)) app.want_clear_filters = true;
        ig.igSeparator();
        const keyed = if (app.data) |g| g.keys.len == g.rows.len else false;
        if (ig.igMenuItem_Bool(tr("menu_mark"), tr("key_space"), false, data_cell and keyed)) app.want_mark = app.data_sel.row;
        if (ig.igMenuItem_Bool(tr("menu_unmark_all"), null, false, has_db and app.marksOf(app.selected).len > 0)) app.want_unmark_all = true;
    }
    if (ig.igBeginMenu(view_l, true)) {
        defer ig.igEndMenu();
        if (ig.igMenuItem_Bool(tr("tab_data"), "Ctrl+1", false, has_db)) app.want_tab = .data;
        if (ig.igMenuItem_Bool(tr("tab_schema"), "Ctrl+2", false, has_db)) app.want_tab = .schema;
        if (ig.igMenuItem_Bool(tr("tab_sql"), "Ctrl+3", false, has_db)) app.want_tab = .sql;
        if (ig.igMenuItem_Bool(tr("tab_terms"), "Ctrl+4", false, has_db)) app.want_tab = .terms;
        ig.igSeparator();
        // Linhas > 100 / 500 / 1000 (a lista da aba Dados)
        var rb: [96]u8 = undefined;
        if (ig.igBeginMenu(idLabel(&rb, "rows_label", "rows"), has_db)) {
            defer ig.igEndMenu();
            for (query.row_limits) |n| {
                var nb: [16]u8 = undefined;
                const item = std.fmt.bufPrintSentinel(&nb, "{d}", .{n}, 0) catch continue;
                if (ig.igMenuItem_Bool(item, null, app.limit == n, true) and n != app.limit) {
                    app.limit = n;
                    app.reloadFirstPage();
                }
            }
        }
        // Colunas... da grade da aba atual (o Esquema nao tem)
        const cols_sel: ?*GridSel = switch (app.tab) {
            .data => if (app.data != null) &app.data_sel else null,
            .sql => if (app.result != null) &app.result_sel else null,
            .terms => if (app.terms_grid != null) &app.terms_sel else null,
            .schema => null,
        };
        if (ig.igMenuItem_Bool(tr("columns_button"), null, false, has_db and cols_sel != null)) cols_sel.?.open_columns = true;
        var sb: [96]u8 = undefined;
        if (ig.igBeginMenu(idLabel(&sb, "menu_search_in", "search_in"), has_db)) {
            defer ig.igEndMenu();
            const pick: ?settings.SearchScope = if (ig.igMenuItem_Bool(tr("scope_table"), null, app.scope == .table, true))
                .table
            else if (ig.igMenuItem_Bool(tr("scope_all"), null, app.scope == .all, true)) .all else null;
            if (pick) |s| {
                app.want_tab = .data; // a busca e a da aba Dados
                app.setScope(s);
            }
        }
        if (ig.igMenuItem_Bool(tr("menu_only_marked"), null, app.only_marked, has_db and app.marksOf(app.selected).len > 0)) {
            app.only_marked = !app.only_marked;
            app.reloadFirstPage();
        }
        if (ig.igMenuItem_Bool(tr("menu_goto_tables"), "Ctrl+T", false, has_db)) app.focus_tables = true;
        if (ig.igMenuItem_Bool(tr("fav_toggle"), "Ctrl+D", false, has_db and app.selected != null)) app.want_fav = app.selected;
        ig.igSeparator();
        // desligado na Pesquisa Avancada, como no Python (la o Ctrl+Enter e dos termos)
        if (ig.igMenuItem_Bool(tr("menu_run_sql"), "Ctrl+Enter", false, has_db and app.hasSql() and app.tab != .terms)) {
            app.want_tab = .sql;
            app.want_run = true;
        }
        if (ig.igMenuItem_Bool(tr("templates"), null, false, has_db)) {
            app.want_tab = .sql;
            app.open_templates = true; // a aba SQL abre a lista do Modelos... ao ser desenhada
        }
        if (ig.igMenuItem_Bool(tr("terms_run"), "Enter", false, has_db and app.terms_counted[0] > 0)) {
            app.want_tab = .terms;
            app.want_terms = true;
        }
        ig.igSeparator();
        if (ig.igMenuItem_Bool(tr("menu_log"), "Ctrl+L", app.prefs.log_open, true)) app.setLogOpen(!app.prefs.log_open);
    }
    if (ig.igBeginMenu(settings_l, true)) {
        defer ig.igEndMenu();
        var tb: [96]u8 = undefined;
        const theme_l = idLabel(&tb, "menu_theme", "theme");
        if (ig.igBeginMenu(theme_l, true)) {
            defer ig.igEndMenu();
            const cur = app.prefs.theme;
            if (ig.igMenuItem_Bool(tr("theme_system"), null, cur == .system, true)) app.want_theme = .system;
            if (ig.igMenuItem_Bool(tr("theme_light"), null, cur == .light, true)) app.want_theme = .light;
            if (ig.igMenuItem_Bool(tr("theme_dark"), null, cur == .dark, true)) app.want_theme = .dark;
        }
        if (open_settings) _ = ig.igOpenPopup_Str(lang_l, 0);
        if (ig.igBeginMenu(lang_l, true)) {
            defer ig.igEndMenu();
            for (i18n.names, 0..) |n, i| {
                const l: i18n.Lang = @fromBackingInt(@intCast(i));
                if (ig.igMenuItem_Bool(n, null, i18n.lang == l, true)) app.want_lang = l;
            }
        }
        // as opcoes da tela, com o padrao gravado: escopo da busca e NULL (sem separador: como nas outras 3)
        var sb: [96]u8 = undefined;
        if (ig.igBeginMenu(idLabel(&sb, "menu_search_scope", "scope"), true)) {
            defer ig.igEndMenu();
            const cur = app.prefs.search_scope;
            const pick: ?settings.SearchScope = if (ig.igMenuItem_Bool(tr("scope_table"), null, cur == .table, true))
                .table
            else if (ig.igMenuItem_Bool(tr("scope_all"), null, cur == .all, true)) .all else null;
            if (pick) |s| {
                app.prefs.search_scope = s;
                app.savePrefs();
                app.setScope(s);
            }
        }
        // padrao da aba Termos: Valor inteiro ou Contem
        var mb: [96]u8 = undefined;
        if (ig.igBeginMenu(idLabel(&mb, "menu_term_match", "term_match"), true)) {
            defer ig.igEndMenu();
            const cur = app.prefs.term_match;
            const pick: ?settings.TermMatch = if (ig.igMenuItem_Bool(tr("match_whole"), null, cur == .whole, true))
                .whole
            else if (ig.igMenuItem_Bool(tr("match_contains"), null, cur == .contains, true)) .contains else null;
            if (pick) |m| {
                app.prefs.term_match = m;
                app.savePrefs();
                app.terms_match = m;
            }
        }
        if (ig.igMenuItem_Bool(tr("menu_show_null"), null, app.prefs.show_null, true)) {
            app.prefs.show_null = !app.prefs.show_null;
            app.savePrefs();
        }
        ig.igSeparator();
        if (ig.igMenuItem_Bool(tr("menu_preferences"), null, false, true)) app.want_prefs = .settings;
    }
    if (ig.igBeginMenu(help_l, true)) {
        defer ig.igEndMenu();
        if (ig.igMenuItem_Bool(tr("menu_about"), null, false, true)) app.want_about = true;
    }
    // atalhos do Python (os mesmos nas 4): Ctrl+O, Ctrl+F (busca), F5 (abrir de novo), Ctrl+Q, Ctrl+1/2/3 (abas),
    // Ctrl+L (Log), Ctrl+Enter (rodar o SQL); Ctrl+C fica na grade
    // com dialogo ou menu aberto nenhum dispara atras dele, como nas outras 3 (item 5)
    if (ig.igIsPopupOpen_Str("", ig.ImGuiPopupFlags_AnyPopup)) return;
    const chord = ig.igIsKeyChordPressed_Nil;
    const ctrl = ig.ImGuiMod_Ctrl;
    if (chord(ctrl | ig.ImGuiKey_O) and !app.opening()) app.want_browse = true;
    if (chord(ctrl | ig.ImGuiKey_L)) app.setLogOpen(!app.prefs.log_open);
    if (chord(ctrl | ig.ImGuiKey_Q)) app.requestExit();
    if (has_db) {
        if (chord(ctrl | ig.ImGuiKey_S)) app.want_save = .save;
        if (chord(ctrl | ig.ImGuiMod_Shift | ig.ImGuiKey_S)) app.want_save = .save_as;
        if (chord(ctrl | ig.ImGuiKey_W)) app.want_close = true;
        if (chord(ctrl | ig.ImGuiKey_T)) app.focus_tables = true;
        if (chord(ctrl | ig.ImGuiKey_D)) app.want_fav = app.selected; // favoritar a tabela aberta
        // Ctrl+Shift+C: copiar a linha da celula escolhida na grade da aba atual
        if (chord(ctrl | ig.ImGuiMod_Shift | ig.ImGuiKey_C)) if (app.currentGrid()) |c| copySelection(c.g, c.sel, true, false, c.skip);
        if (chord(ctrl | ig.ImGuiKey_F)) {
            app.want_tab = .data;
            app.focus_search = true;
        }
        if (ig.igIsKeyPressed_Bool(ig.ImGuiKey_F5, false)) app.want_refresh = true;
        // Espaco na aba Dados (fora de uma caixa de texto): marca ou desmarca a linha da celula selecionada
        if (app.tab == .data and !ig.igIsAnyItemActive() and ig.igIsKeyPressed_Bool(ig.ImGuiKey_Space, false)) if (app.data_sel.row) |r| {
            app.want_mark = r;
        };
        if (chord(ctrl | ig.ImGuiKey_1)) app.want_tab = .data;
        if (chord(ctrl | ig.ImGuiKey_2)) app.want_tab = .schema;
        if (chord(ctrl | ig.ImGuiKey_3)) app.want_tab = .sql;
        if (chord(ctrl | ig.ImGuiKey_4)) app.want_tab = .terms;
        // Ctrl+Enter: na aba Termos pesquisa os termos (menos dentro da caixa dos termos, onde Ctrl+Enter quebra a
        // linha e o Enter pesquisa); nas outras roda o SQL
        if (chord(ctrl | ig.ImGuiKey_Enter) or chord(ctrl | ig.ImGuiKey_KeypadEnter)) {
            if (app.tab == .terms) {
                if (!ig.igIsAnyItemActive()) app.want_terms = true;
            } else if (app.hasSql()) {
                app.want_tab = .sql;
                app.want_run = true;
            }
        }
    }
}

// O menu de --menu, uma vez, so depois que o banco abriu e nada esta rodando
pub fn takeStartMenu(app: *App, which: @typeInfo(@FieldType(App, "start_menu")).optional.child) bool {
    if (app.start_menu != which or app.slot.busy() or app.want_open or app.want_reload or app.want_run) return false;
    app.start_menu = null;
    return true;
}
