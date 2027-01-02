// Aba Pesquisa Avancada (secao 22, mockup v8): a caixa dos termos, Limpar e Pesquisar, o resultado (resumo, tabelas e
// grade), Preferencias... | Exportar... Copiar Dados Salvar e os nao encontrados

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const i18n = dbm.i18n;
const tr = i18n.tr;
const App = @import("app.zig").App;
const widgets = @import("widgets.zig");
const style = @import("style.zig");
const grid = @import("grid.zig");
const status = @import("status.zig");
const termsReportFormats = @import("exporting.zig").termsReportFormats;
const rawWidth = widgets.rawWidth;
const fitLine = widgets.fitLine;
const textSlice = widgets.textSlice;
const selectable = widgets.selectable;
const list_rows = widgets.list_rows;
const selectedText = widgets.selectedText;
const textT = widgets.textT;
const px = widgets.px;
const sameWidth = widgets.sameWidth;
const sizedButton = widgets.sizedButton;
const faint_pad = widgets.faint_pad;
const tooltip = widgets.tooltip;
const itemTooltip = widgets.itemTooltip;
const textWidth = widgets.textWidth;
const segmented = widgets.segmented;
const setClipboard = widgets.setClipboard;
const drawGrid = grid.drawGrid;

// px: a lista dos encontrados com a linha a direita dela (1.5.3, as 4) e a borda da moldura e essa linha (dono 17/12)
const found_list_w: f32 = 220;
const found_line: f32 = 1;
// os exemplos de cada modo sempre na dica da caixa vazia (como ate 16/12); o terceiro so quando cabe inteiro (dono 17/12)
const hint_rows_min: usize = 2;

