// A grade (tabela) das abas: celula escolhida, ordenacao, colunas ocultas, os menus da celula e do cabecalho, o dialogo
// Colunas e o Esquema no idioma da tela

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const settings = dbm.settings;
const i18n = dbm.i18n;
const tr = i18n.tr;
const ExportKind = dbm.worker.ExportKind;
const capture_on = @import("build_options").capture;
const widgets = @import("widgets.zig");
const status = @import("status.zig");
const px = widgets.px;
const geo = @import("capture_dialogs.zig"); // --capture: a geometria (x_dialogs)
const textSlice = widgets.textSlice;
const selectable = widgets.selectable;
const selectedText = widgets.selectedText;
const textWidth = widgets.textWidth;
const tooltip = widgets.tooltip;
const rightAlign = widgets.rightAlign;
const columnHeader = widgets.columnHeader;
const dialogKeyClose = widgets.dialogKeyClose;
const focusOnAppear = widgets.focusOnAppear;
const dialogButtonWidth = widgets.dialogButtonWidth;
const zstr = widgets.zstr;
const exporting = @import("exporting.zig");
const termsReportMenu = exporting.termsReportMenu;

extern fn shim_clipper_range(clipper: *const ig.ImGuiListClipper, start: *c_int, end: *c_int) void;
extern fn shim_table_scrolls_x(id: ig.ImGuiID) bool;
extern fn shim_table_fitting(id: ig.ImGuiID) bool;
extern fn shim_table_reset(id: ig.ImGuiID) void;

var schema_titles: [4][:0]const u8 = @splat(""); // titulos da grade do Esquema no idioma da tela

// Coluna "Aceita nulo" do Esquema no idioma da tela (Sim/Nao, Si/No, Yes/No): o YES/NO do DuckDB troca pelo texto
// do catalogo (estatico); refeito ao trocar o idioma
pub fn localizeSchema(g: *dbm.Grid) void {
    // titulos tambem (a grade, Editar > Copiar linha com cabecalho e a exportacao); a chave, so na tabela que a tem
    schema_titles = .{ tr("schema_column"), tr("schema_type"), tr("schema_null"), tr("schema_key") };
    g.columns = schema_titles[0..g.columns.len];
    for (g.rows) |row| if (row.len > 2) if (row[2]) |v| {
        row[2] = i18n.yesNo(v);
    };
}

// "1 coluna oculta", "3 colunas ocultas" ou vazio; as que passam de max_grid_cols tambem nao estao na tela
pub fn hiddenText(buf: []u8, sel: *const GridSel, n_cols: usize) []const u8 {
    const n = sel.hiddenCount(n_cols) + (n_cols -| max_grid_cols);
    if (n == 0) return "";
    return i18n.fmtCount(buf, "hidden_cols", n, .{n});
}

const Sort = struct { col: ?usize, desc: bool };

// Celula selecionada de uma grade (indices da linha em Grid.rows e da coluna)
pub const GridSel = struct {
    row: ?usize = null,
    col: usize = 0,
    popup: bool = false, // abrir o menu da celula ao lado dela (estado inicial --cell)
    popup_header: bool = false, // abrir o menu do cabecalho da coluna header_col (--capture)
    // Colunas ocultas desta grade (indice da coluna). Valem ate trocar de tabela/resultado ou "Mostrar todas";
    // so mudam o que e desenhado: busca e exportacao continuam com todas as colunas.
    hidden: std.StaticBitSet(max_grid_cols) = .empty,
    header_col: usize = 0, // coluna do menu do cabecalho
    open_columns: bool = false, // abrir o dialogo "Colunas"
    close_columns: bool = false, // fechar o dialogo (so o --capture usa)
    col_filter: [64:0]u8 = @splat(0), // busca por nome dentro do dialogo
    has_filters: bool = false, // habilita "Limpar filtros" no menu da celula
    empty_text: [:0]const u8 = "", // aba Dados: a frase da grade sem linhas
    want_filter: bool = false, // menu da celula: filtrar pelo valor da celula selecionada
    want_clear: bool = false, // menu da celula: limpar filtros
    want_mark: ?usize = null, // caixa da linha, Espaco ou menu da celula: marcar ou desmarcar a linha
    want_unmark_all: bool = false, // menu da celula: desmarcar todas
    want_export: ?ExportKind = null, // menu da celula: exportar as linhas marcadas (Dados) ou o relatorio (Termos)
    want_copy_hits: bool = false, // menu da grade de Termos: copiar as linhas achadas da tabela
    // Grade nova (o GridSel volta a .{} com outra tabela ou outro resultado): o drawGrid mede as colunas de novo
    fresh: bool = true,

    // Clique (esquerdo ou direito) na celula: so a selecao muda (refazer o GridSel inteiro mostrava as ocultas de novo)
    pub fn pick(sel: *GridSel, row: usize, col: usize) void {
        sel.row = row;
        sel.col = col;
    }

    pub fn hiddenCount(sel: *const GridSel, n_cols: usize) usize {
        var n: usize = 0;
        for (0..@min(n_cols, max_grid_cols)) |c| n += @intFromBool(sel.hidden.isSet(c));
        return n;
    }
};

