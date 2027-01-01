// Idiomas da interface: ingles (padrao), portugues do Brasil e espanhol. Um catalogo por idioma em src/lang/,
// todos com as mesmas chaves (conferido em tempo de compilacao e no teste abaixo).
// !T: UI languages. tr("key") / fmt(buf, "key", args) read the catalog of the current language.

const std = @import("std");

pub const Lang = enum { en, pt_br, es };

// Nome de cada idioma no proprio idioma (o menu mostra os tres assim, em qualquer idioma)
pub const names = [_][:0]const u8{ "English", "Português (Brasil)", "Español" };

pub const catalogs = .{ @import("lang/en.zig"), @import("lang/pt_br.zig"), @import("lang/es.zig") };

// Idioma atual. So a thread da UI troca; os trabalhos leem para montar mensagens de erro.
pub var lang: Lang = .en;

fn Catalog(comptime l: Lang) type {
    return catalogs[@backingInt(l)];
}

pub fn tr(comptime key: []const u8) [:0]const u8 {
    return switch (lang) {
        inline else => |l| @field(Catalog(l), key),
    };
}

// Inteiro com o separador de milhar do idioma sempre, como o num do Python: 36,804 (en), 36.804 (pt_br e es). Todo
// inteiro de um texto do catalogo ({d}: sao todos contagens) sai assim, e a lista de tabelas tambem (revisao 30/11)
pub const Grouped = struct {
    n: i128,
    sep: u8,

    pub fn format(g: Grouped, w: *std.Io.Writer) std.Io.Writer.Error!void {
        var digits: [40]u8 = undefined;
        const s = std.fmt.bufPrint(&digits, "{d}", .{@abs(g.n)}) catch unreachable;
        if (g.n < 0) try w.writeByte('-');
        for (s, 0..) |c, i| {
            if (i > 0 and (s.len - i) % 3 == 0) try w.writeByte(g.sep);
            try w.writeByte(c);
        }
    }
};

fn sepOf(comptime l: Lang) u8 {
    return if (l == .en) ',' else '.';
}

pub fn num(buf: []u8, n: anytype) []const u8 {
    return switch (lang) {
        inline else => |l| std.fmt.bufPrint(buf, "{f}", .{Grouped{ .n = n, .sep = sepOf(l) }}) catch buf,
    };
}

fn isInt(comptime T: type) bool {
    return switch (@typeInfo(T)) {
        .int, .comptime_int => true,
        else => false,
    };
}

fn Grouping(comptime Args: type) type {
    const field_types = @typeInfo(Args).@"struct".field_types;
    var types: [field_types.len]type = undefined;
    for (field_types, 0..) |ft, i| types[i] = if (isInt(ft)) Grouped else ft;
    return @Tuple(&types);
}

fn grouped(comptime l: Lang, args: anytype) Grouping(@TypeOf(args)) {
    const info = @typeInfo(@TypeOf(args)).@"struct";
    var out: Grouping(@TypeOf(args)) = undefined;
    inline for (info.field_names, info.field_types, 0..) |name, ft, i| {
        out[i] = if (comptime isInt(ft)) Grouped{ .n = @field(args, name), .sep = sepOf(l) } else @field(args, name);
    }
    return out;
}

// o formato do catalogo com {d} trocado por {f} (o Grouped); mesmo tamanho
fn groupedTemplate(comptime template: []const u8) []const u8 {
    comptime {
        var out: [template.len]u8 = undefined;
        _ = std.mem.replace(u8, template, "{d}", "{f}", &out);
        const final = out;
        return &final;
    }
}

// Texto com argumentos; o formato e o do catalogo (os tres precisam aceitar os mesmos argumentos: o compilador confere)
pub fn fmt(buf: []u8, comptime key: []const u8, args: anytype) []const u8 {
    return fmtIn(lang, buf, key, args);
}

// O mesmo texto noutro idioma (a largura de um botao nos 3 idiomas, com o separador de milhar de cada um)
pub fn fmtIn(in: Lang, buf: []u8, comptime key: []const u8, args: anytype) []const u8 {
    return switch (in) {
        inline else => |l| std.fmt.bufPrint(buf, groupedTemplate(@field(Catalog(l), key)), grouped(l, args)) catch buf,
    };
}

// Texto com contagem e plural certo: a chave `key ++ "_one"` quando n == 1 ("1 tabela"), senao `key` ("2 tabelas");
// as duas recebem os mesmos argumentos
pub fn fmtCount(buf: []u8, comptime key: []const u8, n: u64, args: anytype) []const u8 {
    return fmtCountIn(lang, buf, key, n, args);
}

pub fn fmtCountIn(in: Lang, buf: []u8, comptime key: []const u8, n: u64, args: anytype) []const u8 {
    return if (n == 1) fmtIn(in, buf, key ++ "_one", args) else fmtIn(in, buf, key, args);
}

