// Aba Dados: a busca e o escopo (Tabela atual | Todas as tabelas), Linhas, Colunas, os filtros por valor, a grade com
// as marcadas, a contagem com as paginas e o resultado de Todas as tabelas

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const query = dbm.query;
const i18n = dbm.i18n;
const tr = i18n.tr;
const App = @import("app.zig").App;
const widgets = @import("widgets.zig");
const style = @import("style.zig");
const grid = @import("grid.zig");
const px = widgets.px;
const textSlice = widgets.textSlice;
const selectable = widgets.selectable;
const list_rows = widgets.list_rows;
const button = widgets.button;
const plainEnter = widgets.plainEnter;
const textWidth = widgets.textWidth;
const itemTooltip = widgets.itemTooltip;
const buttonWidth = widgets.buttonWidth;
const sameLineIfFits = widgets.sameLineIfFits;
const zstr = widgets.zstr;
const segmented = widgets.segmented;
const checkItem = widgets.checkItem;
const GridSel = grid.GridSel;
const Marking = grid.Marking;
const drawGrid = grid.drawGrid;

pub fn drawData(app: *App) void {
    const index = app.selected orelse return ig.igTextDisabled("%s", tr("select_table").ptr);
    const name = app.db.table_names[index];
    // ID por arquivo e nome da tabela: o ImGui guarda ordenacao e larguras por ID; outra tabela ou arquivo mede de
    // novo, como nas outras 3 (pela posicao na lista, a 1a tabela de outro arquivo herdava as larguras da anterior)
    ig.igPushID_Str(&app.loaded_path);
    defer ig.igPopID();
    ig.igPushID_StrStr(name.ptr, name.ptr + name.len);
    defer ig.igPopID();

    // a busca ocupa o que sobra da linha depois do seletor e (em "Tabela atual") de Linhas e Colunas; minimo de
    // 8 letras. Janela estreita (720 px): Linhas e Colunas descem, depois o seletor (nada cortado)
    const st = ig.igGetStyle();
    const gap = st.*.ItemSpacing.x;
    const selector_w = buttonWidth(tr("scope_table")) + buttonWidth(tr("scope_all"));
    const rows_l = tr("rows_label");
    const limit_w = textWidth(rows_l) + gap + rowsComboWidth();
    // +2 gaps de folga em cada parte: sameLineIfFits mede pela borda da janela, um pouco antes da borda do painel
    // Todas as tabelas: a lista delas so toma o lugar da grade com um termo na busca, como nas outras 3 (1.5.1: a aba
    // ficava vazia ao abrir um arquivo nesse escopo, o padrao)
    const global = app.listsAll();
    // dono 05/12 (item 11): Colunas termina na borda da grade (como o Exportar... na barra de cima), entao a
    // folga e so a distancia real entre a borda que sameLineIfFits mede e a do painel, + 1 px de arredondamento
    const edge = ig.igGetWindowPos().x + ig.igGetWindowWidth() - st.*.WindowPadding.x;
    const slack = @max(0, ig.igGetCursorScreenPos().x + ig.igGetContentRegionAvail().x - edge) + 1;
    const tail_w = if (!global) limit_w + buttonWidth(tr("columns_button")) + slack else 0;
    if (app.focus_search) { // Ctrl+F
        app.focus_search = false;
        ig.igSetKeyboardFocusHere(0);
    }
    ig.igSetNextItemWidth(dbm.gridtools.searchWidth(ig.igGetContentRegionAvail().x, ig.igGetFontSize() * 8, selector_w + 3 * gap, tail_w));
    // busca 300 ms depois da ultima tecla; Enter busca na hora. A dica diz onde a busca vale (dono 16/12, pedido 101)
    var hint_buf: [400]u8 = undefined;
    const named = if (app.scope == .all) "" else i18n.fmtZ(&hint_buf, "search_table", .{name});
    // um nome que nao cabe no buffer dava dica vazia: fica a dica sem o nome (PR 35)
    const hint = if (app.scope == .all) tr("search_all") else if (named.len > 0) named else i18n.fmtZ(&hint_buf, "search_table", .{""});
    // pedido 100 (dono 16/12): a tabela aberta pela lista de Todas as tabelas tem a seta curva de voltar a ela, dentro da
    // caixa, no canto direito (por cima dela: AllowOverlap); a caixa e a seta num grupo, o seletor vem depois da caixa
    const back = app.list_pick != null;
    ig.igBeginGroup();
    if (back) ig.igSetNextItemAllowOverlap();
    if (plainEnter(ig.igInputTextWithHint("##search", hint, &app.search, app.search.len + 1, ig.ImGuiInputTextFlags_EnterReturnsTrue, null, null))) {
        app.runSearch();
    } else if (ig.igIsItemEdited() and (app.search[0] == 0 or !std.mem.eql(u8, zstr(&app.search), zstr(&app.failed_search)))) app.search_wait.edited(ig.igGetTime());
    itemTooltip(tr("search_rule"));
    if (back) backButton(app);
    ig.igEndGroup();
    _ = sameLineIfFits(selector_w, -1);
    app.scopeSelector();
    // Exibir > Colunas com a lista de Todas as tabelas no lugar da grade: o dialogo da tabela aberta, na hora (revisao 15/12)
    if (global) if (app.data) |*g| grid.columnsDialog(g, grid.gridColumns(g), &app.data_sel, name);
    if (global) return app.drawGlobal();
    // Linhas: 50 / 100 / 500 / 1000 primeiras linhas (da busca e dos filtros, na ordem da grade) ou Ajustar a janela (as
    // que cabem inteiras na grade, dono 15/12); o rotulo e a lista descem juntos se nao couberem
    _ = sameLineIfFits(limit_w, -1);
    if (rowsCombo(rows_l, app.limit, null)) |n| app.setLimit(n);
    // exportar a tabela fica so no Exportar... da barra de cima (um botao por acao)
    // so na mesma linha: quebrado, fica a esquerda, como nas outras 3 (item 7, 07/12)
    if (sameLineIfFits(buttonWidth(tr("columns_button")), -1)) widgets.rightAlign(buttonWidth(tr("columns_button")), 0);
    columnsButton(&app.data_sel);

    // Abaixo da busca, igual nas 4 (padrao 24): so com filtros por valor, a linha deles; a grade; embaixo dela a
    // contagem com as paginas ◀ ▶ (item 13 h). Nada acima da grade.
    // Filtros ativos: um botao por filtro (clicar remove) e Limpar filtros; o que nao cabe desce de linha
    const filters_l = tr("filters_label");
    const pad = ig.igGetStyle().*.FramePadding;
    for (app.filters.items, 0..) |f, i| {
        var label: [1024]u8 = undefined; // o valor inteiro (gridtools.filterLabel)
        const chip = dbm.gridtools.filterLabel(&label, f);
        const chip_w = widgets.rawWidth(chip) + 2 * pad.x;
        if (i == 0) {
            ig.igAlignTextToFramePadding();
            ig.igTextDisabled("%s", filters_l.ptr);
        }
        _ = sameLineIfFits(chip_w, -1);
        ig.igPushID_Int(@intCast(i));
        // o texto por cima de um botao sem rotulo: num rotulo do ImGui um "##" do valor cortaria o resto
        if (ig.igButton("##filter", .{ .x = chip_w, .y = 0 })) app.want_unfilter = i;
        const chip_at = ig.igGetItemRectMin();
        ig.ImDrawList_AddText_Vec2(ig.igGetWindowDrawList(), .{ .x = chip_at.x + pad.x, .y = chip_at.y + pad.y }, ig.igGetColorU32_Col(ig.ImGuiCol_Text, 1), chip.ptr, chip.ptr + chip.len);
        itemTooltip(tr("remove_filter"));
        ig.igPopID();
    }
    if (app.filters.items.len > 0) {
        const clear_l = tr("clear_filters");
        _ = sameLineIfFits(buttonWidth(clear_l), -1);
        if (button(clear_l)) app.want_clear_filters = true;
    }

    app.data_sel.has_filters = app.filters.items.len > 0;
    // "<tabela>: linhas 1 a 100 de 36804" (com busca ou filtro: "... encontradas") + ", N marcadas" e as paginas
    // ◀ ▶ (a pagina = a lista Linhas; as marcadas ficam fora dela, no topo de toda pagina); as colunas ocultas
    // ficam na barra de baixo. O que a grade mostra de fato (shown_*), nao o pedido em andamento: numeros e nome so
    // mudam quando a pagina ou a tabela chega (dono 10/12). Nome longo sem espaco quebra a linha (nunca "…") e a
    // linha cresce, a grade encolhe. Com marcadas, a direita a caixa "So as marcadas" (= Exibir > So as linhas marcadas).
    const n_marked = app.marksOf(index).len;
    const shown: u64 = if (app.data) |g| g.rows.len else 0;
    const top: u64 = if (app.shown_only) 0 else app.marked_top;
    const listed = app.total -| top;
    const on_page = shown -| top;
    const first_row = if (on_page == 0) 0 else app.shown_offset + 1;
    const last_row = app.shown_offset + on_page;
    var cb: [700]u8 = undefined;
    // 1.5.3, como as outras 3: a tabela (ou pagina) que carrega ha mais de 1 s fica no lugar da contagem
    const loading = app.loadingTable(false);
    const narrowed = app.applied_search[0] != 0 or app.filters.items.len > 0;
    // 1.5.11, como as outras: sem linhas, "mostrando 0 de 0" embaixo e o motivo na grade
    app.data_sel.empty_text = if (narrowed or app.shown_only) tr("empty_no_match") else tr("empty_no_rows");
    const rows_line = if (loading) |table|
        i18n.fmt(&cb, "busy_loading", .{table})
    else if (on_page == 0 and narrowed)
        i18n.fmt(&cb, "rows_showing_found", .{ name, on_page, listed })
    else if (on_page == 0)
        i18n.fmt(&cb, "rows_showing", .{ name, on_page, listed })
    else if (narrowed)
        (if (listed == 1) i18n.fmt(&cb, "row_only_found", .{name}) else i18n.fmt(&cb, "rows_page_found", .{ name, first_row, last_row, listed }))
    else if (listed == 1) i18n.fmt(&cb, "row_only", .{name}) else i18n.fmt(&cb, "rows_page", .{ name, first_row, last_row, listed });
    var mb: [64]u8 = undefined;
    var clb: [780]u8 = undefined;
    const count_line = if (n_marked > 0 and loading == null) std.fmt.bufPrint(&clb, "{s}{s}", .{ rows_line, i18n.fmtCount(&mb, "marked_count", n_marked, .{n_marked}) }) catch rows_line else rows_line;
    const only_l = tr("only_marked");
    const box_w = if (n_marked > 0) widgets.checkWidth(only_l) + 2 * gap else 0;
    const prev_l = "\u{25C0}##page_prev";
    const next_l = "\u{25B6}##page_next";
    const arrow_w = px(style.arrow_w); // as duas setas com a largura das outras 3, a `tight` uma da outra
    const pager_w = 2 * arrow_w + px(style.tight) + gap;
    const wrap_w = @max(px(40), ig.igGetContentRegionAvail().x - box_w - pager_w);
    const wrapped_h = ig.igCalcTextSize(count_line.ptr, count_line.ptr + count_line.len, false, wrap_w).y;
    // a grade deixa embaixo a linha da contagem; dono 10/12: a linha no minimo (a do texto, `text_line`, mais `tight`:
    // metade em cima e embaixo dele), a `tight` da grade; mais as linhas que o nome longo quebrou
    const line_pad = (px(style.text_line + style.tight) - ig.igGetFontSize()) / 2;
    const one_line_h = ig.igGetFontSize() + 2 * line_pad + px(style.tight);
    const count_h = one_line_h + @max(0, wrapped_h - ig.igGetTextLineHeight());
    // Ajustar a janela (1.5.4): as linhas que cabem na grade, medidas com a contagem numa linha so (o nome longo que
    // quebra corta a ultima, em vez de pedir outra pagina a cada quebra, ida e volta)
    app.fitSeen(&app.fit_data, grid.fitRows(ig.igGetContentRegionAvail().y - one_line_h), ig.igGetTime());
    // a coluna das caixas de marcar so com a identidade das linhas (a grade carregada com ela)
    const marking: ?Marking = if (app.data) |g| (if (g.keys.len == g.rows.len) Marking{ .marks = &app.marks, .table = index } else null) else null;
    if (app.data) |*g| if (drawGrid("##data", g, .{ .col = app.sort_col, .desc = app.sort_desc }, &app.data_sel, null, .filter, &app.prefs, name, count_h, marking, if (app.shown_only) 1 else app.shown_offset + 1)) |s| {
        app.sort_col = s.col;
        app.sort_desc = s.desc;
        app.reloadFirstPage();
    };
    // o EndTable soma o ItemSpacing.y: a linha fica a `tight` da grade; as setas de pagina (e a caixa "So as marcadas")
    // tem a altura da linha, nao a dos outros botoes (dono 10/12)
    if (app.data != null) ig.igSetCursorPosY(ig.igGetCursorPosY() - st.*.ItemSpacing.y + px(style.tight));
    ig.igPushStyleVarY(ig.ImGuiStyleVar_FramePadding, line_pad);
    defer ig.igPopStyleVar(1);
    ig.igAlignTextToFramePadding();
    ig.igPushTextWrapPos(ig.igGetCursorPosX() + wrap_w);
    textSlice(count_line);
    ig.igPopTextWrapPos();
    // dono 09/12: "So as marcadas" e as paginas fixas na direita (nao andam com o texto), como nas outras 3
    if (n_marked > 0) {
        ig.igSameLine(0, -1);
        ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - (box_w - 2 * gap) - pager_w));
        var only = app.only_marked;
        if (checkItem(only_l, &only, ig.igGetFrameHeight())) {
            app.only_marked = only;
            app.reloadFirstPage();
        }
    }
    ig.igSameLine(0, -1);
    ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - (pager_w - gap)));
    // ◀ ▶ pela pagina da tela (a 1a linha e as linhas dela): a de ◀ ▶ logo depois de um resize em Ajustar a janela nao
    // comeca num multiplo das linhas dela (PR 35)
    ig.igBeginDisabled(app.shown_offset == 0 or app.only_marked);
    if (widgets.sizedButton(prev_l, arrow_w, false)) app.turnPage(false);
    itemTooltip(tr("page_prev"));
    ig.igEndDisabled();
    ig.igSameLine(0, px(style.tight));
    ig.igBeginDisabled(app.shown_offset + app.shown_rows >= listed or app.only_marked);
    if (widgets.sizedButton(next_l, arrow_w, false)) app.turnPage(true);
    itemTooltip(tr("page_next"));
    ig.igEndDisabled();
    // pedidos da grade (caixas de marcar) e do menu da celula
    const sel = &app.data_sel;
    if (sel.want_mark) |r| app.want_mark = r;
    if (sel.want_unmark_all) app.want_unmark_all = true;
    if (sel.want_export) |k| app.want_export = k;
    sel.want_mark = null;
    sel.want_unmark_all = false;
    sel.want_export = null;
    if (sel.want_clear) app.want_clear_filters = true;
    if (sel.want_filter and app.want_filter == null) if (app.data) |g| if (sel.row) |r| if (r < g.rows.len and sel.col < g.columns.len) {
        // o valor e copiado agora: a pagina pode ser trocada antes de o filtro ser aplicado
        if (g.rows[r][sel.col]) |s| {
            if (app.gpa.dupe(u8, s)) |v| {
                app.want_filter = .{ .col = sel.col, .value = v };
            } else |_| {}
        } else app.want_filter = .{ .col = sel.col, .value = null };
    };
    sel.want_filter = false;
    sel.want_clear = false;
}