// bytes de uma celula desenhados: o ImGui faz a conta do texto inteiro a cada quadro, e uma foto de alguns MB parava a janela
// shortcut: the rest is not on the screen; copy, filter and export take the whole value
const max_cell_bytes = 2000;

// shortcut: an ImGui table takes fewer than 512 columns (its assert stops the program at 512), the row number and the mark
// boxes are two of them; the others stay out of the grid and count as hidden
const max_grid_cols = 511 - 2;

// Colunas do banco que a grade desenha, depois da do numero da linha e da das caixas de marcar
pub fn gridColumns(g: *const dbm.Grid) usize {
    return @min(g.columns.len, max_grid_cols);
}

// dono 09/12: a barra horizontal da grade ocupa 5 px (aparecendo ou nao), como nas outras 3
const grid_bar_h: f32 = 5;
// px: cada caixa de Colunas no minimo (dono 17/12, como o Go: o meio termo, nome inteiro e sem branco demais) e o vao
// entre elas, que no Zig entra na celula
const column_cell_min: f32 = 160;
const column_cell_gap: f32 = 12;
// sem a barra, a linha de baixo da moldura (TABLE_BORDER_SIZE do ImGui) corta 1 px da area das linhas
const grid_border: f32 = 1;

// Ajustar a janela (dono 15/12, 1.5.4): as linhas que cabem inteiras numa grade de `area` px de altura (a do drawGrid,
// ja sem o `below`): menos a barra de baixo, sempre reservada, a moldura e o titulo. A linha do ImGui e o texto mais o
// respiro de cima e de baixo (TableNextRow); o titulo, essa linha e no minimo header_px (widgets.headerHeight, que so
// mede dentro de uma tabela)
pub fn fitRows(area: f32) u32 {
    const row = ig.igGetFontSize() + 2 * ig.igGetStyle().*.CellPadding.y;
    return dbm.query.fitRows(area - grid_bar_h - grid_border - @max(row, px(widgets.header_px)), row);
}

// O menu da celula. plain: so copia (o Schema, que fica com a margem das celulas dele); hide: so copia (resultado do
// SQL); filter: tambem "Filtrar por este valor" (aba Dados); terms: grade da aba Termos (copiar linha sem a coluna
// Termo, copiar as linhas achadas, relatorio). O menu do cabecalho e o mesmo em toda grade (dono 14/12)
const GridMode = enum { plain, hide, filter, terms };

// Coluna das caixas de marcar (aba Dados e Pesquisa Avancada): as marcadas de `table`, pela identidade da linha (Grid.keys)
pub const Marking = struct { marks: *const dbm.marks.Marks, table: usize };

// Espaco vazio de altura `h` logo abaixo do item anterior, sem somar outro espacamento entre itens
fn gap(h: f32) void {
    ig.igPushStyleVar_Vec2(ig.ImGuiStyleVar_ItemSpacing, .{ .x = 0, .y = 0 });
    ig.igDummy(.{ .x = 0, .y = h });
    ig.igPopStyleVar(1);
}

// Logo abaixo da tabela (o ultimo item): a faixa vazia da barra horizontal quando ela nao aparece (`strip`, dono 09/12:
// a moldura tem a mesma altura com e sem barra), no fundo da grade e com as bordas dela (`edges`; a grade da Pesquisa
// Avancada nao tem, dono 17/12: a moldura e a dos encontrados, terms_tab.foundFrame)
fn under(strip: f32, edges: bool) void {
    if (strip <= 0) return;
    const a = ig.igGetItemRectMin();
    const b = ig.igGetItemRectMax();
    const dl = ig.igGetWindowDrawList();
    const border = ig.igGetColorU32_Col(ig.ImGuiCol_TableBorderStrong, 1);
    ig.ImDrawList_AddRectFilled(dl, .{ .x = a.x, .y = b.y }, .{ .x = b.x, .y = b.y + strip }, ig.igGetColorU32_Col(ig.ImGuiCol_TableRowBg, 1), 0, 0);
    if (edges) {
        ig.ImDrawList_AddLine(dl, .{ .x = a.x, .y = b.y - 1 }, .{ .x = a.x, .y = b.y + strip - 1 }, border, 1, 0);
        ig.ImDrawList_AddLine(dl, .{ .x = b.x - 1, .y = b.y - 1 }, .{ .x = b.x - 1, .y = b.y + strip - 1 }, border, 1, 0);
        ig.ImDrawList_AddLine(dl, .{ .x = a.x, .y = b.y + strip - 1 }, .{ .x = b.x, .y = b.y + strip - 1 }, border, 1, 0);
    }
    gap(strip);
}

