// Dialogos: Preferencias (as da aba e Configuracoes > Preferencias...), o progresso da Pesquisa Avancada, o Sobre, o
// "Como a pesquisa compara", o aviso do Linux sem X11 e as perguntas ao sair

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const platform = @import("../platform.zig");
const settings = dbm.settings;
const i18n = dbm.i18n;
const tr = i18n.tr;
const capture_on = @import("build_options").capture;
const main = @import("../main.zig");
const App = @import("app.zig").App;
const ExitAsk = @import("app.zig").ExitAsk;
const openLink = main.openLink;
const widgets = @import("widgets.zig");
const style = @import("style.zig");
const geo = @import("capture_dialogs.zig"); // --capture: a geometria (x_dialogs)
const data_tab = @import("data_tab.zig"); // a caixa Linhas, a mesma em Preferencias > Geral
const textSlice = widgets.textSlice;
const px = widgets.px;
const sizedButton = widgets.sizedButton;
const tabItem = widgets.tabItem;
const faintLine = widgets.faintLine;
const checkItem = widgets.checkItem;
const radioItem = widgets.radioItem;
const textWidth = widgets.textWidth;
const itemTooltip = widgets.itemTooltip;
const idLabel = widgets.idLabel;
const dialogKeyClose = widgets.dialogKeyClose;
const focusOnAppear = widgets.focusOnAppear;
const dialogButtonWidth = widgets.dialogButtonWidth;
const zstr = widgets.zstr;

// px de texto da caixa de andamento (dono 17/12: um tamanho so no trabalho todo), os --progress-min e --progress-max do
// Rust e do Go e os PROGRESS_WIDTHS do Python
const progress_text_min: f32 = 460;
const progress_text_max: f32 = 640;
const copyZ = widgets.copyZ;
const setClipboard = widgets.setClipboard;

extern fn glfwGetVersion(major: *c_int, minor: *c_int, rev: *c_int) void;

// A janela de Preferencias aberta (secao 22): o que esta sendo escolhido; so vale no OK
pub const PrefsWindow = struct {
    settings: bool, // Configuracoes > Preferencias... (com a aba Geral); false = o botao da aba
    tab: enum { general, terms } = .terms,
    match: settings.TermMatch,
    scope: settings.SearchScope,
    ignore: dbm.terms.Ignore,
    theme: settings.Theme = .system,
    lang: i18n.Lang = .en,
    data_scope: settings.SearchScope = .all,
    rows: u32 = dbm.query.default_limit, // Linhas padrao (1.5.4)
    show_null: bool = false,
    default_dir: [2048:0]u8 = @splat(0), // a pasta do Arquivo > Abrir, o texto do campo
    default_dir_start: [2048:0]u8 = @splat(0), // o texto com que a janela abriu: so grava se mudou
    button_focus: bool = false, // um botao (Cancelar, Escolher...) tinha o foco no quadro anterior: o Enter e dele
    choose_focus: bool = false, // o Escolher... com o foco neste quadro (prefsGeneral); entra no button_focus
    rows_open: bool = false, // a lista Linhas aberta no quadro anterior: o Enter e dela (escolhe), nao do OK
};

fn prefsTitle(buf: []u8, from_settings: bool) [:0]const u8 {
    return if (from_settings) idLabel(buf, "prefs_title", "prefs") else idLabel(buf, "terms_prefs_title", "prefs");
}

