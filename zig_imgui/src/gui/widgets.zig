// Componentes e medidas da interface: px na escala da tela, a largura comum dos botoes, botao e aba no estilo do
// mockup v8, linha tenue, textos e tooltips, alinhamento, segmentos colados, a area de transferencia e os textos do
// menu padrao do Dear ImGui

const std = @import("std");
const ig = @import("cimgui");
// shim.c: a ponta direita do conteudo da janela do menu (campo de ImGuiWindow que o translate-c deixa opaco)
extern fn shim_current_window() *anyopaque;
extern fn shim_window_max_x(w: *anyopaque) f32;
extern fn shim_set_window_max_x(w: *anyopaque, x: f32) void;
pub extern fn shim_set_window_width(w: *anyopaque, x: f32) void;
pub const currentWindow = shim_current_window;
const dbm = @import("db");
const i18n = dbm.i18n;
const tr = i18n.tr;
const style = @import("style.zig");
const accent = &style.accent;
const mark = &style.mark;
const panel = &style.panel;

// A borda de painel (dono 10/12): o ImGuiCol_Border do tema e a de controle (botoes, caixas) e o ImGui desenha a borda
// de uma janela dentro do Begin dela, entao vai antes do Begin de toda janela com borda (filho com moldura, popup, menu,
// dica, dialogo) e sai com igPopStyleColor(1) logo depois dele (nos menus, depois do bloco: os submenus a herdam)
pub fn pushPanelBorder() void {
    ig.igPushStyleColor_Vec4(ig.ImGuiCol_Border, panel.*);
}

pub var log_gpa: std.mem.Allocator = std.heap.page_allocator; // trocado pelo gpa do programa em run()

// Largura do texto como ele e (sem tratar "##" como fim do rotulo)
pub fn rawWidth(s: []const u8) f32 {
    return ig.igCalcTextSize(s.ptr, s.ptr + s.len, false, -1).x;
}

// Uma linha em `w` px: o que nao cabe vira "…" no fim (cortado num caractere UTF-8 inteiro)
pub fn fitLine(buf: []u8, s: []const u8, w: f32) []const u8 {
    return dbm.gridtools.fitLine(buf, s, w, rawWidth);
}

pub fn textSlice(s: []const u8) void {
    ig.igTextUnformatted(s.ptr, s.ptr + s.len);
}

pub fn textT(comptime key: []const u8, args: anytype) void {
    var buf: [512]u8 = undefined;
    textSlice(i18n.fmt(&buf, key, args));
}

pub fn button(label: [*:0]const u8) bool {
    return ig.igButton(label, .{ .x = 0, .y = 0 });
}

// tamanho da fonte do ImGui a 100%: 18.6 = letra de 14 px (o ImGui mede a altura da linha, 1.33x a letra no Segoe UI)
pub const font_size_100: f32 = 18.6;
// Tamanhos de letra, num lugar so (dono 10/12): font_size_100 e o texto (14 px); os titulos das abas um tamanho acima
// (no peso normal: a semibold parecia outra letra), o numero da linha das grades um abaixo, nas proporcoes das outras 3
// versoes (15 e 13 px)
pub const font_tab_ratio: f32 = 15.0 / 14.0;
pub const font_small_ratio: f32 = 13.0 / 14.0;
pub fn pushFont(ratio: f32) void {
    ig.igPushFont(null, ig.igGetStyle().*.FontSizeBase * ratio);
}

// listas "tabela (n)" (Todas as tabelas, Pesquisa Avancada): listras e linha tenue entre as linhas, como a lista de
// tabelas e as outras 3 (item 7)
pub const list_rows = ig.ImGuiTableFlags_RowBg | ig.ImGuiTableFlags_BordersInnerH;

// escala do monitor (run); o tamanho da fonte nao serve de escala: o ImGui o arredonda (18.6 -> 19 a 100%)
pub var ui_scale: f32 = 1;

// `v` pixels a 100% na escala da tela (170 = 170 px a 100%, como no mockup v8)
pub fn px(v: f32) f32 {
    return v * ui_scale;
}

// secao 22: os botoes da barra de cima e da Pesquisa Avancada com uma largura so, a do maior texto deles nos 3
// idiomas com 16 px de cada lado (como Python, Go, Tauri e o mockup v8); nunca a do proprio texto
pub fn sameWidth() f32 {
    return dbm.screen.commonWidth(&dbm.screen.same_keys, textWidth, px(32), 0);
}

// Botao da largura `w` (0: a do texto). primary = a acao principal da area, no azul do tema com o texto escuro do
// mockup; o botao comum ja e neutro no tema (como nas outras 3). Os botoes dos dialogos passam todos por aqui: dono
// 14/12, o que tem o foco (o padrao ao abrir, o do Tab ou o clicado) so com a propria borda na cor apagada do texto (a
// TextDisabled), tambem depois de um clique, como o :focus de Go e Rust (o anel do ImGui so aparece pelo teclado)
pub fn sizedButton(label: [*:0]const u8, w: f32, primary: bool) bool {
    if (primary) {
        ig.igPushStyleColor_Vec4(ig.ImGuiCol_Button, accent[0]);
        ig.igPushStyleColor_Vec4(ig.ImGuiCol_ButtonHovered, accent[1]);
        ig.igPushStyleColor_Vec4(ig.ImGuiCol_ButtonActive, accent[2]);
        ig.igPushStyleColor_Vec4(ig.ImGuiCol_Text, accent[3]);
    }
    defer if (primary) ig.igPopStyleColor(4);
    const pressed = ig.igButton(label, .{ .x = w, .y = 0 });
    if (dialog_depth > 0 and ig.igIsItemFocused()) {
        const st = ig.igGetStyle();
        ig.ImDrawList_AddRect(ig.igGetWindowDrawList(), ig.igGetItemRectMin(), ig.igGetItemRectMax(), ig.igGetColorU32_Col(ig.ImGuiCol_TextDisabled, 1), st.*.FrameRounding, st.*.FrameBorderSize, 0);
        dialog_button_focused = true;
    }
    return pressed;
}

// Aba no estilo do mockup v8 (como as outras 3): sem fundo, a escolhida sublinhada no azul; todas na cor do texto
// (dono 10/12: a escolhida so pelo traco). pad_y: o FramePadding.y da barra (igBeginTabBar), a aba tem a fonte + 2 x
// pad_y de altura
pub fn tabItem(label: [*:0]const u8, flags: c_int, pad_y: f32) bool {
    // sem fundo: o Tab/TabSelected do tema e o fundo da janela, que no dialogo (PopupBg) virava caixa (relat. 07/12);
    // os Dimmed tambem: com a janela sem foco (seletor de pasta, menu por cima) o ImGui desenhava as caixas (item 7)
    for ([_]c_int{ ig.ImGuiCol_TabSelected, ig.ImGuiCol_Tab, ig.ImGuiCol_TabDimmed, ig.ImGuiCol_TabDimmedSelected }) |col|
        ig.igPushStyleColor_U32(col, 0);
    ig.igPushStyleVarY(ig.ImGuiStyleVar_FramePadding, pad_y);
    pushFont(font_tab_ratio); // so o titulo da aba; o conteudo dela fica na letra do texto
    const open = ig.igBeginTabItem(label, null, flags);
    ig.igPopFont();
    ig.igPopStyleVar(1);
    ig.igPopStyleColor(4);
    if (open) {
        const a = ig.igGetItemRectMin();
        const b = ig.igGetItemRectMax();
        ig.ImDrawList_AddLine(ig.igGetWindowDrawList(), .{ .x = a.x, .y = b.y - 1 }, .{ .x = b.x, .y = b.y - 1 }, ig.igGetColorU32_Vec4(mark.*), 2, 0);
    }
    return open;
}

