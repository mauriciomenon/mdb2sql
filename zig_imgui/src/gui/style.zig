// Tema: a paleta escura e a clara (mockup v8), o azul da acao principal, os tamanhos do estilo e as cores de erro e
// aviso. main.zig chama applyTheme e setupSizes; os componentes (widgets.zig) leem `accent`.

const ig = @import("cimgui");
const platform = @import("../platform.zig");

pub var light_theme = false;

const Color = struct { c_int, u24, f32 }; // ImGuiCol, 0xRRGGBB, alfa

// Dono 10/12, como nas outras 3: botoes e caixas de texto com a borda de controle (a do tema, ImGuiCol_Border: a mais
// fraca com contraste 3 do WCAG nos 2 fundos); molduras de painel, menus, dicas e dialogos com a de painel
// (widgets.pushPanelBorder antes do Begin deles)
const dark_control_border: u24 = 0x677080;
const light_control_border: u24 = 0x8690A0;
const dark_panel_border: u24 = 0x3A414B;
const light_panel_border: u24 = 0xD5D9E0;
// dono 17/12: a dica da caixa vazia, a ajuda e o ? da Pesquisa Avancada, bem mais apagados (o --hint de Go e Rust)
const dark_hint: u24 = 0x646C76;
const light_hint: u24 = 0xB4B9C1;
// o fundo escurecido atras das caixas: preto a 0,45 nos 2 temas, como Rust (rgb(0 0 0 / 0.45)) e Go (dono 16/12 16h55;
// eram 0,55 no escuro e 0,35 no claro)
const modal_dim: f32 = 0.45;

const dark_colors = [_]Color{
    .{ ig.ImGuiCol_Text, 0xE6E9ED, 1 },                      .{ ig.ImGuiCol_TextDisabled, 0x9AA3AD, 1 },
    .{ ig.ImGuiCol_WindowBg, 0x1B1F24, 1 },                  .{ ig.ImGuiCol_ChildBg, 0x000000, 0 },
    .{ ig.ImGuiCol_PopupBg, 0x22272E, 1 },                   .{ ig.ImGuiCol_Border, dark_control_border, 1 },
    .{ ig.ImGuiCol_FrameBg, 0x22272E, 1 },                   .{ ig.ImGuiCol_FrameBgHovered, 0x272D34, 1 },
    .{ ig.ImGuiCol_FrameBgActive, 0x2C323A, 1 },             .{ ig.ImGuiCol_TitleBg, 0x22272E, 1 },
    .{ ig.ImGuiCol_TitleBgActive, 0x2B3138, 1 },             .{ ig.ImGuiCol_MenuBarBg, 0x22272E, 1 },
    // barra de rolagem como a do Python (medida na foto): sem trilho, pegador fino de uma cor so
    .{ ig.ImGuiCol_ScrollbarBg, 0x1B1F24, 0 },               .{ ig.ImGuiCol_ScrollbarGrab, 0x97999B, 1 },
    .{ ig.ImGuiCol_ScrollbarGrabHovered, 0x97999B, 1 },      .{ ig.ImGuiCol_ScrollbarGrabActive, 0x97999B, 1 },
    .{ ig.ImGuiCol_CheckMark, 0x5AA0F0, 1 },                 .{ ig.ImGuiCol_Button, 0x22272E, 1 },
    .{ ig.ImGuiCol_ButtonHovered, 0x2C323A, 1 },             .{ ig.ImGuiCol_ButtonActive, 0x353C45, 1 },
    .{ ig.ImGuiCol_Header, 0x2F5D8F, 1 },                    .{ ig.ImGuiCol_HeaderHovered, 0x2C323A, 1 },
    .{ ig.ImGuiCol_HeaderActive, 0x3A6CA3, 1 },              .{ ig.ImGuiCol_Separator, 0x3A414B, 1 },
    .{ ig.ImGuiCol_Tab, 0x1B1F24, 1 },                       .{ ig.ImGuiCol_TabHovered, 0x22272E, 1 },
    .{ ig.ImGuiCol_TabSelected, 0x1B1F24, 1 },               .{ ig.ImGuiCol_TabSelectedOverline, 0x000000, 0 },
    // sem foco (menu, dialogo, seletor de pasta por cima) as abas e a linha embaixo delas ficam iguais (item 7)
    .{ ig.ImGuiCol_TabDimmed, 0x1B1F24, 1 },                 .{ ig.ImGuiCol_TabDimmedSelected, 0x1B1F24, 1 },
    .{ ig.ImGuiCol_TabDimmedSelectedOverline, 0x000000, 0 }, .{ ig.ImGuiCol_TableHeaderBg, 0x22272E, 1 },
    .{ ig.ImGuiCol_TableBorderStrong, 0x3A414B, 1 },         .{ ig.ImGuiCol_TableBorderLight, 0x2C323A, 1 },
    .{ ig.ImGuiCol_TableRowBg, 0x000000, 0 },                .{ ig.ImGuiCol_TableRowBgAlt, 0x262B32, 1 },
    .{ ig.ImGuiCol_TextSelectedBg, 0x5AA0F0, 0.4 },          .{ ig.ImGuiCol_NavCursor, 0x5AA0F0, 1 },
    .{ ig.ImGuiCol_ModalWindowDimBg, 0x000000, modal_dim },  .{ ig.ImGuiCol_PlotHistogram, 0x5AA0F0, 1 },
};