// Preferencias (secao 22): a do botao da aba (so esta execucao) ou Configuracoes > Preferencias... (Geral = o que o
// menu Configuracoes tem; Pesquisa Avancada = os padroes, gravados). Um item por linha, linha tenue entre os grupos;
// OK aplica, Cancelar e Esc nao mudam nada
pub fn drawPrefs(app: *App) void {
    var tb: [96]u8 = undefined;
    if (app.want_prefs) |k| {
        const p = &app.prefs;
        app.prefs_open = if (k == .settings) .{
            .settings = true,
            .tab = if (app.tab == .terms) .terms else .general,
            .match = p.term_match,
            .scope = p.terms_scope,
            .ignore = .{ .blank = !p.terms_keep_blank, .dash = !p.terms_keep_dash },
            .theme = p.theme,
            .lang = i18n.lang,
            .data_scope = p.search_scope,
            .rows = p.rows,
            .show_null = p.show_null,
        } else .{ .settings = false, .match = app.terms_match, .scope = app.terms_scope, .ignore = app.terms_ignore };
        if (k == .settings) {
            const x = &app.prefs_open.?;
            copyZ(&x.default_dir, settings.openDir(app.io, p.defaultDir(), app.user_dirs.downloads, app.user_dirs.home));
            x.default_dir_start = x.default_dir;
        }
        app.want_prefs = null;
        _ = ig.igOpenPopup_Str(prefsTitle(&tb, k == .settings), 0);
    }
    const w = if (app.prefs_open) |*x| x else return;
    var open = true;
    if (!widgets.beginDialog(prefsTitle(&tb, w.settings), &open, ig.ImGuiWindowFlags_AlwaysAutoResize)) {
        if (!open) app.prefs_open = null; // o X = Cancelar
        return;
    }
    defer widgets.endDialog();
    defer if (capture_on) geo.geoEnd(if (!w.settings) "prefs_search" else if (w.tab == .general) "prefs_general" else "prefs_terms");
    // Enter = OK antes das caixas serem desenhadas: o Enter do ImGui tambem marcava a caixa com o foco (marcava e
    // fechava); nas outras 3 o Enter so aceita. Com o foco num botao (Cancelar, Escolher...) o Enter e dele (prefsOk)
    const enter = (ig.igIsKeyPressed_Bool(ig.ImGuiKey_Enter, false) or ig.igIsKeyPressed_Bool(ig.ImGuiKey_KeypadEnter, false)) and !w.rows_open;
    if (dbm.screen.prefsOk(false, enter, w.button_focus)) {
        app.applyPrefs(w.*);
        app.prefs_open = null;
        return ig.igCloseCurrentPopup();
    }
    // largura minima (decisao 14): 340 px as da aba, 460 as de Configuracoes, com a margem de 20 px (beginDialog); a
    // caixa cresce com o conteudo
    ig.igDummy(.{ .x = px(dbm.screen.prefsMinWidth(w.settings)) - 2 * px(20), .y = 0 });
    widgets.pushFont(widgets.font_tab_ratio); // a barra na altura da letra das abas (widgets.tabItem)
    const tabs = w.settings and ig.igBeginTabBar("##prefs_tabs", 0);
    ig.igPopFont();
    if (tabs) {
        defer ig.igEndTabBar();
        var lb: [2][96]u8 = undefined;
        const first = ig.igIsWindowAppearing();
        const sel = ig.ImGuiTabItemFlags_SetSelected;
        const pad = ig.igGetStyle().*.FramePadding.y; // aqui as abas ficam na altura de sempre
        // no quadro em que a janela aparece a aba pedida so e escolhida (vale no seguinte): a que o ImGui ainda mostra,
        // a primeira ou a da vez anterior, nao troca a pedida (Preferencias aberta na Pesquisa Avancada abria na Geral)
        if (tabItem(idLabel(&lb[0], "prefs_general", "general"), if (first and w.tab == .general) sel else 0, pad)) {
            if (!first) w.tab = .general;
            ig.igEndTabItem();
        }
        if (tabItem(idLabel(&lb[1], "tab_terms", "terms"), if (first and w.tab == .terms) sel else 0, pad)) {
            if (!first) w.tab = .terms;
            ig.igEndTabItem();
        }
    }
    // a geometria confere do conteudo para baixo: a linha da barra de abas do ImGui passa meia margem da borda
    if (capture_on) geo.geoBegin();
    if (w.settings) {
        // as duas abas no mesmo lugar, a escondida invisivel e sem clique: a caixa fica do tamanho da maior e nao muda
        // ao trocar de aba (decisao 14)
        const top = ig.igGetCursorPos();
        var bottom = top.y;
        for ([_]@TypeOf(w.tab){ .general, .terms }) |tab| {
            const hidden = tab != w.tab;
            ig.igSetCursorPos(top);
            if (hidden) {
                ig.igPushStyleVar_Float(ig.ImGuiStyleVar_Alpha, 0);
                ig.igBeginDisabled(true);
            }
            ig.igPushID_Int(@backingInt(tab));
            ig.igBeginGroup();
            if (tab == .general) prefsGeneral(app, w) else prefsTerms(w);
            ig.igEndGroup();
            ig.igPopID();
            if (hidden) {
                ig.igEndDisabled();
                ig.igPopStyleVar(1);
            }
            bottom = @max(bottom, ig.igGetCursorPos().y);
        }
        ig.igSetCursorPos(.{ .x = top.x, .y = bottom });
    } else prefsTerms(w);
    // 28 px do ultimo item ao OK, como no Go e no Python (o ItemSpacing vem antes e depois do espaco)
    ig.igDummy(.{ .x = 0, .y = @max(0, px(28) - 2 * ig.igGetStyle().*.ItemSpacing.y) });
    const bw = dialogButtonWidth(&.{ "ok", "cancel" });
    ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - (2 * bw + ig.igGetStyle().*.ItemSpacing.x)));
    // Esc = Cancelar; com o foco no Cancelar o Enter e dele, como o botao padrao das outras 3 (antes o Enter aplicava
    // o OK tambem ali)
    if (dbm.screen.prefsOk(sizedButton(tr("ok"), bw, false), enter, w.button_focus)) {
        app.applyPrefs(w.*);
        app.prefs_open = null;
        return ig.igCloseCurrentPopup();
    }
    if (capture_on) geo.geoButton("ok");
    focusOnAppear();
    ig.igSameLine(0, -1);
    const cancel = sizedButton(tr("cancel"), bw, false);
    if (capture_on) geo.geoButton("cancel");
    w.button_focus = ig.igIsItemFocused() or w.choose_focus;
    w.choose_focus = false; // so vale no quadro em que o Escolher... foi desenhado (item 5: Enter nele tambem fechava)
    if (cancel or ig.igIsKeyPressed_Bool(ig.ImGuiKey_Escape, false)) {
        app.prefs_open = null;
        ig.igCloseCurrentPopup();
    }
}