// Palavra de uma contagem com o plural certo ("1 linha", "2 linhas"): `key ++ "_one"` quando n == 1
pub fn trCount(comptime key: []const u8, n: u64) [:0]const u8 {
    return if (n == 1) tr(key ++ "_one") else tr(key);
}

pub fn fmtCountZ(buf: []u8, comptime key: []const u8, n: u64, args: anytype) [:0]const u8 {
    return if (n == 1) fmtZ(buf, key ++ "_one", args) else fmtZ(buf, key, args);
}

// !T: A system error as a sentence of the catalog (ZI-D5: the Zig error name, in English, was on the screen): file not
// found, open in another program or read-only folder, not enough memory; another one keeps its name (rare).
pub fn errText(err: anyerror) []const u8 {
    return switch (err) {
        error.FileNotFound => tr("why_not_found"),
        error.AccessDenied, error.PermissionDenied, error.FileBusy, error.ReadOnlyFileSystem => tr("why_locked"),
        error.OutOfMemory => tr("why_memory"),
        else => @errorName(err),
    };
}

// Coluna "Aceita nulo" do Esquema: o YES/NO do DuckDB (ou o Sim/Nao de outro idioma, ao trocar o idioma) no idioma
// atual; outro texto volta como veio
pub fn yesNo(v: []const u8) []const u8 {
    if (std.mem.eql(u8, v, "YES")) return tr("yes");
    if (std.mem.eql(u8, v, "NO")) return tr("no");
    inline for (catalogs) |C| {
        if (std.mem.eql(u8, v, C.yes)) return tr("yes");
        if (std.mem.eql(u8, v, C.no)) return tr("no");
    }
    return v;
}

pub fn fmtZ(buf: []u8, comptime key: []const u8, args: anytype) [:0]const u8 {
    return switch (lang) {
        inline else => |l| std.fmt.bufPrintSentinel(buf, groupedTemplate(@field(Catalog(l), key)), grouped(l, args), 0) catch "",
    };
}

// -------------------------------------------------------------------- tests

const t = std.testing;

fn keys(comptime C: type) []const [:0]const u8 {
    return std.meta.declarations(C);
}

test "the three catalogs have the same keys and no empty text" {
    @setEvalBranchQuota(100_000);
    inline for (catalogs) |C| {
        try t.expectEqual(keys(catalogs[0]).len, keys(C).len);
        inline for (comptime keys(catalogs[0])) |d| {
            try t.expect(@hasDecl(C, d));
            const s: []const u8 = @field(C, d);
            try t.expect(s.len > 0);
            // mesmos marcadores {..} nos tres idiomas e na mesma ordem
            const base: []const u8 = @field(catalogs[0], d);
            try t.expectEqual(std.mem.count(u8, base, "{"), std.mem.count(u8, s, "{"));
        }
    }
}

test "plural: every _one key has its plural key with the same arguments, and fmtCount picks by the count" {
    @setEvalBranchQuota(100_000);
    inline for (catalogs) |C| {
        inline for (comptime keys(C)) |d| {
            if (comptime std.mem.endsWith(u8, d, "_one")) {
                const base = d[0 .. d.len - "_one".len];
                try t.expect(@hasDecl(C, base));
                try t.expectEqual(std.mem.count(u8, @field(C, base), "{"), std.mem.count(u8, @field(C, d), "{"));
            }
        }
    }
    defer lang = .en;
    var b: [128]u8 = undefined;
    lang = .pt_br;
    try t.expectEqualStrings("Aberto: a.mdb (1 tabela)", fmtCount(&b, "status_loaded", 1, .{ "a.mdb", 1 }));
    try t.expectEqualStrings("Aberto: a.mdb (3 tabelas)", fmtCount(&b, "status_loaded", 3, .{ "a.mdb", 3 }));
    try t.expectEqualStrings("Aberto: a.mdb (0 tabelas)", fmtCount(&b, "status_loaded", 0, .{ "a.mdb", 0 }));
    lang = .en;
    try t.expectEqualStrings("1 unread error or warning", fmtCount(&b, "log_unread", 1, .{1}));
    try t.expectEqualStrings("2 unread errors or warnings", fmtCount(&b, "log_unread", 2, .{2}));
    // SQL, exportacao e progresso
    lang = .pt_br;
    try t.expectEqualStrings("1 linha", fmtCount(&b, "sql_rows", 1, .{1}));
    try t.expectEqualStrings("1 coluna", fmtCount(&b, "sql_cols", 1, .{1}));
    try t.expectEqualStrings("1 de 1 linha encontrada", fmtCount(&b, "rows_match", 1, .{ 1, 1 }));
    // 1.5.11: a frase das outras versoes ("N tabelas exportadas para <caminho>")
    try t.expectEqualStrings("1 linha exportada para T.csv", fmtCount(&b, "status_exported", 1, .{ 1, trCount("unit_rows", 1), "T.csv", "", "" }));
    try t.expectEqualStrings("3 tabelas exportadas para T.sqlite", fmtCount(&b, "status_exported", 3, .{ 3, trCount("unit_tables", 3), "T.sqlite", "", "" }));
}

