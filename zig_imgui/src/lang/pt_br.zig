// Portugues (Brasil). Mesmas chaves de en.zig; textos com {..} recebem os mesmos argumentos na mesma ordem.

// janela principal
pub const path_hint = "arquivo do banco (.accdb, .mdb, .sqlite, .duckdb)";
pub const open = "Abrir...";
pub const export_button = "Exportar...";
pub const no_db = "Nenhum banco aberto";
pub const filter_tables = "Filtrar {d} tabelas";
pub const filter_tables_one = "Filtrar {d} tabela";
pub const search_rule = "Todas as palavras, em qualquer ordem, na mesma célula; ignora maiúsculas e acentos";
pub const col_table = "Tabela";
pub const col_rows = "Linhas";
pub const tab_data = "Dados";
pub const tab_schema = "Schema";
pub const tab_sql = "SQL";
pub const select_table = "Selecione uma tabela";
pub const search_all = "Pesquisar em todas as tabelas";
pub const search_table = "Pesquisar na tabela atual {s}";
pub const search_back = "Voltar à lista de todas as tabelas";
pub const columns_button = "Colunas";
pub const columns_tip = "Pesquisa e exportação usam todas as colunas";
pub const rows_label = "Linhas";
pub const rows_fit = "Ajustar à janela";
pub const rows_showing = "{s}: mostrando {d} de {d} linhas";
pub const rows_showing_one = "{s}: mostrando {d} de {d} linha";
pub const rows_showing_found = "{s}: mostrando {d} de {d} linhas encontradas";
pub const empty_no_rows = "Esta tabela não tem linhas.";
pub const empty_no_match = "Nenhuma linha corresponde.";
pub const rows_page = "{s}: linhas {d} a {d} de {d}";
pub const row_only = "{s}: linha 1 de 1";
pub const rows_page_found = "{s}: linhas {d} a {d} de {d} encontradas";
pub const row_only_found = "{s}: linha 1 de 1 encontrada";
pub const page_prev = "Anterior";
pub const page_next = "Próxima";
pub const hidden_cols = "{d} colunas ocultas";
pub const hidden_cols_one = "{d} coluna oculta";
pub const filters_label = "Filtros:";
pub const remove_filter = "Remover este filtro";
pub const clear_filters = "Limpar filtros";
pub const run = "Executar";
pub const templates = "Modelos...";
pub const tpl_preview = "Ver primeiras linhas";
pub const tpl_filter = "Filtrar por texto";
pub const tpl_sort = "Ordenar por coluna";
pub const tpl_count = "Contar por valor";
pub const tpl_duplicates = "Valores repetidos";
pub const tpl_distinct = "Valores únicos";
pub const tpl_empty = "Contar vazios ou nulos";
pub const tpl_word_table = "tabela";
pub const tpl_word_column = "coluna";
pub const tpl_word_text = "texto";
pub const tpl_word_empty = "vazios";
pub const sql_hint = "SELECT * FROM ...";
pub const rows_match = "{d} de {d} linhas encontradas";
pub const rows_match_one = "{d} de {d} linha encontrada";
pub const schema_column = "Coluna";
pub const schema_type = "Tipo";
pub const schema_null = "Aceita nulo";
pub const schema_key = "Chave primária";
pub const null_text = "NULL";
pub const yes = "Sim";
pub const no = "Não";
pub const scope_table = "Tabela atual";
pub const scope_all = "Todas as tabelas";
pub const scope_label = "Pesquisar em";
pub const global_found = "{d} tabelas com linhas que contêm \"{s}\"";
pub const global_found_one = "{d} tabela com linhas que contêm \"{s}\"";

