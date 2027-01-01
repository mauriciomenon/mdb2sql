// Espanol. Mismas claves que en.zig; los textos con {..} reciben los mismos argumentos en el mismo orden.

// ventana principal
pub const path_hint = "archivo de base de datos (.accdb, .mdb, .sqlite, .duckdb)";
pub const open = "Abrir...";
pub const export_button = "Exportar...";
pub const no_db = "Ninguna base de datos abierta";
pub const filter_tables = "Filtrar {d} tablas";
pub const filter_tables_one = "Filtrar {d} tabla";
pub const search_rule = "Todas las palabras, en cualquier orden, en la misma celda; ignora mayúsculas y acentos";
pub const col_table = "Tabla";
pub const col_rows = "Filas";
pub const tab_data = "Datos";
pub const tab_schema = "Schema";
pub const tab_sql = "SQL";
pub const select_table = "Seleccione una tabla";
pub const search_all = "Buscar en todas las tablas";
pub const search_table = "Buscar en la tabla actual {s}";
pub const search_back = "Volver a la lista de todas las tablas";
pub const columns_button = "Columnas";
pub const columns_tip = "La búsqueda y la exportación usan todas las columnas";
pub const rows_label = "Filas";
pub const rows_fit = "Ajustar a la ventana";
pub const rows_showing = "{s}: mostrando {d} de {d} filas";
pub const rows_showing_one = "{s}: mostrando {d} de {d} fila";
pub const rows_showing_found = "{s}: mostrando {d} de {d} filas encontradas";
pub const empty_no_rows = "Esta tabla no tiene filas.";
pub const empty_no_match = "Ninguna fila coincide.";
pub const rows_page = "{s}: filas {d} a {d} de {d}";
pub const row_only = "{s}: fila 1 de 1";
pub const rows_page_found = "{s}: filas {d} a {d} de {d} encontradas";
pub const row_only_found = "{s}: fila 1 de 1 encontrada";
pub const page_prev = "Anterior";
pub const page_next = "Siguiente";
pub const hidden_cols = "{d} columnas ocultas";
pub const hidden_cols_one = "{d} columna oculta";
pub const filters_label = "Filtros:";
pub const remove_filter = "Quitar este filtro";
pub const clear_filters = "Quitar filtros";
pub const run = "Ejecutar";
pub const templates = "Plantillas...";
pub const tpl_preview = "Ver primeras filas";
pub const tpl_filter = "Filtrar por texto";
pub const tpl_sort = "Ordenar por columna";
pub const tpl_count = "Contar por valor";
pub const tpl_duplicates = "Valores repetidos";
pub const tpl_distinct = "Valores únicos";
pub const tpl_empty = "Contar vacíos o nulos";
pub const tpl_word_table = "tabla";
pub const tpl_word_column = "columna";
pub const tpl_word_text = "texto";
pub const tpl_word_empty = "vacíos";
pub const sql_hint = "SELECT * FROM ...";
pub const rows_match = "{d} de {d} filas coinciden";
pub const rows_match_one = "{d} de {d} fila coincide";
pub const schema_column = "Columna";
pub const schema_type = "Tipo";
pub const schema_null = "Admite nulo";
pub const schema_key = "Clave primaria";
pub const null_text = "NULL";
pub const yes = "Sí";
pub const no = "No";
pub const scope_table = "Tabla actual";
pub const scope_all = "Todas las tablas";
pub const scope_label = "Buscar en";
pub const global_found = "{d} tablas con filas que contienen \"{s}\"";
pub const global_found_one = "{d} tabla con filas que contienen \"{s}\"";