// Configuracoes > Preferencias, aba Geral: o que o menu Configuracoes tem
fn prefsGeneral(app: *App, w: *PrefsWindow) void {
    ig.igTextDisabled("%s", tr("menu_theme").ptr);
    if (radioItem(tr("theme_system"), w.theme == .system)) w.theme = .system;
    if (radioItem(tr("theme_light"), w.theme == .light)) w.theme = .light;
    if (radioItem(tr("theme_dark"), w.theme == .dark)) w.theme = .dark;
    faintLine();
    ig.igTextDisabled("%s", tr("menu_language").ptr);
    for (i18n.names, 0..) |n, i| {
        const l: i18n.Lang = @fromBackingInt(@intCast(i));
        if (radioItem(n, w.lang == l)) w.lang = l;
    }
    faintLine();
    ig.igTextDisabled("%s", tr("menu_search_scope").ptr);
    if (radioItem(tr("scope_table"), w.data_scope == .table)) w.data_scope = .table;
    if (radioItem(tr("scope_all"), w.data_scope == .all)) w.data_scope = .all;
    faintLine();
    // 1.5.4 (dono 15/12): as Linhas com que o programa abre, a ultima Ajustar a janela (como Python e Go); dono 16/12: o
    // controle da aba Dados numa linha (as 5 opcoes em lista passavam da janela de 1280 x 800)
    if (data_tab.rowsCombo(tr("prefs_rows"), w.rows, &w.rows_open)) |n| w.rows = n;
    faintLine();
    _ = checkItem(tr("menu_show_null"), &w.show_null, ig.igGetTextLineHeight());
    faintLine();
    ig.igTextDisabled("%s", tr("prefs_default_dir").ptr);
    const bw = dialogButtonWidth(&.{ "ok", "cancel", "prefs_choose" });
    ig.igSetNextItemWidth(ig.igGetContentRegionAvail().x - bw - ig.igGetStyle().*.ItemSpacing.x);
    _ = ig.igInputText("##default_dir", &w.default_dir, w.default_dir.len + 1, 0, null, null);
    ig.igSameLine(0, -1);
    if (sizedButton(tr("prefs_choose"), bw, false)) app.want_pick_default_dir = true; // a caixa abre no update
    w.choose_focus = ig.igIsItemFocused();
}

// A Pesquisa Avancada: comparacao, escopo e as linhas da entrada que nao viram termo
fn prefsTerms(w: *PrefsWindow) void {
    ig.igTextDisabled("%s", tr("menu_term_match").ptr);
    // 1.5.3: o que cada comparacao faz, na dica das duas opcoes (como Python, Go e Rust)
    if (radioItem(tr("match_whole"), w.match == .whole)) w.match = .whole;
    itemTooltip(tr("match_tip"));
    if (radioItem(tr("match_contains"), w.match == .contains)) w.match = .contains;
    itemTooltip(tr("match_tip"));
    faintLine();
    ig.igTextDisabled("%s", tr("scope_label").ptr);
    if (radioItem(tr("scope_table"), w.scope == .table)) w.scope = .table;
    if (radioItem(tr("scope_all"), w.scope == .all)) w.scope = .all;
    faintLine();
    ig.igTextDisabled("%s", tr("terms_input_lines").ptr);
    _ = checkItem(tr("terms_ignore_blank"), &w.ignore.blank, ig.igGetTextLineHeight());
    _ = checkItem(tr("terms_ignore_dash"), &w.ignore.dash, ig.igGetTextLineHeight());
}