// Linha que se escolhe (tabela da lista, celula da grade, item de lista): a escolhida no destaque cheio do tema, que
// continua sob o mouse, com a letra do destaque (branca no tema claro). O texto desenhado depois usa selectedText
pub fn selectable(label: [*:0]const u8, chosen: bool, flags: c_int) bool {
    if (chosen) {
        ig.igPushStyleColor_Vec4(ig.ImGuiCol_HeaderHovered, accent[0]);
        ig.igPushStyleColor_Vec4(ig.ImGuiCol_HeaderActive, accent[2]);
        ig.igPushStyleColor_Vec4(ig.ImGuiCol_Text, accent[3]);
    }
    defer if (chosen) ig.igPopStyleColor(3);
    return ig.igSelectable_Bool(label, chosen, flags, .{ .x = 0, .y = 0 });
}

// O texto de uma linha escolhida, desenhado depois do selectable de rotulo vazio
pub fn selectedText(chosen: bool, s: []const u8) void {
    if (chosen) ig.igPushStyleColor_Vec4(ig.ImGuiCol_Text, accent[3]);
    defer if (chosen) ig.igPopStyleColor(1);
    textSlice(s);
}

// Linha tenue de 1 px entre as areas (secao 22): 10% da cor do texto sobre o fundo, 4 px vazios de cada lado
pub const faint_pad: f32 = 4;

pub fn faintColor() u32 {
    const c = &ig.igGetStyle().*.Colors;
    const text = c[@intCast(ig.ImGuiCol_Text)];
    const bg = c[@intCast(ig.ImGuiCol_WindowBg)];
    const mix: ig.ImVec4 = .{ .x = bg.x + (text.x - bg.x) * 0.1, .y = bg.y + (text.y - bg.y) * 0.1, .z = bg.z + (text.z - bg.z) * 0.1, .w = 1 };
    return ig.igGetColorU32_Vec4(mix);
}

pub fn faintLine() void {
    const p = ig.igGetCursorScreenPos();
    const w = ig.igGetContentRegionAvail().x;
    ig.ImDrawList_AddLine(ig.igGetWindowDrawList(), .{ .x = p.x, .y = p.y + faint_pad }, .{ .x = p.x + w, .y = p.y + faint_pad }, faintColor(), 1, 0);
    ig.igDummy(.{ .x = w, .y = 2 * faint_pad + 1 });
}

// Dono 13/12: a linha tenue que arrasta a altura (as divisorias da Pesquisa Avancada, a de baixo da caixa do SQL):
// devolve os px que o mouse andou desde o quadro anterior (0 sem arraste), como a borda do Log
pub fn dividerLine(id: [*:0]const u8) f32 {
    const p = ig.igGetCursorScreenPos();
    const w = @max(1, ig.igGetContentRegionAvail().x);
    _ = ig.igInvisibleButton(id, .{ .x = w, .y = 2 * faint_pad + 1 }, 0);
    ig.ImDrawList_AddLine(ig.igGetWindowDrawList(), .{ .x = p.x, .y = p.y + faint_pad }, .{ .x = p.x + w, .y = p.y + faint_pad }, faintColor(), 1, 0);
    if (ig.igIsItemHovered(0) or ig.igIsItemActive()) ig.igSetMouseCursor(ig.ImGuiMouseCursor_ResizeNS);
    if (!ig.igIsItemActive()) return 0;
    const dy = ig.igGetMouseDragDelta(0, 0).y;
    ig.igResetMouseDragDelta(0);
    return dy;
}

pub fn textWidth(s: []const u8) f32 {
    return ig.igCalcTextSize(s.ptr, s.ptr + s.len, true, -1).x; // true: sem o "##id" do rotulo
}

pub fn tooltip(s: []const u8) void {
    pushPanelBorder();
    defer ig.igPopStyleColor(1);
    ig.igSetTooltip("%.*s", @as(c_int, @intCast(@min(s.len, 4096))), s.ptr);
}

pub fn itemTooltip(s: [:0]const u8) void {
    pushPanelBorder();
    defer ig.igPopStyleColor(1);
    ig.igSetItemTooltip("%s", s.ptr);
}

pub fn buttonWidth(label: [:0]const u8) f32 {
    return textWidth(label) + 2 * ig.igGetStyle().*.FramePadding.x;
}

// Rotulo traduzido com ID fixo ("Texto###id"): popups, menus e abas nao mudam de ID ao trocar o idioma
pub fn idLabel(buf: []u8, comptime key: []const u8, comptime id: []const u8) [:0]const u8 {
    return std.fmt.bufPrintSentinel(buf, "{s}###" ++ id, .{tr(key)}, 0) catch "###" ++ id;
}

// Proximo item na mesma linha se `width` ainda cabe ate a borda da janela; senao ele desce (nunca e cortado).
// Devolve se ficou na mesma linha
pub fn sameLineIfFits(width: f32, spacing: f32) bool {
    const st = ig.igGetStyle();
    const gap = if (spacing < 0) st.*.ItemSpacing.x else spacing;
    const right = ig.igGetWindowPos().x + ig.igGetWindowWidth() - st.*.WindowPadding.x;
    if (ig.igGetItemRectMax().x + gap + width > right) return false;
    ig.igSameLine(0, spacing);
    return true;
}

// Proximo item encostado a direita do espaco que sobra (numero numa celula de tabela), menos `reserve` px
pub fn rightAlign(width: f32, reserve: f32) void {
    const avail = ig.igGetContentRegionAvail().x - reserve;
    if (avail > width) ig.igSetCursorPosX(ig.igGetCursorPosX() + avail - width);
}

// Altura da linha dos titulos das grades e da lista: 28 px (dono 10/12; a das linhas, 27, e a do texto + o respiro)
pub const header_px: f32 = 28;
pub fn headerHeight() f32 {
    return @max(ig.igTableGetHeaderRowHeight(), px(header_px));
}

// O texto de uma escolha de Linhas (a lista da aba Dados, Exibir > Linhas, Preferencias > Geral): o numero ou Ajustar a
// janela (dono 15/12, 1.5.4)
pub fn rowsLabel(buf: []u8, n: u32) [:0]const u8 {
    return if (n == dbm.query.fit_rows) tr("rows_fit") else std.fmt.bufPrintSentinel(buf, "{d}", .{n}, 0) catch "";
}