test "Schema nullable column: YES/NO in the screen language, again after a language change" {
    defer lang = .en;
    lang = .pt_br;
    try t.expectEqualStrings("Sim", yesNo("YES"));
    try t.expectEqualStrings("Não", yesNo("NO"));
    lang = .es;
    try t.expectEqualStrings("Sí", yesNo("Sim")); // o texto ja traduzido, refeito no idioma novo
    try t.expectEqualStrings("No", yesNo("Não"));
    lang = .en;
    try t.expectEqualStrings("Yes", yesNo("Sí"));
    try t.expectEqualStrings("No", yesNo("No"));
    try t.expectEqualStrings("PRI", yesNo("PRI"));
}

test "texts as in the Go catalog (the reference wording), in the three languages" {
    const want = .{
        .{ "search_rule", "All words, any order, in one cell; ignores case and accents", "Todas as palavras, em qualquer ordem, na mesma célula; ignora maiúsculas e acentos", "Todas las palabras, en cualquier orden, en la misma celda; ignora mayúsculas y acentos" },
        .{ "columns_tip", "Search and export use every column", "Pesquisa e exportação usam todas as colunas", "La búsqueda y la exportación usan todas las columnas" },
        .{ "find_column", "Filter columns", "Filtrar colunas", "Filtrar columnas" },
        .{ "search_all", "Search all tables", "Pesquisar em todas as tabelas", "Buscar en todas las tablas" },
        .{ "search_table", "Search the current table {s}", "Pesquisar na tabela atual {s}", "Buscar en la tabla actual {s}" },
        .{ "clear_filters", "Clear filters", "Limpar filtros", "Quitar filtros" },
        .{ "menu_search_scope", "Default search scope", "Escopo padrão da busca", "Alcance predeterminado de la búsqueda" },
        .{ "menu_log", "Log", "Log", "Log" },
        // itens 27 e 28 (BRIEF de 25/11, secao 8)
        // dono 16/12 16h30 (opcao 3): o titulo diz o que houve e a frase so pergunta, como as outras 3
        .{ "exit_text", "Save the converted SQLite of {s} before exiting?", "Salvar o SQLite convertido de {s} antes de sair?", "¿Guardar el SQLite convertido de {s} antes de salir?" },
        .{ "converted_title", "Database not saved", "Banco não salvo", "Base de datos no guardada" },
        .{ "btn_back", "Back", "Voltar", "Volver" },
        .{ "log_discarded", "SQLite converted from {s} discarded", "SQLite convertido de {s} descartado", "SQLite convertido de {s} descartado" },
        .{ "export_run_text", "Exiting cancels the export of {s}.", "Sair cancela a exportação de {s}.", "Salir cancela la exportación de {s}." },
        .{ "copy_name", "{s} (copy)", "{s} (cópia)", "{s} (copia)" },
        .{ "menu_open_typed", "Open the typed path", "Abrir o caminho digitado", "Abrir la ruta escrita" },
        // item 14: o botao Abrir... escolhe o arquivo; arquivo que nao existe, so a mensagem curta com o caminho
        .{ "open", "Open...", "Abrir...", "Abrir..." },
        .{ "err_file_not_found", "File not found: {s}", "Arquivo não encontrado: {s}", "Archivo no encontrado: {s}" },
        // item 17: com Tabela atual o resumo diz onde pesquisou
        .{ "terms_only_in", " (only in {s})", " (só em {s})", " (solo en {s})" },
        // item 21: os botoes do layout novo da Pesquisa Avançada (Exibir > Pesquisar termos continua)
        .{ "terms_search", "Search", "Pesquisar", "Buscar" },
        .{ "terms_clear", "Clear", "Limpar", "Limpiar" },
        .{ "terms_run", "Search terms", "Pesquisar termos", "Buscar términos" },
        .{ "menu_save_as", "Save as...", "Salvar como...", "Guardar como..." },
        // itens 31 e 32
        .{ "only_marked", "Only marked", "Só as marcadas", "Solo las marcadas" },
        .{ "menu_copy_log", "Copy the whole log", "Copiar todo o Log", "Copiar todo el log" },
        // o Access reaproveitado diz o formato real do salvo (SQLite ou DuckDB)
        .{ "converted_reused", "{s}: opened the {s} saved from it ({s})", "{s}: aberto o {s} salvo dele ({s})", "{s}: abierto el {s} guardado de él ({s})" },
        // item 13 c: Schema nos 3 idiomas (aba, Exibir e Exportar)
        .{ "tab_schema", "Schema", "Schema", "Schema" },
        .{ "export_schema", "Current table schema", "Schema da tabela atual", "Schema de la tabla actual" },
        .{ "export_dbschema", "Database schema", "Schema do banco", "Schema de la base de datos" },
        // item 13 d: a aba Termos vira Pesquisa Avançada (Exibir e Exportar)
        .{ "tab_terms", "Advanced Search", "Pesquisa Avançada", "Búsqueda Avanzada" },
        .{ "export_terms", "Advanced Search report", "Relatório da Pesquisa Avançada", "Informe de la Búsqueda Avanzada" },
        // 1.5.4 (dono 16/12, pedido 102; era o rotulo longo da SPEC_142 item 2): o rotulo curto, e a ajuda e o ? na linha
        // dele; a caixa vazia mostra a regra curta de cada modo (era o texto de fundo com os exemplos de termo; dono
        // 16/12 ~14h: "encontra", nunca "acha", e sem repetir "um termo por linha"); a linha de baixo junta as linhas e o
        // modo em uso
        .{ "terms_rule_whole", "Exact: the whole cell equals the term", "Exato: a célula inteira é igual ao termo", "Exacto: la celda entera es igual al término" },
        .{ "terms_mode", "{s} · {s} · {s}", "{s} · {s} · {s}", "{s} · {s} · {s}" },
        .{ "terms_rule_contains", "Contains: the cell contains the term", "Contém: a célula contém o termo", "Contiene: la celda contiene el término" },
        .{ "terms_help", "One term per line; Ctrl+Enter new line", "Um termo por linha; Ctrl+Enter nova linha", "Un término por línea; Ctrl+Enter nueva línea" },
        .{ "terms_how", "How the search compares", "Como a pesquisa compara", "Cómo compara la búsqueda" },
        .{ "terms_finds", "finds: {s}", "encontra: {s}", "halla: {s}" },
        .{ "terms_misses", "does not find: {s}", "não encontra: {s}", "no halla: {s}" },
        .{ "terms_text_cell", "{s} (text)", "{s} (texto)", "{s} (texto)" },
        .{ "terms_col_mode", "Mode", "Modo", "Modo" },
        .{ "terms_col_term", "Term", "Termo", "Término" },
        .{ "terms_col_finds", "Finds", "Encontra", "Halla" },
        .{ "terms_col_misses", "Does not find", "Não encontra", "No halla" },
        // os textos do "Como a pesquisa compara" iguais aos do Rust (4d68aa4), as 4 iguais
        .{ "terms_how_lines", "Each line of the box is a term; case, accents and spaces at the ends do not count.", "Cada linha da caixa é um termo; maiúsculas, acentos e espaços nas pontas não contam.", "Cada línea del cuadro es un término; mayúsculas, acentos y espacios en los extremos no cuentan." },
        .{ "terms_how_ignored", "Blank lines and lines with only \"-\" are left out (Preferences...).", "Linhas em branco e linhas só com \"-\" ficam de fora (Preferências...).", "Las líneas en blanco y las líneas solo con \"-\" quedan fuera (Preferencias...)." },
        .{ "terms_how_numbers", "Exact with a number: the term counts as a number in numeric columns (1.234,5 and 1,234.5 = 1234.5); text columns compare the text.", "Exato com número: o termo vale como número nas colunas numéricas (1.234,5 e 1,234.5 = 1234,5); nas colunas de texto, compara o texto.", "Exacto con número: el término vale como número en las columnas numéricas (1.234,5 y 1,234.5 = 1234,5); en las columnas de texto, compara el texto." },
        .{ "terms_how_where", "Every column of every table (or only of the current table, in Preferences...).", "Todas as colunas de todas as tabelas (ou só da tabela atual, nas Preferências...).", "Todas las columnas de todas las tablas (o solo de la tabla actual, en Preferencias...)." },
        .{ "terms_in_mode", " ({s})", " ({s})", " ({s})" },
        // pedido 100: a seta de voltar a lista de Todas as tabelas, dentro da busca da aba Dados
        .{ "search_back", "Back to the list of all tables", "Voltar à lista de todas as tabelas", "Volver a la lista de todas las tablas" },
        // 1.5.0 (SPEC_142 item 1): Modelos... da aba SQL e os 7 modelos, os textos das outras 3
        .{ "templates", "Templates...", "Modelos...", "Plantillas..." },
        .{ "tpl_preview", "Preview rows", "Ver primeiras linhas", "Ver primeras filas" },
        .{ "tpl_filter", "Filter by text", "Filtrar por texto", "Filtrar por texto" },
        .{ "tpl_sort", "Sort by column", "Ordenar por coluna", "Ordenar por columna" },
        .{ "tpl_count", "Count by value", "Contar por valor", "Contar por valor" },
        .{ "tpl_duplicates", "Duplicate values", "Valores repetidos", "Valores repetidos" },
        .{ "tpl_distinct", "Distinct values", "Valores únicos", "Valores únicos" },
        .{ "tpl_empty", "Count empty or null", "Contar vazios ou nulos", "Contar vacíos o nulos" },
        // 1.5.0 (decisao 5): a pergunta do Esc durante a abertura e o aviso da abertura cancelada, os textos das outras 3
        .{ "cancel_open_ask", "Cancel opening {s}?", "Cancelar a abertura de {s}?", "¿Cancelar la apertura de {s}?" },
        .{ "open_canceled", "Opening cancelled: {s}", "Abertura cancelada: {s}", "Apertura cancelada: {s}" },
        .{ "export_canceled", "Export cancelled: {s} not written", "Exportação cancelada: {s} não foi gravado", "Exportación cancelada: {s} no se escribió" },
        .{ "copy_rows", "Copy Data", "Copiar Dados", "Copiar Datos" },
        // revisao 30/11: os outros textos da secao 22 (BRIEF 22), nos 3 idiomas
        .{ "terms_preferences", "Preferences...", "Preferências...", "Preferencias..." },
        .{ "terms_prefs_title", "Preferences for this search", "Preferências desta pesquisa", "Preferencias de esta búsqueda" },
        .{ "prefs_title", "Preferences", "Preferências", "Preferencias" },
        .{ "prefs_general", "General", "Geral", "General" },
        .{ "menu_preferences", "Preferences...", "Preferências...", "Preferencias..." },
        .{ "scope_label", "Search in", "Pesquisar em", "Buscar en" },
        .{ "terms_input_lines", "Input lines", "Linhas da entrada", "Líneas de entrada" },
        .{ "terms_ignore_blank", "Ignore blank lines", "Ignorar linhas em branco", "Ignorar líneas en blanco" },
        .{ "btn_save", "Save", "Salvar", "Guardar" },
        .{ "terms_ignore_dash", "Ignore lines with only \"-\"", "Ignorar linhas só com \"-\"", "Ignorar líneas solo con \"-\"" },
        // 1.5.4 (dono 16/12, pedido 98 b e secao 1 da A46): "Valor inteiro" vira "Exato" em todo lugar
        .{ "match_whole", "Exact", "Exato", "Exacto" },
        .{ "match_tip", "Exact: the whole cell equals the term. Contains: the cell contains the term. Case, accents and spaces at the ends do not count.", "Exato: a célula inteira é igual ao termo. Contém: a célula contém o termo. Maiúsculas, acentos e espaços nas pontas não contam.", "Exacto: la celda entera es igual al término. Contiene: la celda contiene el término. Mayúsculas, acentos y espacios en los extremos no cuentan." },
        .{ "terms_progress", "Searching terms: table {d} of {d} ({s})", "Pesquisando termos: tabela {d} de {d} ({s})", "Buscando términos: tabla {d} de {d} ({s})" },
        .{ "copy_hits", "Copy the rows found in this table", "Copiar as linhas encontradas desta tabela", "Copiar las filas encontradas en esta tabla" },
        .{ "overwrite_many_one", "{d} file already exists in this folder. Replace it?", "{d} arquivo já existe nesta pasta. Substituir?", "{d} archivo ya existe en esta carpeta. ¿Reemplazarlo?" },
        // revisao 1.4.1: os textos da secao 22 que faltavam (Go: top.export, display.ok, job.cancel, status.copy,
        // terms.contains, terms.notFound, terms.lines)
        .{ "export_button", "Export...", "Exportar...", "Exportar..." },
        .{ "ok", "OK", "OK", "Aceptar" },
        .{ "cancel", "Cancel", "Cancelar", "Cancelar" },
        .{ "copy", "Copy", "Copiar", "Copiar" },
        .{ "match_contains", "Contains", "Contém", "Contiene" },
        .{ "not_found_title", "Not found ({d})", "Não encontrados ({d})", "No encontrados ({d})" },
        .{ "terms_lines", "{d} input lines", "{d} linhas de entrada", "{d} líneas de entrada" },
        // 1.5.3: a tabela que carrega, na linha embaixo da grade, como Python, Go e Rust (era "Carregando a tabela 1,2 s")
        .{ "busy_loading", "Loading {s}", "Carregando {s}", "Cargando {s}" },
        // 1.5.4 (dono 15/12): Linhas > Ajustar a janela e Preferencias > Geral > Linhas padrao, os textos do Go
        .{ "rows_fit", "Fit to window", "Ajustar à janela", "Ajustar a la ventana" },
        .{ "prefs_rows", "Default rows", "Linhas padrão", "Filas predeterminadas" },
        // dono 28/12: a pergunta dos inteiros que nao cabem no SQLite, os textos das 5 versoes
        .{ "wide_title", "Integer beyond the SQLite limit", "Inteiro fora do limite do SQLite", "Entero fuera del límite de SQLite" },
        .{ "wide_limit", "Save the largest value", "Gravar o maior valor", "Guardar el mayor valor" },
        .{ "wide_text", "Save as text", "Gravar como texto", "Guardar como texto" },
        // 1.5.11: as etapas e as marcas da Pesquisa Avancada e Exportar > Banco inteiro, os textos do Python
        .{ "terms_new_search", "New search", "Nova pesquisa", "Nueva búsqueda" },
        .{ "terms_in_results", "In results", "No resultado", "En el resultado" },
        .{ "terms_step_tip", "Step {d} ({s}) — click to edit", "Etapa {d} ({s}) — clique para editar", "Etapa {d} ({s}) — clic para editar" },
        .{ "terms_step_remove", "Remove step {d}", "Remover etapa {d}", "Quitar etapa {d}" },
        .{ "terms_ask_export", "Export all rows found or only the {d} marked?", "Exportar todas as linhas encontradas ou só as {d} marcadas?", "¿Exportar todas las filas encontradas o solo las {d} marcadas?" },
        .{ "terms_ask_copy_one", "Copy all rows found in this table or only the {d} marked?", "Copiar todas as linhas encontradas desta tabela ou só a {d} marcada?", "¿Copiar todas las filas encontradas de esta tabla o solo la {d} marcada?" },
        .{ "terms_all_found", "All found", "Todas as encontradas", "Todas las encontradas" },
        .{ "terms_marked_rows", "Only the {d} marked", "Só as {d} marcadas", "Solo las {d} marcadas" },
        .{ "export_whole_db", "Whole database", "Banco inteiro", "Base de datos entera" },
        // 1.5.11 (dono 31/12): os textos do C++ nas 5
        .{ "schema_key", "Primary key", "Chave primária", "Clave primaria" },
        .{ "terms_unmark", "Unmark all", "Desmarcar todas", "Desmarcar todas" },
        .{ "log_sql_done", "SQL: {s} in {d} ms", "SQL: {s} em {d} ms", "SQL: {s} en {d} ms" },
    };
    inline for (want) |w| {
        inline for (0..3) |l| try t.expectEqualStrings(w[l + 1], @field(catalogs[l], w[0]));
    }
    // sem Title Case nas frases (so a primeira letra maiuscula)
    inline for (catalogs) |C| {
        inline for (.{ "search_all", "find_column", "menu_search_scope", "copy_row_header", "show_all_columns" }) |k| {
            const s: []const u8 = @field(C, k);
            var it = std.mem.tokenizeScalar(u8, s, ' ');
            _ = it.next();
            while (it.next()) |word| try t.expect(!std.ascii.isUpper(word[0]) or std.mem.eql(u8, word, "NULL"));
        }
    }
}