// A janela de progresso (Pesquisa Avancada, exportar e Arquivo > Salvar, como o Python): titulo, texto (quebra a linha),
// a barra e Cancelar, o padrao (Enter, Esc e o X tambem cancelam); abre depois de 0,15 s e some quando o trabalho termina
// ou e cancelado. A pergunta de sair com a exportacao rodando passa na frente (Voltar traz a janela de volta)
pub fn drawProgress(app: *App) void {
    const kind = dbm.screen.progressWindow(app.slot.req.kind, app.saving);
    var tb: [96]u8 = undefined;
    const title = switch (kind) {
        .terms => idLabel(&tb, "terms_run", "progress"),
        .save => idLabel(&tb, "btn_save", "progress"),
        else => idLabel(&tb, "menu_export", "progress"),
    };
    const running = kind != .none and app.slot.busy() and app.exit_ask == null and !app.slot.progress.cancel.load(.monotonic);
    if (running and ig.igGetTime() - app.busy_since > 0.15 and !ig.igIsPopupOpen_Str(title, 0)) _ = ig.igOpenPopup_Str(title, 0);
    var open = true;
    if (!beginModal(title, &open)) {
        if (!open) app.slot.cancel(); // o X (janela fechada nao cancela nada)
        return;
    }
    // a foto e "<passo>_<este nome>_<idioma>": o Salvar com outro nome, senao sobrescreve a da pesquisa (PR 35)
    defer endModal(if (kind == .terms) "progress" else "save_progress");
    if (!running) return ig.igCloseCurrentPopup();
    const done = app.slot.progress.done.load(.monotonic);
    const total = app.slot.progress.total.load(.monotonic);
    // dono 17/12: a caixa fica do tamanho do texto mais largo que o trabalho pode mostrar (o nome de tabela mais largo do
    // arquivo), entre o minimo e o maximo; a altura e a do texto mais alto dos dois (o atual quebra menos ou igual)
    var wb: [600]u8 = undefined;
    var xb: [600]u8 = undefined;
    const now = progressText(app, &wb, kind);
    const wide = widestProgress(app, &xb, kind);
    const bar_w = std.math.clamp(textWidth(wide), px(progress_text_min), px(progress_text_max));
    const text_h = @max(wrappedHeight(now, bar_w), wrappedHeight(wide, bar_w));
    const at = ig.igGetCursorPos();
    ig.igDummy(.{ .x = bar_w, .y = text_h }); // o lugar do texto mais alto: a caixa nao muda com o nome
    const after = ig.igGetCursorPos();
    ig.igSetCursorPos(at);
    ig.igPushTextWrapPos(at.x + bar_w);
    textSlice(now);
    ig.igPopTextWrapPos();
    ig.igSetCursorPos(after);
    const frac: f32 = if (total == 0) 0 else @floatCast(@as(f64, @floatFromInt(@min(done, total))) / @as(f64, @floatFromInt(total)));
    var ob: [64]u8 = undefined;
    const r = &app.slot.req;
    const unit = if (r.export_kind.countsTables()) i18n.trCount("unit_tables", total) else i18n.trCount("unit_rows", total);
    ig.igProgressBar(frac, .{ .x = bar_w, .y = 0 }, if (kind == .terms or total == 0) "" else i18n.fmtZ(&ob, "progress_overlay", .{ done, total, unit }));
    const bw = dialogButtonWidth(&.{"cancel"});
    ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - bw));
    const cancel = sizedButton(tr("cancel"), bw, false);
    if (capture_on) geo.geoButton("cancel");
    focusOnAppear(); // Cancelar: o botao padrao (o Enter, como o Python)
    if (cancel or !open or ig.igIsKeyPressed_Bool(ig.ImGuiKey_Escape, false)) app.slot.cancel();
}

// Esc durante a abertura de um arquivo (decisao 5): "Cancelar a abertura de <arquivo>?" com Sim e Nao do catalogo e o
// titulo Abrir banco de dados; Nao e o padrao (foco visivel) e Enter, Esc e o X = Nao: a abertura continua. Sim cancela,
// como o Cancelar da barra de baixo. A pergunta some quando a abertura termina. Esc com um menu, um dialogo ou um campo
// em edicao e deles; a pergunta abre no quadro seguinte ao Esc (nele o Esc ja nao conta como o Nao dela)
// O vao de 14 px e os botoes Sim e Nao a direita, da mesma largura, com o foco no Nao (o seguro): as perguntas de
// cancelar a abertura e de substituir arquivos (1.5.3: um lugar so; eram duas copias)
pub fn yesNoButtons() struct { yes: bool, no: bool } {
    widgets.buttonGap();
    const bw = dialogButtonWidth(&.{ "yes", "no" });
    ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - 2 * bw - ig.igGetStyle().*.ItemSpacing.x));
    const yes = sizedButton(tr("yes"), bw, false);
    if (capture_on) geo.geoButton("yes");
    ig.igSameLine(0, -1);
    const no = sizedButton(tr("no"), bw, false);
    if (capture_on) geo.geoButton("no");
    focusOnAppear(); // Nao: o padrao (o seguro)
    return .{ .yes = yes, .no = no };
}

pub fn drawCancelOpen(app: *App) void {
    var tb: [96]u8 = undefined;
    const title = idLabel(&tb, "open_title", "cancel_open");
    const esc = ig.igIsKeyPressed_Bool(ig.ImGuiKey_Escape, false);
    const asking = app.ask_cancel_open and app.slot.busyWith(.open);
    if (!asking and !ig.igIsPopupOpen_Str(title, 0)) {
        const taken = ig.igIsPopupOpen_Str("", ig.ImGuiPopupFlags_AnyPopup) or ig.igIsAnyItemActive();
        app.ask_cancel_open = dbm.screen.escAsksOpen(if (app.slot.busy()) app.slot.req.kind else null, taken, esc);
        return;
    }
    if (!ig.igIsPopupOpen_Str(title, 0)) _ = ig.igOpenPopup_Str(title, 0);
    var open = true;
    if (!beginModal(title, &open)) {
        if (!open) app.ask_cancel_open = false; // o X = Nao
        return;
    }
    defer endModal("cancel_open");
    var qb: [700]u8 = undefined;
    ig.igPushTextWrapPos(ig.igGetFontSize() * 30);
    textSlice(i18n.fmt(&qb, "cancel_open_ask", .{std.fs.path.basename(zstr(&app.slot.req.path))}));
    ig.igPopTextWrapPos();
    const answer = yesNoButtons();
    const step = dbm.screen.openAskStep(asking, answer.yes, answer.no or esc or !open); // o X = Nao
    if (step.cancel) app.slot.cancel();
    if (step.asking) return;
    app.ask_cancel_open = false;
    ig.igCloseCurrentPopup();
}