// tecla Menu ou Shift+F10: o menu de clique direito do item com o foco, como nas outras 3
pub fn menuKey() bool {
    return ig.igIsKeyReleased_Nil(ig.ImGuiKey_Menu) or ig.igIsKeyChordPressed_Nil(ig.ImGuiMod_Shift | ig.ImGuiKey_F10);
}

// o que o titulo pediu: ponteiro em cima (dica) e o menu (clique direito, ou tecla Menu com o foco nele)
pub const Header = struct { hovered: bool, menu: bool };

// Cabecalho de coluna: o nome sempre a esquerda, tambem na coluna numerica (dono 10/12: so a celula vai a direita). O rotulo
// do TableHeader fica invisivel e so conta para a largura automatica. Dono 07/12: o lugar da seta de ordenar fica em
// toda coluna de tabela ordenavel (`sortable`, o ImGui ja o soma), ordenar nao muda largura; a seta (`arrow`, a
// direcao) so na ordenada. O nome para antes do lugar da seta. Devolve o que o titulo pediu (Header). Dono 10/12: o
// lugar da seta e o respiro da direita do titulo (14 px com o da celula), a seta a 3 px da linha, no meio da linha do
// texto; o TableHeader soma ao nome o mesmo lugar (a fonte x 0,65 + FramePadding.x, truncado: o X vai a essa conta)
pub fn columnHeader(label: [:0]const u8, sortable: bool, arrow: ?ig.ImGuiDir) Header {
    const at = ig.igGetCursorScreenPos();
    const pad = shim_table_cell_padding_x();
    const w_arrow: f32 = if (sortable) px(14) - pad else 0;
    ig.igPushStyleColor_U32(ig.ImGuiCol_Text, 0); // tambem a seta do ImGui: a dele sairia invisivel, a nossa vem abaixo
    ig.igPushStyleVarX(ig.ImGuiStyleVar_FramePadding, w_arrow - ig.igGetFontSize() * 0.65 + 0.5);
    ig.igTableHeader(label.ptr);
    ig.igPopStyleVar(1);
    ig.igPopStyleColor(1);
    const hovered = ig.igIsItemHovered(0);
    const menu = (hovered and ig.igIsMouseReleased_Nil(1)) or (ig.igIsItemFocused() and menuKey());
    const cell_end = ig.igGetItemRectMax().x;
    const h = ig.igGetFontSize(); // a seta de smallArrow tem 0,45 da letra de largura
    if (arrow) |dir| smallArrow(ig.igGetWindowDrawList(), .{ .x = cell_end - px(3) - 0.45 * h, .y = at.y }, .{ .x = cell_end - px(3), .y = at.y + h }, dir, ig.igGetColorU32_Col(ig.ImGuiCol_Text, 1));
    const end = cell_end - pad - w_arrow; // o lugar da seta em todo titulo (dono 07/12)
    const bottom = ig.igGetItemRectMax().y;
    ig.igSameLine(0, 0);
    ig.igSetCursorScreenPos(at);
    // cortado antes do lugar da seta: estreitando a coluna, o nome passava por cima dela (item 7)
    ig.igPushClipRect(at, .{ .x = end, .y = bottom }, true);
    textSlice(label);
    ig.igPopClipRect();
    return .{ .hovered = hovered, .menu = menu };
}

// Seta do Log (dono 10/12: a do Python nas 4, no lugar da seta pequena): um "^" de traco fino, 10 x 5 px a 100%, no meio
// da caixa `min`-`max`; `up` falso aponta para baixo (Log aberto)
pub fn chevron(dl: *ig.ImDrawList, min: ig.ImVec2, max: ig.ImVec2, up: bool, col: ig.ImU32) void {
    const cx = (min.x + max.x) / 2;
    const cy = (min.y + max.y) / 2;
    const tip: f32 = if (up) -px(2.2) else px(2.2);
    ig.ImDrawList_PathLineTo(dl, .{ .x = cx - px(4.4), .y = cy - tip });
    ig.ImDrawList_PathLineTo(dl, .{ .x = cx, .y = cy + tip });
    ig.ImDrawList_PathLineTo(dl, .{ .x = cx + px(4.4), .y = cy - tip });
    ig.ImDrawList_PathStroke(dl, col, px(1.25), 0);
}

// Icone desenhado, sem moldura (dono 16/12: o ? da Pesquisa Avancada e a seta de voltar da busca): `figure` o faz no meio
// do botao de `w` px de largura, na cor apagada da dica (sob o mouse ou com o foco no traco fino `mark`, como as outras 3).
// O Tab chega nele (EnableNav) e Enter ou Espaco o aciona; a dica e `tip`. `rest`: a cor fora do mouse e do foco no
// lugar da apagada (o ? da Pesquisa Avancada usa a da dica, style.hint; dono 17/12). Devolve o clique
pub fn iconButton(id: [*:0]const u8, tip: [:0]const u8, figure: *const fn (*ig.ImDrawList, ig.ImVec2, ig.ImU32) void, w: f32, rest: ?ig.ImVec4) bool {
    const pressed = ig.igInvisibleButton(id, .{ .x = w, .y = ig.igGetFrameHeight() }, ig.ImGuiButtonFlags_EnableNav);
    const lit = ig.igIsItemHovered(0) or ig.igIsItemFocused();
    const min = ig.igGetItemRectMin();
    const max = ig.igGetItemRectMax();
    figure(ig.igGetWindowDrawList(), .{ .x = (min.x + max.x) / 2, .y = (min.y + max.y) / 2 }, if (lit) ig.igGetColorU32_Vec4(mark.*) else if (rest) |c| ig.igGetColorU32_Vec4(c) else ig.igGetColorU32_Col(ig.ImGuiCol_TextDisabled, 1));
    itemTooltip(tip);
    return pressed;
}

// As figuras dos icones, as do Python, em coordenadas de 0 a figure_box da caixa de icon_box px com o meio em `c`
const figure_box: f32 = 16;

fn figurePoint(c: ig.ImVec2, x: f32, y: f32) ig.ImVec2 {
    const k = px(style.icon_box) / figure_box;
    return .{ .x = c.x + (x - figure_box / 2) * k, .y = c.y + (y - figure_box / 2) * k };
}

// O ? de ajuda classico (dono 16/12 ~14h): um circulo da altura da linha do texto com o "?" da letra do texto no meio
pub fn helpMark(dl: *ig.ImDrawList, c: ig.ImVec2, col: ig.ImU32) void {
    const pen = px(style.icon_pen);
    ig.ImDrawList_AddCircle(dl, c, ig.igGetTextLineHeight() / 2 - pen / 2, col, 0, pen, 0);
    const q = "?";
    const q_size = ig.igCalcTextSize(q, null, false, -1);
    ig.ImDrawList_AddText_Vec2(dl, .{ .x = c.x - q_size.x / 2, .y = c.y - q_size.y / 2 }, col, q, null);
}