test "translations differ from English where words are involved" {
    // pelo menos os menus principais estao traduzidos (pega catalogo copiado por engano)
    inline for (.{ "menu_file", "menu_settings", "menu_help", "export_button", "converted_title" }) |k| {
        try t.expect(!std.mem.eql(u8, @field(catalogs[0], k), @field(catalogs[1], k)));
        try t.expect(!std.mem.eql(u8, @field(catalogs[0], k), @field(catalogs[2], k)));
    }
}

// Texto de tela fora do catalogo: literal com espaco ou comecando por maiuscula (chaves e IDs sao minusculos,
// sem espaco). Excecoes: SQL, nomes de produto, atalhos, variaveis de ambiente e mensagens do --capture.
fn uiTextOutsideCatalog(src: []const u8) ?[]const u8 {
    const allowed_lines = [_][]const u8{ "c.failed", "c.skip(", "c.note(", "rep.print(", "sql.appendSlice(", "@import(", "extern ", "\\x00*.", "--file-filter=", "segoeui", "seguisym", "consola.ttf", "copyZ(&app.sql", "SQLite format 3", "env.get(" };
    const allowed = [_][]const u8{ "GLFW {d}.{d}.{d} + OpenGL 3.3", "DuckDB {s}", "#version 330", "X11 (DISPLAY={s}: {t})", "Ctrl+O", "Ctrl+C", "Ctrl+Q", "Ctrl+S", "Ctrl+Shift+S", "Ctrl+W", "F5", "Enter", "Ctrl+F", "Ctrl+Enter", "Ctrl+D" };
    var lines = std.mem.splitScalar(u8, src, '\n');
    while (lines.next()) |full| {
        // sem o comentario do fim da linha (// fora de string)
        var in_str = false;
        var cut = full.len;
        var p: usize = 0;
        while (p < full.len) : (p += 1) {
            const ch = full[p];
            if (in_str and ch == '\\') {
                p += 1;
            } else if (ch == '"' and !(p > 0 and full[p - 1] == '\'')) {
                in_str = !in_str;
            } else if (!in_str and ch == '/' and p + 1 < full.len and full[p + 1] == '/') {
                cut = p;
                break;
            }
        }
        const line = full[0..cut];
        const code = std.mem.trimStart(u8, line, " \t");
        if (std.mem.startsWith(u8, code, "//")) continue;
        const skip_line = for (allowed_lines) |a| {
            if (std.mem.indexOf(u8, line, a) != null) break true;
        } else false;
        if (!skip_line) {
            var i: usize = 0;
            while (std.mem.indexOfScalarPos(u8, line, i, '"')) |q| {
                if (q >= 2 and std.mem.eql(u8, line[q - 2 .. q], "//")) break;
                if (q > 0 and line[q - 1] == '\'') { // '"' de um caractere
                    i = q + 2;
                    continue;
                }
                var e = q + 1;
                while (e < line.len and line[e] != '"') : (e += 1) {
                    if (line[e] == '\\') e += 1;
                }
                if (e >= line.len) break;
                const lit = line[q + 1 .. e];
                i = e + 1;
                // so marcadores {..} e escapes (\n): nao e texto
                var words: usize = 0;
                var k: usize = 0;
                while (k < lit.len) : (k += 1) {
                    if (lit[k] == '{') k = std.mem.indexOfScalarPos(u8, lit, k, '}') orelse lit.len else if (lit[k] == '\\') {
                        k += 1;
                    } else if (std.ascii.isAlphabetic(lit[k])) words += 1;
                }
                if (words == 0) continue;
                const upper_id = for (lit) |ch| {
                    if (!std.ascii.isUpper(ch) and !std.ascii.isDigit(ch) and ch != '_') break false;
                } else true;
                const looks_ui = std.mem.indexOfScalar(u8, lit, ' ') != null or std.ascii.isUpper(lit[0]);
                if (!looks_ui or upper_id or std.mem.startsWith(u8, lit, "##")) continue;
                const ok = for (allowed) |a| {
                    if (std.mem.eql(u8, a, lit)) break true;
                } else false;
                if (!ok) return lit;
            }
        }
    }
    return null;
}