// o destaque CHEIO de cada tema (tabela e celula escolhidas, botao em destaque, segmento escolhido): fundo, sob o
// mouse, apertado e o texto em cima. Um tom so nas 4 versoes (dono 05/12); o traco fino usa `mark`
const dark_accent = [4]u24{ 0x2F5D8F, 0x3A6CA3, 0x284F7A, 0xE6E9ED };
const light_accent = [4]u24{ 0x1A5FB4, 0x2B6FC2, 0x164F96, 0xFFFFFF };

const light_colors = [_]Color{
    .{ ig.ImGuiCol_Text, 0x1C2330, 1 },                      .{ ig.ImGuiCol_TextDisabled, 0x5D6778, 1 },
    .{ ig.ImGuiCol_WindowBg, 0xF6F7F9, 1 },                  .{ ig.ImGuiCol_ChildBg, 0x000000, 0 },
    .{ ig.ImGuiCol_PopupBg, 0xFFFFFF, 1 },                   .{ ig.ImGuiCol_Border, light_control_border, 1 },
    .{ ig.ImGuiCol_FrameBg, 0xFFFFFF, 1 },                   .{ ig.ImGuiCol_FrameBgHovered, 0xEDF3FA, 1 },
    .{ ig.ImGuiCol_FrameBgActive, 0xDDE9F7, 1 },             .{ ig.ImGuiCol_TitleBg, 0xE4E7EB, 1 },
    .{ ig.ImGuiCol_TitleBgActive, 0xD5DAE0, 1 },             .{ ig.ImGuiCol_MenuBarBg, 0xFFFFFF, 1 },
    .{ ig.ImGuiCol_ScrollbarBg, 0xFFFFFF, 0 },               .{ ig.ImGuiCol_ScrollbarGrab, 0x8D8D8D, 1 },
    .{ ig.ImGuiCol_ScrollbarGrabHovered, 0x8D8D8D, 1 },      .{ ig.ImGuiCol_ScrollbarGrabActive, 0x8D8D8D, 1 },
    .{ ig.ImGuiCol_CheckMark, 0x1A5FB4, 1 },                 .{ ig.ImGuiCol_Button, 0xFFFFFF, 1 },
    .{ ig.ImGuiCol_ButtonHovered, 0xE3EDFB, 1 },             .{ ig.ImGuiCol_ButtonActive, 0xDDE9F7, 1 },
    .{ ig.ImGuiCol_Header, 0x1A5FB4, 1 },                    .{ ig.ImGuiCol_HeaderHovered, 0xE3EDFB, 1 },
    .{ ig.ImGuiCol_HeaderActive, 0xA3C4EA, 1 },              .{ ig.ImGuiCol_Separator, 0xD5D9E0, 1 },
    .{ ig.ImGuiCol_Tab, 0xF6F7F9, 1 },                       .{ ig.ImGuiCol_TabHovered, 0xE4E7EB, 1 },
    .{ ig.ImGuiCol_TabSelected, 0xF6F7F9, 1 },               .{ ig.ImGuiCol_TabSelectedOverline, 0x000000, 0 },
    .{ ig.ImGuiCol_TabDimmed, 0xF6F7F9, 1 },                 .{ ig.ImGuiCol_TabDimmedSelected, 0xF6F7F9, 1 },
    .{ ig.ImGuiCol_TabDimmedSelectedOverline, 0x000000, 0 }, .{ ig.ImGuiCol_TableHeaderBg, 0xFFFFFF, 1 },
    .{ ig.ImGuiCol_TableBorderStrong, 0xD5D9E0, 1 },         .{ ig.ImGuiCol_TableBorderLight, 0xD8DCE2, 1 },
    .{ ig.ImGuiCol_TableRowBg, 0xFFFFFF, 1 },                .{ ig.ImGuiCol_TableRowBgAlt, 0xF2F4F7, 1 },
    .{ ig.ImGuiCol_TextSelectedBg, 0x1A5FB4, 0.3 },          .{ ig.ImGuiCol_NavCursor, 0x1A5FB4, 1 },
    .{ ig.ImGuiCol_ModalWindowDimBg, 0x000000, modal_dim },  .{ ig.ImGuiCol_PlotHistogram, 0x1A5FB4, 1 },
};

fn channel(hex: u24, shift: u5) f32 {
    return @as(f32, @floatFromInt((hex >> shift) & 0xFF)) / 255.0;
}