// Uma caixa do tamanho do conteudo: sem a caixa na tela, `open` so fica false quando o X a fechou (dbm.screen.closedByX)
pub fn beginModal(title: [:0]const u8, open: *bool) bool {
    const was_open = ig.igIsPopupOpen_Str(title, 0);
    const shown = widgets.beginDialog(title, open, ig.ImGuiWindowFlags_AlwaysAutoResize);
    if (!shown) open.* = !dbm.screen.closedByX(was_open, open.*);
    if (capture_on and shown) geo.geoBegin();
    return shown;
}

// O fim dela; `name`: o nome na geometria do --capture
pub fn endModal(name: []const u8) void {
    defer widgets.endDialog();
    if (capture_on) geo.geoEnd(name);
}

// O texto do trabalho com janela: "Pesquisando termos: tabela 3 de 287 (orders)", "Exportando para X.csv",
// "Salvando em X.sqlite" (a barra de baixo mostra o mesmo)
pub fn progressText(app: *const App, buf: []u8, kind: dbm.screen.ProgressWindow) []const u8 {
    const r = &app.slot.req;
    const name = std.fs.path.basename(r.destPath());
    switch (kind) {
        .terms => {
            const done = app.slot.progress.done.load(.monotonic);
            const total = app.slot.progress.total.load(.monotonic);
            const names = app.db.table_names;
            const at = if (r.terms_only) |o| o else @min(done, names.len -| 1);
            return i18n.fmt(buf, "terms_progress", .{ @min(done + 1, @max(total, 1)), @max(total, 1), if (at < names.len) names[at] else "" });
        },
        .save => return i18n.fmt(buf, "save_running", .{name}),
        else => return i18n.fmt(buf, "export_running", .{name}),
    }
}

// O texto mais largo que o trabalho pode mostrar (dono 17/12, como Go, Rust e Python): na pesquisa, a tabela de nome mais
// largo do arquivo e o total de tabelas do arquivo no lugar da contagem, tambem com Tabela atual (17/12: era so
// a pesquisada, e a caixa saia mais estreita que nas outras 3); exportar e salvar tem um texto so
fn widestProgress(app: *const App, buf: []u8, kind: dbm.screen.ProgressWindow) []const u8 {
    if (kind != .terms) return progressText(app, buf, kind);
    const names = app.db.table_names;
    var wide: []const u8 = "";
    for (names) |n| {
        if (textWidth(n) > textWidth(wide)) wide = n;
    }
    return i18n.fmt(buf, "terms_progress", .{ @max(names.len, 1), @max(names.len, 1), wide });
}

// A altura de `s` quebrado em `w` px
fn wrappedHeight(s: []const u8, w: f32) f32 {
    return ig.igCalcTextSize(s.ptr, s.ptr + s.len, false, w).y;
}

pub fn applyPrefs(app: *App, w: PrefsWindow) void {
    app.terms_match = w.match;
    app.terms_scope = w.scope;
    app.terms_ignore = w.ignore;
    app.countTerms(); // as linhas ignoradas mudam a contagem e o Pesquisar
    if (!w.settings) return; // Preferencias... da aba: so esta execucao
    const p = &app.prefs;
    p.term_match = w.match;
    p.terms_scope = w.scope;
    p.terms_keep_blank = !w.ignore.blank;
    p.terms_keep_dash = !w.ignore.dash;
    p.show_null = w.show_null;
    if (w.data_scope != p.search_scope) {
        p.search_scope = w.data_scope;
        app.setScope(w.data_scope);
    }
    if (w.rows != p.rows) { // gravada, e as Linhas de agora mudam junto (como Python e Go)
        p.rows = w.rows;
        app.setLimit(w.rows);
    }
    const dir = std.mem.trim(u8, zstr(&w.default_dir), &std.ascii.whitespace);
    if (!std.mem.eql(u8, dir, zstr(&w.default_dir_start))) p.setDefaultDir(dir);
    app.savePrefs();
    if (w.theme != p.theme) app.want_theme = w.theme;
    if (w.lang != i18n.lang) app.want_lang = w.lang;
}

// O passo entre as linhas do Sobre das outras 3 (a linha de 14 px x 1,4 e 4 px entre elas: Dialogs.svelte dialog.about p)
// e a margem antes da primeira e depois da ultima, px a 100% (dono 16/12 16h55; o ImGui dava 25 px)
const about_line_step: f32 = 19.6 + 4;
const about_line_margin: f32 = 4;