// A seta curva de voltar (o "desfazer"): a ponta para a esquerda e o corpo para a direita, que desce num arco e volta
pub fn backArrow(dl: *ig.ImDrawList, c: ig.ImVec2, col: ig.ImU32) void {
    const pen = px(style.icon_pen);
    ig.ImDrawList_PathLineTo(dl, figurePoint(c, 6.5, 3));
    ig.ImDrawList_PathLineTo(dl, figurePoint(c, 3.5, 6));
    ig.ImDrawList_PathLineTo(dl, figurePoint(c, 6.5, 9));
    ig.ImDrawList_PathStroke(dl, col, pen, 0);
    ig.ImDrawList_PathLineTo(dl, figurePoint(c, 3.5, 6));
    ig.ImDrawList_PathLineTo(dl, figurePoint(c, 10, 6));
    ig.ImDrawList_PathArcTo(dl, figurePoint(c, 10, 10), 4 * px(style.icon_box) / figure_box, -std.math.pi / 2.0, std.math.pi / 2.0, 0);
    ig.ImDrawList_PathLineTo(dl, figurePoint(c, 5, 14));
    ig.ImDrawList_PathStroke(dl, col, pen, 0);
}

// Seta pequena (a da ordenacao do cabecalho, 0,65 da letra) no meio da caixa `min`-`max`: a caixa Linhas (dono 05/12,
// item 9: como a seta pequena do Rust e do Go, sem caixa propria)
pub fn smallArrow(dl: *ig.ImDrawList, min: ig.ImVec2, max: ig.ImVec2, dir: ig.ImGuiDir, col: ig.ImU32) void {
    const s: f32 = 0.65;
    const h = ig.igGetFontSize(); // igRenderArrow: centro em pos + (h / 2, h / 2 * s)
    ig.igRenderArrow(dl, .{ .x = (min.x + max.x - h) / 2, .y = (min.y + max.y) / 2 - h * 0.5 * s }, col, dir, s);
}

// Menus como os do Tauri (dono 10/12, medidos la a 100%, letra de 14 px): item de 29 px (a linha + 2 x 5), realce a 5
// px da borda da caixa com o texto 13 px dentro dele; atalho e seta do submenu (o ▸ discreto, na cor apagada) 13 px
// antes da ponta do realce; a bolinha da opcao escolhida e o visto do item ligado (no traco fino) na coluna da marca
// (1,4 letra), que so existe nos menus com escolha (menu_marks: Exibir, Configuracoes e as escolhas). O ImGui faz o
// item (realce, clique, teclado) com o texto transparente e o texto e as marcas sao desenhados aqui por cima
pub var menu_marks = false;
const menu_inset: f32 = 13; // texto, atalho e seta a 13 px das pontas do realce (o realce: metade do ItemSpacing.x)
const menu_col: f32 = 19.6; // coluna da marca
const menu_gap: f32 = 16; // menor vao entre o texto e o atalho ou a seta
const menu_sep_gap: f32 = 4; // a divisoria a 4 px do realce de cima e do de baixo (a do Tauri: margin 4px 0)

// Largura minima da caixa inteira, a do Tauri (min-width + 2 x 4 de margem + 2 x 1 de borda onde a borda fica fora):
// os menus da barra e os dos botoes Exportar e Modelos (.dropdown, 240) e os submenus deles (120); os da grade (.menu,
// 200 com a borda) e os submenus dela (160); o Copiar da barra de status e da lista de tabelas (.context, 140)
pub const MenuWidth = struct { box: f32, sub: f32 };
pub const bar_menu: MenuWidth = .{ .box = 240 + 10, .sub = 120 + 10 };
pub const grid_menu: MenuWidth = .{ .box = 200, .sub = 160 };
pub const copy_menu: MenuWidth = .{ .box = 140 + 10, .sub = 140 + 10 };
var menu_kind: MenuWidth = bar_menu; // o do menu aberto: dele saem os submenus (beginMenu)
const menu_round: f32 = 4; // 1.5.3: o canto de toda caixa de menu nas 4 (revisao 30/11: cantos de 4 px)

// a caixa de um menu que vai abrir (antes do Begin dele: o da barra ou o BeginPopup): o texto a 5 + 13 px da borda e o
// canto de 4 px (o das dicas continua o do estilo); popMenuBox desfaz, logo depois do Begin
pub fn pushMenuBox() void {
    ig.igPushStyleVar_Vec2(ig.ImGuiStyleVar_WindowPadding, .{ .x = px(5 + menu_inset), .y = px(10) });
    ig.igPushStyleVar_Float(ig.ImGuiStyleVar_PopupRounding, px(menu_round));
}

pub fn popMenuBox() void {
    ig.igPopStyleVar(2);
}

// os itens de um menu aberto, antes do 1o item: a linha + 10, o realce de canto arredondado e a largura minima da caixa
// (a margem da janela e a mesma dos dois lados); endMenu (ou PopStyleVar(2)) desfaz
pub fn pushMenuItems(marks: bool, width: MenuWidth) void {
    menu_marks = marks;
    menu_kind = width;
    ig.igPushStyleVar_Vec2(ig.ImGuiStyleVar_ItemSpacing, .{ .x = px(2 * menu_inset), .y = px(10) });
    ig.igPushStyleVar_Float(ig.ImGuiStyleVar_MenuItemRounding, px(4));
    const win = shim_current_window();
    const x = ig.igGetCursorScreenPos().x;
    shim_set_window_max_x(win, @max(shim_window_max_x(win), x + px(width.box) - 2 * (x - ig.igGetWindowPos().x)));
}

// a divisoria de um menu, na largura do realce dos itens; o realce passa metade do vao acima e abaixo da linha do texto
pub fn menuSeparator() void {
    const p = ig.igGetCursorScreenPos();
    const half = ig.igGetStyle().*.ItemSpacing.y / 2;
    const y = @round(p.y - half + px(menu_sep_gap));
    const right = p.x + ig.igGetContentRegionAvail().x + px(menu_inset);
    ig.ImDrawList_AddRectFilled(ig.igGetWindowDrawList(), .{ .x = p.x - px(menu_inset), .y = y }, .{ .x = right, .y = y + 1 }, ig.igGetColorU32_Col(ig.ImGuiCol_Separator, 1), 0, 0);
    ig.igSetCursorScreenPos(.{ .x = p.x, .y = y + 1 + px(menu_sep_gap) + half }); // o item seguinte fecha a posicao
}

pub fn endMenu() void {
    ig.igPopStyleVar(2);
    ig.igEndMenu();
}

// item comum (selected: o visto do item ligado), opcao (a bolinha na escolhida) e submenu (a seta); os submenus herdam
// a coluna da marca do menu de cima (igual em todos os deste app)
pub fn menuItem(label: [*:0]const u8, shortcut: ?[*:0]const u8, selected: bool, enabled: bool) bool {
    return menuEntry(label, shortcut, if (selected) 2 else 0, enabled, false);
}

pub fn menuChoice(label: [*:0]const u8, chosen: bool) bool {
    return menuEntry(label, null, if (chosen) 1 else 0, true, false);
}