// Aba Pesquisa Avançada (secao 22, mockup v8 aprovado pelo dono), de cima para baixo: o rotulo e a caixa dos termos
// (Enter pesquisa, Ctrl+Enter quebra a linha), com as etapas ja pesquisadas no alto dela; "N linhas de entrada" | Nova
// pesquisa / No resultado, Limpar Voltar Pesquisar; linha tenue; o resultado (resumo, tabelas e grade, a contagem);
// Preferencias... | Exportar... Copiar Dados Salvar; linha tenue; os nao encontrados com Copiar embaixo a direita. Botoes
// da mesma largura; em destaque so Pesquisar, Salvar e esse Copiar.
// A aba rola quando nao cabe (o resultado tem no minimo 80 px); nada rola sozinho
pub fn drawTerms(app: *App) void {
    const st = ig.igGetStyle();
    const gap = st.*.ItemSpacing.x;
    const bw = sameWidth();
    _ = ig.igBeginChild_Str("##terms_page", .{ .x = 0, .y = 0 }, 0, 0);
    defer ig.igEndChild();
    // mockup v8: a linha do Exato | Contem 15 px abaixo da barra das abas (a linha de 1 px + 14); a caixa 6 px abaixo dela
    ig.igDummy(.{ .x = 0, .y = px(3) }); // + o espacamento depois das abas e o deste item: 15 px
    // pedido 102 (dono 16/12) e 29/12 (sem o rotulo "Termos para pesquisa"), numa linha: Exato | Contem (o
    // par colado do escopo da aba Dados; o modo desta pesquisa, o mesmo das Preferencias...) e, encostados a direita, a
    // ajuda no tom da dica e o ? do "Como a pesquisa compara". Na janela estreita a ajuda e o ? descem inteiros para a
    // linha de baixo (nada cortado)
    const match_l = [_][:0]const u8{ tr("match_whole"), tr("match_contains") };
    ig.igBeginGroup(); // a dica vale para o par inteiro
    if (segmented(1, &match_l, @intFromBool(app.terms_match == .contains), null)) |i| app.terms_match = if (i == 0) .whole else .contains;
    ig.igEndGroup();
    itemTooltip(tr("match_tip"));
    const help = tr("terms_help");
    const mark_w = ig.igGetTextLineHeight(); // o ? da altura da linha do texto
    const help_w = textWidth(help) + px(style.tight) + mark_w;
    _ = widgets.sameLineIfFits(help_w, -1);
    widgets.rightAlign(help_w, 0);
    ig.igAlignTextToFramePadding();
    ig.igTextColored(style.hint, "%s", help.ptr); // dono 17/12: a ajuda no cinza da dica
    ig.igSameLine(0, px(style.tight));
    if (widgets.iconButton("##terms_how", tr("terms_how"), widgets.helpMark, mark_w, style.hint)) app.want_how = true; // o ? no cinza da ajuda (dono 17/12)
    // dono 13/12: pesquisa, achou e nao achou dividem a altura livre da aba pelos pesos das divisorias (partes iguais no
    // comeco), 80 px no minimo cada; o resto sao as linhas fixas e os 8 espacos entre os 9 itens daqui para baixo
    const frame = ig.igGetFrameHeight();
    const sp = st.*.ItemSpacing.y;
    const line_h = ig.igGetTextLineHeight();
    const two_rows = ig.igGetContentRegionAvail().x < 4 * bw + 3 * gap; // janela estreita: as acoes em 2 linhas
    const rows: f32 = if (two_rows) 2 else 1;
    // "N linhas de entrada · Exato · Todas as tabelas" (1.5.0: o modo em uso): na janela estreita quebra e a
    // linha cresce (contada como 1, a aba rolava)
    var lb: [64]u8 = undefined;
    var mb: [200]u8 = undefined;
    const mode = i18n.fmt(&mb, "terms_mode", .{
        i18n.fmtCount(&lb, "terms_lines", app.terms_lines, .{app.terms_lines}),
        dbm.screen.matchName(app.terms_match),
        if (app.terms_scope == .table) tr("scope_table") else tr("scope_all"),
    });
    // 1.5.11: a direita dela Nova pesquisa | No resultado, Limpar, Voltar e Pesquisar; quando a contagem ficaria com menos
    // de `count_min`, os 3 botoes descem juntos para a linha de baixo
    const target_l = [_][:0]const u8{ tr("terms_new_search"), tr("terms_in_results") };
    const target_w = widgets.buttonWidth(target_l[0]) + widgets.buttonWidth(target_l[1]) - 1; // as bordas do meio sao uma so
    const three_w = 3 * bw + 2 * gap;
    const room = ig.igGetContentRegionAvail().x;
    const one_row = room >= px(style.count_min) + target_w + three_w + 2 * gap;
    const mode_w = @max(px(120), room - target_w - gap - (if (one_row) three_w + gap else 0));
    const mode_h = @max(frame, ig.igCalcTextSize(mode.ptr, mode.ptr + mode.len, false, mode_w).y + st.*.FramePadding.y);
    const buttons_h = if (one_row) 0 else frame + px(style.tight);
    // o resumo e a contagem das achadas que quebram a linha aumentam a aba (terms_wrap_h), como nas outras
    const fixed = frame + 2 * (2 * faint_pad + 1) + (line_h + sp + frame + sp) + (frame * rows + sp * (rows - 1)) + line_h + frame + 8 * sp + buttons_h + app.terms_wrap_h + (mode_h - frame);
    const h = dbm.screen.shareHeights(ig.igGetContentRegionAvail().y - fixed, app.terms_share, px(80));
    const box_h = h[0];
    // dono 26/11: Enter pesquisa; Ctrl+Enter quebra a linha (colar uma coluna do Excel ja traz as linhas)
    // WordWrap (1.5.0): a linha longa quebra na tela, como nas outras 3
    // pedido 102: vazia, a caixa fica sem fundo e o fundo e as regras dos dois modos vao por baixo dela (drawRules)
    // com etapas, a caixa e desenhada por baixo (drawRules) das linhas delas e do texto, que fica so com a parte de baixo
    const empty = app.terms_text[0] == 0;
    const steps_h = dbm.screen.stepsHeight(app.steps.shown().len, box_h, px(style.step_line));
    ig.igBeginGroup();
    if (steps_h > 0) {
        drawSteps(app, steps_h);
        ig.igPushStyleColor_Vec4(ig.ImGuiCol_NavCursor, .{ .x = 0, .y = 0, .z = 0, .w = 0 }); // o anel do foco cortava as linhas das etapas: o cursor do texto ja diz onde esta o foco
        ig.igPushStyleColor_U32(ig.ImGuiCol_FrameBg, 0);
        ig.igPushStyleVar_Float(ig.ImGuiStyleVar_FrameBorderSize, 0);
    }
    ig.igPushID_Int(app.terms_box);
    if (app.focus_terms) ig.igSetKeyboardFocusHere(0);
    app.focus_terms = false;
    if (empty) ig.igPushStyleColor_U32(ig.ImGuiCol_FrameBg, 0);
    widgets.escKeepsText("##terms");
    if (ig.igInputTextEx("##terms", null, app.terms_text.ptr, @intCast(app.terms_text.len), .{ .x = -1, .y = box_h - steps_h }, ig.ImGuiInputTextFlags_Multiline | ig.ImGuiInputTextFlags_EnterReturnsTrue | ig.ImGuiInputTextFlags_CtrlEnterForNewLine | ig.ImGuiInputTextFlags_WordWrap, null, null)) app.want_terms = true;
    if (empty) ig.igPopStyleColor(1);
    ig.igPopID();
    if (ig.igIsItemEdited()) app.countTerms();
    if (steps_h > 0) {
        ig.igPopStyleVar(1);
        ig.igPopStyleColor(2);
    }
    ig.igEndGroup();
    if (empty) drawRules(app, ig.igGetItemRectMin(), ig.igGetItemRectMax());
    if (steps_h > 0 and !empty) drawRules(app, ig.igGetItemRectMin(), ig.igGetItemRectMax());

    // o modo (mode, acima) | a direita o alvo e os botoes; na janela estreita o texto quebra antes deles
    ig.igAlignTextToFramePadding();
    ig.igPushTextWrapPos(ig.igGetCursorPosX() + mode_w);
    textSlice(mode);
    ig.igPopTextWrapPos();
    ig.igSameLine(0, -1);
    widgets.rightAlign(target_w + (if (one_row) three_w + gap else 0), 0);
    if (segmented(2, &target_l, @intFromBool(app.steps.in_results), if (app.termsButtons().in_results) null else 1)) |i| app.pickTarget(i == 1);
    if (one_row) ig.igSameLine(0, -1) else {
        ig.igSetCursorPosY(ig.igGetCursorPosY() - sp + px(style.tight));
        widgets.rightAlign(three_w, 0);
    }
    // Limpar: os termos, as etapas e o resultado (nada a limpar com um trabalho rodando); cada botao le o estado de agora
    ig.igBeginDisabled(!app.termsButtons().clear);
    if (sizedButton(tr("terms_clear"), bw, false)) {
        app.terms_text[0] = 0;
        app.boxChanged();
        app.clearSteps();
        app.clearTerms();
    }
    ig.igEndDisabled();
    ig.igSameLine(0, -1);
    ig.igBeginDisabled(!app.termsButtons().back);
    if (sizedButton(tr("btn_back"), bw, false)) app.want_step = .back;
    ig.igEndDisabled();
    ig.igSameLine(0, -1);
    ig.igBeginDisabled(!app.termsButtons().search);
    if (sizedButton(tr("terms_search"), bw, true)) app.want_terms = true;
    ig.igEndDisabled();
    const dy0 = widgets.dividerLine("##terms_div0");
    if (dy0 != 0) app.terms_share = dbm.screen.dragShare(h, 0, dy0, px(80));

    // o resultado (achou): a caixa (lista e grade) mais as linhas do resumo e do "mostrando", que ficam dentro dele
    const nf_box_h = h[2];
    const area_h = h[1] + (line_h + sp) + (frame + sp) + app.terms_wrap_h;
    _ = ig.igBeginChild_Str("##terms_result", .{ .x = 0, .y = area_h }, 0, ig.ImGuiWindowFlags_NoScrollbar);
    app.drawTermsResult();
    ig.igEndChild();

    // Preferencias... a esquerda; Exportar... (os 4 formatos do relatorio), Copiar Dados e Salvar (Excel) a direita
    const has_res = app.termsButtons().report;
    if (sizedButton(tr("terms_preferences"), bw, false)) app.want_prefs = .terms;
    if (!two_rows) ig.igSameLine(0, -1);
    ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - (3 * bw + 2 * gap)));
    ig.igBeginDisabled(!has_res);
    if (sizedButton(tr("export_button"), bw, false)) _ = ig.igOpenPopup_Str("##terms_save", 0);
    ig.igSameLine(0, -1);
    if (sizedButton(tr("copy_rows"), bw, false)) app.want_terms_copy = true;
    ig.igSameLine(0, -1);
    if (sizedButton(tr("btn_save"), bw, true)) app.want_export = .terms_xlsx;
    ig.igEndDisabled();
    widgets.pushMenuBox(); // o menu do Tauri, como o Exportar da barra (app.zig)
    widgets.pushPanelBorder();
    const save_open = ig.igBeginPopup("##terms_save", 0);
    widgets.popMenuBox();
    if (save_open) {
        defer ig.igEndPopup();
        ig.igPushStyleColor_U32(ig.ImGuiCol_NavCursor, 0); // sem o anel do foco, como a barra de menus (item 5)
        defer ig.igPopStyleColor(1);
        widgets.pushMenuItems(false, widgets.bar_menu);
        defer ig.igPopStyleVar(2);
        if (termsReportFormats()) |k| app.want_export = k;
    }
    ig.igPopStyleColor(1);
    const dy1 = widgets.dividerLine("##terms_div1");
    if (dy1 != 0) app.terms_share = dbm.screen.dragShare(h, 1, dy1, px(80));

    // "Nao encontrados (2)"; a caixa deles (um termo por linha, na ordem colada) e Copiar embaixo, a direita
    const res: ?*const dbm.terms.Result = if (app.terms_res) |*x| x else null;
    const none: [:0]const u8 = "";
    const nf: [:0]const u8 = if (res) |r| r.not_found else none;
    textT("not_found_title", .{dbm.screen.missingTerms(res)});
    // dono 13/12: so a caixa dos termos e de entrada; vazia, os nao encontrados sem cursor de texto nem clique (como os
    // encontrados); com termos, selecionaveis e copiaveis (as 4). DisabledAlpha 1: o mesmo desenho, sem esmaecer
    ig.igPushStyleVar_Float(ig.ImGuiStyleVar_DisabledAlpha, 1);
    ig.igBeginDisabled(nf.len == 0);
    _ = ig.igInputTextMultiline("##notfound", @constCast(nf.ptr), nf.len + 1, .{ .x = -1, .y = nf_box_h }, ig.ImGuiInputTextFlags_ReadOnly, null, null);
    ig.igEndDisabled();
    ig.igPopStyleVar(1);
    ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - bw));
    ig.igBeginDisabled(!app.termsButtons().copy_missing);
    if (sizedButton(tr("copy"), bw, true)) {
        setClipboard(nf);
        status.copied = .{ .terms = dbm.screen.missingTerms(res) };
    }
    ig.igEndDisabled();
}