pub fn drawAbout(app: *App) void {
    var tb: [96]u8 = undefined;
    const title = idLabel(&tb, "about_title", "about");
    if (app.want_about) {
        _ = ig.igOpenPopup_Str(title, 0);
        app.about_open = true;
    }
    app.want_about = false;
    // a margem de todo dialogo (20 px, decisao 15): a linha do commit nao encosta na borda; a caixa cresce com ela. O
    // titulo vai na faixa de cima, como nas outras caixas (dono 16/12, pedido 108; era ao lado do icone)
    if (!widgets.beginDialog(title, &app.about_open, ig.ImGuiWindowFlags_AlwaysAutoResize)) return;
    defer widgets.endDialog();
    if (capture_on) geo.geoBegin();
    defer if (capture_on) geo.geoEnd("about");
    if (!app.about_open) ig.igCloseCurrentPopup(); // --capture fecha pelo estado
    const about = dbm.about;
    // o icone do app a esquerda, no alto, e as linhas e os links ao lado dele, como o Python (about.icon)
    const icon = about.icon(app.about_icon != 0, widgets.ui_scale);
    if (icon.size > 0) {
        ig.igImage(.{ ._TexData = null, ._TexID = app.about_icon }, .{ .x = icon.size, .y = icon.size }, .{ .x = 0, .y = 0 }, .{ .x = 1, .y = 1 });
        ig.igSameLine(0, icon.gap);
    }
    ig.igBeginGroup();
    // dono 16/12 16h55 (o Sobre do tamanho das outras 3): cada linha no passo das linhas do Rust (about_line_step; o
    // ItemSpacing dava 22,9 px na foto), a primeira depois da margem dela; a largura e a do conteudo, como la (a linha
    // mais longa ao lado do icone)
    const top = ig.igGetCursorPosY() + px(about_line_margin);
    // item 18 b: so estas linhas, nesta ordem, igual nas 4 (texto tecnico, a fonte de toda a tela; about.linesFor)
    var glfw_ver: [3]c_int = undefined;
    glfwGetVersion(&glfw_ver[0], &glfw_ver[1], &glfw_ver[2]);
    var bufs: [4][200]u8 = undefined;
    const lines = about.linesNow(&bufs, std.mem.span(ig.igGetVersion()), glfw_ver, dbm.libraryVersion());
    for (lines, 0..) |line, i| {
        ig.igSetCursorPosY(top + @as(f32, @floatFromInt(i)) * px(about_line_step));
        textSlice(line);
    }
    // GitHub / GitLab: links (abrem no navegador), na linha seguinte
    ig.igSetCursorPosY(top + @as(f32, @floatFromInt(lines.len)) * px(about_line_step));
    for (about.links, 0..) |link, i| {
        if (i > 0) {
            ig.igSameLine(0, -1);
            textSlice("/");
            ig.igSameLine(0, -1);
        }
        if (ig.igTextLink(link.label)) openLink(link.url);
        itemTooltip(tr("about_open_browser"));
    }
    ig.igEndGroup();
    // Fechar a direita, 16 px abaixo dos links mais a margem da ultima linha (sem linha, como as outras 3), na largura dos
    // botoes de dialogo
    ig.igDummy(.{ .x = 0, .y = @max(0, px(16 + about_line_margin) - 2 * ig.igGetStyle().*.ItemSpacing.y) });
    const bw = dialogButtonWidth(&.{"close"});
    ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - bw));
    if (sizedButton(tr("close"), bw, false) or dialogKeyClose()) ig.igCloseCurrentPopup();
    if (capture_on) geo.geoButton("close");
    focusOnAppear(); // Fechar: o padrao, com o foco visivel (ZI-A7)
}