// Cores do tema (os tamanhos sao definidos uma vez em setupSizes) + barra de titulo do Windows
pub var accent: [4]ig.ImVec4 = undefined; // o destaque cheio do tema (applyTheme)
pub var mark: ig.ImVec4 = undefined; // o traco fino do tema: sublinhado da aba (o azul do CheckMark e do foco)
pub var panel: ig.ImVec4 = undefined; // a borda de painel do tema (applyTheme)
pub var hint: ig.ImVec4 = undefined; // o cinza da dica da Pesquisa Avancada (applyTheme)

pub fn rgb(hex: u24) ig.ImVec4 {
    return .{ .x = channel(hex, 16), .y = channel(hex, 8), .z = channel(hex, 0), .w = 1 };
}

pub fn applyTheme(light: bool, hwnd: ?*anyopaque) void {
    light_theme = light;
    const st = ig.igGetStyle();
    if (light) ig.igStyleColorsLight(st) else ig.igStyleColorsDark(st);
    for (if (light) &light_colors else &dark_colors) |c|
        st.*.Colors[@intCast(c[0])] = .{ .x = channel(c[1], 16), .y = channel(c[1], 8), .z = channel(c[1], 0), .w = c[2] };
    for (if (light) light_accent else dark_accent, 0..) |hex, i| accent[i] = rgb(hex);
    mark = st.*.Colors[@intCast(ig.ImGuiCol_CheckMark)];
    panel = rgb(if (light) light_panel_border else dark_panel_border);
    hint = rgb(if (light) light_hint else dark_hint);
    platform.darkTitleBar(hwnd, !light);
}

pub fn setupSizes(scale: f32) void {
    const st = ig.igGetStyle();
    st.*.WindowPadding = .{ .x = 10, .y = 10 };
    st.*.FramePadding = .{ .x = 8, .y = 5 };
    st.*.ItemSpacing = .{ .x = 8, .y = 6 };
    st.*.CellPadding = .{ .x = 6, .y = 4 };
    st.*.WindowRounding = 0;
    st.*.FrameRounding = 4;
    st.*.GrabRounding = 4;
    st.*.TabRounding = 4;
    st.*.PopupRounding = 6;
    // barra de rolagem fina como a do Python: trilho de 12 px, pegador de 2 px (12 - 2 x 5; no ImGui fica no meio)
    st.*.ScrollbarSize = 12;
    st.*.ScrollbarPadding = 5;
    st.*.FrameBorderSize = 1; // caixas de texto com contorno: no tema claro o fundo delas e branco
    ig.ImGuiStyle_ScaleAllSizes(st, scale);
}

// Dono 10/12, px a 100% (quem usa passa por widgets.px): `tight` e o vao minimo grade -> linha de baixo -> caixa da barra
// de status; a linha de baixo e as setas de pagina tem `text_line` + `tight` de altura e as setas `arrow_w` de largura;
// a caixa da barra tem `status_box` de altura e fica a `status_edge` do fundo da janela; `side` e a margem dos lados da
// janela nas 4 (painel das tabelas, barra de cima, grade e caixa da barra de status)
pub const side: f32 = 16;
pub const tight: f32 = 4;
pub const text_line: f32 = 20;
pub const arrow_w: f32 = 34;
pub const status_box: f32 = 30;
pub const status_edge: f32 = 6;
// Dono 16/12 (pedidos 100 e 102), px a 100%, os do Python: a caixa da figura da seta de voltar e o traco das figuras
// (a seta e o circulo do ?); `hint_column` entre as colunas da tabela do "Como a pesquisa compara". Dono 16/12 ~14h58: na
// caixa vazia, o espacamento padrao, que nunca encolhe para caber: `rule_column` entre as 3 colunas dos exemplos (os 12
// px do respiro horizontal das caixas de texto das outras 3); o recuo dos exemplos saiu (nao e do padrao)
pub const icon_box: f32 = 16;
pub const icon_pen: f32 = 1.5;
pub const hint_column: f32 = 16;
pub const rule_column: f32 = 12;
// As etapas no alto da caixa dos termos (1.5.11), px a 100%, as do Python: a linha de cada uma, a caixa do x, a folga entre o
// texto e ela, meia diagonal e o traco do x; e o minimo das regras da caixa vazia embaixo delas e da contagem ao lado dos
// botoes
pub const step_line: f32 = 24;
pub const step_x: f32 = 18;
pub const step_x_gap: f32 = 6;
pub const step_x_ink: f32 = 3.5;
pub const step_x_pen: f32 = 1.4;
pub const step_x_round: f32 = 3;
pub const rules_room: f32 = 54;
pub const count_min: f32 = 160;

// Erro em vermelho, aviso em ambar (mensagens e barra de baixo)
pub fn errorColor() [3]f32 {
    return if (light_theme) .{ 0.70, 0.15, 0.12 } else .{ 1, 0.48, 0.45 };
}

pub fn warnColor() [3]f32 {
    return if (light_theme) .{ 0.62, 0.40, 0.0 } else .{ 0.95, 0.75, 0.30 };
}

pub fn pushTextColor(c: [3]f32) void {
    ig.igPushStyleColor_Vec4(ig.ImGuiCol_Text, .{ .x = c[0], .y = c[1], .z = c[2], .w = 1 });
}