test "no screen text outside the catalogs (main.zig, src/gui/, dialog.zig, platform.zig)" {
    inline for (.{ "main.zig", "gui/style.zig", "gui/widgets.zig", "gui/status.zig", "gui/grid.zig", "gui/menu.zig", "gui/dialogs.zig", "gui/exporting.zig", "gui/sidebar.zig", "gui/data_tab.zig", "gui/terms_tab.zig", "gui/jobs.zig", "gui/actions.zig", "gui/state.zig", "gui/capture_steps.zig", "gui/capture_frames.zig", "gui/capture_dialogs.zig", "gui/app.zig", "dialog.zig", "platform.zig" }) |f| {
        if (uiTextOutsideCatalog(@embedFile(f))) |lit| {
            std.debug.print("{s}: \"{s}\" is not in the catalogs\n", .{ f, lit });
            return error.TextOutsideCatalog;
        }
    }
    try t.expectEqualStrings("Open file", uiTextOutsideCatalog("    if (button(\"Open file\")) x();").?);
    try t.expect(uiTextOutsideCatalog("    if (button(tr(\"open\"))) x(); // \"Comment text\"") == null);
}

test "no lecturing hints and no copyright line in any catalog" {
    @setEvalBranchQuota(100_000);
    inline for (catalogs) |C| {
        inline for (comptime keys(C)) |d| {
            const s: []const u8 = @field(C, d);
            for ([_][]const u8{ "Copyright", "(C) 20", "Remember to", "Please", "Make sure", "Lembre", "Por favor", "Verifique", "Recuerde", "Asegúrese" }) |bad|
                try t.expect(std.ascii.findIgnoreCase(s, bad) == null);
            // setas sao Unicode (→ ←), nunca "->", "< " ou " >"
            try t.expect(std.mem.indexOf(u8, s, "->") == null and !std.mem.startsWith(u8, s, "< ") and !std.mem.endsWith(u8, s, " >"));
        }
        // mensagens do app sem "..." (o log e a barra de status mostram estas)
        inline for (.{ "busy_converting", "busy_opening", "busy_loading", "busy_running", "export_running", "save_running", "log_discarded", "status_loaded", "status_closed" }) |k|
            try t.expect(std.mem.indexOf(u8, @field(C, k), "...") == null);
    }
}

