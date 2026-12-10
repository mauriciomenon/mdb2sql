// Acesso a campos de structs do ImGui que o translate-c do Zig nao consegue traduzir
// (ImGuiIO e ImGuiListClipper apontam para ImGuiContext, que vira opaco por ter bitfields).
#define CIMGUI_DEFINE_ENUMS_AND_STRUCTS
#include "cimgui.h"

// Menu (widgets.menuEntry desenha o texto por cima do item): a janela do menu cresce ate a largura que o item pede
void shim_grow_window_x(float x) {
    ImGuiWindow *w = igGetCurrentWindow();
    if (w && w->DC.CursorMaxPos.x < x) w->DC.CursorMaxPos.x = x;
}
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
// estrela U+2605 das favoritas nem as setas U+25B6/U+25C0 das paginas, a Segoe UI Symbol tem. So os caracteres de
// `ranges` (pares inicio-fim terminados em 0, memoria de quem chama, que dura o programa todo) vem da outra fonte.
ImFont *shim_merge_glyphs(const char *path, float size_pixels, const ImWchar *ranges) {
    ImFontConfig *cfg = ImFontConfig_ImFontConfig();
    cfg->MergeMode = true;
    cfg->GlyphRanges = ranges;
    ImFont *font = ImFontAtlas_AddFontFromFileTTF(igGetIO_Nil()->Fonts, path, size_pixels, cfg, NULL);
    ImFontConfig_destroy(cfg);
    return font;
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

// A tabela `id` ainda ajusta a largura de alguma coluna (1a vez, outra tabela, Ajustar coluna): o ImGui mede so as
// celulas desenhadas, entao nesses quadros quem chama desenha todas as linhas (o clipper desenhava so as da tela)
bool shim_table_fitting(ImGuiID id) {
    const ImGuiTable *table = igTableFindByID(id);
    if (!table) return false;
    for (const ImGuiTableColumn *c = table->Columns.Data; c < table->Columns.DataEnd; c++)
        if (c->AutoFitQueue) return true;
    return false;
}