// Pedido 102 (dono 16/12): a caixa vazia mostra, no tom da dica (o peso normal da letra), um bloco por modo (o escolhido a
// esquerda) com a moldura da linha tenue: o modo e a regra curta numa linha e embaixo os exemplos (terms.examples) em 3
// colunas alinhadas nos dois blocos (termo | encontra | nao encontra). Vai na janela de tras da caixa, que fica sem fundo:
// a caixa recebe o clique e o cursor fica por cima; o que nao cabe e cortado, como um texto de fundo. `min`-`max`: a caixa
fn drawRules(app: *const App, min: ig.ImVec2, max: ig.ImVec2) void {
    const st = ig.igGetStyle();
    const dl = ig.igGetWindowDrawList();
    ig.ImDrawList_AddRectFilled(dl, min, max, ig.igGetColorU32_Col(ig.ImGuiCol_FrameBg, 1), st.*.FrameRounding, 0);
    // a borda da caixa de novo, por cima do fundo (dono 17/12: as 3 caixas da aba com a mesma borda; o fundo, desenhado
    // depois do InputText, cobria a dele e a caixa vazia ficava sem borda)
    ig.ImDrawList_AddRect(dl, min, max, ig.igGetColorU32_Col(ig.ImGuiCol_Border, 1), st.*.FrameRounding, st.*.FrameBorderSize, 0);
    if (app.terms_text[0] != 0) return; // o texto chegou neste quadro: so o fundo e a borda
    // embaixo das etapas as regras so entram com altura para elas (1.5.11)
    const steps_h = dbm.screen.stepsHeight(app.steps.shown().len, max.y - min.y, px(style.step_line));
    if (!dbm.screen.rulesFit(max.y - min.y, steps_h, st.*.FramePadding.y, px(style.rules_room))) return;
    const examples = dbm.terms.examples;
    var bufs: [examples.len][3][160]u8 = undefined;
    var cells: [examples.len][3][]const u8 = undefined;
    for (examples, &cells, &bufs) |e, *row, *b|
        row.* = .{ e.term, i18n.fmt(&b[0], "terms_finds", .{e.finds}), i18n.fmt(&b[1], "terms_misses", .{dbm.screen.missText(&b[2], e)}) };
    // dono 16/12 ~14h58: o espacamento padrao, nunca menor para caber: o respiro das caixas de texto (FramePadding) dentro
    // de cada moldura e da borda da caixa ate elas, `rule_column` entre as 3 colunas, 8 px (ItemSpacing.x) entre as molduras
    const pad = st.*.FramePadding;
    const gap = px(style.rule_column);
    const between = st.*.ItemSpacing.x;
    const line = ig.igGetTextLineHeight();
    const muted = ig.igGetColorU32_Vec4(style.hint); // dono 17/12: bem mais apagada (era TextDisabled)
    ig.ImDrawList_PushClipRect(dl, min, max, true);
    defer ig.ImDrawList_PopClipRect(dl);
    // as 3 colunas de cada bloco e a largura que ele pede inteiro (a regra ou as colunas com os vaos, mais o respiro)
    var col_w: [2][3]f32 = @splat(@splat(0));
    for (examples, cells) |e, row| for (row, &col_w[@backingInt(e.match)]) |cell, *w| {
        w.* = @max(w.*, rawWidth(cell));
    };
    const order = dbm.screen.ruleOrder(app.terms_match);
    var need: f32 = 0;
    for (order) |m| {
        const c = col_w[@backingInt(m)];
        need = @max(need, @max(rawWidth(ruleText(m)), c[0] + c[1] + c[2] + 2 * gap) + 2 * pad.x);
    }
    // dono 16/12 14h10: os dois blocos lado a lado, da mesma largura (o escolhido a esquerda), quando os dois cabem
    // inteiros; senao so o escolhido, na largura da caixa, sempre com a moldura inteira (o texto e cortado antes do
    // respiro da direita na janela ainda mais estreita)
    const room = max.x - min.x - 2 * pad.x;
    const shown: usize = if (need <= (room - between) / 2) 2 else 1;
    const width = if (shown == 2) (room - between) / 2 else room;
    var x = min.x + pad.x;
    const y = min.y + steps_h + pad.y;
    for (order[0..shown]) |m| {
        ig.ImDrawList_PushClipRect(dl, .{ .x = x, .y = y }, .{ .x = x + width - pad.x, .y = max.y }, true);
        const rule = ruleText(m);
        ig.ImDrawList_AddText_Vec2(dl, .{ .x = x + pad.x, .y = y + pad.y }, muted, rule.ptr, rule.ptr + rule.len);
        var ty = y + pad.y + line;
        var drawn: usize = 0;
        for (examples, cells) |e, row| if (e.match == m) {
            // dono 17/12 ("mais exemplos, se couber"): depois dos hint_rows_min, o exemplo so entra inteiro na caixa (o
            // respiro da caixa e o da moldura embaixo); a 720 px o terceiro saia cortado nas outras 3
            if (drawn >= hint_rows_min and ty + line > max.y - 2 * pad.y) break;
            drawn += 1;
            var tx = x + pad.x;
            for (row, col_w[@backingInt(m)]) |cell, w| {
                ig.ImDrawList_AddText_Vec2(dl, .{ .x = tx, .y = ty }, muted, cell.ptr, cell.ptr + cell.len);
                tx += w + gap;
            }
            ty += line;
        };
        ig.ImDrawList_PopClipRect(dl); // dono 17/12: sem moldura em cada modo
        x += width + between;
    }
}

