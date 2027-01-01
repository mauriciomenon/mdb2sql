// Auxiliar de teste (escondido da UI): --capture <pasta> [--db <arquivo>] abre o banco, passa sozinho pelos estados
// das capturas de tela e grava cada quadro em PNG, sem janela visivel, sem mouse real e sem tocar nas
// configuracoes salvas. Aqui ficam as partes sem UI: argumentos, roteiro e o codificador PNG.
// !T: Test aid: --capture <dir> renders scripted UI states off-screen and saves PNGs (args, plan, PNG encoder)

const std = @import("std");
const Io = std.Io;
const Allocator = std.mem.Allocator;
const flate = std.compress.flate;

pub const Options = struct {
    out_dir: []const u8,
    db: ?[]const u8 = null, // --db; sem ele vale o caminho posicional
};

// --capture <pasta> e --db <arquivo>; null = modo normal. Os outros argumentos sao do programa (pulados aqui:
// so as opcoes que levam valor precisam ser conhecidas para nao confundir o valor com um caminho).
pub fn parse(args: []const []const u8) error{Usage}!?Options {
    var out: ?[]const u8 = null;
    var db: ?[]const u8 = null;
    var i: usize = 1;
    while (i < args.len) : (i += 1) {
        const a = args[i];
        if (!std.mem.startsWith(u8, a, "-") or std.mem.eql(u8, a, "--about")) continue; // como o laco de main.zig
        if (i + 1 >= args.len) return error.Usage;
        i += 1;
        if (std.mem.eql(u8, a, "--capture")) out = args[i] else if (std.mem.eql(u8, a, "--db")) db = args[i];
    }
    const dir = out orelse return null;
    if (dir.len == 0) return error.Usage;
    return .{ .out_dir = dir, .db = db };
}

