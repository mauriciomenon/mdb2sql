// Acesso a campos de structs do ImGui que o translate-c do Zig nao consegue traduzir
// (ImGuiIO e ImGuiListClipper apontam para ImGuiContext, que vira opaco por ter bitfields).
#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"

// Menu (widgets.menuEntry desenha o texto por cima do item): a ponta direita do conteudo da janela `w` do menu, que
// da a largura da caixa. O item do ImGui soma as colunas dele (o maior texto, o maior atalho e a marca, com os vaos);
// menuEntry volta a ponta de antes e poe a da linha dele, como a caixa do Tauri (a maior linha)
ImGuiWindow *shim_current_window(void) { return igGetCurrentWindow(); }
float shim_window_max_x(const ImGuiWindow *w) { return w->DC.CursorMaxPos.x; }
void shim_set_window_max_x(ImGuiWindow *w, float x) { w->DC.CursorMaxPos.x = x; }
// A largura de um filho com ImGuiChildFlags_ResizeX: o BeginChild so aplica o tamanho na primeira vez (depois vale o
// arraste); a lista de tabelas volta para dentro dos limites dela quando a janela muda (regra das 4, 1.5.3)
void shim_set_window_width(ImGuiWindow *w, float x) { w->Size.x = x; w->SizeFull.x = x; }
// A margem dos lados das celulas da tabela em desenho (a do estilo no BeginTable: dono 10/12, 5 px nas grades)
float shim_table_cell_padding_x(void) {
    const ImGuiTable *table = igGetCurrentTable();
    return table ? table->CellPaddingX : igGetStyle()->CellPadding.x;
}

// O anel do foco do teclado num dialogo (widgets.endDialog, dono 10/12): o retangulo do item com o foco e o recorte da
// janela dele, se o anel esta visivel e o item esta na janela atual ou num filho dela (NavRectRel e relativo a ela)
bool shim_nav_rect(ImVec2 *min, ImVec2 *max, ImVec2 *clip_min, ImVec2 *clip_max) {
    ImGuiContext *g = igGetCurrentContext();
    ImGuiWindow *nw = g->NavWindow;
    if (!g->NavCursorVisible || !g->NavId || !nw || nw->RootWindow != igGetCurrentWindow()) return false;
    ImRect r = igWindowRectRelToAbs(nw, nw->NavRectRel[g->NavLayer]);
    *min = r.Min, *max = r.Max, *clip_min = nw->ClipRect.Min, *clip_max = nw->ClipRect.Max;
    return true;
}

void shim_io_setup(void) {
    ImGuiIO *io = igGetIO_Nil();
    io->IniFilename = NULL; // nao grava imgui.ini no diretorio atual
    io->ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
}

#ifdef MDB2SQL_CAPTURE // so no exe de captura (zig build -Dcapture=true)
// --capture: sem mouse nenhum (nem o real) e tela do tamanho do quadro que vai para o PNG
void shim_capture_setup(void) {
    igGetIO_Nil()->ConfigFlags |= ImGuiConfigFlags_NoMouse;
}

void shim_capture_frame(float w, float h) {
    ImGuiIO *io = igGetIO_Nil();
    io->DisplaySize.x = w;
    io->DisplaySize.y = h;
    io->DisplayFramebufferScale.x = 1;
    io->DisplayFramebufferScale.y = 1;
}

// --capture: tecla simulada (o teste do Esc na pergunta de saida)
void shim_key(int key, bool down) {
    ImGuiIO_AddKeyEvent(igGetIO_Nil(), (ImGuiKey)key, down);
}
#endif

ImFont *shim_add_font(const char *path, float size_pixels) {
    return ImFontAtlas_AddFontFromFileTTF(igGetIO_Nil()->Fonts, path, size_pixels, NULL, NULL);
}

