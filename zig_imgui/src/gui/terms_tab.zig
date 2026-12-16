// Aba Pesquisa Avancada (secao 22, mockup v8): a caixa dos termos, Limpar e Pesquisar, o resultado (resumo, tabelas e
// grade), Preferencias... | Exportar... Copiar Dados Salvar e os nao encontrados

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const i18n = dbm.i18n;
const tr = i18n.tr;
const App = @import("app.zig").App;
const widgets = @import("widgets.zig");
const grid = @import("grid.zig");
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
const setClipboard = widgets.setClipboard;
const drawGrid = grid.drawGrid;

// Aba Pesquisa Avançada (secao 22, mockup v8 aprovado pelo dono), de cima para baixo: o rotulo e a caixa dos termos
// (Enter pesquisa, Ctrl+Enter quebra a linha); "N linhas de entrada" | Limpar Pesquisar; linha tenue; o resultado
// (resumo, tabelas e grade, a contagem); Preferencias... | Exportar... Copiar Dados Salvar; linha tenue; os nao
// encontrados com Copiar embaixo a direita. Botoes da mesma largura; em destaque so Pesquisar, Salvar e esse Copiar.
// A aba rola quando nao cabe (o resultado tem no minimo 80 px); nada rola sozinho
pub fn drawTerms(app: *App) void {
    const st = ig.igGetStyle();
    const gap = st.*.ItemSpacing.x;
    const bw = sameWidth();
    _ = ig.igBeginChild_Str("##terms_page", .{ .x = 0, .y = 0 }, 0, 0);
    defer ig.igEndChild();
    // mockup v8: o rotulo 15 px abaixo da barra das abas (a linha de 1 px + 14), com 20 px; a caixa 6 px abaixo
    ig.igDummy(.{ .x = 0, .y = px(3) }); // + o espacamento depois das abas e o deste item: 15 px
    ig.igPushTextWrapPos(0); // 1.5.0: o rotulo longo cabe em 1 linha a 1280; na janela estreita quebra
    textSlice(tr("terms_label"));
    ig.igPopTextWrapPos();
    ig.igSetCursorPosY(ig.igGetCursorPosY() + px(20) - ig.igGetTextLineHeight());
    // dono 13/12: pesquisa, achou e nao achou dividem a altura livre da aba pelos pesos das divisorias (partes iguais no
    // comeco), 80 px no minimo cada; o resto sao as linhas fixas e os 8 espacos entre os 9 itens daqui para baixo
    const frame = ig.igGetFrameHeight();
    const sp = st.*.ItemSpacing.y;
    const line_h = ig.igGetTextLineHeight();
    const two_rows = ig.igGetContentRegionAvail().x < 4 * bw + 3 * gap; // janela estreita: as acoes em 2 linhas
    const rows: f32 = if (two_rows) 2 else 1;
    // "N linhas de entrada · Valor inteiro · Todas as tabelas" (1.5.0: o modo em uso): na janela estreita quebra e a
    // linha cresce (cubic 4906793654: contada como 1, a aba rolava)
    var lb: [64]u8 = undefined;
    var mb: [200]u8 = undefined;
    const mode = i18n.fmt(&mb, "terms_mode", .{
        i18n.fmtCount(&lb, "terms_lines", app.terms_lines, .{app.terms_lines}),
        if (app.terms_match == .contains) tr("match_contains") else tr("match_whole"),
        if (app.terms_scope == .table) tr("scope_table") else tr("scope_all"),
    });
    const mode_w = @max(px(120), ig.igGetContentRegionAvail().x - (2 * bw + 2 * gap));
    const mode_h = @max(frame, ig.igCalcTextSize(mode.ptr, mode.ptr + mode.len, false, mode_w).y + st.*.FramePadding.y);
    const fixed = frame + 2 * (2 * faint_pad + 1) + (line_h + sp + frame + sp) + (frame * rows + sp * (rows - 1)) + line_h + frame + 8 * sp + (mode_h - frame);
    const h = dbm.screen.shareHeights(ig.igGetContentRegionAvail().y - fixed, app.terms_share, px(80));
    const box_h = h[0];
    // dono 26/11: Enter pesquisa; Ctrl+Enter quebra a linha (colar uma coluna do Excel ja traz as linhas)
    // WordWrap (1.5.0): a linha longa quebra na tela, como nas outras 3 (o texto de fundo nao e cortado na janela estreita)
    if (ig.igInputTextEx("##terms", tr("terms_hint"), app.terms_text.ptr, @intCast(app.terms_text.len), .{ .x = -1, .y = box_h }, ig.ImGuiInputTextFlags_Multiline | ig.ImGuiInputTextFlags_EnterReturnsTrue | ig.ImGuiInputTextFlags_CtrlEnterForNewLine | ig.ImGuiInputTextFlags_WordWrap, null, null)) app.want_terms = true;
    if (ig.igIsItemEdited()) app.countTerms();

    // o modo (mode, acima) | a direita Limpar e Pesquisar; na janela estreita o texto quebra antes dos botoes
    ig.igAlignTextToFramePadding();
    ig.igPushTextWrapPos(ig.igGetCursorPosX() + mode_w);
    textSlice(mode);
    ig.igPopTextWrapPos();
    ig.igSameLine(0, -1);
    ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - (2 * bw + gap)));
    // Limpar: os termos e o resultado (nada a limpar com um trabalho rodando); cada botao le o estado de agora
    ig.igBeginDisabled(!app.termsButtons().clear);
    if (sizedButton(tr("terms_clear"), bw, false)) {
        app.terms_text[0] = 0;
        app.countTerms();
        app.clearTerms();
    }
    ig.igEndDisabled();
    ig.igSameLine(0, -1);
    ig.igBeginDisabled(!app.termsButtons().search);
    if (sizedButton(tr("terms_search"), bw, true)) app.want_terms = true;
    ig.igEndDisabled();
    const dy0 = widgets.dividerLine("##terms_div0");
    if (dy0 != 0) app.terms_share = dbm.screen.dragShare(h, 0, dy0, px(80));

    // o resultado (achou): a caixa (lista e grade) mais as linhas do resumo e do "mostrando", que ficam dentro dele
    const nf_box_h = h[2];
    const area_h = h[1] + (line_h + sp) + (frame + sp);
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
    widgets.pushMenuBox(); // o menu do Tauri, como o Exportar da barra (app.zig; cubic 4906793669)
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
    if (sizedButton(tr("copy"), bw, true)) setClipboard(nf);
    ig.igEndDisabled();
}