// Poe na area de transferencia o valor da celula selecionada ou a linha dela separada por TAB (NULL = vazio);
// `header`: a linha de nomes das colunas vem antes; `skip`: colunas do comeco que a linha nao leva (Termo)
pub fn copySelection(g: *const dbm.Grid, sel: *const GridSel, whole_row: bool, header: bool, skip: usize) void {
    const r = sel.row orelse return;
    if (r >= g.rows.len or sel.col >= g.columns.len or skip >= g.columns.len) return;
    var out: std.Io.Writer.Allocating = .init(widgets.log_gpa); // o alocador do programa (revisao 30/11)
    defer out.deinit();
    const w = &out.writer;
    (if (whole_row) dbm.gridtools.writeRow(w, g.columns[skip..], g.rows[r][skip..], header) else w.writeAll(g.rows[r][sel.col] orelse "")) catch return;
    w.writeByte(0) catch return;
    ig.igSetClipboardText(out.written().ptr);
    status.copied = if (!whole_row) .value else if (header) .row_header else .row;
}

// Desenha um Grid; com `sort` os cabecalhos ordenam e a nova ordenacao pedida e devolvida.
// `rows` limita e ordena as linhas mostradas (filtro); null = todas.
// Clique seleciona a celula; Ctrl+C copia o valor; o clique direito abre o menu da celula (copiar, filtrar).
// O clique direito no cabecalho abre o menu do cabecalho em toda grade, como nas outras 3 (dono 14/12, "menu inteiro
// em toda grade"): ajustar a largura, ocultar e mostrar colunas. NULL aparece como "NULL" ou como celula vazia (Configuracoes > Exibir NULL). `bottom`: altura livre embaixo
// da grade (a linha da contagem na aba Dados). `owner`: tabela ou resultado,
// no titulo do dialogo Colunas. `mark`: a 1a coluna e a das caixas de marcar a linha (Espaco na celula faz o mesmo).
pub fn drawGrid(id: [*:0]const u8, g: *const dbm.Grid, sort: ?Sort, sel: *GridSel, rows: ?[]const usize, mode: GridMode, prefs: *settings.Settings, owner: []const u8, bottom: f32, mark: ?Marking, first: usize) ?Sort {
    // colunas do ImGui = a do numero da linha (`first`: o da 1a linha) + a das caixas + as do banco
    const off = @as(usize, 1) + @intFromBool(mark != null); // usize antes da soma: `1 + u1` estoura (1 bit)
    const n_cols = gridColumns(g);
    if (n_cols == 0) return null;
    var flags: c_int = ig.ImGuiTableFlags_Borders | ig.ImGuiTableFlags_RowBg | ig.ImGuiTableFlags_Resizable |
        ig.ImGuiTableFlags_ScrollX | ig.ImGuiTableFlags_ScrollY | ig.ImGuiTableFlags_SizingFixedFit | ig.ImGuiTableFlags_Hideable;
    if (sort != null) flags |= ig.ImGuiTableFlags_Sortable | ig.ImGuiTableFlags_SortTristate;
    // dono 17/12: a grade da Pesquisa Avancada fica dentro da moldura dos encontrados (terms_tab.foundFrame): sem a de fora
    const framed = mode != .terms;
    if (!framed) flags &= ~ig.ImGuiTableFlags_BordersOuter;
    if (!framed) flags |= ig.ImGuiTableFlags_PadOuterX; // sem a borda de fora o ImGui tira o respiro das pontas: o numero da linha colava na linha
    // dono 10/12: a regra da linha inteira (C7 de 05/12) saiu: a grade ocupa a altura toda ate `bottom` (a ultima linha
    // pode ficar cortada) e nada sobra embaixo. Dono 09/12: o lugar da barra horizontal fica sempre reservado (sem
    // barra, a faixa dela fica vazia em `under`)
    const table_id = ig.igGetID_Str(id); // antes do BeginTable: dentro dela o id sairia com a semente da tabela
    // 1.5.3, como as outras 3: outra tabela ou outro resultado mede as colunas de novo (o ImGui guardava pelo ID a
    // largura arrastada e a 1a medida: o Schema ficava com as da 1a tabela); a pagina, a ordem e o filtro mantem
    if (sel.fresh) shim_table_reset(table_id);
    sel.fresh = false;
    const bar_h: f32 = grid_bar_h;
    const strip: f32 = if (shim_table_scrolls_x(table_id)) 0 else bar_h; // sem barra no quadro anterior
    // embaixo fica ao menos o ItemSpacing.y que o EndTable soma: sem ele, com bottom 0 (Schema, SQL, Pesquisa Avancada)
    // a grade passava 6 px da area e abria uma barra de rolagem por fora (item 7, 07/12)
    const below = @max(bottom, ig.igGetStyle().*.ItemSpacing.y);
    const height = -(below + strip); // negativa: a area que resta menos isto
    // a base da grade (branca no claro) ate embaixo, nao so atras das linhas: o fundo da area que rola
    ig.igPushStyleColor_U32(ig.ImGuiCol_ChildBg, ig.igGetColorU32_Col(ig.ImGuiCol_TableRowBg, 1));
    ig.igPushStyleVar_Float(ig.ImGuiStyleVar_ScrollbarSize, bar_h); // as duas barras da grade: 5 px, pegador de 2
    ig.igPushStyleVar_Float(ig.ImGuiStyleVar_ScrollbarPadding, 1.5);
    // dono 10/12: 5 px de cada lado nas celulas (eram 6; o Schema, .plain, fica com o dele): a tabela guarda o da hora
    if (mode != .plain) ig.igPushStyleVarX(ig.ImGuiStyleVar_CellPadding, px(5));
    const began = ig.igBeginTable(id, @intCast(n_cols + off), flags, .{ .x = 0, .y = height }, 0);
    ig.igPopStyleVar(if (mode != .plain) 3 else 2);
    ig.igPopStyleColor(1);
    if (!began) return null;
    defer under(strip, framed);
    defer ig.igEndTable();
    const table = ig.igGetCurrentTable(); // "Ajustar coluna" do menu do cabecalho

    // o numero da linha e a coluna das caixas, estreitas e sem titulo, ficam paradas na rolagem horizontal
    ig.igTableSetupScrollFreeze(@intCast(off), 1);
    const fixed = ig.ImGuiTableColumnFlags_WidthFixed | ig.ImGuiTableColumnFlags_NoResize | ig.ImGuiTableColumnFlags_NoHide |
        ig.ImGuiTableColumnFlags_NoSort | ig.ImGuiTableColumnFlags_NoReorder;
    ig.igTableSetupColumn("##n", fixed, 0, 0);
    if (mark != null) ig.igTableSetupColumn("##mark", fixed, ig.igGetFontSize(), 0);
    for (g.columns[0..n_cols]) |name| ig.igTableSetupColumn(name.ptr, 0, 0, 0);
    var open_header = false;
    var header_at: ?[2]f32 = null; // --capture: onde o menu do cabecalho abre
    // a lista de ocultas e nossa (GridSel.hidden); o ImGui so executa
    for (0..n_cols) |c| ig.igTableSetColumnEnabled(@intCast(c + off), !sel.hidden.isSet(c));
    // cabecalho como o TableHeadersRow, mais o clique direito com o nosso menu (em toda grade; o Schema tinha o menu
    // padrao do ImGui, em ingles)
    ig.igTableNextRow(ig.ImGuiTableRowFlags_Headers, widgets.headerHeight());
    if (ig.igTableSetColumnIndex(0)) ig.igTableHeader("##n");
    if (mark != null and ig.igTableSetColumnIndex(1)) {
        ig.igTableHeader("##mark");
        if (ig.igIsItemHovered(0)) tooltip(tr("mark_tip"));
    }
    for (g.columns[0..n_cols], 0..) |name, c| {
        if (!ig.igTableSetColumnIndex(@intCast(c + off))) continue;
        const avail = ig.igGetContentRegionAvail().x;
        ig.igPushID_Int(@intCast(c));
        // o nome a esquerda em toda coluna, a numerica tambem (dono 10/12); o lugar da seta de ordenar em todas (dono 07/12)
        const arrow: ?ig.ImGuiDir = if (sort) |s| (if (s.col == c) (if (s.desc) ig.ImGuiDir_Down else ig.ImGuiDir_Up) else null) else null;
        const head = columnHeader(name, sort != null, arrow);
        ig.igPopID();
        // a largura inicial ja inclui o cabecalho (auto-fit do ImGui); estreitada a mao, o nome vai no tooltip
        if (head.hovered and textWidth(name) > avail) tooltip(name);
        if (head.menu) {
            sel.header_col = c;
            open_header = true;
            // pelo teclado o menu abre embaixo do titulo (pelo mouse, onde o ponteiro esta)
            if (!head.hovered) header_at = .{ ig.igGetItemRectMin().x, ig.igGetItemRectMax().y };
        }
        // --capture: o menu desta coluna abre logo abaixo do cabecalho (sem mouse)
        if (capture_on and sel.popup_header and c == sel.header_col) {
            sel.popup_header = false;
            open_header = true;
            header_at = .{ ig.igGetItemRectMin().x, ig.igGetItemRectMax().y };
        }
    }

    widgets.headerBottom(); // a linha de baixo do cabecalho com 2 px (1.5.3)

    var changed: ?Sort = null;
    if (sort) |cur| if (ig.igTableGetSortSpecs()) |specs| if (specs.*.SpecsDirty) {
        specs.*.SpecsDirty = false;
        const new: Sort = if (specs.*.SpecsCount > 0 and specs.*.Specs[0].ColumnIndex >= off)
            .{ .col = @as(usize, @intCast(specs.*.Specs[0].ColumnIndex)) - off, .desc = specs.*.Specs[0].SortDirection == ig.ImGuiSortDirection_Descending }
        else
            .{ .col = null, .desc = false };
        if (new.col != cur.col or new.desc != cur.desc) changed = new; // nenhuma largura muda: a seta tem lugar em todas
    };

    const clipper = ig.ImGuiListClipper_ImGuiListClipper();
    defer ig.ImGuiListClipper_destroy(clipper);
    const count: c_int = @intCast(if (rows) |r| r.len else g.rows.len);
    const menu_key = widgets.menuKey();
    ig.ImGuiListClipper_Begin(clipper, count, -1);
    // largura sendo ajustada: a medida ve todas as linhas da pagina, nao so as da tela, como nas outras 3
    if (shim_table_fitting(table_id)) ig.ImGuiListClipper_IncludeItemsByIndex(clipper, 0, count);
    var open_menu = false;
    while (ig.ImGuiListClipper_Step(clipper)) {
        var start: c_int = 0;
        var end: c_int = 0;
        shim_clipper_range(clipper, &start, &end);
        for (@intCast(start)..@intCast(end)) |shown| {
            const r = if (rows) |list| list[shown] else shown;
            ig.igTableNextRow(0, 0);
            if (ig.igTableNextColumn()) {
                // numero da linha, a esquerda como no Python, sobre a cor do cabecalho
                ig.igTableSetBgColor(ig.ImGuiTableBgTarget_CellBg, ig.igGetColorU32_Col(ig.ImGuiCol_TableHeaderBg, 1), -1);
                var nb: [24]u8 = undefined;
                const full = ig.igGetFontSize(); // um tamanho abaixo (widgets.font_small_ratio), no meio da linha
                widgets.pushFont(widgets.font_small_ratio);
                ig.igSetCursorPosY(ig.igGetCursorPosY() + (full - ig.igGetFontSize()) / 2);
                textSlice(std.fmt.bufPrint(&nb, "{d}", .{first + shown}) catch "");
                ig.igPopFont();
            }
            if (mark) |m| if (ig.igTableNextColumn()) {
                // area de clique da altura do texto (a linha nao cresce), caixa pequena no meio
                var on = m.marks.has(m.table, g.keys[r]);
                ig.igPushID_Int(@intCast(r));
                if (widgets.smallCheckbox("##m", &on)) sel.want_mark = r;
                ig.igPopID();
            };
            for (g.rows[r][0..n_cols], 0..) |cell, c| {
                if (!ig.igTableNextColumn()) continue; // coluna oculta ou fora da tela
                ig.igPushID_Int(@intCast(r * n_cols + c));
                const selected = sel.row == r and sel.col == c;
                // rotulo vazio: a area clicavel e a celula toda e o texto vem logo depois
                if (selectable("##cell", selected, 0)) sel.pick(r, c);
                if (ig.igIsItemHovered(0) and ig.igIsMouseClicked_Bool(1, false)) {
                    sel.pick(r, c);
                    open_menu = true;
                } else if (menu_key and ig.igIsItemFocused()) {
                    sel.pick(r, c); // tecla Menu ou Shift+F10: o menu abre embaixo da celula com o foco, como nas outras 3
                    sel.popup = true;
                }
                if (selected and sel.popup) {
                    sel.popup = false;
                    open_menu = true;
                    const max = ig.igGetItemRectMax();
                    ig.igSetNextWindowPos(.{ .x = ig.igGetItemRectMin().x + 24, .y = max.y }, ig.ImGuiCond_Always, .{ .x = 0, .y = 0 });
                }
                ig.igPopID();
                // DOUBLE inteiro sem ".0" so na tela; a celula (copia, filtro) segue com o texto original
                const float = c < g.float_cols.len and g.float_cols[c];
                const disp: ?[]const u8 = if (cell) |s|
                    (if (float) dbm.gridtools.wholeFloatText(s) else dbm.gridtools.cutUtf8(s, max_cell_bytes))
                else if (prefs.show_null) tr("null_text") else null;
                if (disp) |txt| {
                    ig.igSameLine(0, 0);
                    // numero alinhado a direita (o cabecalho tambem); texto a esquerda
                    if (c < g.num_cols.len and g.num_cols[c]) rightAlign(textWidth(txt), 0);
                    selectedText(selected, txt);
                }
            }
        }
    }
    widgets.endRows(); // as linhas entre as colunas param na ultima linha (1.5.3)
    if (count == 0 and sel.empty_text.len > 0) widgets.emptyText(sel.empty_text);

    // a grade da Pesquisa Avançada so tem as colunas da tabela (item 19 d): nada a pular ao copiar
    const skip: usize = 0;
    if (ig.igIsWindowFocused(0) and ig.igIsKeyChordPressed_Nil(ig.ImGuiMod_Ctrl | ig.ImGuiKey_C)) copySelection(g, sel, false, false, 0);
    if (mark != null and sel.row != null and ig.igIsWindowFocused(0) and ig.igIsKeyPressed_Bool(ig.ImGuiKey_Space, false)) sel.want_mark = sel.row;
    if (open_menu) _ = ig.igOpenPopup_Str("##copy", 0);
    // menu da celula do Go: filtros por valor (aba Dados), depois copiar valor, linha e linha com o cabecalho
    widgets.pushMenuBox(); // os menus de clique direito com a caixa e os itens de 29 px dos da barra, como o Rust
    widgets.pushPanelBorder();
    const copy_open = ig.igBeginPopup("##copy", 0);
    widgets.popMenuBox();
    if (copy_open) {
        defer ig.igEndPopup();
        ig.igPushStyleColor_U32(ig.ImGuiCol_NavCursor, 0); // sem o anel do foco, como a barra de menus (item 5)
        defer ig.igPopStyleColor(1);
        widgets.pushMenuItems(false, widgets.grid_menu);
        defer ig.igPopStyleVar(2);
        if (mode == .filter) {
            if (widgets.menuItem(tr("filter_by_value"), null, false, true)) sel.want_filter = true;
            if (widgets.menuItem(tr("clear_filters"), null, false, sel.has_filters)) sel.want_clear = true;
            widgets.menuSeparator();
        }
        if (widgets.menuItem(tr("copy_value"), "Ctrl+C", false, true)) copySelection(g, sel, false, false, 0);
        if (widgets.menuItem(tr("copy_row"), null, false, true)) copySelection(g, sel, true, false, skip);
        if (widgets.menuItem(tr("copy_row_header"), null, false, true)) copySelection(g, sel, true, true, skip);
        // Pesquisa Avancada: todas as linhas achadas da tabela, as marcas e, no fim, o relatorio (a ordem do Python)
        if (mode == .terms and widgets.menuItem(tr("copy_hits"), null, false, true)) sel.want_copy_hits = true;
        // marcar a linha, exportar as marcadas (aba Dados), desmarcar todas (item 31)
        if (mark) |m| {
            const any = m.marks.of(m.table).len > 0;
            widgets.menuSeparator();
            if (widgets.menuItem(tr("menu_mark"), tr("key_space"), false, sel.row != null)) sel.want_mark = sel.row;
            if (mode == .filter) if (exporting.formatMenu(tr("ctx_export_marked"), .marked, &exporting.all_formats, any)) |k| {
                sel.want_export = k;
            };
            if (widgets.menuItem(tr("menu_unmark_all"), null, false, any)) sel.want_unmark_all = true;
        }
        if (mode == .terms) {
            widgets.menuSeparator();
            if (termsReportMenu(true)) |k| sel.want_export = k;
        }
    }
    ig.igPopStyleColor(1);

    // Cabecalho: este menu abre depois do menu padrao do ImGui (TableHeader) no mesmo quadro e toma o lugar dele.
    // Ordem do Rust: Ajustar coluna, Ajustar todas, Ocultar esta coluna, Colunas, Mostrar todas (sem coluna oculta,
    // desabilitado) e a lista das colunas; a ultima coluna visivel nao pode ser ocultada.
    if (open_header) _ = ig.igOpenPopup_Str("##header", 0);
    if (header_at) |p| ig.igSetNextWindowPos(.{ .x = p[0], .y = p[1] }, ig.ImGuiCond_Always, .{ .x = 0, .y = 0 });
    widgets.pushMenuBox();
    widgets.pushPanelBorder();
    const header_open = ig.igBeginPopup("##header", 0);
    widgets.popMenuBox();
    if (header_open) {
        defer ig.igEndPopup();
        ig.igPushStyleColor_U32(ig.ImGuiCol_NavCursor, 0); // sem o anel do foco, como a barra de menus (item 5)
        defer ig.igPopStyleColor(1);
        widgets.pushMenuItems(false, widgets.grid_menu);
        defer ig.igPopStyleVar(2);
        const visible = n_cols - sel.hiddenCount(n_cols);
        if (widgets.menuItem(tr("fit_column"), null, false, true)) ig.igTableSetColumnWidthAutoSingle(table, @intCast(sel.header_col + off));
        if (widgets.menuItem(tr("fit_all_columns"), null, false, true)) ig.igTableSetColumnWidthAutoAll(table);
        widgets.menuSeparator();
        if (widgets.menuItem(tr("hide_column"), null, false, visible > 1)) sel.hidden.set(sel.header_col);
        if (widgets.menuItem(tr("columns_button"), null, false, true)) sel.open_columns = true;
        if (widgets.menuItem(tr("show_all_columns"), null, false, visible < n_cols)) sel.hidden = .empty;
        widgets.menuSeparator();
        // uma linha por coluna, marcada se visivel: clicar alterna e fecha o menu, como nas outras 3
        // (varias de uma vez: Colunas); o ✓ na coluna da marca so nesta lista, como no Rust (Grid.svelte)
        widgets.menu_marks = true;
        defer widgets.menu_marks = false;
        for (g.columns[0..n_cols], 0..) |name, c| {
            const on = !sel.hidden.isSet(c);
            ig.igPushID_Int(@intCast(c));
            if (widgets.menuItem(name.ptr, null, on, !on or visible > 1)) sel.hidden.setValue(c, on);
            ig.igPopID();
        }
    }
    ig.igPopStyleColor(1);
    columnsDialog(g, n_cols, sel, owner);
    return changed;
}

