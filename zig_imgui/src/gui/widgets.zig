// Componentes e medidas da interface: px na escala da tela, a largura comum dos botoes, botao e aba no estilo do
// mockup v8, linha tenue, textos e tooltips, alinhamento, segmentos colados, a area de transferencia e os textos do
// menu padrao do Dear ImGui

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const i18n = dbm.i18n;
const tr = i18n.tr;
const accent = &@import("style.zig").accent;
const mark = &@import("style.zig").mark;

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
// mockup; o botao comum ja e neutro no tema (como nas outras 3)
pub fn sizedButton(label: [*:0]const u8, w: f32, primary: bool) bool {
    if (primary) {
        ig.igPushStyleColor_Vec4(ig.ImGuiCol_Button, accent[0]);
        ig.igPushStyleColor_Vec4(ig.ImGuiCol_ButtonHovered, accent[1]);
        ig.igPushStyleColor_Vec4(ig.ImGuiCol_ButtonActive, accent[2]);
        ig.igPushStyleColor_Vec4(ig.ImGuiCol_Text, accent[3]);
    }
    defer if (primary) ig.igPopStyleColor(4);
    return ig.igButton(label, .{ .x = w, .y = 0 });
}

// Aba no estilo do mockup v8 (como as outras 3): sem fundo, a escolhida sublinhada no azul, as outras apagadas.
// pad_y: o FramePadding.y da barra (igBeginTabBar), a aba tem a fonte + 2 x pad_y de altura
pub fn tabItem(label: [*:0]const u8, chosen: bool, flags: c_int, pad_y: f32) bool {
    const c = &ig.igGetStyle().*.Colors;
    ig.igPushStyleColor_Vec4(ig.ImGuiCol_Text, c[@intCast(if (chosen) ig.ImGuiCol_Text else ig.ImGuiCol_TextDisabled)]);
    // sem fundo: o Tab/TabSelected do tema e o fundo da janela, que no dialogo (PopupBg) virava caixa (relat. 07/12);
    // os Dimmed tambem: com a janela sem foco (seletor de pasta, menu por cima) o ImGui desenhava as caixas (item 7)
    for ([_]c_int{ ig.ImGuiCol_TabSelected, ig.ImGuiCol_Tab, ig.ImGuiCol_TabDimmed, ig.ImGuiCol_TabDimmedSelected }) |col|
        ig.igPushStyleColor_U32(col, 0);
    ig.igPushStyleVarY(ig.ImGuiStyleVar_FramePadding, pad_y);
    const open = ig.igBeginTabItem(label, null, flags);
    ig.igPopStyleVar(1);
    ig.igPopStyleColor(5);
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

pub fn faintLine() void {
    const c = &ig.igGetStyle().*.Colors;
    const text = c[@intCast(ig.ImGuiCol_Text)];
    const bg = c[@intCast(ig.ImGuiCol_WindowBg)];
    const mix: ig.ImVec4 = .{ .x = bg.x + (text.x - bg.x) * 0.1, .y = bg.y + (text.y - bg.y) * 0.1, .z = bg.z + (text.z - bg.z) * 0.1, .w = 1 };
    const p = ig.igGetCursorScreenPos();
    const w = ig.igGetContentRegionAvail().x;
    ig.ImDrawList_AddLine(ig.igGetWindowDrawList(), .{ .x = p.x, .y = p.y + faint_pad }, .{ .x = p.x + w, .y = p.y + faint_pad }, ig.igGetColorU32_Vec4(mix), 1, 0);
    ig.igDummy(.{ .x = w, .y = 2 * faint_pad + 1 });
}

pub fn textWidth(s: []const u8) f32 {
    return ig.igCalcTextSize(s.ptr, s.ptr + s.len, true, -1).x; // true: sem o "##id" do rotulo
}

pub fn tooltip(s: []const u8) void {
    ig.igSetTooltip("%.*s", @as(c_int, @intCast(@min(s.len, 4096))), s.ptr);
}

pub fn itemTooltip(s: [:0]const u8) void {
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

// tecla Menu ou Shift+F10: o menu de clique direito do item com o foco, como nas outras 3
pub fn menuKey() bool {
    return ig.igIsKeyReleased_Nil(ig.ImGuiKey_Menu) or ig.igIsKeyChordPressed_Nil(ig.ImGuiMod_Shift | ig.ImGuiKey_F10);
}

// o que o titulo pediu: ponteiro em cima (dica) e o menu (clique direito, ou tecla Menu com o foco nele)
pub const Header = struct { hovered: bool, menu: bool };

// Cabecalho de coluna: o nome a esquerda, ou a direita (`right`, coluna numerica) com a margem dos valores. O rotulo
// do TableHeader fica invisivel e so conta para a largura automatica. Dono 07/12: o lugar da seta de ordenar fica em
// toda coluna de tabela ordenavel (`sortable`, o ImGui ja o soma), ordenar nao muda largura; a seta (`arrow`, a
// direcao) so na ordenada. O nome para antes do lugar da seta. Devolve o que o titulo pediu (Header).
pub fn columnHeader(label: [:0]const u8, right: bool, sortable: bool, arrow: ?ig.ImGuiDir) Header {
    const st = ig.igGetStyle();
    const at = ig.igGetCursorScreenPos();
    const w_arrow: f32 = if (sortable) @trunc(ig.igGetFontSize() * 0.65 + st.*.FramePadding.x) else 0; // a conta do TableHeader
    ig.igPushStyleColor_U32(ig.ImGuiCol_Text, 0); // tambem a seta do ImGui: a dele sairia invisivel, a nossa vem abaixo
    ig.igTableHeader(label.ptr);
    ig.igPopStyleColor(1);
    const hovered = ig.igIsItemHovered(0);
    const menu = (hovered and ig.igIsMouseReleased_Nil(1)) or (ig.igIsItemFocused() and menuKey());
    const cell_end = ig.igGetItemRectMax().x;
    if (arrow) |dir| ig.igRenderArrow(ig.igGetWindowDrawList(), .{ .x = cell_end - w_arrow, .y = at.y }, ig.igGetColorU32_Col(ig.ImGuiCol_Text, 1), dir, 0.65);
    const end = cell_end - st.*.CellPadding.x - w_arrow; // o lugar da seta em todo titulo (dono 07/12)
    const bottom = ig.igGetItemRectMax().y;
    ig.igSameLine(0, 0);
    ig.igSetCursorScreenPos(.{ .x = if (right) @max(at.x, end - textWidth(label)) else at.x, .y = at.y });
    // cortado antes do lugar da seta: estreitando a coluna, o nome passava por cima dela (item 7)
    ig.igPushClipRect(at, .{ .x = end, .y = bottom }, true);
    textSlice(label);
    ig.igPopClipRect();
    return .{ .hovered = hovered, .menu = menu };
}

// Seta pequena (a da ordenacao do cabecalho, 0,65 da letra) no meio da caixa `min`-`max`: Linhas e Log (dono 05/12,
// itens 9 e 21: como a seta pequena do Rust e do Go, sem caixa propria)
pub fn smallArrow(dl: *ig.ImDrawList, min: ig.ImVec2, max: ig.ImVec2, dir: ig.ImGuiDir, col: ig.ImU32) void {
    const s: f32 = 0.65;
    const h = ig.igGetFontSize(); // igRenderArrow: centro em pos + (h / 2, h / 2 * s)
    ig.igRenderArrow(dl, .{ .x = (min.x + max.x - h) / 2, .y = (min.y + max.y) / 2 - h * 0.5 * s }, col, dir, s);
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
    const a: ig.ImVec2 = .{ .x = @round((min.x + max.x - box) / 2), .y = @round((min.y + max.y - box) / 2) };
    const b: ig.ImVec2 = .{ .x = a.x + box, .y = a.y + box };
    const dl = ig.igGetWindowDrawList();
    const bg = if (ig.igIsItemActive()) ig.ImGuiCol_FrameBgActive else if (ig.igIsItemHovered(0)) ig.ImGuiCol_FrameBgHovered else ig.ImGuiCol_FrameBg;
    ig.ImDrawList_AddRectFilled(dl, a, b, ig.igGetColorU32_Col(bg, 1), px(2), 0);
    // borda no cinza do texto apagado: a do painel quase some na listra (a do Rust e do Go e cinza medio)
    ig.ImDrawList_AddRect(dl, a, b, ig.igGetColorU32_Col(ig.ImGuiCol_TextDisabled, 1), px(2), 1, 0);
    const pad = @max(1, @trunc(box / 6)); // a margem da marca no Checkbox do ImGui
    if (on.*) ig.igRenderCheckMark(dl, .{ .x = a.x + pad, .y = a.y + pad }, ig.igGetColorU32_Col(ig.ImGuiCol_CheckMark, 1), box - 2 * pad);
    return pressed;
}

// Enter de um campo de uma linha sem o Ctrl: o Ctrl+Enter e o atalho global do SQL (revisao 07/12)
pub fn plainEnter(submitted: bool) bool {
    return submitted and !ig.igIsKeyDown_Nil(ig.ImGuiMod_Ctrl);
}

// Caixa de marcar e opcao com rotulo, 13 px como a smallCheckbox (relatorio 07/12: as do ImGui tem 28 px); a linha
// tem a altura do quadro, como antes, e o clique vale na caixa e no rotulo
pub fn checkItem(label: [*:0]const u8, on: *bool) bool {
    const pressed = choiceItem(label, on.*, false);
    if (pressed) on.* = !on.*;
    return pressed;
}

pub fn radioItem(label: [*:0]const u8, active: bool) bool {
    return choiceItem(label, active, true);
}

fn choiceItem(label: [*:0]const u8, on: bool, round: bool) bool {
    const box = px(13);
    const s = std.mem.span(label);
    const shown = s[0 .. std.mem.indexOf(u8, s, "##") orelse s.len];
    const gap = ig.igGetStyle().*.ItemInnerSpacing.x;
    const fh = ig.igGetFrameHeight();
    // EnableNav: no Tab, como nas outras 3; o InvisibleButton desenha o anel do foco (um so) na caixa e no texto
    const pressed = ig.igInvisibleButton(label, .{ .x = box + gap + @max(1, rawWidth(shown)), .y = fh }, ig.ImGuiButtonFlags_EnableNav);
    const min = ig.igGetItemRectMin();
    const dl = ig.igGetWindowDrawList();
    const a: ig.ImVec2 = .{ .x = @round(min.x), .y = @round(min.y + (fh - box) / 2) };
    const b: ig.ImVec2 = .{ .x = a.x + box, .y = a.y + box };
    const bg = ig.igGetColorU32_Col(if (ig.igIsItemActive()) ig.ImGuiCol_FrameBgActive else if (ig.igIsItemHovered(0)) ig.ImGuiCol_FrameBgHovered else ig.ImGuiCol_FrameBg, 1);
    const edge = ig.igGetColorU32_Col(ig.ImGuiCol_TextDisabled, 1);
    const pad = @max(1, @trunc(box / 6));
    if (round) {
        const c: ig.ImVec2 = .{ .x = a.x + box / 2, .y = a.y + box / 2 };
        ig.ImDrawList_AddCircleFilled(dl, c, box / 2, bg, 0);
        ig.ImDrawList_AddCircle(dl, c, box / 2, edge, 0, 1, 0);
        if (on) ig.ImDrawList_AddCircleFilled(dl, c, box / 2 - pad - 1, ig.igGetColorU32_Col(ig.ImGuiCol_CheckMark, 1), 0);
    } else {
        ig.ImDrawList_AddRectFilled(dl, a, b, bg, px(2), 0);
        ig.ImDrawList_AddRect(dl, a, b, edge, px(2), 1, 0);
        if (on) ig.igRenderCheckMark(dl, .{ .x = a.x + pad, .y = a.y + pad }, ig.igGetColorU32_Col(ig.ImGuiCol_CheckMark, 1), box - 2 * pad);
    }
    const ty = min.y + (fh - ig.igGetFontSize()) / 2;
    ig.ImDrawList_AddText_Vec2(dl, .{ .x = b.x + gap, .y = ty }, ig.igGetColorU32_Col(ig.ImGuiCol_Text, 1), shown.ptr, shown.ptr + shown.len);
    return pressed;
}

// Janela/dialogo sempre no centro da janela principal (mesmo redimensionada)
pub fn centerNext() void {
    const vp = ig.igGetMainViewport();
    ig.igSetNextWindowPos(.{ .x = vp.*.Pos.x + vp.*.Size.x / 2, .y = vp.*.Pos.y + vp.*.Size.y / 2 }, ig.ImGuiCond_Always, .{ .x = 0.5, .y = 0.5 });
}

// Dialogo modal no centro da janela, com a margem do padrao dos dialogos (decisao 15): o conteudo a 20 px das bordas e
// os botoes no canto de baixo a direita a exatamente 20 px, 8 px entre eles (ItemSpacing). So a caixa: o que abre
// dentro dela fica com a margem de sempre
pub fn beginDialog(title: [*:0]const u8, open: ?*bool, flags: c_int) bool {
    centerNext();
    ig.igPushStyleVar_Vec2(ig.ImGuiStyleVar_WindowPadding, .{ .x = px(20), .y = px(20) });
    defer ig.igPopStyleVar(1);
    return ig.igBeginPopupModal(title, open, flags | ig.ImGuiWindowFlags_NoSavedSettings);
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

pub fn zstr(buf: anytype) [:0]const u8 {
    return std.mem.sliceTo(buf, 0);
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

// Segmentos colados ("Esta tabela | Todas as tabelas", "Valor inteiro | Contem"): o escolhido com a cor de botao do
// tema, os outros com a cor das caixas de texto. Devolve o segmento clicado; `hovered`: o mouse esta sobre ele.
pub fn segmented(id: c_int, labels: []const [:0]const u8, current: usize, hovered: ?*bool) ?usize {
    const st = ig.igGetStyle();
    const dl = ig.igGetWindowDrawList();
    var clicked: ?usize = null;
    ig.igPushID_Int(id);
    defer ig.igPopID();
    for (labels, 0..) |label, i| {
        if (i > 0) ig.igSameLine(0, 0);
        ig.igPushID_Int(@intCast(i));
        if (ig.igInvisibleButton("##seg", .{ .x = textWidth(label) + 2 * st.*.FramePadding.x, .y = ig.igGetFrameHeight() }, ig.ImGuiButtonFlags_EnableNav)) clicked = i; // no Tab (item 5)
        ig.igPopID();
        const over = ig.igIsItemHovered(0);
        if (hovered) |h| h.* = h.* or over;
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