fn ruleText(m: dbm.settings.TermMatch) [:0]const u8 {
    return if (m == .contains) tr("terms_rule_contains") else tr("terms_rule_whole");
}

// As etapas ja pesquisadas no alto da caixa dos termos, uma por linha (dbm.screen.stepLine), por dentro da borda dela, com uma
// linha tenue embaixo; o que nao cabe rola com a roda. O clique na linha poe a etapa na caixa para editar e no x a tira; o
// cursor fica onde o texto comeca
fn drawSteps(app: *App, h: f32) void {
    const at = ig.igGetCursorScreenPos();
    const line = px(style.step_line);
    ig.igSetCursorScreenPos(.{ .x = at.x + 1, .y = at.y + 1 });
    if (ig.igBeginChild_Str("##terms_steps", .{ .x = ig.igGetContentRegionAvail().x - 1, .y = h - 1 }, 0, ig.ImGuiWindowFlags_NoScrollbar)) {
        const min = ig.igGetWindowPos();
        const max: ig.ImVec2 = .{ .x = min.x + ig.igGetWindowWidth(), .y = min.y + ig.igGetWindowHeight() };
        // o fundo aqui e nao no ChildBg: o ImGui desenha esse na janela de tras, por baixo do fundo da caixa (drawRules)
        ig.ImDrawList_AddRectFilled(ig.igGetWindowDrawList(), min, max, ig.igGetColorU32_Col(ig.ImGuiCol_TableRowBgAlt, 1), 0, 0);
        const steps = app.steps.shown();
        for (steps, 0..) |*step, i| {
            ig.igPushID_Int(@intCast(i));
            if (stepRow(i, step, .{ .x = at.x + 1, .y = at.y + 1 + @as(f32, @floatFromInt(i)) * line - ig.igGetScrollY() }, line)) |ask| if (!app.slot.busyWith(.terms)) {
                app.want_step = ask;
            };
            ig.igPopID();
        }
        ig.ImDrawList_AddRectFilled(ig.igGetWindowDrawList(), .{ .x = min.x, .y = max.y - 1 }, max, ig.igGetColorU32_Col(ig.ImGuiCol_TableBorderStrong, 1), 0, 0);
    }
    ig.igEndChild();
    ig.igSetCursorScreenPos(.{ .x = at.x, .y = at.y + h });
}