pub fn beginMenu(label: [*:0]const u8, enabled: bool) bool {
    const open = menuEntry(label, null, 0, enabled, true);
    if (open) pushMenuItems(menu_marks, .{ .box = menu_kind.sub, .sub = menu_kind.sub });
    return open;
}

// kind: 0 sem marca, 1 bolinha, 2 visto. Os contornos sao os da fonte do Tauri a 14 px a partir do topo da linha (a
// linha de base a 15,1 px): ● centro (4,23; 11,14) raio 3; ▸ de (-8,27; 7,7) e (-8,27; 12,68) a (-3,78; 10,18)
fn menuEntry(label: [*:0]const u8, shortcut: ?[*:0]const u8, kind: u2, enabled: bool, sub: bool) bool {
    const dl = ig.igGetWindowDrawList();
    const p = ig.igGetCursorScreenPos();
    const right = p.x + ig.igGetContentRegionAvail().x;
    const x = p.x + if (menu_marks) px(menu_col) else 0;
    const end = ig.igFindRenderedTextEnd(label, null);
    // a largura da linha (texto, vao e atalho ou seta) e a do menu do Tauri: a caixa e a da maior linha. O item do
    // ImGui pede a soma das colunas dele, que sai. A janela e pega antes do BeginMenu: com o submenu aberto ele ja e a
    // janela atual
    const tail: f32 = if (shortcut) |s| ig.igCalcTextSize(s, null, false, -1).x else if (sub) px(12.05) else 0;
    const row_end = x + ig.igCalcTextSize(label, end, false, -1).x + if (tail > 0) px(menu_gap) + tail else 0;
    const win = shim_current_window();
    const max_x = shim_window_max_x(win);
    ig.igPushStyleColor_U32(ig.ImGuiCol_Text, 0);
    ig.igPushStyleColor_U32(ig.ImGuiCol_TextDisabled, 0);
    // o item com o submenu aberto no tom neutro, como os da barra (no Exportar... e nos de clique direito saia no azul
    // cheio, com o texto escuro em cima)
    ig.igPushStyleColor_U32(ig.ImGuiCol_Header, ig.igGetColorU32_Col(ig.ImGuiCol_HeaderHovered, 1));
    if (sub) pushMenuBox(); // a caixa do submenu, que o BeginMenu abre (tambem nos menus de clique direito)
    const hit = if (sub) ig.igBeginMenu(label, enabled) else ig.igMenuItem_Bool(label, null, false, enabled);
    if (sub) popMenuBox();
    ig.igPopStyleColor(1);
    ig.igPopStyleColor(2);
    shim_set_window_max_x(win, @max(max_x, row_end));
    const alpha: f32 = if (enabled) 1 else ig.igGetStyle().*.DisabledAlpha;
    ig.ImDrawList_AddText_Vec2(dl, .{ .x = x, .y = p.y }, ig.igGetColorU32_Col(ig.ImGuiCol_Text, alpha), label, end);
    const muted = ig.igGetColorU32_Col(ig.ImGuiCol_TextDisabled, alpha);
    if (shortcut) |s| {
        ig.ImDrawList_AddText_Vec2(dl, .{ .x = right - tail, .y = p.y }, muted, s, null);
    } else if (sub) {
        ig.ImDrawList_AddTriangleFilled(dl, .{ .x = right - px(8.27), .y = p.y + px(7.7) }, .{ .x = right - px(3.78), .y = p.y + px(10.18) }, .{ .x = right - px(8.27), .y = p.y + px(12.68) }, muted);
    }
    const col = ig.igGetColorU32_Vec4(mark.*);
    if (kind == 1) ig.ImDrawList_AddCircleFilled(dl, .{ .x = p.x + px(4.23), .y = p.y + px(11.14) }, px(3), col, 0);
    if (kind == 2) ig.igRenderCheckMark(dl, .{ .x = p.x, .y = p.y + px(5) }, col, px(10));
    return hit;
}

// Caixa de marcar pequena (dono 05/12, item 17: 13 px na escala 100%, a do Rust e do Go) com as cores da do ImGui,
// que tem a altura da letra; a area de clique e a celula inteira (altura da linha)
pub fn smallCheckbox(id: [*:0]const u8, on: *bool) bool {
    const h = ig.igGetTextLineHeight();
    const pressed = ig.igInvisibleButton(id, .{ .x = h, .y = h }, 0);
    if (pressed) on.* = !on.*;
    const box = px(13);
    const min = ig.igGetItemRectMin();
    const max = ig.igGetItemRectMax();
    choiceMark(ig.igGetWindowDrawList(), .{ .x = @round((min.x + max.x - box) / 2), .y = @round((min.y + max.y - box) / 2) }, on.*, false);
    return pressed;
}

// A caixa de marcar (ou o circulo de opcao) de 13 px a partir do canto `a`: o fundo no estado do item que acabou de ser
// feito, a borda de controle (ImGuiCol_Border; dono 10/12: a caixa do Rust e do Go, como o Python) e a marca no traco
// fino. 1.5.3: uma so para a grade e os dialogos (eram duas copias; a dos dialogos ficou com a borda apagada)
fn choiceMark(dl: *ig.ImDrawList, a: ig.ImVec2, on: bool, round: bool) void {
    const box = px(13);
    const b: ig.ImVec2 = .{ .x = a.x + box, .y = a.y + box };
    const bg = ig.igGetColorU32_Col(if (ig.igIsItemActive()) ig.ImGuiCol_FrameBgActive else if (ig.igIsItemHovered(0)) ig.ImGuiCol_FrameBgHovered else ig.ImGuiCol_FrameBg, 1);
    const edge = ig.igGetColorU32_Col(ig.ImGuiCol_Border, 1);
    const tick = ig.igGetColorU32_Col(ig.ImGuiCol_CheckMark, 1);
    const pad = @max(1, @trunc(box / 6)); // a margem da marca no Checkbox do ImGui
    if (round) {
        const c: ig.ImVec2 = .{ .x = a.x + box / 2, .y = a.y + box / 2 };
        ig.ImDrawList_AddCircleFilled(dl, c, box / 2, bg, 0);
        ig.ImDrawList_AddCircle(dl, c, box / 2, edge, 0, 1, 0);
        if (on) ig.ImDrawList_AddCircleFilled(dl, c, box / 2 - pad - 1, tick, 0);
    } else {
        ig.ImDrawList_AddRectFilled(dl, a, b, bg, px(2), 0);
        ig.ImDrawList_AddRect(dl, a, b, edge, px(2), 1, 0);
        if (on) ig.igRenderCheckMark(dl, .{ .x = a.x + pad, .y = a.y + pad }, tick, box - 2 * pad);
    }
}

// Enter de um campo de uma linha sem o Ctrl: o Ctrl+Enter so vale na caixa do SQL (dono 10/12), nos campos nao faz nada
pub fn plainEnter(submitted: bool) bool {
    return submitted and !ig.igIsKeyDown_Nil(ig.ImGuiMod_Ctrl);
}