test "Data tab count line under the grid: shown of all rows, or of the rows found; plural by the count" {
    defer lang = .en;
    var b: [160]u8 = undefined;
    lang = .pt_br;
    try t.expectEqualStrings("Tipos: mostrando 3 de 3 linhas", fmtCount(&b, "rows_showing", 3, .{ "Tipos", 3, 3 }));
    try t.expectEqualStrings("Tipos: mostrando 1 de 1 linha", fmtCount(&b, "rows_showing", 1, .{ "Tipos", 1, 1 }));
    // aba Dados (item 13 h): a pagina, de quantas (com busca ou filtro: encontradas)
    // com o milhar, como o Python e o Tauri (revisao 30/11; era 36804)
    try t.expectEqualStrings("T: linhas 1 a 100 de 36.804", fmt(&b, "rows_page", .{ "T", 1, 100, 36804 }));
    try t.expectEqualStrings("Medições: linha 1 de 1 encontrada", fmt(&b, "row_only_found", .{"Medições"}));
    try t.expectEqualStrings("T: linhas 601 a 604 de 604 encontradas", fmt(&b, "rows_page_found", .{ "T", 601, 604, 604 }));
    lang = .en;
    try t.expectEqualStrings("T: rows 101 to 200 of 250", fmt(&b, "rows_page", .{ "T", 101, 200, 250 }));
    lang = .es;
    try t.expectEqualStrings("T: filas 0 a 0 de 0", fmt(&b, "rows_page", .{ "T", 0, 0, 0 }));
    try t.expectEqualStrings("T: mostrando 0 de 0 filas", fmtCount(&b, "rows_showing", 0, .{ "T", 0, 0 }));
    try t.expectEqualStrings("T: mostrando 0 de 0 filas encontradas", fmt(&b, "rows_showing_found", .{ "T", 0, 0 })); // 1.5.11
    try t.expectEqualStrings("Esta tabla no tiene filas.", tr("empty_no_rows"));
    // Todas as tabelas
    lang = .pt_br;
    try t.expectEqualStrings("1 tabela com linhas que contêm \"campo\"", fmtCount(&b, "global_found", 1, .{ 1, "campo" }));
    try t.expectEqualStrings("3 tabelas com linhas que contêm \"ELSUL\"", fmtCount(&b, "global_found", 3, .{ 3, "ELSUL" }));
}