fn stepRow(i: usize, step: *const dbm.terms.Step, at: ig.ImVec2, h: f32) ?@import("app.zig").StepAsk {
    const pad = ig.igGetStyle().*.FramePadding.x;
    const w = ig.igGetWindowWidth();
    const side = px(style.step_x);
    const x: ig.ImVec2 = .{ .x = at.x + w - pad - side, .y = at.y + (h - side) / 2 };
    var tip: [4096]u8 = undefined;
    var ask: ?@import("app.zig").StepAsk = null;
    ig.igSetCursorScreenPos(at);
    ig.igSetNextItemAllowOverlap();
    if (ig.igInvisibleButton("##step", .{ .x = w, .y = h }, ig.ImGuiButtonFlags_EnableNav)) ask = .{ .edit = i };
    const on_line = ig.igIsItemHovered(0);
    if (ig.igIsItemHovered(ig.ImGuiHoveredFlags_ForTooltip)) tooltip(dbm.screen.stepTip(&tip, i, step));
    ig.igSetCursorScreenPos(x);
    if (ig.igInvisibleButton("##drop", .{ .x = side, .y = side }, ig.ImGuiButtonFlags_EnableNav)) ask = .{ .remove = i };
    const on_x = ig.igIsItemHovered(0);
    if (ig.igIsItemHovered(ig.ImGuiHoveredFlags_ForTooltip)) tooltip(i18n.fmt(&tip, "terms_step_remove", .{i + 1}));
    const over = on_line or on_x;
    if (over) ig.igSetMouseCursor(ig.ImGuiMouseCursor_Hand);

    const dl = ig.igGetWindowDrawList();
    const muted = ig.igGetColorU32_Col(ig.ImGuiCol_TextDisabled, 1);
    const text = ig.igGetColorU32_Col(ig.ImGuiCol_Text, 1);
    if (over) ig.ImDrawList_AddRectFilled(dl, at, .{ .x = at.x + w, .y = at.y + h }, ig.igGetColorU32_Col(ig.ImGuiCol_HeaderHovered, 1), 0, 0);
    if (i > 0) ig.ImDrawList_AddRectFilled(dl, at, .{ .x = at.x + w, .y = at.y + 1 }, ig.igGetColorU32_Col(ig.ImGuiCol_TableBorderStrong, 1), 0, 0);
    var sb: [2048]u8 = undefined;
    var fb: [2048]u8 = undefined;
    const label = fitLine(&fb, dbm.screen.stepLine(&sb, i, step), x.x - at.x - pad - px(style.step_x_gap));
    ig.ImDrawList_AddText_Vec2(dl, .{ .x = at.x + pad, .y = at.y + (h - ig.igGetFontSize()) / 2 }, if (on_line and !on_x) text else muted, label.ptr, label.ptr + label.len);
    if (over) {
        const end: ig.ImVec2 = .{ .x = x.x + side, .y = x.y + side };
        const round = px(style.step_x_round);
        ig.ImDrawList_AddRectFilled(dl, x, end, ig.igGetColorU32_Col(ig.ImGuiCol_FrameBg, 1), round, 0);
        ig.ImDrawList_AddRect(dl, x, end, if (on_x) ig.igGetColorU32_Col(ig.ImGuiCol_Border, 1) else ig.igGetColorU32_Vec4(style.panel), round, 1, 0);
    }
    const c: ig.ImVec2 = .{ .x = x.x + side / 2, .y = x.y + side / 2 };
    const ink = px(style.step_x_ink);
    const pen = px(style.step_x_pen);
    ig.ImDrawList_AddLine(dl, .{ .x = c.x - ink, .y = c.y - ink }, .{ .x = c.x + ink, .y = c.y + ink }, if (over) text else muted, pen, 0);
    ig.ImDrawList_AddLine(dl, .{ .x = c.x + ink, .y = c.y - ink }, .{ .x = c.x - ink, .y = c.y + ink }, if (over) text else muted, pen, 0);
    return ask;
}