// Roteiro das capturas: cada passo leva a interface a um estado e grava <nome>.png no tamanho dado
// prompt: pergunta ao sair com o Access convertido e nao salvo; prompt_delete: Fechar (sem pergunta) e confere que o
// temporario sumiu e o Log diz que foi descartado (com MDB2SQL_CAPTURE_SAVE=sqlite|duckdb|xlsx salva antes, sem a
// caixa, e confere o arquivo). Os passos de idioma trocam o idioma da tela (a captura comeca em ingles).
// display_warning: aviso do Linux sem X11 na abertura (pulado quando nao ha aviso).
// click_cell, global*, open_hit, reopen: estados conferidos (a conferencia que falha vai para capture_error.txt e a
// captura segue): clique numa celula com colunas ocultas, busca em todas as tabelas (global_late: tabela depois da
// coluna 10.000 do catalogo; global_clear: termo apagado com a busca rodando), acerto da tabela aberta com filtro por
// valor e o mesmo arquivo aberto de novo.
// Estados do padrao das 4 versoes: export_ask (pergunta tabela inteira / so as encontradas, com a busca do acerto),
// header_menu e cell_menu (os menus da grade), file_menu e export_menu, schema_tab (a aba Esquema da tabela aberta),
// sql_tab (dica do campo vazio), sql_error e
// key_ctrl_enter (erro e depois SQL certo pelo Ctrl+Enter na caixa: o erro sai da barra), key_* (atalhos de verdade:
// Ctrl+F, F5) e reopen_saved (Access salvo aberto de novo: o arquivo salvo, sem converter; so com
// MDB2SQL_CAPTURE_SAVE=sqlite ou duckdb). exit_esc sai pelo Ctrl+Q.
// Itens 27-33 (passos t_, u_, s_, em pt-BR): table abre a tabela `arg`; search_mark busca `arg` na aba Dados e marca a
// 1a linha nao marcada (o exemplo do dono: 3 buscas, 1 marcada em cada); search_only busca `arg` (as 3 marcadas
// continuam no topo); only_marked liga "So as marcadas"; unmark_all desmarca e desliga; edit_menu e view_menu abrem
// os menus; terms cola a lista de MDB2SQL_CAPTURE_TERMS (arquivo) na aba Termos, Todas as tabelas, comparacao `arg`
// (whole|contains), pesquisa, escolhe a tabela RANGER_SOSTAT e grava o resultado em capture_terms.txt (sem a
// variavel: pulado); terms_show mostra a aba Termos (outro idioma); save_dialog abre a caixa de salvar nativa (so com
// MDB2SQL_CAPTURE_DIALOG=1: ela bloqueia ate um script de fora fotografar e fechar).
// 1.5.11 (passos y_): terms_target escolhe No resultado (a lista vira a linha de uma etapa); terms_more pesquisa `arg`
// ("<modo>:<termos>") no resultado; terms_mark marca a 1a linha achada; terms_only liga "So as marcadas" da grade;
// terms_menu abre o menu da celula dela; terms_ask pede Copiar Dados (`arg` copy) ou Salvar (report) com marcadas: a
// pergunta; terms_back e o Voltar; export_whole abre Exportar... com o submenu Banco inteiro, pelo teclado; copied mostra
// o aviso de uma copia na barra de baixo (sem copiar: a area de transferencia e a do usuario).
pub const Action = enum { copied, terms_target, terms_more, terms_mark, terms_only, terms_menu, terms_ask, terms_back, export_whole, display_warning, log_error, log_error_open, exit_esc, show, filter, columns, close_columns, other_table, about, log, settings_menu, lang_en, lang_pt_br, lang_es, prompt, prompt_delete, click_cell, global_late, global_clear, global, open_hit, reopen, export_ask, header_menu, cell_menu, file_menu, export_menu, schema_tab, sql_tab, sql_templates, sql_template, sql_error, key_ctrl_enter, key_ctrl_f, key_f5, reopen_saved, sql_write, favorites, table, search_mark, search_only, only_marked, unmark_all, page_next, edit_menu, view_menu, terms, terms_show, terms_empty, prefs_terms, prefs_settings, terms_keep, terms_save, save_dialog, dialogs, wide_save, open_wait, open_ask };
pub const Step = struct { name: []const u8, action: Action, w: u32, h: u32, arg: []const u8 = "" };
pub const default_size = [2]u32{ 1280, 800 }; // tamanho das capturas (o programa abre em 1264x761 por dentro)
pub const max_size = [2]u32{ 1920, 1129 }; // area de trabalho de 1920x1200 menos a barra de tarefas e o titulo
pub const narrow_size = [2]u32{ 720, 800 }; // a linha da tabela quebra em vez de ser cortada
pub const filter_column = "SUBNAM";
pub const filter_value = "U02";
pub const first_table = "RANGER_SOSTAT";
pub const second_table = "RANGER_SOANLG";
// no DB4 (287 tabelas; 10.364 colunas no .duckdb) ELSUL esta em 3 tabelas; a RANGER_SOXAGC vem depois da coluna 10.000
pub const late_term = "ELSUL";
pub const late_table = "RANGER_SOXAGC";
// tabelas favoritas da captura (no topo, em ordem alfabetica: SOEQID, SOSTAT, SOTEXT)
pub const fav_tables = [_][]const u8{ "RANGER_SOSTAT", "RANGER_SOEQID", "RANGER_SOTEXT" };
// linhas marcadas: 3 buscas com 1 marcada em cada, depois outra busca (os PNTNAM da lista do dono, RANGER_SOSTAT)
pub const mark_terms = [_][]const u8{ "TURBINA CGI VIBRACION ANORMAL 1 CANAL 1", "GENERADOR GGB ALIMENTACION CONTROL 24VCC", "GENERADOR GGB INTERRUPTORES CONTROL CIRCUITO 2", "GENERADOR COJ EMP VIBRACION" };

// x_dialogs: o aviso de tela mais longo (Debian sem servidor X e sem as 5 bibliotecas, com o comando de instalacao)
pub const display_os_release = "ID=debian\nPRETTY_NAME=\"Debian GNU/Linux 13 (trixie)\"\n";
// x_dialogs: o Access da pergunta de sair (o banco da captura nao e Access), o nome longo de um arquivo do dono: a frase
// numa linha da caixa de 580 px nos 3 idiomas (dono 16/12 16h30)
pub const exit_source = "2026-06-25 DB3 1.accdb"; // so o nome: std.fs.path.stem nao separa a barra invertida no Linux (PR 35)