test "Terms tab counts and summary with the right plural (item 32)" {
    defer lang = .en;
    var b: [4][96]u8 = undefined;
    lang = .pt_br;
    // item 18 c: as linhas coladas (os repetidos contam), na caixa da linha dos controles
    try t.expectEqualStrings("8 linhas de entrada", fmtCount(&b[0], "terms_lines", 8, .{8}));
    try t.expectEqualStrings("1 linha de entrada", fmtCount(&b[0], "terms_lines", 1, .{1}));
    try t.expectEqualStrings("Encontrados (1 de 1 termo): 1 linha em 1 tabela", fmt(&b[3], "terms_summary", .{
        fmtCount(&b[0], "terms_found", 1, .{ 1, 1 }), fmtCount(&b[1], "terms_rows", 1, .{1}), fmtCount(&b[2], "terms_tables", 1, .{1}),
    }));
    lang = .es;
    try t.expectEqualStrings("Encontrados (7 de 9 términos): 12 filas en 3 tablas", fmt(&b[3], "terms_summary", .{
        fmtCount(&b[0], "terms_found", 9, .{ 7, 9 }), fmtCount(&b[1], "terms_rows", 12, .{12}), fmtCount(&b[2], "terms_tables", 3, .{3}),
    }));
    try t.expectEqualStrings(", 1 marcada", fmtCount(&b[0], "marked_count", 1, .{1}));
}