// O resultado da Pesquisa Avançada: o resumo, as tabelas e a grade e, embaixo, "tabela: mostrando X de Y linhas"
pub fn drawTermsResult(app: *App) void {
    const st = ig.igGetStyle();
    const res: *const dbm.terms.Result = if (app.terms_res) |*x| x else return emptyResult(app);
    // "8 de 8 termos encontrados: 16 linhas em 2 tabelas" e, com Tabela atual, "(so em X)" (item 17)
    var sb: [3][96]u8 = undefined;
    var summary: [400]u8 = undefined;
    textSlice(i18n.fmt(&summary, "terms_summary", .{
        i18n.fmtCount(&sb[0], "terms_found", res.terms.len, .{ res.found, res.terms.len }),
        i18n.fmtCount(&sb[1], "terms_rows", res.rows, .{res.rows}),
        i18n.fmtCount(&sb[2], "terms_tables", res.tables.len, .{res.tables.len}),
    }));
    if (res.only) |ti| if (ti < app.db.table_names.len) {
        ig.igSameLine(0, 0);
        var ob: [600]u8 = undefined;
        textSlice(i18n.fmt(&ob, "terms_only_in", .{app.db.table_names[ti]}));
    };
    if (res.tables.len == 0) return emptyFrames(app); // nenhuma tabela achada: as molduras vazias ficam, como nas outras 3
    const count_h = ig.igGetFrameHeight() + st.*.ItemSpacing.y;
    const mid_h = @max(ig.igGetFrameHeight() * 3, ig.igGetContentRegionAvail().y - count_h);
    fitTerms(app, mid_h);
    // lista "tabela (n)" com 220 px antes e depois de pesquisar, como as outras 3 (1.5.3; era o nome mais longo, 160 px a 35%)
    var nb: [600]u8 = undefined;
    const list_w = px(220);
    widgets.pushPanelBorder();
    const tables = ig.igBeginChild_Str("##terms_tables", .{ .x = list_w, .y = mid_h }, ig.ImGuiChildFlags_Borders, 0);
    ig.igPopStyleColor(1);
    if (tables and ig.igBeginTable("##terms_rows", 1, list_rows, .{ .x = 0, .y = 0 }, 0)) {
        defer ig.igEndTable();
        for (res.tables, 0..) |hit, i| {
            ig.igTableNextRow(0, 0);
            _ = ig.igTableNextColumn();
            ig.igPushID_Int(@intCast(i));
            if (selectable("##h", app.terms_hit == i, 0) and i != app.termsHitWanted()) {
                app.want_terms_page = i;
                if (i != app.terms_hit) app.terms_left = true; // revisao 16/12: A, B e A antes de B chegar (ou B falhou)
            }
            const hovered = ig.igIsItemHovered(0);
            ig.igPopID();
            ig.igSameLine(0, 0);
            const label = std.fmt.bufPrint(&nb, "{s} ({d})", .{ app.db.table_names[hit.table], hit.rows }) catch app.db.table_names[hit.table];
            if (hovered and rawWidth(label) > ig.igGetContentRegionAvail().x) tooltip(label); // nome mais largo que a lista: na dica
            selectedText(app.terms_hit == i, label);
        }
    }
    ig.igEndChild();
    ig.igSameLine(0, px(8)); // 8 px da lista a grade, como sem resultado e nas outras 3
    const hit = if (app.terms_hit < res.tables.len) res.tables[app.terms_hit] else res.tables[0];
    const name = app.db.table_names[hit.table];
    if (ig.igBeginChild_Str("##terms_grid", .{ .x = 0, .y = mid_h }, 0, 0)) {
        if (app.terms_grid) |*g| _ = drawGrid("##termsgrid", g, null, &app.terms_sel, null, .terms, &app.prefs, name, 0, null, 1);
    }
    ig.igEndChild();
    // pedidos do menu da grade
    if (app.terms_sel.want_copy_hits) app.want_terms_copy = true;
    if (app.terms_sel.want_export) |k| app.want_export = k;
    app.terms_sel.want_copy_hits = false;
    app.terms_sel.want_export = null;
    // "<tabela>: mostrando X de Y linhas" (as linhas achadas; copiar e exportar usam todas)
    const shown: u64 = if (app.terms_grid) |g| g.rows.len else 0;
    var rlb: [700]u8 = undefined;
    var fb: [760]u8 = undefined;
    // 1.5.3, como as outras 3: a tabela escolhida que carrega ha mais de 1 s fica no lugar da contagem
    const line = if (app.loadingTable(true)) |table| i18n.fmt(&rlb, "busy_loading", .{table}) else i18n.fmtCount(&rlb, "rows_showing", hit.rows, .{ name, shown, hit.rows });
    ig.igAlignTextToFramePadding();
    const fitted = fitLine(&fb, line, ig.igGetContentRegionAvail().x);
    textSlice(fitted);
    if (fitted.len != line.len and ig.igIsItemHovered(0)) tooltip(line);
}

