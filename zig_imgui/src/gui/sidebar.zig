// Lateral: a lista de tabelas com o filtro, as favoritas no topo, o menu do clique direito e a coluna Linhas

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const i18n = dbm.i18n;
const tr = i18n.tr;
const capture_on = @import("build_options").capture;
const App = @import("app.zig").App;
const widgets = @import("widgets.zig");
const selectable = widgets.selectable;
const plainEnter = widgets.plainEnter;
const selectedText = widgets.selectedText;
const textWidth = widgets.textWidth;
const tooltip = widgets.tooltip;
const itemTooltip = widgets.itemTooltip;
const rightAlign = widgets.rightAlign;
const columnHeader = widgets.columnHeader;
const zstr = widgets.zstr;
const status = @import("status.zig");
const logEvent = status.logEvent;

var table_order_err: dbm.log.Once = .{}; // lista de tabelas (refeita a cada quadro)

pub fn drawTables(app: *App) void {
    ig.igSetNextItemWidth(-1);
    // filtra 300 ms depois da ultima tecla; Enter filtra na hora
    var hb: [96]u8 = undefined;
    if (plainEnter(ig.igInputTextWithHint("##filter", i18n.fmtCountZ(&hb, "filter_tables", app.db.table_names.len, .{app.db.table_names.len}), &app.table_filter, app.table_filter.len + 1, ig.ImGuiInputTextFlags_EnterReturnsTrue, null, null))) {
        app.table_filter_wait.due = null;
        app.table_filter_applied = app.table_filter;
    } else if (ig.igIsItemEdited()) app.table_filter_wait.edited(ig.igGetTime());
    itemTooltip(tr("search_rule"));
    // favoritas primeiro, em ordem alfabetica; depois as outras na ordem do arquivo (o filtro vale para todas)
    // refeita a cada quadro: o erro vai para o Log uma vez (de novo so depois de dar certo)
    var fbuf: [app.table_filter.len]u8 = undefined;
    const words = dbm.gridtools.fold(&fbuf, zstr(&app.table_filter_applied));
    if (dbm.gridtools.tableOrder(app.gpa, &app.table_order, &app.filter_scratch, app.db.table_names, app.favorites.items, words)) |_| {
        table_order_err.ok();
    } else |e| if (table_order_err.first(e)) {
        var eb: [128]u8 = undefined;
        logEvent(.err, i18n.fmt(&eb, "err_generic", .{i18n.errText(e)}));
    }
    // Linhas encostada na direita (como nas outras 3), sem barra horizontal quando cabe e sem cortar nomes longos
    const st = ig.igGetStyle();
    var max_name: f32 = textWidth(tr("col_table"));
    var max_rows: f32 = textWidth(tr("col_rows"));
    for (app.table_order.items) |idx| {
        const name = app.db.table_names[idx];
        const fav_w: f32 = if (dbm.gridtools.isFavorite(app.favorites.items, name)) textWidth("\u{2605} ") else 0;
        max_name = @max(max_name, fav_w + textWidth(name));
        if (idx < app.counts.len and app.counts[idx] != dbm.Db.uncounted) {
            var rb: [32]u8 = undefined;
            max_rows = @max(max_rows, textWidth(i18n.num(&rb, app.counts[idx])));
        }
    }
    const rows_w = @ceil(max_rows);
    const avail = ig.igGetContentRegionAvail();
    const line_h = ig.igGetTextLineHeight() + 2 * st.*.CellPadding.y;
    const has_vscroll = @as(f32, @floatFromInt(app.table_order.items.len + 1)) * line_h > avail.y - 2;
    const usable_w = avail.x - (if (has_vscroll) st.*.ScrollbarSize + 1 else 2);
    // bordas externas (2) + interna (1) + 2*CellPadding por coluna (4) + conteudo das duas
    const min_w = @ceil(max_name) + rows_w + 4 * st.*.CellPadding.x + 3;
    const inner_w: f32 = if (min_w > usable_w) min_w else 0;
    // colunas na largura do conteudo: o nome inteiro aparece (rolagem horizontal se o painel for estreito)
    // moldura e linhas tenues nos dois sentidos, como a grade dos dados (dono 05/12)
    const flags = ig.ImGuiTableFlags_RowBg | ig.ImGuiTableFlags_ScrollY | ig.ImGuiTableFlags_ScrollX | ig.ImGuiTableFlags_Borders;
    // a base da lista (branca no claro) ate embaixo, nao so atras das linhas: o fundo da area que rola
    ig.igPushStyleColor_U32(ig.ImGuiCol_ChildBg, ig.igGetColorU32_Col(ig.ImGuiCol_TableRowBg, 1));
    const began = ig.igBeginTable("##tbl", 2, flags, .{ .x = 0, .y = 0 }, inner_w);
    ig.igPopStyleColor(1);
    if (!began) return;
    defer ig.igEndTable();
    ig.igTableSetupScrollFreeze(0, 1);
    ig.igTableSetupColumn(tr("col_table"), ig.ImGuiTableColumnFlags_WidthStretch, 1, 0);
    ig.igTableSetupColumn(tr("col_rows"), ig.ImGuiTableColumnFlags_WidthFixed, rows_w, 0);
    // o cabecalho "Linhas" a esquerda como os outros titulos (dono 10/12); so os numeros vao a direita
    ig.igTableNextRow(ig.ImGuiTableRowFlags_Headers, widgets.headerHeight());
    if (ig.igTableSetColumnIndex(0)) ig.igTableHeader(tr("col_table"));
    if (ig.igTableSetColumnIndex(1)) {
        _ = columnHeader(tr("col_rows"), false, null);
    }
    widgets.headerBottom(); // a linha de baixo do cabecalho com 2 px, como a grade (1.5.3)
    // Exibir > Ir para a lista de tabelas: foco na tabela escolhida (ou na primeira), como nas outras 3; nao no filtro
    const shown = app.table_order.items;
    const in_list = if (app.selected) |s| std.mem.indexOfScalar(usize, shown, s) != null else false;
    const focus: ?usize = if (!app.focus_tables or shown.len == 0) null else if (in_list) app.selected else shown[0];
    app.focus_tables = false;
    for (app.table_order.items) |i| {
        const name = app.db.table_names[i];
        const fav = dbm.gridtools.isFavorite(app.favorites.items, name);
        ig.igTableNextRow(0, 0);
        _ = ig.igTableNextColumn();
        ig.igPushID_Int(@intCast(i));
        // "##" + PushID: o rotulo fica vazio e o nome (que nao termina em 0) vai por selectedText
        const chosen = app.selected == i;
        if (focus == i) {
            ig.igSetScrollHereY(0.5);
            ig.igSetKeyboardFocusHere(0);
        }
        // a tabela que ja esta aberta (ou ja pedida): o clique nao faz nada, como nas outras 3 (dono 15/12)
        if (selectable("##t", chosen, ig.ImGuiSelectableFlags_SpanAllColumns) and app.tableWanted() != i) {
            app.want_select = i;
            app.scope = .table; // a aba Data mostra a tabela escolhida
        }
        const hovered = ig.igIsItemHovered(0);
        // clique direito: Favoritar / Desfavoritar (--capture abre o menu sem mouse, logo abaixo da linha)
        if (capture_on and app.fav_menu == i) {
            app.fav_menu = null;
            _ = ig.igOpenPopup_Str("##tablemenu", 0);
            ig.igSetNextWindowPos(.{ .x = ig.igGetItemRectMin().x + 24, .y = ig.igGetItemRectMax().y }, ig.ImGuiCond_Always, .{ .x = 0, .y = 0 });
        }
        widgets.pushMenuBox(); // caixa e itens de 29 px, como os menus da barra (e os do Rust)
        widgets.pushPanelBorder();
        const table_menu = ig.igBeginPopupContextItem("##tablemenu", ig.ImGuiPopupFlags_MouseButtonRight);
        widgets.popMenuBox();
        if (table_menu) {
            defer ig.igEndPopup();
            ig.igPushStyleColor_U32(ig.ImGuiCol_NavCursor, 0); // sem o anel do foco, como a barra de menus (item 5)
            defer ig.igPopStyleColor(1);
            widgets.pushMenuItems(false, widgets.copy_menu);
            defer ig.igPopStyleVar(2);
            if (widgets.menuItem(if (fav) tr("fav_remove") else tr("fav_add"), null, false, true)) app.want_fav = i;
        }
        ig.igPopStyleColor(1);
        ig.igPopID();
        if (app.selected == i and app.reveal_selected) {
            ig.igSetScrollHereY(0.5);
            app.reveal_selected = false;
        }
        ig.igSameLine(0, 0);
        // nome mais largo que a coluna (painel estreito): o nome inteiro aparece no tooltip
        if (hovered and textWidth(name) > ig.igGetContentRegionAvail().x) tooltip(name);
        // favorita: "★ " antes do nome, na cor do texto
        if (fav) {
            selectedText(chosen, "\u{2605} ");
            ig.igSameLine(0, 0);
        }
        selectedText(chosen, name);
        _ = ig.igTableNextColumn();
        if (i < app.counts.len and app.counts[i] != dbm.Db.uncounted) { // sem contagem: a celula vazia
            var nb: [32]u8 = undefined;
            const n = i18n.num(&nb, app.counts[i]); // com o milhar, como nas outras 3
            rightAlign(textWidth(n), 0);
            selectedText(chosen, n);
        }
    }
    widgets.endRows(); // a linha entre Tabela e Linhas para na ultima tabela (1.5.3)
}