// A largura da caixa de Linhas: a da escolha mais longa (1000 ou Ajustar a janela, 1.5.4) com a seta, como a lista das
// outras 3
pub fn rowsComboWidth() f32 {
    return @max(textWidth("0000"), textWidth(tr("rows_fit"))) + ig.igGetFrameHeight() + 2 * ig.igGetStyle().*.FramePadding.x;
}

// Linhas: o rotulo `rows_l` e a caixa da escolha `value`, da largura rowsComboWidth. O mesmo controle na aba Dados e em
// Preferencias > Geral (dono 16/12: as 5 opcoes em lista passavam da janela de 800). Devolve a escolha nova (null:
// nenhuma); `open` recebe se a lista esta aberta (nas Preferencias o Enter dela escolhe, nao e o OK)
pub fn rowsCombo(rows_l: [:0]const u8, value: u32, open: ?*bool) ?u32 {
    const st = ig.igGetStyle();
    ig.igAlignTextToFramePadding();
    textSlice(rows_l);
    ig.igSameLine(0, -1);
    const combo_w = rowsComboWidth();
    ig.igSetNextItemWidth(combo_w);
    var lb: [16]u8 = undefined;
    // dono 05/12 (item 9): a caixa como a do Rust e do Go, com a seta pequena (a do ImGui e grande, numa caixa propria)
    const dl = ig.igGetWindowDrawList();
    const at = ig.igGetCursorScreenPos();
    // a lista que abre com a borda de painel; a caixa e um controle: sem a borda do ImGui, com a de controle por cima
    widgets.pushPanelBorder();
    ig.igPushStyleVar_Float(ig.ImGuiStyleVar_FrameBorderSize, 0);
    const rows_open = ig.igBeginCombo("##limit", widgets.rowsLabel(&lb, value), ig.ImGuiComboFlags_NoArrowButton);
    if (open) |o| o.* = rows_open;
    ig.igPopStyleVar(1);
    ig.igPopStyleColor(1);
    const fh = ig.igGetFrameHeight();
    ig.ImDrawList_AddRect(dl, at, .{ .x = at.x + combo_w, .y = at.y + fh }, ig.igGetColorU32_Col(ig.ImGuiCol_Border, 1), st.*.FrameRounding, st.*.FrameBorderSize, 0);
    widgets.smallArrow(dl, .{ .x = at.x + combo_w - fh, .y = at.y }, .{ .x = at.x + combo_w, .y = at.y + fh }, ig.ImGuiDir_Down, ig.igGetColorU32_Col(ig.ImGuiCol_Text, 1));
    var picked: ?u32 = null;
    if (rows_open) {
        defer ig.igEndCombo();
        for (query.row_choices) |n| {
            var nb: [16]u8 = undefined;
            const item = widgets.rowsLabel(&nb, n);
            if (selectable(item, n == value, 0) and n != value) picked = n;
        }
    }
    return picked;
}