// "Como a pesquisa compara" (dono 16/12, pedido 102), o ? da linha do Exato | Contem da Pesquisa Avancada: a dica dos modos, os
// exemplos da caixa vazia numa tabela (Modo | Termo | Acha | Nao acha, os titulos no tom da dica) e as regras, com a
// caixa, as margens e o Fechar do padrao (o foco nele: Enter; Esc e o x tambem fecham). O texto quebra na largura da
// pergunta de sair (exit_text_w), como o do Python
pub fn drawHow(app: *App) void {
    var tb: [96]u8 = undefined;
    const title = idLabel(&tb, "terms_how", "how");
    if (app.want_how) {
        _ = ig.igOpenPopup_Str(title, 0);
        app.how_open = true;
    }
    app.want_how = false;
    if (!widgets.beginDialog(title, &app.how_open, ig.ImGuiWindowFlags_AlwaysAutoResize)) return;
    defer widgets.endDialog();
    if (capture_on) geo.geoBegin();
    defer if (capture_on) geo.geoEnd("how");
    if (!app.how_open) ig.igCloseCurrentPopup(); // --capture fecha pelo estado
    const text_w = px(exit_text_w);
    ig.igPushTextWrapPos(ig.igGetCursorPosX() + text_w);
    textSlice(tr("match_tip"));
    ig.igPopTextWrapPos();
    widgets.buttonGap();
    const gap = px(style.hint_column);
    ig.igPushStyleVarX(ig.ImGuiStyleVar_CellPadding, gap / 2); // hint_column entre as colunas, como a caixa vazia
    if (ig.igBeginTable("##how_examples", 4, ig.ImGuiTableFlags_SizingFixedFit | widgets.list_rows, .{ .x = 0, .y = 0 }, 0)) {
        defer ig.igEndTable();
        ig.igTableNextRow(0, 0);
        for ([_][:0]const u8{ tr("terms_col_mode"), tr("terms_col_term"), tr("terms_col_finds"), tr("terms_col_misses") }) |head| {
            _ = ig.igTableNextColumn();
            ig.igTextDisabled("%s", head.ptr);
        }
        for (dbm.terms.examples) |e| {
            var mb: [96]u8 = undefined;
            ig.igTableNextRow(0, 0);
            for ([_][]const u8{ dbm.screen.matchName(e.match), e.term, e.finds, dbm.screen.missText(&mb, e) }) |cell| {
                _ = ig.igTableNextColumn();
                textSlice(cell);
            }
        }
    }
    ig.igPopStyleVar(1);
    widgets.buttonGap();
    ig.igPushTextWrapPos(ig.igGetCursorPosX() + text_w);
    for ([_][:0]const u8{ tr("terms_how_lines"), tr("terms_how_ignored"), tr("terms_how_numbers"), tr("terms_how_where") }) |rule| {
        ig.igBullet(); // ja deixa o texto na mesma linha
        textSlice(rule);
    }
    ig.igPopTextWrapPos();
    // Fechar a direita, 16 px abaixo das regras, como o Sobre
    ig.igDummy(.{ .x = 0, .y = @max(0, px(16) - 2 * ig.igGetStyle().*.ItemSpacing.y) });
    const bw = dialogButtonWidth(&.{"close"});
    ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - bw));
    if (sizedButton(tr("close"), bw, false) or dialogKeyClose()) {
        app.how_open = false;
        ig.igCloseCurrentPopup();
    }
    if (capture_on) geo.geoButton("close");
    focusOnAppear(); // Fechar: o padrao, com o foco visivel
}

// Linux sem X11: aviso curto da abertura (Wayland por reserva): 2 linhas de texto, a distro com o comando
// selecionavel e Copiar, o link Ajuda (abre o navegador) e OK
pub fn drawDisplayWarning(app: *App) void {
    const w = if (app.display_warning) |*x| x else return;
    var tb: [96]u8 = undefined;
    const title = idLabel(&tb, "display_title", "display");
    if (!app.display_shown) {
        _ = ig.igOpenPopup_Str(title, 0);
        app.display_shown = true;
    }
    var open = true;
    if (!widgets.beginDialog(title, &open, ig.ImGuiWindowFlags_AlwaysAutoResize)) {
        if (!open) app.display_warning = null; // o X = OK
        return;
    }
    defer widgets.endDialog();
    if (capture_on) geo.geoBegin();
    defer if (capture_on) geo.geoEnd("display");
    if (capture_on and app.display_dismiss) {
        app.display_warning = null;
        return ig.igCloseCurrentPopup();
    }
    const text = w.text();
    const lines_end = if (w.command_len > 0) std.mem.lastIndexOfScalar(u8, text[0..w.command_start], '\n') orelse text.len else text.len;
    ig.igPushTextWrapPos(ig.igGetFontSize() * 34);
    textSlice(text[0..lines_end]);
    ig.igPopTextWrapPos();
    const copy_l = tr("copy");
    const ok_l = tr("ok");
    const bw = dialogButtonWidth(&.{ "copy", "ok" });
    if (w.command_len > 0) {
        // "<distro>:" e o comando numa caixa somente leitura (selecionavel) com Copiar ao lado
        ig.igAlignTextToFramePadding();
        textSlice(text[lines_end + 1 .. w.command_start]);
        ig.igSameLine(0, -1);
        const cmd = std.fmt.bufPrintSentinel(&app.display_cmd, "{s}", .{w.command()}, 0) catch "";
        // a caixa do comando nunca passa da janela (720 px): o resto rola dentro dela e Copiar copia tudo
        const room = ig.igGetMainViewport().*.Size.x - 2 * px(16) - 2 * px(20) - (ig.igGetCursorPosX() - ig.igGetCursorStartPos().x) - ig.igGetStyle().*.ItemSpacing.x - bw;
        ig.igSetNextItemWidth(@min(@max(textWidth(cmd) + 2 * ig.igGetStyle().*.FramePadding.x + 4, ig.igGetFontSize() * 12), room));
        _ = ig.igInputText("##displaycmd", &app.display_cmd, app.display_cmd.len + 1, ig.ImGuiInputTextFlags_ReadOnly, null, null);
        ig.igSameLine(0, -1);
        if (sizedButton(copy_l, bw, false)) setClipboard(cmd);
        if (capture_on) geo.geoButton("copy");
    }
    ig.igSpacing();
    ig.igAlignTextToFramePadding();
    if (ig.igTextLink(tr("display_help"))) if (main.main_io) |io| platform.openUrl(io, dbm.display.help_url);
    ig.igSameLine(0, -1);
    ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - bw));
    if (sizedButton(ok_l, bw, false) or dialogKeyClose()) {
        app.display_warning = null;
        ig.igCloseCurrentPopup();
    }
    if (capture_on) geo.geoButton("ok");
    focusOnAppear(); // OK: o padrao, com o foco visivel (ZI-A7)
}