pub const plan = [_]Step{
    .{ .name = "0_display_warning", .action = .display_warning, .w = default_size[0], .h = default_size[1] },
    .{ .name = "a_table", .action = .show, .w = default_size[0], .h = default_size[1] },
    .{ .name = "d_filter", .action = .filter, .w = default_size[0], .h = default_size[1] },
    .{ .name = "c_columns_default", .action = .columns, .w = default_size[0], .h = default_size[1] },
    .{ .name = "c_hidden_default", .action = .close_columns, .w = default_size[0], .h = default_size[1] },
    .{ .name = "a_max", .action = .show, .w = max_size[0], .h = max_size[1] },
    .{ .name = "c_columns_max", .action = .columns, .w = max_size[0], .h = max_size[1] },
    .{ .name = "f_narrow", .action = .close_columns, .w = narrow_size[0], .h = narrow_size[1] },
    .{ .name = "m_hidden_click", .action = .click_cell, .w = default_size[0], .h = default_size[1] },
    .{ .name = "m_global_late", .action = .global_late, .w = default_size[0], .h = default_size[1] },
    .{ .name = "m_global_cleared", .action = .global_clear, .w = default_size[0], .h = default_size[1] },
    .{ .name = "n_global", .action = .global, .w = default_size[0], .h = default_size[1] },
    .{ .name = "n_hit_opened", .action = .open_hit, .w = default_size[0], .h = default_size[1] },
    .{ .name = "p_export_ask", .action = .export_ask, .w = default_size[0], .h = default_size[1] },
    .{ .name = "p_header_menu", .action = .header_menu, .w = default_size[0], .h = default_size[1] },
    .{ .name = "p_cell_menu", .action = .cell_menu, .w = default_size[0], .h = default_size[1] },
    .{ .name = "p_file_menu", .action = .file_menu, .w = default_size[0], .h = default_size[1] },
    .{ .name = "p_export_menu", .action = .export_menu, .w = default_size[0], .h = default_size[1] },
    .{ .name = "q_ctrlf_search", .action = .key_ctrl_f, .w = default_size[0], .h = default_size[1] },
    .{ .name = "r_schema", .action = .schema_tab, .w = default_size[0], .h = default_size[1] },
    .{ .name = "r_schema_narrow", .action = .schema_tab, .w = narrow_size[0], .h = narrow_size[1] },
    .{ .name = "r_sql_empty", .action = .sql_tab, .w = default_size[0], .h = default_size[1] },
    // 1.5.0: Modelos... aberto (os 7 modelos) e um modelo na caixa (nao executa: sem resultado)
    .{ .name = "r_sql_templates", .action = .sql_templates, .w = default_size[0], .h = default_size[1] },
    .{ .name = "r_sql_template_in", .action = .sql_template, .w = default_size[0], .h = default_size[1] },
    .{ .name = "r_sql_template_narrow", .action = .sql_template, .w = narrow_size[0], .h = narrow_size[1] },
    .{ .name = "r_sql_error", .action = .sql_error, .w = default_size[0], .h = default_size[1] },
    // item 33: um comando que escreve e recusado antes de rodar (a tabela aberta continua la)
    .{ .name = "r_sql_write_refused", .action = .sql_write, .w = default_size[0], .h = default_size[1], .arg = "DROP TABLE " ++ first_table },
    .{ .name = "r_sql_fixed_ctrl_enter", .action = .key_ctrl_enter, .w = default_size[0], .h = default_size[1] },
    .{ .name = "q_f5_reopened", .action = .key_f5, .w = default_size[0], .h = default_size[1] },
    // itens 27-33, em pt-BR: linhas marcadas, menus, aba Termos, caixa de salvar
    .{ .name = "t_lang_pt_br", .action = .lang_pt_br, .w = default_size[0], .h = default_size[1] },
    .{ .name = "t_table", .action = .table, .w = default_size[0], .h = default_size[1], .arg = first_table },
    // item 13 h: a pagina 2 da tabela (linhas 101 a 200), com ◀ ▶ na linha de baixo
    .{ .name = "w_page_2_pt_br", .action = .page_next, .w = default_size[0], .h = default_size[1] },
    .{ .name = "t_mark_1", .action = .search_mark, .w = default_size[0], .h = default_size[1], .arg = mark_terms[0] },
    .{ .name = "t_mark_2", .action = .search_mark, .w = default_size[0], .h = default_size[1], .arg = mark_terms[1] },
    .{ .name = "t_mark_3", .action = .search_mark, .w = default_size[0], .h = default_size[1], .arg = mark_terms[2] },
    .{ .name = "t_marked_top_pt_br", .action = .search_only, .w = default_size[0], .h = default_size[1], .arg = mark_terms[3] },
    .{ .name = "t_only_marked_pt_br", .action = .only_marked, .w = default_size[0], .h = default_size[1] },
    .{ .name = "s_menu_edit_pt_br", .action = .edit_menu, .w = default_size[0], .h = default_size[1] },
    .{ .name = "s_menu_view_pt_br", .action = .view_menu, .w = default_size[0], .h = default_size[1] },
    .{ .name = "t_unmarked", .action = .unmark_all, .w = default_size[0], .h = default_size[1] },
    .{ .name = "s_menu_file_pt_br", .action = .file_menu, .w = default_size[0], .h = default_size[1] },
    .{ .name = "s_menu_export_pt_br", .action = .export_menu, .w = default_size[0], .h = default_size[1] },
    .{ .name = "s_menu_settings_pt_br", .action = .settings_menu, .w = default_size[0], .h = default_size[1] },
    // item 34: 3 favoritas no topo da lista e o clique direito aberto na primeira
    .{ .name = "v_favorites_pt_br", .action = .favorites, .w = default_size[0], .h = default_size[1] },
    // item 13 e: a aba Pesquisa Avançada vazia, com o texto de fundo do exemplo
    .{ .name = "u_terms_empty_pt_br", .action = .terms_empty, .w = default_size[0], .h = default_size[1] },
    // 1.5.0: na janela estreita o rotulo e a linha do modo quebram (nada cortado, nada por cima dos botoes)
    .{ .name = "u_terms_empty_narrow_pt_br", .action = .terms_empty, .w = narrow_size[0], .h = narrow_size[1] },
    .{ .name = "u_terms_pt_br", .action = .terms, .w = default_size[0], .h = default_size[1], .arg = "whole" },
    .{ .name = "u_terms_contains_pt_br", .action = .terms, .w = default_size[0], .h = default_size[1], .arg = "contains" },
    // 1.5.11: pesquisa em etapas e linhas marcadas das achadas, tambem na janela estreita
    .{ .name = "y_steps_0_pt_br", .action = .terms, .w = default_size[0], .h = default_size[1], .arg = "contains" },
    .{ .name = "y_steps_1_pt_br", .action = .terms_target, .w = default_size[0], .h = default_size[1] },
    .{ .name = "y_steps_1_narrow_pt_br", .action = .terms_show, .w = narrow_size[0], .h = narrow_size[1] },
    .{ .name = "y_steps_2_pt_br", .action = .terms_more, .w = default_size[0], .h = default_size[1], .arg = "contains:VIBRACION\nCONTROL\nNADA DISSO" },
    .{ .name = "y_steps_3_pt_br", .action = .terms_more, .w = default_size[0], .h = default_size[1], .arg = "whole:U02\nU9A" },
    .{ .name = "y_steps_3_narrow_pt_br", .action = .terms_show, .w = narrow_size[0], .h = narrow_size[1] },
    .{ .name = "y_mark_pt_br", .action = .terms_mark, .w = default_size[0], .h = default_size[1] },
    .{ .name = "y_mark_menu_pt_br", .action = .terms_menu, .w = default_size[0], .h = default_size[1] },
    .{ .name = "y_mark_only_pt_br", .action = .terms_only, .w = default_size[0], .h = default_size[1] },
    .{ .name = "y_mark_only_narrow_pt_br", .action = .terms_show, .w = narrow_size[0], .h = narrow_size[1] },
    .{ .name = "y_ask_copy_pt_br", .action = .terms_ask, .w = default_size[0], .h = default_size[1], .arg = "copy" },
    .{ .name = "y_ask_export_pt_br", .action = .terms_ask, .w = narrow_size[0], .h = narrow_size[1], .arg = "report" },
    .{ .name = "y_back_pt_br", .action = .terms_back, .w = default_size[0], .h = default_size[1] },
    .{ .name = "y_copied_pt_br", .action = .copied, .w = default_size[0], .h = default_size[1] },
    .{ .name = "y_export_whole_pt_br", .action = .export_whole, .w = default_size[0], .h = default_size[1] },
    .{ .name = "y_export_whole_narrow_pt_br", .action = .export_whole, .w = narrow_size[0], .h = narrow_size[1] },
    // secao 22: as Preferencias desta pesquisa (na aba) e Configuracoes > Preferencias... (aberta na aba Dados: Geral)
    .{ .name = "u_prefs_terms_pt_br", .action = .prefs_terms, .w = default_size[0], .h = default_size[1] },
    .{ .name = "u_prefs_settings_pt_br", .action = .prefs_settings, .w = default_size[0], .h = default_size[1] },
    // secao 22 no exe: as linhas em branco e so com "-" mantidas (o termo vazio acha as celulas vazias) e o Salvar
    // (Excel direto; a caixa de salvar nativa so com MDB2SQL_CAPTURE_DIALOG=1 e um script que a preenche)
    .{ .name = "u_terms_keep_pt_br", .action = .terms_keep, .w = default_size[0], .h = default_size[1], .arg = "whole" },
    .{ .name = "u_terms_save_pt_br", .action = .terms_save, .w = default_size[0], .h = default_size[1] },
    .{ .name = "u_terms_max_pt_br", .action = .terms_show, .w = max_size[0], .h = max_size[1] },
    .{ .name = "s_save_dialog_pt_br", .action = .save_dialog, .w = default_size[0], .h = default_size[1] },
    .{ .name = "t_lang_en", .action = .lang_en, .w = default_size[0], .h = default_size[1] },
    .{ .name = "e_soanlg", .action = .other_table, .w = default_size[0], .h = default_size[1] },
    .{ .name = "e_soanlg_max", .action = .other_table, .w = max_size[0], .h = max_size[1] },
    .{ .name = "g_log", .action = .log, .w = default_size[0], .h = default_size[1] },
    .{ .name = "h_menu_language", .action = .settings_menu, .w = default_size[0], .h = default_size[1] },
    .{ .name = "b_about", .action = .about, .w = default_size[0], .h = default_size[1] },
    .{ .name = "j_prompt_en", .action = .prompt, .w = default_size[0], .h = default_size[1] },
    // fechar o programa com o Access convertido: a pergunta aparece e o Esc a fecha (o programa continua aberto)
    .{ .name = "j_exit_esc", .action = .exit_esc, .w = default_size[0], .h = default_size[1] },
    .{ .name = "i_table_pt_br", .action = .lang_pt_br, .w = default_size[0], .h = default_size[1] },
    .{ .name = "b_about_pt_br", .action = .about, .w = default_size[0], .h = default_size[1] },
    .{ .name = "j_prompt_pt_br", .action = .prompt, .w = default_size[0], .h = default_size[1] },
    .{ .name = "g_log_pt_br", .action = .log, .w = default_size[0], .h = default_size[1] },
    .{ .name = "g_log_narrow_pt_br", .action = .log, .w = narrow_size[0], .h = narrow_size[1] },
    .{ .name = "i_table_es", .action = .lang_es, .w = default_size[0], .h = default_size[1] },
    .{ .name = "u_terms_es", .action = .terms_show, .w = default_size[0], .h = default_size[1] },
    .{ .name = "u_terms_empty_es", .action = .terms_empty, .w = default_size[0], .h = default_size[1] },
    .{ .name = "u_terms_empty_narrow_es", .action = .terms_empty, .w = narrow_size[0], .h = narrow_size[1] },
    .{ .name = "b_about_es", .action = .about, .w = default_size[0], .h = default_size[1] },
    .{ .name = "j_prompt_es", .action = .prompt, .w = default_size[0], .h = default_size[1] },
    .{ .name = "i_table_en", .action = .lang_en, .w = default_size[0], .h = default_size[1] },
    .{ .name = "u_terms_en", .action = .terms_show, .w = default_size[0], .h = default_size[1] },
    // erro real (SQL errado) com o Log recolhido (a barra mostra o erro) e depois aberto
    .{ .name = "l_log_collapsed_error", .action = .log_error, .w = default_size[0], .h = default_size[1] },
    .{ .name = "l_log_open_error", .action = .log_error_open, .w = default_size[0], .h = default_size[1] },
    .{ .name = "o_reopened", .action = .reopen, .w = default_size[0], .h = default_size[1] },
    // decisao 5 (so com Access: a conversao demora): a barra de baixo durante a abertura, com o Cancelar discreto, e a
    // pergunta do Esc por cima (a abertura continua e, ao terminar, a pergunta some)
    .{ .name = "o_open_wait", .action = .open_wait, .w = default_size[0], .h = default_size[1] },
    .{ .name = "o_open_ask", .action = .open_ask, .w = default_size[0], .h = default_size[1] },
    // Fechar sem pergunta; com MDB2SQL_CAPTURE_SAVE=sqlite|duckdb|xlsx, Salvar antes (na pasta das capturas)
    .{ .name = "k_closed", .action = .prompt_delete, .w = default_size[0], .h = default_size[1] },
    // o mesmo Access aberto de novo depois do Salvar: abre o arquivo salvo, sem converter
    .{ .name = "k_reopened_saved", .action = .reopen_saved, .w = default_size[0], .h = default_size[1] },
    // x_dialogs (so com MDB2SQL_CAPTURE_ONLY=x_dialogs; nunca no roteiro inteiro): cada dialogo nos 3 idiomas, com a
    // geometria conferida (gui/capture_dialogs.zig): nada fora da caixa, botoes da mesma linha do mesmo tamanho
    .{ .name = "x_dialogs", .action = .dialogs, .w = default_size[0], .h = default_size[1] },
    // os mesmos na janela estreita (720 px): a caixa cabe na janela (a pergunta de exportar desce o Cancelar)
    .{ .name = "x_dialogs_narrow", .action = .dialogs, .w = narrow_size[0], .h = narrow_size[1] },
    // x_wide (idem, com um .duckdb que tem um inteiro alem de 64 bits): Salvar em SQLite na pasta das capturas e a pergunta
    // respondida no teclado: Enter (o maior valor), seta e Enter (texto), Esc (cancela: nenhum arquivo e o erro na barra)
    .{ .name = "x_wide_limit", .action = .wide_save, .w = default_size[0], .h = default_size[1], .arg = "limit" },
    .{ .name = "x_wide_text", .action = .wide_save, .w = default_size[0], .h = default_size[1], .arg = "text" },
    .{ .name = "x_wide_cancel", .action = .wide_save, .w = default_size[0], .h = default_size[1], .arg = "cancel" },
};