// A seta de voltar a lista de Todas as tabelas (pedido 100) no canto direito da caixa de busca (o item anterior), com o
// fundo da caixa atras dela: o texto que chega ao fim da caixa some por baixo da seta
fn backButton(app: *App) void {
    const st = ig.igGetStyle();
    const min = ig.igGetItemRectMin();
    const max = ig.igGetItemRectMax();
    const x = max.x - st.*.FramePadding.x - px(style.icon_box);
    const edge = st.*.FrameBorderSize;
    ig.ImDrawList_AddRectFilled(ig.igGetWindowDrawList(), .{ .x = x - px(style.tight), .y = min.y + edge }, .{ .x = max.x - edge, .y = max.y - edge }, ig.igGetColorU32_Col(ig.ImGuiCol_FrameBg, 1), st.*.FrameRounding, ig.ImDrawFlags_RoundRight);
    ig.igSetCursorScreenPos(.{ .x = x, .y = min.y });
    if (widgets.iconButton("##search_back", tr("search_back"), widgets.backArrow, px(style.icon_box), null)) app.backToList();
}

// Escopo da busca ao lado da caixa: "Tabela atual" | "Todas as tabelas", dois segmentos colados; o escolhido com
// a cor de botao do tema, o outro com a cor das caixas de texto
pub fn scopeSelector(app: *App) void {
    const labels = [_][:0]const u8{ tr("scope_table"), tr("scope_all") };
    if (segmented(0, &labels, @intFromBool(app.scope == .all), null)) |i| app.setScope(if (i == 0) .table else .all);
}