// menus da grade e dialogo Colunas
pub const filter_by_value = "Filtrar por este valor";
pub const copy_value = "Copiar valor";
pub const copy_row = "Copiar linha";
pub const copy_row_header = "Copiar linha com cabeçalho";
pub const copied_value = "Valor copiado";
pub const copied_row = "Linha copiada";
pub const copied_row_header = "Linha com cabeçalho copiada";
pub const copied_hits = "{d} linhas copiadas";
pub const copied_hits_one = "{d} linha copiada";
pub const copied_terms = "{d} termos copiados";
pub const copied_terms_one = "{d} termo copiado";
pub const copied_log = "Log copiado";
pub const copied_status = "Texto da barra de status copiado";
pub const fit_column = "Ajustar coluna";
pub const fit_all_columns = "Ajustar todas as colunas";
pub const hide_column = "Ocultar esta coluna";
pub const show_all_columns = "Mostrar todas as colunas";
pub const show_all = "Mostrar todas";
pub const hide_all = "Ocultar todas";
pub const columns_title = "Colunas de {s}";
pub const sql_result = "Resultado SQL";
pub const mark_tip = "Marcar linhas";
pub const marked_count = ", {d} marcadas";
pub const marked_count_one = ", {d} marcada";
pub const only_marked = "Só as marcadas";
pub const menu_mark = "Marcar ou desmarcar linha";
pub const menu_unmark_all = "Desmarcar todas as linhas";
pub const ctx_export_marked = "Exportar linhas marcadas";
pub const key_space = "Espaço";
pub const fmt_csv = "CSV...";
pub const fmt_xlsx = "Excel (.xlsx)...";
pub const fmt_sqlite = "SQLite (.sqlite)...";
pub const fmt_duckdb = "DuckDB (.duckdb)...";

// aba Pesquisa Avançada (pesquisa de termos)
pub const tab_terms = "Pesquisa Avançada";
pub const terms_mode = "{s} · {s} · {s}";
pub const match_whole = "Exato";
pub const match_contains = "Contém";
pub const match_tip = "Exato: a célula inteira é igual ao termo. Contém: a célula contém o termo. Maiúsculas, acentos e espaços nas pontas não contam.";
pub const terms_help = "Um termo por linha; Ctrl+Enter nova linha";
pub const terms_how = "Como a pesquisa compara";
pub const terms_rule_whole = "Exato: a célula inteira é igual ao termo";
pub const terms_rule_contains = "Contém: a célula contém o termo";
pub const terms_finds = "encontra: {s}";
pub const terms_misses = "não encontra: {s}";
pub const terms_text_cell = "{s} (texto)";
pub const terms_col_mode = "Modo";
pub const terms_col_term = "Termo";
pub const terms_col_finds = "Encontra";
pub const terms_col_misses = "Não encontra";
pub const terms_how_lines = "Cada linha da caixa é um termo; maiúsculas, acentos e espaços nas pontas não contam.";
pub const terms_how_ignored = "Linhas em branco e linhas só com \"-\" ficam de fora (Preferências...).";
pub const terms_how_numbers = "Exato com número: o termo vale como número nas colunas numéricas (1.234,5 e 1,234.5 = 1234,5); nas colunas de texto, compara o texto.";
pub const terms_how_where = "Todas as colunas de todas as tabelas (ou só da tabela atual, nas Preferências...).";
pub const terms_in_mode = " ({s})";
pub const terms_new_search = "Nova pesquisa";
pub const terms_in_results = "No resultado";
pub const terms_more = "(+{d} termos)";
pub const terms_more_one = "(+{d} termo)";
pub const terms_step_tip = "Etapa {d} ({s}) — clique para editar";
pub const terms_step_remove = "Remover etapa {d}";
pub const terms_ask_export = "Exportar todas as linhas encontradas ou só as {d} marcadas?";
pub const terms_ask_export_one = "Exportar todas as linhas encontradas ou só a {d} marcada?";
pub const terms_ask_copy = "Copiar todas as linhas encontradas desta tabela ou só as {d} marcadas?";
pub const terms_ask_copy_one = "Copiar todas as linhas encontradas desta tabela ou só a {d} marcada?";
pub const terms_all_found = "Todas as encontradas";
pub const terms_marked_rows = "Só as {d} marcadas";
pub const terms_marked_rows_one = "Só a {d} marcada";
pub const terms_unmark = "Desmarcar todas";
pub const menu_term_match = "Comparação dos termos";
pub const terms_run = "Pesquisar termos";
pub const terms_search = "Pesquisar";
pub const copy_rows = "Copiar Dados";
pub const terms_clear = "Limpar";
pub const terms_preferences = "Preferências...";
pub const terms_prefs_title = "Preferências desta pesquisa";
pub const terms_input_lines = "Linhas da entrada";
pub const terms_ignore_blank = "Ignorar linhas em branco";
pub const terms_ignore_dash = "Ignorar linhas só com \"-\"";
pub const prefs_title = "Preferências";
pub const prefs_general = "Geral";
pub const prefs_rows = "Linhas padrão";
pub const prefs_default_dir = "Pasta padrão para abrir bancos";
pub const prefs_choose = "Escolher...";
pub const terms_lines = "{d} linhas de entrada";
pub const terms_lines_one = "{d} linha de entrada";
pub const terms_summary = "{s}: {s} em {s}";
pub const terms_only_in = " (só em {s})";
pub const terms_found = "Encontrados ({d} de {d} termos)";
pub const terms_found_one = "Encontrados ({d} de {d} termo)";
pub const terms_found_title = "Encontrados ({d})";
pub const terms_rows = "{d} linhas";
pub const terms_rows_one = "{d} linha";
pub const terms_tables = "{d} tabelas";
pub const terms_tables_one = "{d} tabela";
pub const terms_progress = "Pesquisando termos: tabela {d} de {d} ({s})";
pub const not_found_title = "Não encontrados ({d})";
pub const copy_hits = "Copiar as linhas encontradas desta tabela";
pub const export_terms = "Relatório da Pesquisa Avançada";
pub const overwrite_many = "{d} arquivos já existem nesta pasta. Substituir?";
pub const overwrite_many_one = "{d} arquivo já existe nesta pasta. Substituir?";
pub const find_column = "Filtrar colunas";
pub const columns_shown = "{d} de {d} visíveis";