// Caixa de marcar e opcao com rotulo, 13 px como a smallCheckbox (relatorio 07/12: as do ImGui tem 28 px); o clique
// vale na caixa e no rotulo. `line`: a altura da linha, a do quadro ao lado de botoes e caixas (Colunas, So as
// marcadas) ou a do texto numa lista de opcoes (as Preferencias, como as outras 3: dono 16/12, as 14 da aba Geral na
// altura do quadro passavam dos 800 px da janela desde as Linhas da 1.5.4)
pub fn checkItem(label: [*:0]const u8, on: *bool, line: f32) bool {
    const pressed = choiceItem(label, on.*, false, line);
    if (pressed) on.* = !on.*;
    return pressed;
}

// A largura de um checkItem
pub fn checkWidth(label: [:0]const u8) f32 {
    return px(13) + ig.igGetStyle().*.ItemInnerSpacing.x + textWidth(label);
}

// a opcao so existe nas listas das Preferencias: na altura do texto
pub fn radioItem(label: [*:0]const u8, active: bool) bool {
    return choiceItem(label, active, true, ig.igGetTextLineHeight());
}

fn choiceItem(label: [*:0]const u8, on: bool, round: bool, line: f32) bool {
    const box = px(13);
    const s = std.mem.span(label);
    const shown = s[0 .. std.mem.indexOf(u8, s, "##") orelse s.len];
    const gap = ig.igGetStyle().*.ItemInnerSpacing.x;
    const fh = line;
    // EnableNav: no Tab, como nas outras 3; o InvisibleButton desenha o anel do foco (um so) na caixa e no texto
    const pressed = ig.igInvisibleButton(label, .{ .x = box + gap + @max(1, rawWidth(shown)), .y = fh }, ig.ImGuiButtonFlags_EnableNav);
    const min = ig.igGetItemRectMin();
    const dl = ig.igGetWindowDrawList();
    const a: ig.ImVec2 = .{ .x = @round(min.x), .y = @round(min.y + (fh - box) / 2) };
    choiceMark(dl, a, on, round);
    const ty = min.y + (fh - ig.igGetFontSize()) / 2;
    ig.ImDrawList_AddText_Vec2(dl, .{ .x = a.x + box + gap, .y = ty }, ig.igGetColorU32_Col(ig.ImGuiCol_Text, 1), shown.ptr, shown.ptr + shown.len);
    return pressed;
}

// Janela/dialogo sempre no centro da janela principal (mesmo redimensionada)
pub fn centerNext() void {
    const vp = ig.igGetMainViewport();
    ig.igSetNextWindowPos(.{ .x = vp.*.Pos.x + vp.*.Size.x / 2, .y = vp.*.Pos.y + vp.*.Size.y / 2 }, ig.ImGuiCond_Always, .{ .x = 0.5, .y = 0.5 });
}

// Dialogo modal no centro da janela, com a margem do padrao dos dialogos (decisao 15): o conteudo a 20 px das bordas e
// os botoes no canto de baixo a direita a exatamente 20 px, 8 px entre eles (ItemSpacing). So a caixa: o que abre
// dentro dela fica com a margem de sempre. Dono 16/12 (pedido 108, opcao 1 do questionario): a faixa de titulo de uma
// janela, px a 100%: `dialog_head` de altura com a linha de baixo, o corpo `dialog_gap` abaixo da linha; os cantos com o
// raio da caixa das outras 3 (`dialog_radius`; o modal do ImGui usa o WindowRounding, 0 no tema: a caixa era quadrada)
pub const dialog_edge: f32 = 20;
pub const dialog_head: f32 = 32;
pub const dialog_gap: f32 = 16;
pub const dialog_radius: f32 = 8;
pub fn beginDialog(title: [*:0]const u8, open: ?*bool, flags: c_int) bool {
    centerNext();
    ig.igPushStyleVar_Vec2(ig.ImGuiStyleVar_WindowPadding, .{ .x = px(dialog_edge), .y = px(dialog_edge) });
    ig.igPushStyleVar_Float(ig.ImGuiStyleVar_WindowRounding, px(dialog_radius));
    pushPanelBorder();
    // 1.5.3: sem a faixa de titulo do ImGui; a nossa faixa (dialogHead) e a das outras 3, com o x no meio dela
    const shown = ig.igBeginPopupModal(title, open, flags | ig.ImGuiWindowFlags_NoSavedSettings | ig.ImGuiWindowFlags_NoTitleBar);
    ig.igPopStyleColor(1);
    ig.igPopStyleVar(2);
    if (shown) dialogHead(title, open);
    // dono 10/12: o anel do foco do ImGui fica a 2 px da borda do botao (colado); no dialogo o dele some e o endDialog
    // desenha o nosso a ring_gap px (num botao, o sizedButton marca a borda dele)
    if (shown) ig.igPushStyleColor_U32(ig.ImGuiCol_NavCursor, 0);
    if (shown) dialog_depth += 1;
    dialog_button_focused = false;
    return shown;
}