// Busca em todas as tabelas: "<n> tabelas com linhas que contem ..." e a lista "tabela (linhas)" (Python e Rust);
// clicar abre a tabela com a mesma busca
pub fn drawGlobal(app: *App) void {
    ig.igAlignTextToFramePadding();
    // 1.5.3, como as outras 3: "Pesquisando todas as tabelas" nesta linha ate o resultado chegar (era na barra de baixo)
    const g = if (app.global) |*x| x else {
        if (app.slot.busyWith(.search_all)) textSlice(tr("busy_searching"));
        return;
    };
    var hb: [400]u8 = undefined;
    textSlice(i18n.fmtCount(&hb, "global_found", g.hits.len, .{ g.hits.len, zstr(&g.term) }));
    if (g.hits.len == 0) return;
    defer ig.igEndChild();
    widgets.pushPanelBorder();
    const list = ig.igBeginChild_Str("##global", .{ .x = 0, .y = 0 }, ig.ImGuiChildFlags_Borders, 0);
    ig.igPopStyleColor(1);
    if (!list) return;
    // listras e linha tenue entre as linhas (list_rows)
    if (!ig.igBeginTable("##global_rows", 1, list_rows, .{ .x = 0, .y = 0 }, 0)) return;
    defer ig.igEndTable();
    for (g.hits, 0..) |h, i| {
        if (h.table >= app.db.table_names.len) continue;
        ig.igTableNextRow(0, 0);
        _ = ig.igTableNextColumn();
        ig.igPushID_Int(@intCast(i));
        // "##" + PushID: o rotulo fica vazio e o texto (que nao termina em 0 e pode ter "#") vai por textSlice
        if (selectable("##g", false, 0)) app.pickGlobal(h.table, &g.term);
        ig.igPopID();
        ig.igSameLine(0, 0);
        var ib: [600]u8 = undefined;
        textSlice(std.fmt.bufPrint(&ib, "{s} ({d})", .{ app.db.table_names[h.table], h.rows }) catch app.db.table_names[h.table]);
    }
}

// Botao "Colunas" da barra da grade: o dialogo e desenhado por drawGrid
fn columnsButton(sel: *GridSel) void {
    if (button(tr("columns_button"))) sel.open_columns = true;
    itemTooltip(tr("columns_tip"));
}