// Ajustar a janela (1.5.4): as linhas que cabem na grade da tabela achada (ou na moldura vazia), `h` px de altura com a
// grade dentro (o drawGrid deixa embaixo o ItemSpacing.y)
fn fitTerms(app: *App, h: f32) void {
    app.fitSeen(&app.fit_terms, grid.fitRows(h - ig.igGetStyle().*.ItemSpacing.y), ig.igGetTime());
}

// Antes de pesquisar: a lista e a grade vazias, desenhadas como a pesquisa e os nao encontrados (e o Python), no lugar
// delas com um resultado (abaixo da linha do resumo, acima da do "mostrando")
fn emptyResult(app: *App) void {
    ig.igDummy(.{ .x = 0, .y = ig.igGetTextLineHeight() }); // o lugar da linha do resumo
    emptyFrames(app);
}

// A lista e a grade vazias com a moldura: antes de pesquisar e numa pesquisa que nao achou tabela (Copilot 4910034584)
fn emptyFrames(app: *App) void {
    const st = ig.igGetStyle();
    const h = @max(ig.igGetFrameHeight() * 3, ig.igGetContentRegionAvail().y - (ig.igGetFrameHeight() + st.*.ItemSpacing.y));
    fitTerms(app, h);
    widgets.emptyFrame("##terms_tables", .{ .x = px(220), .y = h }); // 220 px e 8 ate a grade, as 4
    ig.igSameLine(0, px(8));
    widgets.emptyFrame("##terms_grid", .{ .x = 0, .y = h });
}