// O resultado da Pesquisa Avançada: o resumo, as tabelas e a grade e, embaixo, "tabela: mostrando X de Y linhas"
pub fn drawTermsResult(app: *App) void {
    const res: *const dbm.terms.Result = if (app.terms_res) |*x| x else return emptyResult(app);
    var sb: [2200]u8 = undefined;
    ig.igPushTextWrapPos(0); // janela estreita: quebra a linha, nada cortado
    textSlice(summaryText(app, &sb, res));
    ig.igPopTextWrapPos();
    app.terms_wrap_h = ig.igGetItemRectMax().y - ig.igGetItemRectMin().y - ig.igGetTextLineHeight(); // drawFound soma o da contagem
    if (res.tables.len == 0) return emptyFrames(app); // nenhuma tabela achada: as molduras vazias ficam, como nas outras 3
    drawFound(app, res);
}

// "Encontrados (8 de 8 termos): 16 linhas em 2 tabelas" e, com Tabela atual, "(so em X)" (item 17)
pub fn summaryText(app: *const App, buf: []u8, res: *const dbm.terms.Result) []const u8 {
    var sb: [3][96]u8 = undefined;
    var part: [1100]u8 = undefined;
    var summary: std.Io.Writer = .fixed(buf);
    summary.writeAll(i18n.fmt(&part, "terms_summary", .{
        i18n.fmtCount(&sb[0], "terms_found", res.terms.len, .{ res.found, res.terms.len }),
        i18n.fmtCount(&sb[1], "terms_rows", res.rows, .{res.rows}),
        i18n.fmtCount(&sb[2], "terms_tables", res.tables.len, .{res.tables.len}),
    })) catch {};
    if (res.only) |ti| if (ti < app.db.table_names.len) summary.writeAll(i18n.fmt(&part, "terms_only_in", .{app.db.table_names[ti]})) catch {};
    // pedido 98 b (dono 16/12): o fim diz o modo da pesquisa que deu o resultado, nao o marcado agora; com etapas, o de cada
    // uma (1.5.11: "Exato → Contem")
    var modes: [1000]u8 = undefined;
    summary.writeAll(i18n.fmt(&part, "terms_in_mode", .{dbm.screen.matchNames(&modes, res.steps)})) catch {};
    return summary.buffered();
}