// menus de la grilla y dialogo Columnas
pub const filter_by_value = "Filtrar por este valor";
pub const copy_value = "Copiar valor";
pub const copy_row = "Copiar fila";
pub const copy_row_header = "Copiar fila con encabezado";
pub const copied_value = "Valor copiado";
pub const copied_row = "Fila copiada";
pub const copied_row_header = "Fila con encabezado copiada";
pub const copied_hits = "{d} filas copiadas";
pub const copied_hits_one = "{d} fila copiada";
pub const copied_terms = "{d} términos copiados";
pub const copied_terms_one = "{d} término copiado";
pub const copied_log = "Log copiado";
pub const copied_status = "Texto de la barra de estado copiado";
pub const fit_column = "Ajustar columna";
pub const fit_all_columns = "Ajustar todas las columnas";
pub const hide_column = "Ocultar esta columna";
pub const show_all_columns = "Mostrar todas las columnas";
pub const show_all = "Mostrar todas";
pub const hide_all = "Ocultar todas";
pub const columns_title = "Columnas de {s}";
pub const mark_tip = "Marcar filas";
pub const marked_count = ", {d} marcadas";
pub const marked_count_one = ", {d} marcada";
pub const only_marked = "Solo las marcadas";
pub const menu_mark = "Marcar o desmarcar fila";
pub const menu_unmark_all = "Desmarcar todas las filas";
pub const ctx_export_marked = "Exportar filas marcadas";
pub const key_space = "Espacio";
pub const fmt_csv = "CSV...";
pub const fmt_xlsx = "Excel (.xlsx)...";
pub const fmt_sqlite = "SQLite (.sqlite)...";
pub const fmt_duckdb = "DuckDB (.duckdb)...";

// pestaña Términos (búsqueda de términos)
pub const tab_terms = "Búsqueda Avanzada";
pub const terms_mode = "{s} · {s} · {s}";
pub const match_whole = "Exacto";
pub const match_contains = "Contiene";
pub const match_tip = "Exacto: la celda entera es igual al término. Contiene: la celda contiene el término. Mayúsculas, acentos y espacios en los extremos no cuentan.";
pub const terms_help = "Un término por línea; Ctrl+Enter nueva línea";
pub const terms_how = "Cómo compara la búsqueda";
pub const terms_rule_whole = "Exacto: la celda entera es igual al término";
pub const terms_rule_contains = "Contiene: la celda contiene el término";
pub const terms_finds = "halla: {s}";
pub const terms_misses = "no halla: {s}";
pub const terms_text_cell = "{s} (texto)";
pub const terms_col_mode = "Modo";
pub const terms_col_term = "Término";
pub const terms_col_finds = "Halla";
pub const terms_col_misses = "No halla";
pub const terms_how_lines = "Cada línea del cuadro es un término; mayúsculas, acentos y espacios en los extremos no cuentan.";
pub const terms_how_ignored = "Las líneas en blanco y las líneas solo con \"-\" quedan fuera (Preferencias...).";
pub const terms_how_numbers = "Exacto con número: el término vale como número en las columnas numéricas (1.234,5 y 1,234.5 = 1234,5); en las columnas de texto, compara el texto.";
pub const terms_how_where = "Todas las columnas de todas las tablas (o solo de la tabla actual, en Preferencias...).";
pub const terms_in_mode = " ({s})";
pub const terms_new_search = "Nueva búsqueda";
pub const terms_in_results = "En el resultado";
pub const terms_more = "(+{d} términos)";
pub const terms_more_one = "(+{d} término)";
pub const terms_step_tip = "Etapa {d} ({s}) — clic para editar";
pub const terms_step_remove = "Quitar etapa {d}";
pub const terms_ask_export = "¿Exportar todas las filas encontradas o solo las {d} marcadas?";
pub const terms_ask_export_one = "¿Exportar todas las filas encontradas o solo la {d} marcada?";
pub const terms_ask_copy = "¿Copiar todas las filas encontradas de esta tabla o solo las {d} marcadas?";
pub const terms_ask_copy_one = "¿Copiar todas las filas encontradas de esta tabla o solo la {d} marcada?";
pub const terms_all_found = "Todas las encontradas";
pub const terms_marked_rows = "Solo las {d} marcadas";
pub const terms_marked_rows_one = "Solo la {d} marcada";
pub const terms_unmark = "Desmarcar todas";
pub const menu_term_match = "Comparación de términos";
pub const terms_run = "Buscar términos";
pub const terms_search = "Buscar";
pub const copy_rows = "Copiar Datos";
pub const terms_clear = "Limpiar";
pub const terms_preferences = "Preferencias...";
pub const terms_prefs_title = "Preferencias de esta búsqueda";
pub const terms_input_lines = "Líneas de entrada";
pub const terms_ignore_blank = "Ignorar líneas en blanco";
pub const terms_ignore_dash = "Ignorar líneas solo con \"-\"";
pub const prefs_title = "Preferencias";
pub const prefs_general = "General";
pub const prefs_rows = "Filas predeterminadas";
pub const prefs_default_dir = "Carpeta predeterminada para abrir bases";
pub const prefs_choose = "Elegir...";
pub const terms_lines = "{d} líneas de entrada";
pub const terms_lines_one = "{d} línea de entrada";
pub const terms_summary = "{s}: {s} en {s}";
pub const terms_only_in = " (solo en {s})";
pub const terms_found = "Encontrados ({d} de {d} términos)";
pub const terms_found_one = "Encontrados ({d} de {d} término)";
pub const terms_found_title = "Encontrados ({d})";
pub const terms_rows = "{d} filas";
pub const terms_rows_one = "{d} fila";
pub const terms_tables = "{d} tablas";
pub const terms_tables_one = "{d} tabla";
pub const terms_progress = "Buscando términos: tabla {d} de {d} ({s})";
pub const not_found_title = "No encontrados ({d})";
pub const copy_hits = "Copiar las filas encontradas en esta tabla";
pub const export_terms = "Informe de la Búsqueda Avanzada";
pub const overwrite_many = "{d} archivos ya existen en esta carpeta. ¿Reemplazarlos?";
pub const overwrite_many_one = "{d} archivo ya existe en esta carpeta. ¿Reemplazarlo?";
pub const sql_result = "Resultado SQL";
pub const find_column = "Filtrar columnas";
pub const columns_shown = "{d} de {d} visibles";