// menus
pub const menu_file = "Arquivo";
pub const menu_open = "Abrir...";
pub const menu_open_typed = "Abrir o caminho digitado";
pub const menu_reopen = "Reabrir";
pub const menu_save = "Salvar";
pub const menu_save_as = "Salvar como...";
pub const menu_export = "Exportar";
pub const menu_close = "Fechar";
pub const menu_exit = "Sair";
pub const menu_view = "Exibir";
pub const menu_log = "Log";
pub const menu_settings = "Configurações";
pub const menu_theme = "Tema";
pub const theme_system = "Sistema";
pub const theme_light = "Claro";
pub const theme_dark = "Escuro";
pub const menu_language = "Idioma";
pub const menu_search_scope = "Escopo padrão da busca";
pub const menu_show_null = "Exibir NULL";
pub const menu_preferences = "Preferências...";
pub const menu_help = "Ajuda";
pub const menu_about = "Sobre o mdb2sql";
pub const export_table = "Tabela atual";
pub const export_marked = "Linhas marcadas";
pub const export_schema = "Schema da tabela atual";
pub const export_dbschema = "Schema do banco";
pub const export_all_csv = "Todas as tabelas em CSV (um arquivo por tabela)...";
pub const export_result = "Resultado do SQL";
pub const export_global = "Resultado da busca em todas as tabelas (Excel)...";
pub const export_whole_db = "Banco inteiro";
pub const menu_edit = "Editar";
pub const menu_copy_log = "Copiar todo o Log";
pub const menu_search = "Pesquisar";
pub const menu_search_in = "Pesquisar em";
pub const menu_only_marked = "Só as linhas marcadas";
pub const menu_goto_tables = "Ir para a lista de tabelas";
pub const fav_add = "Favoritar";
pub const fav_remove = "Desfavoritar";
pub const fav_toggle = "Favoritar ou desfavoritar tabela";
pub const menu_run_sql = "Executar SQL";
pub const export_ask = "Exportar a tabela inteira ou só as {d} linhas encontradas?";
pub const export_ask_one = "Exportar a tabela inteira ou só a {d} linha encontrada?";
pub const export_whole = "Tabela inteira";
pub const export_found = "Só as {d} linhas encontradas";
pub const export_found_one = "Só a {d} linha encontrada";
pub const wide_title = "Inteiro fora do limite do SQLite";
pub const wide_ask = "O SQLite aceita inteiros de até 64 bits. {d} valores não cabem:";
pub const wide_ask_one = "O SQLite aceita inteiros de até 64 bits. {d} valor não cabe:";
pub const wide_more = "e mais {d} colunas";
pub const wide_more_one = "e mais {d} coluna";
pub const wide_limit = "Gravar o maior valor";
pub const wide_text = "Gravar como texto";