// Caracteres que a fonte da interface nao tem vem de outra fonte, juntada a ela (MergeMode): a Segoe UI nao tem a
// estrela U+2605 das favoritas, as setas U+25B6/U+25C0 das paginas nem o ✕ U+2715 dos dialogos, a Segoe UI Symbol tem.
// So os caracteres de `ranges` (pares inicio-fim terminados em 0, memoria de quem chama, que dura o programa todo) vem
// da outra fonte.
ImFont *shim_merge_glyphs(const char *path, float size_pixels, const ImWchar *ranges) {
    ImFontConfig *cfg = ImFontConfig_ImFontConfig();
    cfg->MergeMode = true;
    cfg->GlyphRanges = ranges;
    ImFont *font = ImFontAtlas_AddFontFromFileTTF(igGetIO_Nil()->Fonts, path, size_pixels, cfg, NULL);
    ImFontConfig_destroy(cfg);
    return font;
}

// A tinta do caractere `c` na fonte em uso: X0, Y0, X1, Y1 a partir da caneta (o alto da linha) e o avanco. O
// ImFontGlyph tem bitfields e fica opaco no Zig (o ✕ dos dialogos, spec_x_prefs 16/12: posto pela tinta, como a amostra)
void shim_glyph_box(ImWchar c, float out[5]) {
    const ImFontGlyph *g = ImFontBaked_FindGlyph(igGetFontBaked(), c);
    out[0] = g->X0, out[1] = g->Y0, out[2] = g->X1, out[3] = g->Y1, out[4] = g->AdvanceX;
}

void shim_clipper_range(const ImGuiListClipper *clipper, int *start, int *end) {
    *start = clipper->DisplayStart;
    *end = clipper->DisplayEnd;
}

// A tabela `id` mostrou a barra de rolagem horizontal no quadro anterior (ImGuiTable e opaco no Zig: tem bitfields)
bool shim_table_scrolls_x(ImGuiID id) {
    const ImGuiTable *table = igTableFindByID(id);
    return table && table->InnerWindow && table->InnerWindow->ScrollbarX;
}

// 1.5.3, como Go, Rust e Python: chamada logo depois das celulas do cabecalho, a linha de baixo dele com 2 px (o ImGui
// desenha 1); chamada depois da ultima linha (antes do EndTable), o fundo `bg` da tabela da ultima linha ate o fim da
// area, por cima das linhas entre as colunas que o ImGui desce ate la (as outras 3 param na ultima linha)
// O retangulo no canal de fundo da tabela (por cima das linhas e bordas que o ImGui poe no BG0) pelo divisor de canais:
// o TablePushBackgroundChannel/Pop pede uma coluna atual, e depois do clipper nao ha (assert do ImSpan, 14/12)
static void table_bg_rect(ImGuiTable *table, ImVec2 min, ImVec2 max, ImU32 col) {
    ImDrawList *dl = igGetCurrentWindow()->DrawList;
    const int prev = table->DrawSplitter->_Current;
    ImDrawListSplitter_SetCurrentChannel(table->DrawSplitter, dl, table->Bg2DrawChannelCurrent);
    ImDrawList_PushClipRect(dl, table->Bg2ClipRectForDrawCmd.Min, table->Bg2ClipRectForDrawCmd.Max, false);
    ImDrawList_AddRectFilled(dl, min, max, col, 0, 0);
    ImDrawList_PopClipRect(dl);
    ImDrawListSplitter_SetCurrentChannel(table->DrawSplitter, dl, prev);
}
// Dono 14/12, como Go, Rust e Python: a tabela termina na ultima coluna. Depois dela o fundo `bg`, por cima do titulo
// (fundo e linha de baixo), da listra e da linha de cada linha que o ImGui leva ate a borda; a linha que fecha a ultima
// coluna (o ImGui a poe em MaxX) fica. O x em que a tabela termina (a borda, se a ultima coluna passa dela)
static float table_end_x(const ImGuiTable *table) {
    if (table->RightMostEnabledColumn < 0) return table->BorderX2;
    const float x = table->Columns.Data[table->RightMostEnabledColumn].MaxX + 1;
    return x < table->BorderX2 ? x : table->BorderX2;
}
void shim_table_header_bottom(ImU32 bg) {
    ImGuiTable *table = igGetCurrentTable();
    if (!table) return;
    const float end = table_end_x(table);
    table_bg_rect(table, (ImVec2){table->BorderX1, table->RowPosY2 - 1}, (ImVec2){end, table->RowPosY2}, table->BorderColorStrong);
    // + 1 embaixo: a linha de 1 px do ImGui sob o titulo; em cima a borda de fora fica
    table_bg_rect(table, (ImVec2){end, table->RowPosY1 + 1}, (ImVec2){table->BorderX2, table->RowPosY2 + 1}, bg);
}
void shim_table_end_rows(ImU32 bg) {
    ImGuiTable *table = igGetCurrentTable();
    if (!table) return;
    float y = table->RowPosY2; // a linha aberta (sem clipper) termina aqui ou embaixo do conteudo dela, como no TableEndRow
    if (table->IsInsideRow && igGetCurrentWindow()->DC.CursorMaxPos.y + table->RowCellPaddingY > y)
        y = igGetCurrentWindow()->DC.CursorMaxPos.y + table->RowCellPaddingY;
    const ImRect clip = table->InnerClipRect;
    if (y + 1 < clip.Max.y) table_bg_rect(table, (ImVec2){clip.Min.x, y + 1}, clip.Max, bg);
    // as linhas, depois da ultima coluna (o recorte do canal tira o titulo, que o shim_table_header_bottom ja cobriu)
    if (y > clip.Min.y) table_bg_rect(table, (ImVec2){table_end_x(table), clip.Min.y + 1}, (ImVec2){table->BorderX2, y + 1}, bg);
}