// Perguntas ao sair do programa. Access convertido e nao salvo: "Salvar" a esquerda; "Voltar" e "Sair" a direita,
// lado a lado. Exportacao em andamento: "Voltar" e "Sair" (Sair cancela a exportacao; o arquivo pela metade e
// apagado). Esc e o X da caixa = Voltar.
pub const exit_box_w: f32 = 580; // largura da caixa da pergunta de sair (px a 100%): 538 de texto + 2 x 20 + as bordas (dono 13/12), as 4
pub const exit_text_w: f32 = 538;

pub fn drawExit(app: *App) void {
    var tb: [2][96]u8 = undefined;
    const titles = [_][:0]const u8{ idLabel(&tb[0], "export_run_title", "exit_export"), idLabel(&tb[1], "converted_title", "exit_unsaved") };
    for (titles, [_]ExitAsk{ .export_running, .unsaved }) |title, kind| {
        const want = app.exit_ask == kind;
        if (want and !ig.igIsPopupOpen_Str(title, 0)) _ = ig.igOpenPopup_Str(title, 0);
        var open = true;
        // dono 13/12: a caixa das perguntas com 580 px (o texto quebra em 538) nas 4, a altura pelo conteudo (0); numa
        // janela estreita, 16 px de folga de cada lado (como a pergunta de exportar; no Tauri)
        const box_w = @min(px(exit_box_w), ig.igGetMainViewport().*.Size.x - 2 * px(16));
        ig.igSetNextWindowSize(.{ .x = box_w, .y = 0 }, ig.ImGuiCond_Always);
        // dono 16/12 16h30: com a faixa de titulo, como toda caixa (o "sem faixa" das 15h saiu); a do Access nao salvo
        // diz "Banco nao salvo" na faixa e so pergunta
        if (!widgets.beginDialog(title, &open, 0)) {
            if (!open and want) app.exit_ask = null; // o X fecha o popup antes de chegar aqui
            continue;
        }
        defer widgets.endDialog();
        if (capture_on) geo.geoBegin();
        defer if (capture_on) geo.geoEnd(if (kind == .unsaved) "exit_unsaved" else "exit_export");
        if (!want or !open or ig.igIsKeyPressed_Bool(ig.ImGuiKey_Escape, false)) {
            if (want) app.exit_ask = null;
            ig.igCloseCurrentPopup();
            continue;
        }
        var mb: [1300]u8 = undefined;
        // --capture (o banco da captura nao e Access): um nome longo de arquivo do dono, para a foto e a conferencia da frase
        const source = if (app.converted) |*cv| zstr(&cv.source) else if (capture_on) dbm.capture.exit_source else "";
        ig.igPushTextWrapPos(@min(px(20 + exit_text_w), box_w - px(22))); // local a janela: a margem de 20 px do dialogo e depois o texto
        textSlice(if (kind == .unsaved)
            i18n.fmt(&mb, "exit_text", .{std.fs.path.stem(source)})
        else
            i18n.fmt(&mb, "export_run_text", .{std.fs.path.basename(app.slot.req.destPath())}));
        ig.igPopTextWrapPos();
        widgets.buttonGap(); // 14 px ate os botoes, como Go, Rust e Python
        const save_l = tr("btn_save");
        const back_l = tr("btn_back");
        const exit_l = tr("btn_exit");
        const bw = dialogButtonWidth(&.{ "btn_save", "btn_back", "btn_exit" });
        if (kind == .unsaved) {
            // Salvar abre a caixa de Arquivo > Salvar; cancelada, esta pergunta volta
            if (sizedButton(save_l, bw, false)) {
                app.exit_ask = null;
                app.exit_save = true;
                app.want_save = .save;
                ig.igCloseCurrentPopup();
            }
            if (capture_on) geo.geoButton("save");
            ig.igSameLine(0, -1);
        }
        ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - 2 * bw - ig.igGetStyle().*.ItemSpacing.x));
        if (sizedButton(back_l, bw, false)) {
            app.exit_ask = null;
            ig.igCloseCurrentPopup();
        }
        if (capture_on) geo.geoButton("back");
        if (kind == .export_running) focusOnAppear(); // exportacao em andamento: foco em Voltar
        ig.igSameLine(0, -1);
        if (sizedButton(exit_l, bw, false)) {
            app.exit_ask = null;
            ig.igCloseCurrentPopup();
            if (kind == .export_running) {
                app.slot.cancel();
                app.exitUnlessUnsaved();
            } else app.quit = true;
        }
        if (kind == .unsaved) focusOnAppear(); // dono 09/12: foco inicial (Enter) em Sair sem salvar
        if (capture_on) geo.geoButton("exit");
    }
}