// PNG RGBA 8 bits. `pixels` vem do glReadPixels: linhas de baixo para cima, 4 bytes por pixel.
pub fn encodePng(gpa: Allocator, w: u32, h: u32, pixels: []const u8) ![]u8 {
    std.debug.assert(pixels.len == @as(usize, w) * h * 4);
    var idat = try Io.Writer.Allocating.initCapacity(gpa, 64 * 1024); // o compressor pede buffer de saida
    defer idat.deinit();
    const window = try gpa.create([flate.max_window_len]u8);
    defer gpa.destroy(window);
    var comp = try flate.Compress.init(&idat.writer, window, .zlib, .level_4);
    const stride = @as(usize, w) * 4;
    var y = h;
    while (y > 0) {
        y -= 1;
        try comp.writer.writeByte(0); // filtro "None"
        try comp.writer.writeAll(pixels[y * stride ..][0..stride]);
    }
    try comp.finish();

    var out: Io.Writer.Allocating = .init(gpa);
    errdefer out.deinit();
    const ow = &out.writer;
    try ow.writeAll("\x89PNG\r\n\x1a\n");
    var ihdr: [13]u8 = undefined;
    std.mem.writeInt(u32, ihdr[0..4], w, .big);
    std.mem.writeInt(u32, ihdr[4..8], h, .big);
    ihdr[8..13].* = .{ 8, 6, 0, 0, 0 }; // 8 bits, RGBA, deflate, filtro adaptativo, sem entrelacamento
    try chunk(ow, "IHDR", &ihdr);
    try chunk(ow, "IDAT", idat.written());
    try chunk(ow, "IEND", "");
    return out.toOwnedSlice();
}