// A faixa de titulo (screen.dialogHead): o fundo da janela (WindowBg), a linha na borda de painel, o titulo (sem o ##id)
// na cor do texto e o corpo `dialog_gap` abaixo da linha (um Dummy com a largura do titulo leva o cursor); com `open`, o
// x: clicar fecha como o X da faixa do ImGui fechava. Toda caixa propria tem a faixa (dono 16/12 16h30: as duas
// perguntas ao sair tambem)
pub var dialog_top: f32 = 0; // do alto da caixa ao corpo, no dialogo desenhado agora (a geometria do --capture)
pub var dialog_x: ?[2]dbm.screen.Rect = null; // a tinta do x e a area de clique dele, no dialogo desenhado agora (idem)
// spec_x_prefs (dono 16/12, a amostra aprovada do questionario 108): o ✕ (U+2715, da fonte de simbolos juntada a da
// interface: main.symbol_glyphs) na letra do texto, a tinta a 10 px da borda de dentro da direita e o meio dela 16 px
// abaixo da borda de cima (o meio da faixa); o clique com 24 px de altura e 8 px dos lados da tinta, como o padding do
// botao do Rust (PR 34)
const x_glyph = "\u{2715}";
const dialog_x_pad: f32 = 8;
pub const dialog_x_right: f32 = 10;
pub const dialog_x_middle: f32 = 16;
pub const dialog_x_hit: f32 = 24;
// a caixa do caractere no atlas passa 1 px da tinta a direita (a sobreamostragem horizontal do rasterizador, medido a
// 100% nas fotos do x_dialogs, 16/12): a tinta e a caixa menos ele
const x_quad_right: f32 = 1;
// a caixa de um caractere da fonte em uso a partir da caneta (X0, Y0, X1, Y1) e o avanco (shim.c)
extern fn shim_glyph_box(c: ig.ImWchar, out: *[5]f32) void;
fn dialogHead(title: [*:0]const u8, open: ?*bool) void {
    const st = ig.igGetStyle();
    const win = ig.igGetWindowPos();
    const box: dbm.screen.Rect = .{ .x0 = win.x, .y0 = win.y, .x1 = win.x + ig.igGetWindowWidth(), .y1 = win.y + ig.igGetWindowHeight() };
    var glyph: [5]f32 = undefined;
    shim_glyph_box(0x2715, &glyph);
    glyph[2] -= x_quad_right;
    const border = st.*.WindowBorderSize; // a do modal (o PopupBorderSize e o dos menus e dicas)
    const sizes: dbm.screen.HeadSizes = .{ .head = px(dialog_head), .edge = px(dialog_edge), .gap = px(dialog_gap), .border = border, .x_right = px(dialog_x_right), .x_middle = px(dialog_x_middle), .x_pad = px(dialog_x_pad), .x_hit = px(dialog_x_hit) };
    const h = dbm.screen.dialogHead(box, sizes, ig.igGetFontSize(), .{ .x = glyph[2] - glyph[0], .y = glyph[3] - glyph[1] });
    dialog_top = h.body_top - box.y0;
    const s = h.strip;
    const dl = ig.igGetWindowDrawList();
    const end = ig.igFindRenderedTextEnd(title, null);
    ig.ImDrawList_AddRectFilled(dl, .{ .x = s.x0, .y = s.y0 }, .{ .x = s.x1, .y = s.y1 }, ig.igGetColorU32_Col(ig.ImGuiCol_WindowBg, 1), px(dialog_radius) - border, ig.ImDrawFlags_RoundTop);
    ig.ImDrawList_AddRectFilled(dl, .{ .x = s.x0, .y = s.y1 }, .{ .x = s.x1, .y = s.y1 + 1 }, ig.igGetColorU32_Vec4(panel.*), 0, 0);
    ig.ImDrawList_AddText_Vec2(dl, .{ .x = h.title.x, .y = h.title.y }, ig.igGetColorU32_Col(ig.ImGuiCol_Text, 1), title, end);
    ig.igDummy(.{ .x = ig.igCalcTextSize(title, end, false, -1).x, .y = h.body_top - box.y0 - px(dialog_edge) - st.*.ItemSpacing.y });
    dialog_x = null;
    const o = open orelse return;
    // desenhado e testado pelo mouse, sem item nem SetCursorPos: um SetCursorPos sem item depois (a caixa que fecha no
    // mesmo quadro) dava o assert do ImGui, e o x nao alarga a caixa que se ajusta ao conteudo
    dialog_x = .{ h.x, h.x_hit };
    const hovered = ig.igIsMouseHoveringRect(.{ .x = h.x_hit.x0, .y = h.x_hit.y0 }, .{ .x = h.x_hit.x1, .y = h.x_hit.y1 }, true);
    // apagado; sob o mouse na cor do texto, como o do Rust. A caneta e a tinta menos o deslocamento dela no caractere
    const pen: ig.ImVec2 = .{ .x = h.x.x0 - glyph[0], .y = h.x.y0 - glyph[1] };
    ig.ImDrawList_AddText_Vec2(ig.igGetWindowDrawList(), pen, ig.igGetColorU32_Col(if (hovered) ig.ImGuiCol_Text else ig.ImGuiCol_TextDisabled, 1), x_glyph, null);
    if (hovered and ig.igIsMouseClicked_Bool(0, false)) {
        o.* = false;
        ig.igCloseCurrentPopup();
    }
}

// Uma caixa vazia com a moldura e a base da lista ou da grade: o lugar delas antes de um resultado (aba SQL, Pesquisa
// Avancada), como nas outras 3
pub fn emptyFrame(id: [*:0]const u8, size: ig.ImVec2) void {
    ig.igPushStyleColor_U32(ig.ImGuiCol_ChildBg, ig.igGetColorU32_Col(ig.ImGuiCol_TableRowBg, 1));
    pushPanelBorder();
    _ = ig.igBeginChild_Str(id, size, ig.ImGuiChildFlags_Borders, 0);
    ig.igEndChild();
    ig.igPopStyleColor(2);
}

pub const ring_gap: f32 = 3; // o anel do foco dos outros itens do dialogo a 3 px da borda deles (dono 10/12)

// os dialogos abertos agora (de beginDialog ao endDialog): dentro deles o sizedButton com o foco marca a propria borda
var dialog_depth: u32 = 0;
// o item do dialogo com o foco e um botao, ja marcado pelo sizedButton (beginDialog zera)
var dialog_button_focused = false;

// Fim de um dialogo aberto por beginDialog (defer widgets.endDialog()): o anel do foco do teclado num item que nao e
// botao (no dialogo ou num filho dele), traco de 2 px na cor do foco a ring_gap px da borda, por cima de tudo, e o
// EndPopup. O botao com o foco ja tem a borda dele (sizedButton, dono 14/12)
pub fn endDialog() void {
    ig.igPopStyleColor(1);
    dialog_depth -|= 1;
    var min: ig.ImVec2 = undefined;
    var max: ig.ImVec2 = undefined;
    var clip_min: ig.ImVec2 = undefined;
    var clip_max: ig.ImVec2 = undefined;
    if (!dialog_button_focused and shim_nav_rect(&min, &max, &clip_min, &clip_max)) {
        const d = px(ring_gap + 2);
        const dl = ig.igGetForegroundDrawList_Nil();
        ig.ImDrawList_PushClipRect(dl, clip_min, clip_max, false);
        ig.ImDrawList_AddRect(dl, .{ .x = min.x - d, .y = min.y - d }, .{ .x = max.x + d, .y = max.y + d }, ig.igGetColorU32_Col(ig.ImGuiCol_NavCursor, 1), ig.igGetStyle().*.FrameRounding, px(2), 0);
        ig.ImDrawList_PopClipRect(dl);
    }
    ig.igEndPopup();
}
extern fn shim_nav_rect(min: *ig.ImVec2, max: *ig.ImVec2, clip_min: *ig.ImVec2, clip_max: *ig.ImVec2) bool;
extern fn shim_table_cell_padding_x() f32;
extern fn shim_table_header_bottom(bg: ig.ImU32) void;
extern fn shim_table_end_rows(bg: ig.ImU32) void;
extern fn shim_table_empty_text(text: [*:0]const u8, pad: f32, col: ig.ImU32) void;

// a base da tabela: a TableRowBg no claro (branca); no escuro ela e transparente e a base e o fundo da janela
fn tableBase() ig.ImU32 {
    const row_bg = ig.igGetStyle().*.Colors[ig.ImGuiCol_TableRowBg].w > 0;
    return ig.igGetColorU32_Col(if (row_bg) ig.ImGuiCol_TableRowBg else ig.ImGuiCol_WindowBg, 1);
}
// 1.5.3, como Go, Rust e Python: a linha de baixo do cabecalho com 2 px; dono 14/12: depois da ultima coluna o titulo
// some (a base da tabela por cima). Chamar logo depois das celulas dele
pub fn headerBottom() void {
    shim_table_header_bottom(tableBase());
}
// 1.5.3: as linhas entre as colunas param na ultima linha, como nas outras 3: o fundo da tabela cobre o resto da area;
// dono 14/12: e depois da ultima coluna, a listra e a linha de cada linha (chamar depois da ultima linha, antes do EndTable)
pub fn endRows() void {
    shim_table_end_rows(tableBase());
}