// menus
pub const menu_file = "Archivo";
pub const menu_open = "Abrir...";
pub const menu_open_typed = "Abrir la ruta escrita";
pub const menu_reopen = "Reabrir";
pub const menu_save = "Guardar";
pub const menu_save_as = "Guardar como...";
pub const menu_export = "Exportar";
pub const menu_close = "Cerrar";
pub const menu_exit = "Salir";
pub const menu_view = "Ver";
pub const menu_log = "Log";
pub const menu_settings = "Configuración";
pub const menu_theme = "Tema";
pub const theme_system = "Sistema";
pub const theme_light = "Claro";
pub const theme_dark = "Oscuro";
pub const menu_language = "Idioma";
pub const menu_search_scope = "Alcance predeterminado de la búsqueda";
pub const menu_show_null = "Mostrar NULL";
pub const menu_preferences = "Preferencias...";
pub const menu_help = "Ayuda";
pub const menu_about = "Acerca de mdb2sql";
pub const export_table = "Tabla actual";
pub const export_marked = "Filas marcadas";
pub const export_schema = "Schema de la tabla actual";
pub const export_dbschema = "Schema de la base de datos";
pub const export_all_csv = "Todas las tablas a CSV (un archivo por tabla)...";
pub const export_result = "Resultado del SQL";
pub const export_global = "Resultado de la búsqueda en todas las tablas (Excel)...";
pub const export_whole_db = "Base de datos entera";
pub const menu_edit = "Editar";
pub const menu_copy_log = "Copiar todo el log";
pub const menu_search = "Buscar";
pub const menu_search_in = "Buscar en";
pub const menu_only_marked = "Solo las filas marcadas";
pub const menu_goto_tables = "Ir a la lista de tablas";
pub const fav_add = "Añadir a favoritas";
pub const fav_remove = "Quitar de favoritas";
pub const fav_toggle = "Marcar o desmarcar tabla favorita";
pub const menu_run_sql = "Ejecutar SQL";
pub const export_ask = "¿Exportar la tabla entera o solo las {d} filas encontradas?";
pub const export_ask_one = "¿Exportar la tabla entera o solo la {d} fila encontrada?";
pub const export_whole = "Tabla entera";
pub const export_found = "Solo las {d} filas encontradas";
pub const export_found_one = "Solo la {d} fila encontrada";
pub const wide_title = "Entero fuera del límite de SQLite";
pub const wide_ask = "SQLite acepta enteros de hasta 64 bits. {d} valores no caben:";
pub const wide_ask_one = "SQLite acepta enteros de hasta 64 bits. {d} valor no cabe:";
pub const wide_more = "y {d} columnas más";
pub const wide_more_one = "y {d} columna más";
pub const wide_limit = "Guardar el mayor valor";
pub const wide_text = "Guardar como texto";