fn chunk(w: *Io.Writer, kind: *const [4]u8, data: []const u8) !void {
    try w.writeInt(u32, @intCast(data.len), .big);
    try w.writeAll(kind);
    try w.writeAll(data);
    var crc: std.hash.Crc32 = .init();
    crc.update(kind);
    crc.update(data);
    try w.writeInt(u32, crc.final(), .big);
}

// -------------------------------------------------------------------- tests

const t = std.testing;

test "capture arguments: --capture DIR and --db PATH among the normal ones" {
    try t.expect((try parse(&.{ "exe", "x.duckdb", "--table", "T", "--theme", "dark" })) == null);
    const o = (try parse(&.{ "exe", "x.duckdb", "--capture", "C:\\out", "--theme", "dark" })).?;
    try t.expectEqualStrings("C:\\out", o.out_dir);
    try t.expect(o.db == null);
    const o2 = (try parse(&.{ "exe", "--about", "--db", "--capture", "--capture", "out" })).?; // valor e valor, mesmo com "--"
    try t.expectEqualStrings("--capture", o2.db.?);
    try t.expectEqualStrings("out", o2.out_dir);
    try t.expectError(error.Usage, parse(&.{ "exe", "--capture" }));
    try t.expectError(error.Usage, parse(&.{ "exe", "--capture", "" }));
    try t.expectError(error.Usage, parse(&.{ "exe", "--db", "a.duckdb", "--capture" }));
}