// A frase no lugar das linhas de uma grade vazia, apagada e com a margem das outras versoes (depois do endRows)
pub fn emptyText(text: [:0]const u8) void {
    shim_table_empty_text(text.ptr, px(style.side), ig.igGetColorU32_Col(ig.ImGuiCol_TextDisabled, 1));
}

// Dialogo com um botao so (Fechar/OK): Esc fecha sempre; Enter fecha so sem item em foco (na caixa de busca o Enter
// so filtra; um botao com foco e acionado pela navegacao do Dear ImGui)
pub fn dialogKeyClose() bool {
    const enter = ig.igIsKeyPressed_Bool(ig.ImGuiKey_Enter, false) or ig.igIsKeyPressed_Bool(ig.ImGuiKey_KeypadEnter, false);
    return dbm.gridtools.dialogCloses(ig.igIsKeyPressed_Bool(ig.ImGuiKey_Escape, false), enter, ig.igIsAnyItemFocused() or ig.igIsAnyItemActive());
}

// Foco de teclado visivel no item anterior (o botao padrao) quando o dialogo aparece; Enter o aciona
pub fn focusOnAppear() void {
    if (!ig.igIsWindowAppearing()) return;
    ig.igSetItemDefaultFocus();
    ig.igSetKeyboardFocusHere(-1);
    ig.igSetNavCursorVisible(true);
}

// Botoes de um dialogo todos do mesmo tamanho (a altura e a de sempre, 29 px): o maior texto entre eles nos 3 idiomas
// + 32 px, nunca menos que a largura comum da barra de cima (padrao dos dialogos, decisao 2); nenhum botao muda de
// tamanho com o idioma nem com o vizinho (pedido do dono, 26/11)
pub fn dialogButtonWidth(comptime keys: []const []const u8) f32 {
    return dbm.screen.dialogWidth(keys, textWidth, px(32));
}

// O vao de 14 px entre o texto de um dialogo e os botoes, como Go, Rust e Python (o ImGui ja poe o ItemSpacing em cima e
// embaixo do item; 1.5.3: um lugar so para as 4 caixas)
pub fn buttonGap() void {
    ig.igDummy(.{ .x = 0, .y = @max(0, px(14) - 2 * ig.igGetStyle().*.ItemSpacing.y) });
}

pub fn zstr(buf: anytype) [:0]const u8 {
    return std.mem.sliceTo(buf, 0);
}

// Esc numa caixa de varias linhas so tira o foco: o ImGui voltava ao texto de quando ela ganhou o foco, e uma lista colada
// sumia. Chamar logo antes da caixa, com o mesmo rotulo
pub fn escKeepsText(label: [*:0]const u8) void {
    if (ig.igIsKeyPressed_Bool(ig.ImGuiKey_Escape, false) and ig.igGetActiveID() == ig.igGetID_Str(label)) ig.igClearActiveID();
}

pub fn copyZ(dst: anytype, src: []const u8) void {
    const n = @min(src.len, dst.len);
    @memcpy(dst[0..n], src[0..n]);
    dst[n] = 0;
}

pub fn setClipboard(s: []const u8) void {
    var out: std.Io.Writer.Allocating = .init(log_gpa); // o alocador do programa (revisao 30/11)
    defer out.deinit();
    out.writer.writeAll(s) catch return;
    out.writer.writeByte(0) catch return;
    ig.igSetClipboardText(out.written().ptr);
}

// Segmentos colados ("Tabela atual | Todas as tabelas", "Exato | Contem"): o escolhido com a cor de botao do
// tema, os outros com a cor das caixas de texto. Devolve o segmento clicado; `off`: o que esta desligado.
pub fn segmented(id: c_int, labels: []const [:0]const u8, current: usize, off: ?usize) ?usize {
    const st = ig.igGetStyle();
    const dl = ig.igGetWindowDrawList();
    var clicked: ?usize = null;
    ig.igPushID_Int(id);
    defer ig.igPopID();
    for (labels, 0..) |label, i| {
        if (i > 0) { // colados e uma so borda no meio: o proximo comeca sobre a borda do anterior (1 px, sem vao)
            ig.igSameLine(0, 0);
            ig.igSetCursorPosX(ig.igGetCursorPosX() - 1);
        }
        ig.igBeginDisabled(off == i);
        defer ig.igEndDisabled();
        ig.igPushID_Int(@intCast(i));
        if (ig.igInvisibleButton("##seg", .{ .x = textWidth(label) + 2 * st.*.FramePadding.x, .y = ig.igGetFrameHeight() }, ig.ImGuiButtonFlags_EnableNav)) clicked = i; // no Tab (item 5)
        ig.igPopID();
        const over = ig.igIsItemHovered(0);
        const col: c_int = if (current == i) ig.ImGuiCol_Header else if (over) ig.ImGuiCol_FrameBgHovered else ig.ImGuiCol_FrameBg;
        const corners: c_int = if (i == 0) ig.ImDrawFlags_RoundLeft else if (i + 1 == labels.len) ig.ImDrawFlags_RoundRight else ig.ImDrawFlags_RoundNone;
        const min = ig.igGetItemRectMin();
        const max = ig.igGetItemRectMax();
        ig.ImDrawList_AddRectFilled(dl, min, max, ig.igGetColorU32_Col(col, 1), st.*.FrameRounding, corners);
        ig.ImDrawList_AddRect(dl, min, max, ig.igGetColorU32_Col(ig.ImGuiCol_Border, 1), st.*.FrameRounding, st.*.FrameBorderSize, corners);
        ig.ImDrawList_AddText_Vec2(dl, .{ .x = min.x + st.*.FramePadding.x, .y = min.y + st.*.FramePadding.y }, if (current == i) ig.igGetColorU32_Vec4(accent[3]) else ig.igGetColorU32_Col(ig.ImGuiCol_Text, 1), label.ptr, label.ptr + label.len);
    }
    return clicked;
}

// Menu padrao do cabecalho do Dear ImGui (grade do Esquema): os textos do nosso menu, no idioma da tela
pub fn localizeImGui() void {
    switch (i18n.lang) {
        inline else => |l| {
            const C = i18n.catalogs[@backingInt(l)];
            const entries = struct {
                const list = [_]ig.ImGuiLocEntry{
                    .{ .Key = ig.ImGuiLocKey_TableSizeOne, .Text = C.fit_column ++ "###SizeOne" },
                    .{ .Key = ig.ImGuiLocKey_TableSizeAllFit, .Text = C.fit_all_columns ++ "###SizeAll" },
                    .{ .Key = ig.ImGuiLocKey_TableSizeAllDefault, .Text = C.fit_all_columns ++ "###SizeAll" },
                };
            };
            ig.igLocalizeRegisterEntries(&entries.list, entries.list.len);
        },
    }
}