// Acerca de
pub const about_title = "Acerca de mdb2sql";
pub const about_version = "Versión {s} - commit {s}";
pub const about_version_dev = "Versión {s} - dev";
pub const about_tools = "Herramientas: SQLite {s}, DuckDB {s}, mdbtools {s}";
pub const about_odbc = "Soporte del controlador ODBC, si está instalado.";
pub const about_author_line = "Autor: {s}";
pub const about_license_line = "Licencia: GPLv2";
pub const about_open_browser = "Abrir en el navegador predeterminado";

// botones comunes
pub const close = "Cerrar";
pub const cancel = "Cancelar";
pub const copy = "Copiar";
pub const copy_all = "Copiar todo";

// SQLite convertido, Guardar y Salir
pub const converted_title = "Base de datos no guardada"; // dono 16/12 16h30 (opcao 3)
pub const exit_text = "¿Guardar el SQLite convertido de {s} antes de salir?";
pub const btn_save = "Guardar";
pub const btn_back = "Volver";
pub const btn_exit = "Salir";
pub const log_discarded = "SQLite convertido de {s} descartado";
pub const export_run_title = "Exportación en curso";
pub const export_run_text = "Salir cancela la exportación de {s}.";
pub const save_title = "Guardar como SQLite, DuckDB o Excel (los archivos .mdb y .accdb no se pueden escribir)";
pub const copy_name = "{s} (copia)";
pub const converted_reused = "{s}: abierto el {s} guardado de él ({s})";
pub const converted_saved = "SQLite guardado: {s}";
pub const log_stale_removed = "{d} archivos convertidos de una sesión anterior eliminados";
pub const log_stale_removed_one = "{d} archivo convertido de una sesión anterior eliminado";

// ventana Registro
pub const log_title = "Log";
pub const log_hide = "Contraer el log";
pub const log_show = "Mostrar el log";
pub const log_unread = "{d} errores o advertencias sin leer";
pub const log_unread_one = "{d} error o advertencia sin leer";

// trabajo en curso
pub const busy_converting = "Convirtiendo {s}";
pub const busy_opening = "Abriendo: {s}";
pub const busy_loading = "Cargando {s}";
pub const busy_running = "Ejecutando la consulta";
pub const busy_searching = "Buscando en todas las tablas";
pub const export_running = "Exportando a {s}";
pub const save_running = "Guardando en {s}";
pub const progress_overlay = "{d} / {d} {s}";
pub const unit_tables = "tablas";
pub const unit_tables_one = "tabla";
pub const unit_rows = "filas";
pub const unit_rows_one = "fila";

// linea de estado
pub const status_loaded = "Abierto: {s} ({d} tablas)";
pub const status_loaded_one = "Abierto: {s} ({d} tabla)";
pub const source_via = "Abierto con {s}";
pub const source_via_converted = "Abierto con {s}, convertido a SQLite";
pub const source_tip = "Lector usado para abrir el archivo";
pub const status_closed = "Cerrado: {s}";
pub const status_exported = "{d} {s} exportadas a {s}{s}{s}";
pub const status_exported_one = "{d} {s} exportada a {s}{s}{s}";
pub const export_cut_cells = " | {d} celdas cortadas a 32.767 caracteres";
pub const export_cut_cols = " | {d} columnas después de la 16.384 quedaron fuera";
pub const sql_more_rows = "{d}+ filas"; // 1.5.3: "100+ linhas, 3 colunas" no limite, nas 4
pub const sql_rows = "{d} filas";
pub const sql_rows_one = "{d} fila";
pub const sql_cols = "{d} columnas";
pub const sql_cols_one = "{d} columna";
pub const log_sql_done = "SQL: {s} en {d} ms";
pub const source_access_odbc = "Access ODBC";
pub const source_access_mdbtools = "mdbtools";