// "Colunas de <tabela>": dialogo no centro da janela, uma caixa por coluna; marcar e desmarcar varias e fechar. A aba
// Dados o chama tambem com a lista de Todas as tabelas no lugar da grade: Exibir > Colunas abre na hora, como nas
// outras 3 (revisao 15/12: o pedido ficava guardado e o dialogo abria sozinho depois)
pub fn columnsDialog(g: *const dbm.Grid, n_cols: usize, sel: *GridSel, owner: []const u8) void {
    var nb: [400]u8 = undefined;
    var tb: [420]u8 = undefined;
    const dialog_title = std.fmt.bufPrintSentinel(&tb, "{s}###columns", .{i18n.fmt(&nb, "columns_title", .{owner})}, 0) catch "###columns";
    if (sel.open_columns) {
        sel.open_columns = false;
        sel.col_filter[0] = 0;
        _ = ig.igOpenPopup_Str(dialog_title, 0);
    }
    if (!ig.igIsPopupOpen_Str(dialog_title, 0)) {
        sel.close_columns = false;
        return;
    }
    // Tamanho proporcional a janela (REGRA_VISUAL): largura ~65% (420..900 px), altura ate 70%; redimensionavel,
    // a grade de caixas se refaz pela largura disponivel; a fonte e sempre a base do app
    const st = ig.igGetStyle();
    const vp = ig.igGetMainViewport();
    const row_h = ig.igGetFrameHeight() + 2 * st.*.CellPadding.y;
    // linha tenue + contagem e botoes (a ultima linha a exatamente 20 px do fundo, decisao 15)
    const footer_h = ig.igGetFrameHeightWithSpacing() + st.*.ItemSpacing.y + 2 * widgets.faint_pad + 1;
    // celula: nome mais longo + caixa + folga, nunca menos que a do Go (dono 17/12: column_cell_min e o vao, ~4 colunas no
    // tamanho padrao)
    var longest: f32 = 0;
    for (g.columns[0..n_cols]) |name| longest = @max(longest, textWidth(name));
    const cell_w = @max(longest + ig.igGetFrameHeight() + st.*.ItemInnerSpacing.x + 2 * st.*.CellPadding.x + px(column_cell_gap), px(column_cell_min + column_cell_gap));
    const dlg_w = dbm.gridtools.columnsDialogWidth(vp.*.Size.x, widgets.ui_scale);
    const per_row0 = dbm.gridtools.checkboxGridColumns(dlg_w - 2 * px(20) - 2 * st.*.WindowPadding.x - st.*.ScrollbarSize, cell_w);
    const n_rows: f32 = @floatFromInt((n_cols + per_row0 - 1) / per_row0);
    const overhead = ig.igGetFrameHeight() + 2 * px(20) + ig.igGetFrameHeightWithSpacing() + 2 * st.*.WindowPadding.y + footer_h;
    const dlg_h = @min(overhead + n_rows * row_h, vp.*.Size.y * 0.7);
    ig.igSetNextWindowSize(.{ .x = dlg_w, .y = dlg_h }, ig.ImGuiCond_Appearing);
    ig.igSetNextWindowSizeConstraints(.{ .x = @min(px(420), vp.*.Size.x - px(16)), .y = overhead + 3 * row_h }, .{ .x = vp.*.Size.x - px(16), .y = vp.*.Size.y - px(16) }, null, null);
    var dialog_open = true;
    if (widgets.beginDialog(dialog_title, &dialog_open, 0)) { // sempre no centro e dentro da janela
        defer widgets.endDialog();
        if (capture_on) geo.geoBegin();
        defer if (capture_on) geo.geoEnd("columns");
        if (capture_on and sel.close_columns) {
            sel.close_columns = false;
            ig.igCloseCurrentPopup();
        }
        var cb: [96]u8 = undefined;
        const count_txt = i18n.fmt(&cb, "columns_shown", .{ n_cols - sel.hiddenCount(n_cols), n_cols });
        ig.igSetNextItemWidth(@max(px(120), ig.igGetContentRegionAvail().x - textWidth(count_txt) - st.*.ItemSpacing.x));
        // 1.5.3: Enter na busca fecha, como Fechar (e como nas outras 3); antes so filtrava
        const search_enter = widgets.plainEnter(ig.igInputTextWithHint("##colfilter", tr("find_column"), &sel.col_filter, sel.col_filter.len + 1, ig.ImGuiInputTextFlags_EnterReturnsTrue, null, null));
        ig.igSameLine(0, -1);
        ig.igAlignTextToFramePadding();
        ig.igPushStyleColor_U32(ig.ImGuiCol_Text, ig.igGetColorU32_Col(ig.ImGuiCol_TextDisabled, 1));
        textSlice(count_txt);
        ig.igPopStyleColor(1);
        const needle = zstr(&sel.col_filter);
        // so rolagem vertical: a grade usa a largura da lista, sem barra horizontal
        widgets.pushPanelBorder();
        const list = ig.igBeginChild_Str("##list", .{ .x = 0, .y = -footer_h }, ig.ImGuiChildFlags_Borders, 0);
        ig.igPopStyleColor(1);
        if (list) {
            const per_row = dbm.gridtools.checkboxGridColumns(ig.igGetContentRegionAvail().x, cell_w);
            if (ig.igBeginTable("##grid", @intCast(per_row), ig.ImGuiTableFlags_SizingStretchSame, .{ .x = 0, .y = 0 }, 0)) {
                defer ig.igEndTable();
                const last = n_cols - sel.hiddenCount(n_cols) == 1; // a ultima visivel nao pode ser desmarcada
                for (g.columns[0..n_cols], 0..) |name, c| {
                    if (!dbm.gridtools.columnListed(name, needle)) continue;
                    _ = ig.igTableNextColumn();
                    var shown = !sel.hidden.isSet(c);
                    ig.igPushID_Int(@intCast(c));
                    ig.igBeginDisabled(shown and last);
                    if (widgets.checkItem(name.ptr, &shown, ig.igGetFrameHeight())) sel.hidden.setValue(c, !shown);
                    ig.igEndDisabled();
                    ig.igPopID();
                }
            }
        }
        ig.igEndChild();
        widgets.faintLine();
        // Mostrar todas e Ocultar todas a esquerda; Fechar a direita, todos do mesmo tamanho (como nas outras 3)
        const show_l = tr("show_all");
        const hide_l = tr("hide_all");
        const close_l = tr("close");
        const bw = dialogButtonWidth(&.{ "show_all", "hide_all", "close" });
        const x0 = ig.igGetCursorPosX();
        const full = ig.igGetContentRegionAvail().x;
        // com o campo de busca preenchido, Mostrar/Ocultar todas agem so nas colunas listadas
        if (widgets.sizedButton(show_l, bw, false)) dbm.gridtools.setListed(&sel.hidden, g.columns[0..n_cols], needle, false);
        if (capture_on) geo.geoButton("show_all");
        ig.igSameLine(0, -1);
        if (widgets.sizedButton(hide_l, bw, false)) dbm.gridtools.setListed(&sel.hidden, g.columns[0..n_cols], needle, true);
        if (capture_on) geo.geoButton("hide_all");
        ig.igSameLine(@max(x0 + 2 * bw + 2 * st.*.ItemSpacing.x, x0 + full - bw), -1);
        if (widgets.sizedButton(close_l, bw, false) or dialogKeyClose() or search_enter) ig.igCloseCurrentPopup();
        focusOnAppear(); // Fechar: o padrao, com o foco visivel (ZI-A7)
        if (capture_on) geo.geoButton("close");
    }
}