// Sobre
pub const about_title = "Sobre o mdb2sql";
pub const about_version = "Versão {s} - commit {s}";
pub const about_version_dev = "Versão {s} - dev";
pub const about_tools = "Ferramentas: SQLite {s}, DuckDB {s}, mdbtools {s}";
pub const about_odbc = "Suporte ao driver ODBC, caso instalado.";
pub const about_author_line = "Autor: {s}";
pub const about_license_line = "Licença: GPLv2";
pub const about_open_browser = "Abrir no navegador padrão";

// botoes comuns
pub const close = "Fechar";
pub const cancel = "Cancelar";
pub const copy = "Copiar";
pub const copy_all = "Copiar tudo";

// SQLite convertido, Salvar e Sair
pub const converted_title = "Banco não salvo"; // dono 16/12 16h30 (opcao 3)
pub const exit_text = "Salvar o SQLite convertido de {s} antes de sair?";
pub const btn_save = "Salvar";
pub const btn_back = "Voltar";
pub const btn_exit = "Sair";
pub const log_discarded = "SQLite convertido de {s} descartado";
pub const export_run_title = "Exportação em andamento";
pub const export_run_text = "Sair cancela a exportação de {s}.";
pub const save_title = "Salvar como SQLite, DuckDB ou Excel (arquivos .mdb e .accdb não podem ser gravados)";
pub const copy_name = "{s} (cópia)";
pub const converted_reused = "{s}: aberto o {s} salvo dele ({s})";
pub const converted_saved = "SQLite salvo: {s}";
pub const log_stale_removed = "{d} arquivos convertidos de uma sessão anterior removidos";
pub const log_stale_removed_one = "{d} arquivo convertido de uma sessão anterior removido";

// janela Log
pub const log_title = "Log";
pub const log_hide = "Recolher o log";
pub const log_show = "Mostrar o log";
pub const log_unread = "{d} erros ou avisos não lidos";
pub const log_unread_one = "{d} erro ou aviso não lido";

// trabalho em andamento
pub const busy_converting = "Convertendo {s}";
pub const busy_opening = "Abrindo: {s}";
pub const busy_loading = "Carregando {s}";
pub const busy_running = "Executando a consulta";
pub const busy_searching = "Pesquisando todas as tabelas";
pub const export_running = "Exportando para {s}";
pub const save_running = "Salvando em {s}";
pub const progress_overlay = "{d} / {d} {s}";
pub const unit_tables = "tabelas";
pub const unit_tables_one = "tabela";
pub const unit_rows = "linhas";
pub const unit_rows_one = "linha";

// linha de status
pub const status_loaded = "Aberto: {s} ({d} tabelas)";
pub const status_loaded_one = "Aberto: {s} ({d} tabela)";
pub const source_via = "Aberto via {s}";
pub const source_via_converted = "Aberto via {s}, convertido para SQLite";
pub const source_tip = "Leitor usado para abrir o arquivo";
pub const status_closed = "Fechado: {s}";
pub const status_exported = "{d} {s} exportadas para {s}{s}{s}";
pub const status_exported_one = "{d} {s} exportada para {s}{s}{s}";
pub const export_cut_cells = " | {d} células cortadas em 32.767 caracteres";
pub const export_cut_cols = " | {d} colunas além da 16.384ª ficaram de fora";
pub const sql_more_rows = "{d}+ linhas"; // 1.5.3: "100+ linhas, 3 colunas" no limite, nas 4
pub const sql_rows = "{d} linhas";
pub const sql_rows_one = "{d} linha";
pub const sql_cols = "{d} colunas";
pub const sql_cols_one = "{d} coluna";
pub const log_sql_done = "SQL: {s} em {d} ms";
pub const source_access_odbc = "Access ODBC";
pub const source_access_mdbtools = "mdbtools";