test "capture plan: every step has a unique name and a sane size" {
    for (plan, 0..) |s, i| {
        try t.expect(s.w >= 640 and s.h >= 480 and s.w <= 3840);
        for (plan[0..i]) |p| try t.expect(!std.mem.eql(u8, p.name, s.name));
    }
}

test "PNG: signature, chunk CRCs and the zlib image rows (top row first)" {
    // 2x2, de baixo para cima como o glReadPixels: linha de baixo = azul, de cima = vermelho
    const px = [_]u8{ 0, 0, 255, 255, 0, 0, 255, 255, 255, 0, 0, 255, 255, 0, 0, 255 };
    const png = try encodePng(t.allocator, 2, 2, &px);
    defer t.allocator.free(png);
    try t.expectEqualStrings("\x89PNG\r\n\x1a\n", png[0..8]);
    var pos: usize = 8;
    var kinds: [3][4]u8 = undefined;
    var idat: []const u8 = "";
    for (&kinds) |*k| {
        const len = std.mem.readInt(u32, png[pos..][0..4], .big);
        k.* = png[pos + 4 ..][0..4].*;
        const data = png[pos + 8 ..][0..len];
        var crc: std.hash.Crc32 = .init();
        crc.update(k);
        crc.update(data);
        try t.expectEqual(crc.final(), std.mem.readInt(u32, png[pos + 8 + len ..][0..4], .big));
        if (std.mem.eql(u8, k, "IHDR")) {
            try t.expectEqual(2, std.mem.readInt(u32, data[0..4], .big));
            try t.expectEqualSlices(u8, &.{ 8, 6, 0, 0, 0 }, data[8..13]);
        }
        if (std.mem.eql(u8, k, "IDAT")) idat = data;
        pos += 12 + len;
    }
    try t.expectEqual(png.len, pos);
    try t.expectEqualStrings("IEND", &kinds[2]);
    var in: Io.Reader = .fixed(idat);
    var buf: [flate.max_window_len]u8 = undefined;
    var dec: flate.Decompress = .init(&in, .zlib, &buf);
    var raw: [18]u8 = undefined;
    try dec.reader.readSliceAll(&raw);
    try t.expectEqualSlices(u8, &.{ 0, 255, 0, 0, 255, 255, 0, 0, 255, 0, 0, 0, 255, 255, 0, 0, 255, 255 }, &raw);
}