// As tabelas achadas, a grade da escolhida e a linha da contagem
fn drawFound(app: *App, res: *const dbm.terms.Result) void {
    const st = ig.igGetStyle();
    const hit = if (app.terms_hit < res.tables.len) res.tables[app.terms_hit] else res.tables[0];
    const name = app.db.table_names[hit.table];
    // com marcadas nesta tabela, a direita da contagem a caixa "So as marcadas" e o botao Desmarcar todas; a contagem quebra
    // antes deles
    const marked = app.term_marks.of(hit.table).len > 0;
    const only_l = tr("only_marked");
    const unmark_l = tr("terms_unmark");
    const marks_w = widgets.checkWidth(only_l) + st.*.ItemSpacing.x + widgets.buttonWidth(unmark_l);
    var clb: [780]u8 = undefined;
    const line = countLine(app, &clb, hit, name);
    const line_w = ig.igGetContentRegionAvail().x - (if (marked) marks_w + 2 * st.*.ItemSpacing.x else 0);
    const frame = ig.igGetFrameHeight();
    const text_h = @max(frame, ig.igCalcTextSize(line.ptr, line.ptr + line.len, false, line_w).y + st.*.FramePadding.y);
    app.terms_wrap_h += text_h - frame;
    const mid_h = @max(px(80), ig.igGetContentRegionAvail().y - text_h - st.*.ItemSpacing.y); // o minimo da caixa (drawTerms)
    fitTerms(app, mid_h);
    // lista "tabela (n)" com 220 px antes e depois de pesquisar, como as outras 3 (1.5.3; era o nome mais longo, 160 px a 35%)
    var nb: [600]u8 = undefined;
    const area = foundFrame(mid_h);
    ig.igSetCursorScreenPos(area.list);
    const tables = ig.igBeginChild_Str("##terms_tables", area.list_size, 0, 0);
    if (tables and ig.igBeginTable("##terms_rows", 1, list_rows, .{ .x = 0, .y = 0 }, 0)) {
        defer ig.igEndTable();
        for (res.tables, 0..) |found, i| {
            ig.igTableNextRow(0, 0);
            _ = ig.igTableNextColumn();
            ig.igPushID_Int(@intCast(i));
            if (selectable("##h", app.terms_hit == i, 0) and i != app.termsHitWanted()) {
                app.want_terms_page = i;
                if (i != app.terms_hit) app.terms_left = true; // revisao 16/12: A, B e A antes de B chegar (ou B falhou)
            }
            const hovered = ig.igIsItemHovered(0);
            ig.igPopID();
            ig.igSameLine(0, st.*.FramePadding.x); // o respiro das outras caixas da aba: o nome colava na borda da moldura
            const label = std.fmt.bufPrint(&nb, "{s} ({d})", .{ app.db.table_names[found.table], found.rows }) catch app.db.table_names[found.table];
            if (hovered and rawWidth(label) > ig.igGetContentRegionAvail().x) tooltip(label); // nome mais largo que a lista: na dica
            selectedText(app.terms_hit == i, label);
        }
    }
    ig.igEndChild();
    ig.igSetCursorScreenPos(area.grid);
    if (ig.igBeginChild_Str("##terms_grid", area.grid_size, 0, 0)) {
        if (app.terms_grid) |*g| _ = drawGrid("##termsgrid", g, null, &app.terms_sel, null, .terms, &app.prefs, name, 0, .{ .marks = &app.term_marks, .table = hit.table }, 1);
    }
    ig.igEndChild();
    endFound(area);
    // pedidos da grade (caixas de marcar) e do menu dela
    const sel = &app.terms_sel;
    if (sel.want_copy_hits) app.want_terms_copy = true;
    if (sel.want_export) |k| app.want_export = k;
    if (sel.want_mark) |r| app.want_term_mark = r;
    if (sel.want_unmark_all) app.want_term_unmark = true;
    sel.want_copy_hits = false;
    sel.want_export = null;
    sel.want_mark = null;
    sel.want_unmark_all = false;
    ig.igAlignTextToFramePadding();
    ig.igPushTextWrapPos(ig.igGetCursorPosX() + line_w);
    textSlice(line);
    ig.igPopTextWrapPos();
    if (!marked) return;
    ig.igSameLine(0, -1);
    widgets.rightAlign(marks_w, 0);
    var only = app.terms_only_marked;
    if (widgets.checkItem(only_l, &only, ig.igGetFrameHeight())) {
        app.terms_only_marked = only;
        app.want_terms_page = app.termsHitWanted();
    }
    ig.igSameLine(0, -1);
    if (widgets.sizedButton(unmark_l, widgets.buttonWidth(unmark_l), false)) app.want_term_unmark = true;
}