// errores
pub const canceled = "Cancelado";
pub const terms_canceled = "Búsqueda cancelada";
pub const open_canceled = "Apertura cancelada: {s}";
pub const cancel_open_ask = "¿Cancelar la apertura de {s}?";
pub const export_canceled = "Exportación cancelada: {s} no se escribió";
pub const err_open = "No se pudo abrir el archivo: {s}";
pub const err_extension = "Formato de base de datos no compatible: {s}";
pub const err_cannot_write = "No se puede escribir el archivo: está abierto en otro programa o la carpeta es de solo lectura";
pub const err_old_kept = "Los archivos antiguos están en {s}";
pub const why_not_found = "archivo no encontrado";
pub const why_locked = "el archivo está abierto en otro programa o la carpeta es de solo lectura";
pub const why_memory = "memoria insuficiente";
pub const err_generic = "Error: {s}";
pub const err_sql = "Error en la consulta SQL: {s}";
pub const sql_read_only = "La pestaña SQL solo lee la base de datos: este comando no está permitido";
pub const err_db = "Error de la base de datos: {s}";
pub const err_plain = "{s}";
pub const err_worker = "No se pudo iniciar la tarea en segundo plano: {s}";
pub const err_settings = "No se pudo guardar la configuración: {s}";
pub const err_choose_other = "Elija otro archivo: este es la base de datos abierta";
pub const err_table_name_long = "Nombre de tabla demasiado largo";
pub const err_save_sqlite = "No se pudo guardar el archivo SQLite: {s}";
pub const err_no_dialog = "Diálogo de archivos no disponible (falta zenity): escriba la ruta en el cuadro";
pub const err_file_not_found = "Archivo no encontrado: {s}";
pub const err_reader_name = "MDB2SQL_ACCESS_READER debe ser odbc, mdbtools o auto";
pub const err_reader_forced = "El lector de Access definido en MDB2SQL_ACCESS_READER no está disponible en este equipo";
pub const err_no_reader = "No se pueden abrir archivos Access: falta la carpeta mdbtools junto al programa";
pub const err_temp_dir = "No se puede crear la carpeta temporal {s} ({s})";
pub const err_tool_run = "No se pudo ejecutar {s}: {s}";
pub const err_tool_failed = "{s} falló: {s}";
pub const err_export_table = "mdb-export falló en la tabla {s}";
pub const err_sqlite_missing = "Falta el soporte de SQLite: sqlite_scanner.duckdb_extension no está junto al programa";
pub const err_internal = "Error interno, el programa se cerrará:\n{s}";
pub const err_start = "MDB2SQL no pudo iniciar: {s}{s}";
pub const err_opengl = "\nEl controlador de video debe admitir OpenGL 3.3 (un escritorio remoto o una máquina virtual sin 3D puede no admitirlo).";

// modo de visualizacion en Linux (X11 primero, Wayland como reserva)
pub const display_title = "Modo de visualización";
pub const display_headline = "X11 no disponible; usando Wayland.";
pub const display_no_server = "Servidor X no definido (DISPLAY)";
pub const display_not_installed = "{s} no instalada";
pub const display_help = "Ayuda";
pub const display_none = "mdb2sql: no se pudo abrir la ventana: ni X11 ni Wayland están disponibles ({t}). Ayuda: {s}\n";
pub const ok = "Aceptar";

// dialogos de abrir y guardar
pub const open_title = "Abrir base de datos";
pub const dlg_databases = "Todas las bases de datos";
pub const dlg_all_files = "Todos los archivos";

// ayuda de la linea de comandos (cuadro de mensaje)
pub const usage =
    \\uso: mdb2sql-zig [archivo.accdb|.mdb|.sqlite|.sqlite3|.db|.duckdb] [--table NOMBRE] [--sql "SELECT ..."]
    \\                 [--search TEXTO] [--cell FILA,COLUMNA] [--theme system|dark|light] [--lang en|pt_br|es]
    \\                 [--about] [--menu NOMBRE] [--export TIPO]
    \\  sin archivo: la variable de entorno MDB2SQL_DB_PATH, si existe
    \\  MDB2SQL_ACCESS_READER=odbc|mdbtools fuerza el lector de archivos .accdb/.mdb
    \\  las opciones fijan el estado inicial: tabla seleccionada, SQL a ejecutar, búsqueda de la pestaña Datos,
    \\  celda seleccionada con su menú de copia abierto, colores e idioma (solo en esta ejecución),
    \\  Acerca de abierto, un menú abierto (File, Edit, View, Settings, Help, Export)
    \\  --export db_sqlite|db_xlsx|db_duckdb|table_csv|table_xlsx|table_sqlite|table_duckdb
    \\           result_csv|result_xlsx|result_sqlite|result_duckdb
    \\  abre el diálogo de guardar de esa exportación al cargar el archivo
    \\
;