// erros
pub const canceled = "Cancelado";
pub const terms_canceled = "Pesquisa cancelada";
pub const open_canceled = "Abertura cancelada: {s}";
pub const cancel_open_ask = "Cancelar a abertura de {s}?";
pub const export_canceled = "Exportação cancelada: {s} não foi gravado";
pub const err_open = "Não foi possível abrir o arquivo: {s}";
pub const err_extension = "Formato de banco não suportado: {s}";
pub const err_cannot_write = "Não foi possível gravar o arquivo: ele está aberto em outro programa ou a pasta é somente leitura";
pub const err_old_kept = "Os arquivos antigos estão em {s}";
pub const why_not_found = "arquivo não encontrado";
pub const why_locked = "o arquivo está aberto em outro programa ou a pasta é somente leitura";
pub const why_memory = "memória insuficiente";
pub const err_generic = "Erro: {s}";
pub const err_sql = "Erro na consulta SQL: {s}";
pub const sql_read_only = "A aba SQL só lê o banco: este comando não é permitido";
pub const err_db = "Erro no banco: {s}";
pub const err_plain = "{s}";
pub const err_worker = "Não foi possível iniciar a tarefa em segundo plano: {s}";
pub const err_settings = "Não foi possível salvar as configurações: {s}";
pub const err_choose_other = "Escolha outro arquivo: este é o banco que está aberto";
pub const err_table_name_long = "Nome de tabela longo demais";
pub const err_save_sqlite = "Não foi possível salvar o arquivo SQLite: {s}";
pub const err_no_dialog = "Diálogo de arquivos indisponível (falta o zenity): digite o caminho na caixa";
pub const err_file_not_found = "Arquivo não encontrado: {s}";
pub const err_reader_name = "MDB2SQL_ACCESS_READER deve ser odbc, mdbtools ou auto";
pub const err_reader_forced = "O leitor do Access definido em MDB2SQL_ACCESS_READER não está disponível neste computador";
pub const err_no_reader = "Não é possível abrir arquivos Access: falta a pasta mdbtools ao lado do programa";
pub const err_temp_dir = "Não foi possível criar a pasta temporária {s} ({s})";
pub const err_tool_run = "{s} não pôde ser executado: {s}";
pub const err_tool_failed = "{s} falhou: {s}";
pub const err_export_table = "mdb-export falhou na tabela {s}";
pub const err_sqlite_missing = "Suporte a SQLite ausente: sqlite_scanner.duckdb_extension não está ao lado do programa";
pub const err_internal = "Erro interno, o programa será fechado:\n{s}";
pub const err_start = "O MDB2SQL não pôde iniciar: {s}{s}";
pub const err_opengl = "\nO driver de vídeo precisa suportar OpenGL 3.3 (área de trabalho remota ou máquina virtual sem 3D podem não suportar).";

// modo de exibicao no Linux (X11 primeiro, Wayland como reserva)
pub const display_title = "Modo de exibição";
pub const display_headline = "X11 indisponível; usando Wayland.";
pub const display_no_server = "Servidor X não definido (DISPLAY)";
pub const display_not_installed = "{s} não instalada";
pub const display_help = "Ajuda";
pub const display_none = "mdb2sql: não foi possível abrir a janela: nem X11 nem Wayland disponíveis ({t}). Ajuda: {s}\n";
pub const ok = "OK";

// dialogos de abrir e salvar
pub const open_title = "Abrir banco de dados";
pub const dlg_databases = "Todos os bancos";
pub const dlg_all_files = "Todos os arquivos";

// ajuda da linha de comando (caixa de mensagem)
pub const usage =
    \\uso: mdb2sql-zig [arquivo.accdb|.mdb|.sqlite|.sqlite3|.db|.duckdb] [--table NOME] [--sql "SELECT ..."]
    \\                 [--search TEXTO] [--cell LINHA,COLUNA] [--theme system|dark|light] [--lang en|pt_br|es]
    \\                 [--about] [--menu NOME] [--export TIPO]
    \\  sem arquivo: a variável de ambiente MDB2SQL_DB_PATH, se existir
    \\  MDB2SQL_ACCESS_READER=odbc|mdbtools força o leitor de arquivos .accdb/.mdb
    \\  as opções definem o estado inicial: tabela selecionada, SQL a executar, pesquisa da aba Dados,
    \\  célula selecionada com o menu de cópia aberto, cores e idioma (só nesta execução),
    \\  Sobre aberto, um menu aberto (File, Edit, View, Settings, Help, Export)
    \\  --export db_sqlite|db_xlsx|db_duckdb|table_csv|table_xlsx|table_sqlite|table_duckdb
    \\           result_csv|result_xlsx|result_sqlite|result_duckdb
    \\  abre o diálogo de salvar dessa exportação quando o arquivo é carregado
    \\
;