// "<tabela>: mostrando X de Y linhas" (as linhas achadas; copiar e exportar usam todas) e, com marcadas, ", N marcadas"
fn countLine(app: *const App, buf: []u8, hit: dbm.terms.Table, name: []const u8) []const u8 {
    const marked = app.term_marks.of(hit.table).len;
    const shown: u64 = if (app.terms_grid) |g| g.rows.len else 0;
    const listed = dbm.screen.termRows(hit.rows, shown, marked, app.terms_shown_only);
    // 1.5.3, como as outras 3: a tabela escolhida que carrega ha mais de 1 s fica no lugar da contagem
    var rlb: [700]u8 = undefined;
    const loading = app.loadingTable(true) != null;
    const rows = if (app.loadingTable(true)) |table| i18n.fmt(&rlb, "busy_loading", .{table}) else i18n.fmtCount(&rlb, "rows_showing", listed, .{ name, shown, listed });
    var mb: [64]u8 = undefined;
    const marks = if (marked > 0 and !loading) i18n.fmtCount(&mb, "marked_count", marked, .{marked}) else "";
    return std.fmt.bufPrint(buf, "{s}{s}", .{ rows, marks }) catch marks;
}

// Ajustar a janela (1.5.4): as linhas que cabem na grade da tabela achada (ou na moldura vazia), `h` px de altura com a
// grade dentro (o drawGrid deixa embaixo o ItemSpacing.y). Dono 17/12: a moldura dos encontrados tira 1 px em cima e 1
// embaixo e a grade dentro dela nao tem a borda de baixo que o fitRows desconta: 1 px a menos
fn fitTerms(app: *App, h: f32) void {
    app.fitSeen(&app.fit_terms, grid.fitRows(h - found_line - ig.igGetStyle().*.ItemSpacing.y), ig.igGetTime());
}

// Antes de pesquisar: a lista e a grade vazias, desenhadas como a pesquisa e os nao encontrados (e o Python), no lugar
// delas com um resultado (abaixo da linha do resumo, acima da do "mostrando")
fn emptyResult(app: *App) void {
    app.terms_wrap_h = 0;
    textT("terms_found_title", .{@as(usize, 0)}); // dono 17/12: "Encontrados (0)", como "Nao encontrados (0)"
    emptyFrames(app);
}

// A lista e a grade vazias na moldura: antes de pesquisar e numa pesquisa que nao achou tabela (PR 34)
fn emptyFrames(app: *App) void {
    const st = ig.igGetStyle();
    const h = @max(ig.igGetFrameHeight() * 3, ig.igGetContentRegionAvail().y - (ig.igGetFrameHeight() + st.*.ItemSpacing.y));
    fitTerms(app, h);
    endFound(foundFrame(h));
}

// Onde ficam a lista e a grade dentro da moldura dos encontrados (foundFrame) e o lugar inteiro dela (endFound)
const FoundArea = struct { at: ig.ImVec2, size: ig.ImVec2, list: ig.ImVec2, list_size: ig.ImVec2, grid: ig.ImVec2, grid_size: ig.ImVec2 };

// Dono 17/12: a lista e a grade numa moldura so, a borda das caixas de texto (ImGuiCol_Border, cantos do FrameRounding),
// como a caixa dos termos e a dos nao encontrados; entre elas a linha tenue das grades (TableBorderStrong) e nenhuma
// moldura propria (a grade .terms sai sem a de fora: grid.zig). A lista tem 220 px com a linha, como as outras 3
fn foundFrame(h: f32) FoundArea {
    const st = ig.igGetStyle();
    const dl = ig.igGetWindowDrawList();
    const at = ig.igGetCursorScreenPos();
    const w = ig.igGetContentRegionAvail().x;
    const line_x = at.x + px(found_list_w); // a borda da moldura, a lista e a linha: a lista com a linha mede 220
    ig.ImDrawList_AddRectFilled(dl, at, .{ .x = at.x + w, .y = at.y + h }, ig.igGetColorU32_Col(ig.ImGuiCol_TableRowBg, 1), st.*.FrameRounding, 0);
    ig.ImDrawList_AddRect(dl, at, .{ .x = at.x + w, .y = at.y + h }, ig.igGetColorU32_Col(ig.ImGuiCol_Border, 1), st.*.FrameRounding, found_line, 0);
    ig.ImDrawList_AddRectFilled(dl, .{ .x = line_x, .y = at.y + found_line }, .{ .x = line_x + found_line, .y = at.y + h - found_line }, ig.igGetColorU32_Col(ig.ImGuiCol_TableBorderStrong, 1), 0, 0);
    const inner_h = h - 2 * found_line;
    return .{
        .at = at,
        .size = .{ .x = w, .y = h },
        .list = .{ .x = at.x + found_line, .y = at.y + found_line },
        .list_size = .{ .x = line_x - at.x - found_line, .y = inner_h },
        .grid = .{ .x = line_x + found_line, .y = at.y + found_line },
        .grid_size = .{ .x = at.x + w - found_line - (line_x + found_line), .y = inner_h },
    };
}

// O cursor depois da moldura, como se ela fosse um item so (a lista e a grade foram postas dentro dela)
fn endFound(area: FoundArea) void {
    ig.igSetCursorScreenPos(area.at);
    ig.igDummy(area.size);
}