// A frase da grade sem linhas, embaixo do cabecalho, com `pad` em volta e quebra na largura da area. Depois do
// shim_table_end_rows e no mesmo canal: no da ultima coluna do titulo, que e desenhado antes, o fundo pintado ali a cobria
void shim_table_empty_text(const char *text, float pad, ImU32 col) {
    ImGuiTable *table = igGetCurrentTable();
    if (!table) return;
    const ImRect clip = table->InnerClipRect;
    const float width = clip.Max.x - clip.Min.x - 2 * pad;
    if (width <= 0) return;
    ImDrawList *dl = igGetCurrentWindow()->DrawList;
    const int prev = table->DrawSplitter->_Current;
    ImDrawListSplitter_SetCurrentChannel(table->DrawSplitter, dl, table->Bg2DrawChannelCurrent);
    ImDrawList_PushClipRect(dl, clip.Min, clip.Max, false);
    ImDrawList_AddText_FontPtr(dl, igGetFont(), igGetFontSize(), (ImVec2){clip.Min.x + pad, table->RowPosY2 + pad}, col, text, NULL, width, NULL);
    ImDrawList_PopClipRect(dl);
    ImDrawListSplitter_SetCurrentChannel(table->DrawSplitter, dl, prev);
}

// A tabela `id` ainda ajusta a largura de alguma coluna (1a vez, outra tabela, Ajustar coluna): o ImGui mede so as
// celulas desenhadas, entao nesses quadros quem chama desenha todas as linhas (o clipper desenhava so as da tela)
bool shim_table_fitting(ImGuiID id) {
    const ImGuiTable *table = igTableFindByID(id);
    if (!table) return false;
    for (const ImGuiTableColumn *c = table->Columns.Data; c < table->Columns.DataEnd; c++)
        if (c->AutoFitQueue) return true;
    return false;
}

// A tabela `id` volta ao estado inicial no proximo BeginTable: as colunas medem de novo (a largura arrastada sai). Outra
// tabela ou outro resultado na mesma grade, como nas outras 3 (1.5.3: o ImGui guardava as larguras pelo ID)
void shim_table_reset(ImGuiID id) {
    ImGuiTable *table = igTableFindByID(id);
    if (table) igTableResetSettings(table);
}