test "tr and fmt follow the current language" {
    defer lang = .en;
    var b: [128]u8 = undefined;
    lang = .en;
    try t.expectEqualStrings("File", tr("menu_file"));
    try t.expectEqualStrings("3 of 7 visible", fmt(&b, "columns_shown", .{ 3, 7 }));
    try t.expectEqualStrings("Columns of Tipos", fmt(&b, "columns_title", .{"Tipos"}));
    lang = .pt_br;
    try t.expectEqualStrings("Arquivo", tr("menu_file"));
    try t.expectEqualStrings("3 de 7 visíveis", fmt(&b, "columns_shown", .{ 3, 7 }));
    try t.expectEqualStrings("Colunas de Tipos", fmt(&b, "columns_title", .{"Tipos"}));
    lang = .es;
    try t.expectEqualStrings("Archivo", tr("menu_file"));
    try t.expectEqualStrings("3 de 7 visibles", fmt(&b, "columns_shown", .{ 3, 7 }));
    try t.expectEqualStrings("Columnas de Tipos", fmt(&b, "columns_title", .{"Tipos"}));
}

test "review 30/11: counts with the thousands mark of the language, as Python" {
    const saved = lang;
    defer lang = saved;
    var b: [128]u8 = undefined;
    lang = .en;
    try t.expectEqualStrings("T: rows 1 to 100 of 36,804", fmt(&b, "rows_page", .{ "T", 1, 100, @as(u64, 36804) }));
    try t.expectEqualStrings("1,234,567", num(&b, @as(u64, 1234567)));
    lang = .pt_br;
    try t.expectEqualStrings("4.452", num(&b, @as(usize, 4452)));
    lang = .es;
    try t.expectEqualStrings("4.452", num(&b, @as(i64, 4452))); // o espanhol tambem com 4 digitos, como o Python
    try t.expectEqualStrings("27", num(&b, @as(u32, 27)));
    try t.expectEqualStrings("-1.000", num(&b, @as(i64, -1000)));
    try t.expectEqualStrings("SQL: 2 filas, 3 columnas en 1.234 ms", fmt(&b, "log_sql_done", .{ "2 filas, 3 columnas", @as(u64, 1234) })); // 1.5.11
}
