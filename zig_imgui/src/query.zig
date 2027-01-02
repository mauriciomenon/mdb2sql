// Logica pura (sem UI, sem DuckDB): validacao de caminho, montagem de SQL, limite de linhas
// !T: Pure logic: path validation, SQL building with bound parameters, row limits

const std = @import("std");
const foldKey = @import("terms.zig").foldKey;
const Allocator = std.mem.Allocator;

// Linhas da aba Dados: lista 50 / 100 / 500 / 1000 / Ajustar a janela (as 4 versoes, nesta ordem tambem em Exibir >
// Linhas e Preferencias > Geral); mais desenharia celulas demais (tabelas de 130 colunas). fit_rows (dono 15/12, 1.5.4):
// as linhas que cabem inteiras na grade, medidas pela tela; nunca vai ao banco (o LIMIT 0 seria todas as linhas)
pub const row_limits = [_]u32{ 50, 100, 500, 1000 };
pub const fit_rows: u32 = 0;
pub const row_choices = row_limits ++ [_]u32{fit_rows};
pub const default_limit: u32 = 100; // sem nada gravado em Preferencias > Geral

// !T: Rows as saved (Preferences > General), as Go saves them: "50" ... "1000" or "fit"; anything else is the default
pub fn rowsChoice(saved: []const u8) u32 {
    if (std.mem.eql(u8, saved, "fit")) return fit_rows;
    const n = std.fmt.parseInt(u32, saved, 10) catch return default_limit;
    return if (std.mem.indexOfScalar(u32, &row_limits, n) != null) n else default_limit;
}

// !T: Fit to window: the rows of `row` px that fit whole in `body` px (at least 1)
pub fn fitRows(body: f32, row: f32) u32 {
    if (!(row > 0) or !(body >= row)) return 1;
    return @intFromFloat(@min(@floor(body / row), @as(f32, @floatFromInt(std.math.maxInt(u32)))));
}

// !T: Column names of a result without repeats (SELECT a, a, A: a, a_2, A_3), as unique_names of the Python: the grid of the
// SQL tab and the table of a SQLite or DuckDB file, which take "a" and "A" as one name. `names` and the result live in `a`
// (an arena)
pub fn uniqueNames(a: Allocator, names: []const [:0]const u8) Allocator.Error![]const [:0]const u8 {
    var seen: std.StringHashMapUnmanaged(void) = .empty;
    const out = try a.alloc([:0]const u8, names.len);
    for (names, out) |name, *unique| {
        unique.* = name;
        var n: usize = 2;
        while ((try seen.getOrPut(a, try foldKey(a, unique.*, .case))).found_existing) : (n += 1)
            unique.* = try std.fmt.allocPrintSentinel(a, "{s}_{d}", .{ name, n }, 0);
    }
    return out;
}

test "result column names without repeats, ignoring case: _2, _3, the next one when the new name exists (as Python)" {
    var arena: std.heap.ArenaAllocator = .init(std.testing.allocator);
    defer arena.deinit();
    const got = try uniqueNames(arena.allocator(), &.{ "a", "a", "A", "a_2", "b", "É", "é", "a" });
    for ([_][]const u8{ "a", "a_2", "A_3", "a_2_2", "b", "É", "é_2", "a_4" }, got) |want, name| try std.testing.expectEqualStrings(want, name);
}

test "Rows: 50, 100, 500, 1000 and Fit to window; the saved choice read as Go saves it; the rows that fit whole" {
    try std.testing.expectEqualSlices(u32, &.{ 50, 100, 500, 1000, fit_rows }, &row_choices);
    try std.testing.expectEqual(100, default_limit);
    for ([_][]const u8{ "50", "fit", "1000", "0", "x", "" }, [_]u32{ 50, fit_rows, 1000, 100, 100, 100 }) |saved, want|
        try std.testing.expectEqual(want, rowsChoice(saved));
    try std.testing.expectEqual(7, fitRows(27 * 7 + 26, 27));
    try std.testing.expectEqual(1, fitRows(10, 27)); // menos de uma linha: ao menos 1
    try std.testing.expectEqual(1, fitRows(-5, 27));
}

// bytes do SQL da caixa, do resultado e do pedido
// shortcut: a longer text does not fit the box (ImGui leaves the paste out); the 8 KiB of before were too few for a pasted query
pub const sql_max = 64 * 1024;

pub const PathError = error{UnsupportedExtension};

pub const SourceKind = enum { duckdb, sqlite, access };

// !T: Only database file extensions are opened: .duckdb/.db, .sqlite/.sqlite3, .mdb/.accdb
pub fn sourceKind(path: []const u8) PathError!SourceKind {
    const ext = std.fs.path.extension(path);
    const table = [_]struct { []const u8, SourceKind }{
        .{ ".duckdb", .duckdb },  .{ ".db", .duckdb },  .{ ".sqlite", .sqlite },
        .{ ".sqlite3", .sqlite }, .{ ".mdb", .access }, .{ ".accdb", .access },
    };
    for (table) |e| if (std.ascii.eqlIgnoreCase(ext, e[0])) return e[1];
    return error.UnsupportedExtension;
}

// !T: SQLite declared type of a column from its DuckDB type (item 20): the schema keeps the nature of the number.
// DECIMAL(p,s) stays DECIMAL(p,s) (NUMERIC affinity: the values are stored as numbers), integers INTEGER, FLOAT REAL,
// DOUBLE DOUBLE, DATE and TIMESTAMP as they are, BOOLEAN, BLOB, the rest TEXT. The sqlite writer of DuckDB would
// declare DECIMAL and TIMESTAMP as VARCHAR (text), so tables are created by SQLite itself with these types.
pub fn sqliteType(duck: []const u8) []const u8 {
    if (std.mem.startsWith(u8, duck, "DECIMAL(")) return duck;
    const map = [_]struct { []const u8, []const u8 }{
        .{ "BOOLEAN", "BOOLEAN" },        .{ "TINYINT", "INTEGER" },        .{ "SMALLINT", "INTEGER" },       .{ "INTEGER", "INTEGER" },
        .{ "BIGINT", "INTEGER" },         .{ "UTINYINT", "INTEGER" },       .{ "USMALLINT", "INTEGER" },      .{ "UINTEGER", "INTEGER" },
        .{ "UBIGINT", "INTEGER" },        .{ "HUGEINT", "DECIMAL(38,0)" },  .{ "UHUGEINT", "DECIMAL(38,0)" }, .{ "FLOAT", "REAL" },
        .{ "DOUBLE", "DOUBLE" },          .{ "DATE", "DATE" },              .{ "TIMESTAMP", "TIMESTAMP" },    .{ "TIMESTAMP_S", "TIMESTAMP" },
        .{ "TIMESTAMP_MS", "TIMESTAMP" }, .{ "TIMESTAMP_NS", "TIMESTAMP" }, .{ "BLOB", "BLOB" },
    };
    for (map) |m| if (std.mem.eql(u8, duck, m[0])) return m[1];
    return "TEXT";
}

test "SQLite declared types from DuckDB types: DECIMAL stays DECIMAL, integers INTEGER, never a number as TEXT" {
    try std.testing.expectEqualStrings("DECIMAL(19,4)", sqliteType("DECIMAL(19,4)"));
    try std.testing.expectEqualStrings("INTEGER", sqliteType("BIGINT"));
    try std.testing.expectEqualStrings("INTEGER", sqliteType("UTINYINT"));
    try std.testing.expectEqualStrings("REAL", sqliteType("FLOAT"));
    try std.testing.expectEqualStrings("DOUBLE", sqliteType("DOUBLE"));
    try std.testing.expectEqualStrings("TIMESTAMP", sqliteType("TIMESTAMP"));
    try std.testing.expectEqualStrings("BOOLEAN", sqliteType("BOOLEAN"));
    try std.testing.expectEqualStrings("TEXT", sqliteType("VARCHAR"));
    try std.testing.expectEqualStrings("DECIMAL(38,0)", sqliteType("HUGEINT"));
}

// !T: What the typed path does (Enter in the box, File > Open the typed path; item 14): empty = the open dialog; a
// relative path is never resolved (against the exe folder or any other) = "File not found"; else open it
pub const Typed = enum { pick, not_found, open };

pub fn typedPath(text: []const u8) Typed {
    const p = cleanPath(text);
    if (p.len == 0) return .pick;
    return if (std.fs.path.isAbsolute(p)) .open else .not_found;
}

// O texto depois da palavra-chave (sem diferenciar maiusculas), se ele comeca com ela
fn keyword(text: []const u8, word: []const u8) ?[]const u8 {
    if (text.len < word.len or !std.ascii.eqlIgnoreCase(text[0..word.len], word)) return null;
    const rest = text[word.len..];
    return if (rest.len > 0 and (std.ascii.isAlphanumeric(rest[0]) or rest[0] == '_')) null else rest;
}

// O comando que um EXPLAIN explica: o texto depois de EXPLAIN [ANALYZE | ANALYSE | (opcoes)]; null se o texto nao
// comeca assim ou se as opcoes tem algo alem de palavras e virgulas (a aba SQL recusa), como nas outras 3
pub fn explained(sql: []const u8) ?[]const u8 {
    const ws = &std.ascii.whitespace;
    const rest = std.mem.trimStart(u8, keyword(std.mem.trimStart(u8, sql, ws), "EXPLAIN") orelse return null, ws);
    if (keyword(rest, "ANALYZE") orelse keyword(rest, "ANALYSE")) |after| return std.mem.trimStart(u8, after, ws);
    if (rest.len == 0 or rest[0] != '(') return rest;
    const end = std.mem.indexOfScalar(u8, rest, ')') orelse return null;
    for (rest[1..end]) |ch| if (!(std.ascii.isAlphanumeric(ch) or ch == '_' or ch == ',' or std.ascii.isWhitespace(ch))) return null;
    return std.mem.trimStart(u8, rest[end + 1 ..], ws);
}

test "1.5.1 (auditoria): explained da o comando que o EXPLAIN explica, como nas outras 3" {
    try std.testing.expectEqualStrings("SELECT 1", explained("  EXPLAIN SELECT 1").?);
    try std.testing.expectEqualStrings("COPY t TO 'x'", explained("explain analyse COPY t TO 'x'").?);
    try std.testing.expectEqualStrings("COPY t TO 'x'", explained("EXPLAIN (ANALYZE) COPY t TO 'x'").?);
    try std.testing.expectEqualStrings("(SELECT 1)", explained("EXPLAIN ANALYZE (SELECT 1)").?);
    try std.testing.expect(explained("EXPLAIN (FORMAT 'json') SELECT 1") == null);
    try std.testing.expect(explained("EXPLAINED SELECT 1") == null);
    try std.testing.expect(explained("SELECT 1") == null);
}

// O caminho digitado sem espacos e sem as aspas em volta ("Copiar como caminho" do Windows), como o Python
pub fn cleanPath(text: []const u8) []const u8 {
    return std.mem.trim(u8, std.mem.trim(u8, text, &std.ascii.whitespace), "\"");
}

test "typed path: empty opens the dialog, relative is not found, absolute opens" {
    try std.testing.expectEqual(Typed.pick, typedPath(""));
    try std.testing.expectEqual(Typed.pick, typedPath("  \t"));
    try std.testing.expectEqual(Typed.not_found, typedPath("data"));
    try std.testing.expectEqual(Typed.not_found, typedPath("bancos\\DB3.accdb"));
    const abs = if (@import("builtin").os.tag == .windows) "C:\\dados\\DB3.accdb" else "/dados/DB3.accdb";
    try std.testing.expectEqual(Typed.open, typedPath(abs));
    // com as aspas de "Copiar como caminho" (ZI-A10): abre o caminho sem elas
    try std.testing.expectEqual(Typed.open, typedPath(" \"" ++ abs ++ "\" "));
    try std.testing.expectEqualStrings(abs, cleanPath(" \"" ++ abs ++ "\" "));
}

// !T: Whitelist check, the SQL injection guard every implementation uses
pub fn contains(names: []const []const u8, name: []const u8) bool {
    for (names) |n| if (std.mem.eql(u8, n, name)) return true;
    return false;
}

// Escreve "nome" com aspas duplicadas
pub fn writeIdent(out: *std.ArrayList(u8), a: Allocator, name: []const u8) Allocator.Error!void {
    return writeQuoted(out, a, name, '"');
}

// Escreve 'texto' com apostrofos duplicados (caminhos em ATTACH, que nao aceita parametros)
pub fn writeLiteral(out: *std.ArrayList(u8), a: Allocator, text: []const u8) Allocator.Error!void {
    return writeQuoted(out, a, text, '\'');
}

fn writeQuoted(out: *std.ArrayList(u8), a: Allocator, s: []const u8, q: u8) Allocator.Error!void {
    try out.append(a, q);
    for (s) |ch| {
        if (ch == q) try out.append(a, q);
        try out.append(a, ch);
    }
    try out.append(a, q);
}

pub const Op = enum {
    contains,
    equals,
    not_equals,
    starts_with,
    greater,
    less,
    is_null,
    not_null,
    exact, // texto exibido igual ao valor, com caixa e acentos (filtro do clique direito); valor vazio vale

    pub const labels = [_][:0]const u8{ "contains", "equals", "not equals", "starts with", ">", "<", "is null", "is not null", "is exactly" };

    pub fn needsValue(op: Op) bool {
        return op != .is_null and op != .not_null;
    }
};

pub const Criterion = struct {
    column: []const u8,
    op: Op,
    value: []const u8 = "",
};

// !T: Row identity of the marked rows and of the term search: the engine's rowid when the table has one; a view, or
// a table with a column of its own called rowid, has none and uses the text of the whole row (identical rows are
// then one row: they are marked together).
pub const RowKey = enum { rowid, hash };

pub const row_alias = "mdb2sql_row"; // alias da tabela nas consultas que usam a identidade da linha
pub const keyed_id = "mdb2sql_id"; // a coluna do rowid na SELECT com chave (Spec.from, Db.keyed)

pub fn keyExpr(k: RowKey) []const u8 {
    return switch (k) {
        .rowid => row_alias ++ ".rowid",
        .hash => "md5(CAST(" ++ row_alias ++ " AS VARCHAR))",
    };
}

// A identidade da linha lida da tabela ou, com a SELECT com chave (`from`), da coluna mdb2sql_id dela
pub fn idExpr(k: RowKey, from: ?[]const u8) []const u8 {
    return if (k == .rowid and from != null) row_alias ++ "." ++ keyed_id else keyExpr(k);
}

// A SELECT com chave da tabela, so no caminho do rowid
fn keyedFrom(spec: Spec) ?[]const u8 {
    return if (spec.key == .rowid) spec.from else null;
}

pub fn hasRowidColumn(columns: []const []const u8) bool {
    for (columns) |c| if (std.ascii.eqlIgnoreCase(c, "rowid")) return true;
    return false;
}

// Linhas marcadas na consulta: todas as linhas; so as nao marcadas (o resto da busca, embaixo das marcadas); so as
// marcadas (na ordem da tabela, qualquer que seja a busca, os filtros e a ordenacao)
pub const Marked = enum { any, without, only };

pub const Spec = struct {
    table: []const u8,
    tables: []const []const u8, // tabelas conhecidas (whitelist)
    columns: []const []const u8, // colunas conhecidas (whitelist + busca global)
    search: []const u8 = "", // busca global, sem diferenciar caixa/acentos
    criteria: []const Criterion = &.{},
    match_any: bool = false, // false = AND, true = OR
    sort_column: ?[]const u8 = null,
    sort_desc: bool = false,
    limit: u32 = default_limit,
    offset: u64 = 0,
    key: ?RowKey = null, // identidade de linha da tabela (precisa dela quem usa `marks` ou `with_key`)
    with_key: bool = false, // a identidade vem como 1a coluna do SELECT (a grade guarda uma por linha)
    marks: []const []const u8 = &.{}, // identidades das linhas marcadas
    marked: Marked = .any,
    from: ?[]const u8 = null, // com key .rowid: a SELECT com chave da tabela (Db.keyedSpec), lida no lugar dela
};

pub const BuildError = error{ TableNotFound, ColumnNotFound } || Allocator.Error;

pub const Built = struct {
    sql: [:0]u8,
    params: []const []const u8, // valores para os '?' na ordem

    pub fn deinit(self: Built, a: Allocator) void {
        a.free(self.sql);
        a.free(self.params);
    }
};

// !T: Case- and accent-insensitive text form of a column / of a parameter
fn writeNorm(out: *std.ArrayList(u8), a: Allocator, column: ?[]const u8) !void {
    try out.appendSlice(a, "strip_accents(lower(");
    if (column) |c| {
        try out.appendSlice(a, "CAST(");
        try writeIdent(out, a, c);
        try out.appendSlice(a, " AS VARCHAR)");
    } else try out.appendSlice(a, "CAST(? AS VARCHAR)");
    try out.appendSlice(a, "))");
}

fn writeCriterion(out: *std.ArrayList(u8), params: *std.ArrayList([]const u8), a: Allocator, c: Criterion) !void {
    switch (c.op) {
        .is_null, .not_null => {
            try writeIdent(out, a, c.column);
            try out.appendSlice(a, if (c.op == .is_null) " IS NULL" else " IS NOT NULL");
            return;
        },
        .greater, .less => {
            // Compara como numero quando os dois lados sao numericos, senao como texto
            const sym = if (c.op == .greater) ">" else "<";
            try out.appendSlice(a, "CASE WHEN TRY_CAST(? AS DOUBLE) IS NOT NULL THEN TRY_CAST(");
            try writeIdent(out, a, c.column);
            try out.print(a, " AS DOUBLE) {s} TRY_CAST(? AS DOUBLE) ELSE ", .{sym});
            try writeNorm(out, a, c.column);
            try out.print(a, " {s} ", .{sym});
            try writeNorm(out, a, null);
            try out.appendSlice(a, " END");
            try params.appendNTimes(a, c.value, 3);
            return;
        },
        .contains, .starts_with => {
            try out.appendSlice(a, if (c.op == .contains) "contains(" else "starts_with(");
            try writeNorm(out, a, c.column);
            try out.appendSlice(a, ", ");
            try writeNorm(out, a, null);
            try out.append(a, ')');
        },
        .equals, .not_equals => {
            try writeNorm(out, a, c.column);
            try out.appendSlice(a, if (c.op == .equals) " = " else " IS DISTINCT FROM ");
            try writeNorm(out, a, null);
        },
        .exact => {
            // o mesmo texto que a grade mostra (todo tipo chega como VARCHAR): vale para numero, data e texto
            try out.appendSlice(a, "CAST(");
            try writeIdent(out, a, c.column);
            try out.appendSlice(a, " AS VARCHAR) = ?");
        },
    }
    try params.append(a, c.value);
}

fn writeFromWhere(out: *std.ArrayList(u8), params: *std.ArrayList([]const u8), a: Allocator, spec: Spec) BuildError!void {
    if (!contains(spec.tables, spec.table)) return error.TableNotFound;
    try out.appendSlice(a, " FROM ");
    if (keyedFrom(spec)) |f| {
        try out.append(a, '(');
        try out.appendSlice(a, f);
        try out.append(a, ')');
    } else try writeIdent(out, a, spec.table);
    if (spec.key != null) try out.appendSlice(a, " AS " ++ row_alias);
    if (spec.marked == .only) return writeMarks(out, params, a, spec, " WHERE ", " IN ");

    var n_groups: usize = 0;

    // Busca global: uma coluna que contem todas as palavras, em qualquer ordem (mesma regra de gridtools.rowMatches)
    const ws = &std.ascii.whitespace;
    if (std.mem.indexOfNone(u8, spec.search, ws) != null and spec.columns.len > 0) {
        try out.appendSlice(a, " WHERE (");
        var first_col = true;
        for (spec.columns) |col| {
            if (col.len == 0) continue; // a coluna sem nome de um SQLite: o DuckDB nao aceita "" num SELECT
            if (!first_col) try out.appendSlice(a, " OR ");
            first_col = false;
            try out.append(a, '(');
            var words = std.mem.tokenizeAny(u8, spec.search, ws);
            var first_word = true;
            while (words.next()) |w| {
                if (!first_word) try out.appendSlice(a, " AND ");
                first_word = false;
                try writeCriterion(out, params, a, .{ .column = col, .op = .contains, .value = w });
            }
            try out.append(a, ')');
        }
        try out.append(a, ')');
        n_groups += 1;
    }

    var first = true;
    for (spec.criteria) |c| {
        if (c.op.needsValue() and c.op != .exact and c.value.len == 0) continue; // criterio incompleto nao filtra
        if (!contains(spec.columns, c.column)) return error.ColumnNotFound;
        if (first) {
            try out.appendSlice(a, if (n_groups == 0) " WHERE (" else " AND (");
            first = false;
        } else try out.appendSlice(a, if (spec.match_any) " OR " else " AND ");
        try writeCriterion(out, params, a, c);
    }
    if (!first) try out.append(a, ')');
    if (spec.marked == .without and spec.marks.len > 0)
        try writeMarks(out, params, a, spec, if (n_groups == 0 and first) " WHERE " else " AND ", " NOT IN ");
}

// "<identidade> IN (?, ...)" com as linhas marcadas (ou NOT IN); sem marcas, nenhuma linha
fn writeMarks(out: *std.ArrayList(u8), params: *std.ArrayList([]const u8), a: Allocator, spec: Spec, lead: []const u8, op: []const u8) Allocator.Error!void {
    try out.appendSlice(a, lead);
    const key = spec.key orelse .rowid;
    if (spec.marks.len == 0 or spec.key == null) return out.appendSlice(a, "1 = 0");
    try out.appendSlice(a, idExpr(key, keyedFrom(spec)));
    try out.appendSlice(a, op);
    try writeKeys(out, params, a, key, spec.marks);
}

// "(?, ?...)" com as identidades (nunca vazio: "IN ()" nao e SQL)
pub fn writeKeys(out: *std.ArrayList(u8), params: *std.ArrayList([]const u8), a: Allocator, key: RowKey, marks: []const []const u8) Allocator.Error!void {
    for (marks, 0..) |m, i| {
        try out.appendSlice(a, if (i == 0) "(" else ", ");
        try out.appendSlice(a, if (key == .rowid) "CAST(? AS BIGINT)" else "?");
        try params.append(a, m);
    }
    try out.append(a, ')');
}

pub fn finish(out: *std.ArrayList(u8), params: *std.ArrayList([]const u8), a: Allocator) Allocator.Error!Built {
    const sql = try out.toOwnedSliceSentinel(a, 0);
    errdefer a.free(sql);
    return .{ .sql = sql, .params = try params.toOwnedSlice(a) };
}

// SELECT * com filtro, ordenacao e pagina
pub fn buildSelect(a: Allocator, spec: Spec) BuildError!Built {
    var out: std.ArrayList(u8) = .empty;
    errdefer out.deinit(a);
    var params: std.ArrayList([]const u8) = .empty;
    errdefer params.deinit(a);

    try out.appendSlice(a, "SELECT ");
    const id = idExpr(spec.key orelse .rowid, keyedFrom(spec));
    if (spec.with_key) try out.print(a, "{s} AS mdb2sql_key, ", .{id});
    // a coluna da identidade da SELECT com chave nunca chega ao usuario
    try out.appendSlice(a, if (keyedFrom(spec) != null) "* EXCLUDE (" ++ keyed_id ++ ")" else "*");
    try writeFromWhere(&out, &params, a, spec);
    if (spec.marked == .only) {
        if (spec.key == .rowid) try out.print(a, " ORDER BY {s}", .{id});
    } else if (spec.sort_column) |col| {
        if (!contains(spec.columns, col)) return error.ColumnNotFound;
        try out.appendSlice(a, " ORDER BY ");
        try writeIdent(&out, a, col);
        try out.appendSlice(a, if (spec.sort_desc) " DESC NULLS LAST" else " ASC NULLS LAST");
        // empates na ordem da tabela: as paginas nao repetem nem pulam linhas (a ordenacao do motor nao e estavel)
        if (spec.key == .rowid) try out.print(a, ", {s}", .{id});
    }
    // limit 0 = todas as linhas (exportacao da tabela inteira)
    if (spec.limit > 0) try out.print(a, " LIMIT {d} OFFSET {d}", .{ spec.limit, spec.offset });
    return finish(&out, &params, a);
}

// COUNT(*) com o mesmo filtro (total para a paginacao)
pub fn buildCount(a: Allocator, spec: Spec) BuildError!Built {
    var out: std.ArrayList(u8) = .empty;
    errdefer out.deinit(a);
    var params: std.ArrayList([]const u8) = .empty;
    errdefer params.deinit(a);

    try out.appendSlice(a, "SELECT COUNT(*)");
    try writeFromWhere(&out, &params, a, spec);
    return finish(&out, &params, a);
}

// Modelos da aba SQL (1.5.0), o mesmo SQL nas 4 versoes: 7 consultas so de leitura com a tabela aberta {t} e a 1a
// coluna dela {c}; a chave e a do rotulo no catalogo. CAST(... AS VARCHAR): ILIKE numa coluna numerica da Binder Error
// no DuckDB. Sem JOIN e so SELECT
pub const sql_templates = [_][2][]const u8{
    .{ "tpl_preview", "SELECT * FROM {t} LIMIT 100;" },
    .{ "tpl_filter", "SELECT * FROM {t} WHERE CAST({c} AS VARCHAR) ILIKE '%{text}%' LIMIT 100;" },
    .{ "tpl_sort", "SELECT * FROM {t} ORDER BY {c} DESC NULLS LAST LIMIT 100;" },
    .{ "tpl_count", "SELECT {c}, COUNT(*) AS total FROM {t} GROUP BY {c} ORDER BY total DESC LIMIT 100;" },
    .{ "tpl_duplicates", "SELECT {c}, COUNT(*) AS total FROM {t} GROUP BY {c} HAVING COUNT(*) > 1 ORDER BY total DESC LIMIT 100;" },
    .{ "tpl_distinct", "SELECT DISTINCT {c} FROM {t} ORDER BY {c} LIMIT 100;" },
    .{ "tpl_empty", "SELECT COUNT(*) AS total, COUNT(*) FILTER (WHERE {c} IS NULL OR trim(CAST({c} AS VARCHAR)) = '') AS {empty} FROM {t};" },
};

pub const TemplateWords = struct { table: []const u8, column: []const u8, text: []const u8, empty: []const u8 };

// Os comandos de um texto SQL, um por vez (sem o ";"); pedacos so com espaco ou comentario sao pulados. O ";" dentro de
// texto ('...'), de nome ("..."), de $$...$$ ou de comentario nao separa.
// !T: only to hand DuckDB one statement at a time (its C API prepares one): each piece is prepared and classified by
// DuckDB alone before it runs, so a wrong cut can only give an error, never run a write.
pub const Statements = struct {
    rest: []const u8,

    pub fn next(self: *Statements) ?[]const u8 {
        while (self.rest.len > 0) {
            const sql = self.rest;
            var content = false;
            var i: usize = 0;
            while (i < sql.len and sql[i] != ';') {
                const ch = sql[i];
                const tail = sql[i..];
                if (std.mem.startsWith(u8, tail, "--")) {
                    i = std.mem.indexOfScalarPos(u8, sql, i, '\n') orelse sql.len;
                } else if (std.mem.startsWith(u8, tail, "/*")) {
                    i = commentEnd(sql, i);
                } else {
                    content = content or !std.ascii.isWhitespace(ch);
                    if (ch == '\'' and i > 0 and std.ascii.toUpper(sql[i - 1]) == 'E' and (i < 2 or !(std.ascii.isAlphanumeric(sql[i - 2]) or sql[i - 2] == '_'))) {
                        // E'...' (e nao nome'...'): a barra escapa o caractere seguinte, o \' nao fecha o texto
                        i += 1;
                        while (i < sql.len and sql[i] != '\'') i += if (sql[i] == '\\') 2 else 1;
                        i = @min(i + 1, sql.len);
                        continue;
                    }
                    // um $ logo depois de um nome e parte dele (a$$), nao abre texto
                    const in_name = i > 0 and (std.ascii.isAlphanumeric(sql[i - 1]) or sql[i - 1] == '_' or sql[i - 1] == '$');
                    const close: []const u8 = if (ch == '\'' or ch == '"') tail[0..1] else if (ch == '$' and !in_name) dollarTag(tail) else "";
                    i = if (close.len == 0) i + 1 else if (std.mem.indexOfPos(u8, sql, i + close.len, close)) |e| e + close.len else sql.len;
                }
            }
            self.rest = sql[@min(i + 1, sql.len)..];
            if (content) return sql[0..i];
        }
        return null;
    }

    // "$$" ou "$nome$" no inicio de `tail` (o que abre um texto entre cifroes); "" se nao for (um parametro $1)
    pub fn dollarTag(tail: []const u8) []const u8 {
        var end: usize = 1;
        while (end < tail.len and (std.ascii.isAlphanumeric(tail[end]) or tail[end] == '_')) end += 1;
        return if (end < tail.len and tail[end] == '$') tail[0 .. end + 1] else "";
    }
};

// O ultimo comando de um texto SQL, o do resultado (os de antes so leem), sem o ";" nem o que vem depois dele
pub fn lastStatement(sql: []const u8) []const u8 {
    var it: Statements = .{ .rest = sql };
    var last = sql;
    while (it.next()) |one| last = one;
    return last;
}

// O fim do comentario /* */ que abre em sql[start]; o DuckDB aninha: cada /* abre um nivel, cada */ fecha um (sem
// fechar: o fim do texto)
pub fn commentEnd(sql: []const u8, start: usize) usize {
    var depth: usize = 0;
    var i = start;
    while (i + 1 < sql.len) {
        if (sql[i] == '/' and sql[i + 1] == '*') {
            depth += 1;
            i += 2;
        } else if (sql[i] == '*' and sql[i + 1] == '/') {
            depth -= 1;
            i += 2;
            if (depth == 0) return i;
        } else i += 1;
    }
    return sql.len;
}

// !T: The SQL box after a template goes in: the box as it is, a blank line and the template at the end (alone when the
// box is empty); nothing is erased. Table and column go as quoted identifiers.
pub fn withTemplate(a: Allocator, box: []const u8, template: []const u8, w: TemplateWords) Allocator.Error![]u8 {
    var out: std.ArrayList(u8) = .empty;
    errdefer out.deinit(a);
    const kept = std.mem.trimEnd(u8, box, " \t\r\n");
    if (kept.len > 0) { // o SQL que ja estava termina com ; (os dois comandos rodam), depois uma linha em branco
        try out.appendSlice(a, kept);
        // depois de um comentario "--" o ; vai na linha de baixo: na mesma linha o comentario o engoliria
        const last_line = kept[if (std.mem.lastIndexOfScalar(u8, kept, '\n')) |n| n + 1 else 0..];
        const commented = std.mem.indexOf(u8, last_line, "--") != null;
        try out.appendSlice(a, if (commented) "\n;\n\n" else if (kept[kept.len - 1] == ';') "\n\n" else ";\n\n");
    }
    var rest = template;
    while (std.mem.indexOfScalar(u8, rest, '{')) |open| {
        const close = std.mem.indexOfScalarPos(u8, rest, open, '}') orelse break;
        const word = rest[open + 1 .. close];
        try out.appendSlice(a, rest[0..open]);
        if (std.mem.eql(u8, word, "t")) try writeIdent(&out, a, w.table) else if (std.mem.eql(u8, word, "c")) try writeIdent(&out, a, w.column) else try out.appendSlice(a, if (std.mem.eql(u8, word, "text")) w.text else w.empty);
        rest = rest[close + 1 ..];
    }
    try out.appendSlice(a, rest);
    return out.toOwnedSlice(a);
}

// !T: DESCRIBE gives name, type and YES/NO null as text (same 3 fields as python_pyqt6 get_table_schema)
pub fn buildSchema(a: Allocator, tables: []const []const u8, table: []const u8) BuildError![:0]u8 {
    if (!contains(tables, table)) return error.TableNotFound;
    var out: std.ArrayList(u8) = .empty;
    errdefer out.deinit(a);
    try out.appendSlice(a, "DESCRIBE ");
    try writeIdent(&out, a, table);
    return out.toOwnedSliceSentinel(a, 0);
}

// !T: SQL of the Schema tab export: column, type and nullable with the titles of the screen and Yes/No in the screen
// language (DuckDB's DESCRIBE says YES/NO), the same table the tab shows: with the fourth title, the primary key position
// of each column as `rows` (the grid of the tab) has it
pub fn buildSchemaExport(a: Allocator, table: []const u8, titles: []const [:0]const u8, rows: []const []const ?[]const u8, yes: []const u8, no: []const u8) Allocator.Error![:0]u8 {
    var out: std.ArrayList(u8) = .empty;
    errdefer out.deinit(a);
    try out.appendSlice(a, "SELECT column_name AS ");
    try writeIdent(&out, a, titles[0]);
    try out.appendSlice(a, ", column_type AS ");
    try writeIdent(&out, a, titles[1]);
    try out.appendSlice(a, ", CASE \"null\" WHEN 'YES' THEN ");
    try writeLiteral(&out, a, yes);
    try out.appendSlice(a, " ELSE ");
    try writeLiteral(&out, a, no);
    try out.appendSlice(a, " END AS ");
    try writeIdent(&out, a, titles[2]);
    if (titles.len > 3) {
        try out.appendSlice(a, ", CASE column_name");
        for (rows) |row| if (row[3]) |pos| if (pos.len > 0) {
            try out.appendSlice(a, " WHEN ");
            try writeLiteral(&out, a, row[0] orelse "");
            try out.print(a, " THEN {s}", .{pos});
        };
        try out.appendSlice(a, " END AS ");
        try writeIdent(&out, a, titles[3]);
    }
    try out.appendSlice(a, " FROM (DESCRIBE ");
    try writeIdent(&out, a, table);
    try out.append(a, ')');
    return out.toOwnedSliceSentinel(a, 0);
}

// !T: SQL of the database schema export: one row per column of every table of the open file (table, column, type,
// nullable), with the titles and the Yes/No of the screen language, in the order of the table list
pub fn buildDbSchemaExport(a: Allocator, titles: [4][]const u8, yes: []const u8, no: []const u8) Allocator.Error![:0]u8 {
    var out: std.ArrayList(u8) = .empty;
    errdefer out.deinit(a);
    try out.appendSlice(a, "SELECT table_name AS ");
    try writeIdent(&out, a, titles[0]);
    try out.appendSlice(a, ", column_name AS ");
    try writeIdent(&out, a, titles[1]);
    try out.appendSlice(a, ", data_type AS ");
    try writeIdent(&out, a, titles[2]);
    try out.appendSlice(a, ", CASE WHEN is_nullable THEN ");
    try writeLiteral(&out, a, yes);
    try out.appendSlice(a, " ELSE ");
    try writeLiteral(&out, a, no);
    try out.appendSlice(a, " END AS ");
    try writeIdent(&out, a, titles[3]);
    try out.appendSlice(a, " FROM duckdb_columns() WHERE database_name = current_database() AND schema_name = current_schema() " ++
        "ORDER BY table_name, column_index");
    return out.toOwnedSliceSentinel(a, 0);
}

// -------------------------------------------------------------------- tests

const t = std.testing;

test "extension decides the source kind" {
    try t.expectEqual(.duckdb, try sourceKind("C:\\data\\sample.duckdb"));
    try t.expectEqual(.duckdb, try sourceKind("/tmp/x.DB"));
    try t.expectEqual(.sqlite, try sourceKind("a.SQLite3"));
    try t.expectEqual(.sqlite, try sourceKind("a b.sqlite"));
    try t.expectEqual(.access, try sourceKind("2026-07-14 DB4.accdb"));
    try t.expectEqual(.access, try sourceKind("old.MDB"));
    try t.expectError(error.UnsupportedExtension, sourceKind("invalid.txt"));
    try t.expectError(error.UnsupportedExtension, sourceKind("noext"));
}

const t_tables = [_][]const u8{ "RANGER_SOACCU", "odd\"name" };
const t_cols = [_][]const u8{ "ID", "NAME" };

test "plain page select" {
    const b = try buildSelect(t.allocator, .{ .table = "RANGER_SOACCU", .tables = &t_tables, .columns = &t_cols });
    defer b.deinit(t.allocator);
    try t.expectEqualStrings("SELECT * FROM \"RANGER_SOACCU\" LIMIT 100 OFFSET 0", b.sql);
    try t.expectEqual(0, b.params.len);
    const all = try buildSelect(t.allocator, .{ .table = "RANGER_SOACCU", .tables = &t_tables, .columns = &t_cols, .limit = 0 });
    defer all.deinit(t.allocator);
    try t.expectEqualStrings("SELECT * FROM \"RANGER_SOACCU\"", all.sql);
    var lit: std.ArrayList(u8) = .empty;
    defer lit.deinit(t.allocator);
    try writeLiteral(&lit, t.allocator, "C:\\a'b.duckdb");
    try t.expectEqualStrings("'C:\\a''b.duckdb'", lit.items);
}

test "unknown table and column are rejected, identifiers are quoted" {
    try t.expectError(error.TableNotFound, buildSelect(t.allocator, .{ .table = "x\"; DROP TABLE y; --", .tables = &t_tables, .columns = &t_cols }));
    try t.expectError(error.TableNotFound, buildSchema(t.allocator, &t_tables, "nope"));
    try t.expectError(error.ColumnNotFound, buildSelect(t.allocator, .{ .table = "RANGER_SOACCU", .tables = &t_tables, .columns = &t_cols, .sort_column = "EVIL" }));
    try t.expectError(error.ColumnNotFound, buildCount(t.allocator, .{
        .table = "RANGER_SOACCU",
        .tables = &t_tables,
        .columns = &t_cols,
        .criteria = &.{.{ .column = "EVIL", .op = .equals, .value = "1" }},
    }));
    const s = try buildSchema(t.allocator, &t_tables, "odd\"name");
    defer t.allocator.free(s);
    try t.expectEqualStrings("DESCRIBE \"odd\"\"name\"", s);
}

test "1.5.1: a /* */ comment inside a comment (DuckDB nests them) does not end the outer one" {
    var it: Statements = .{ .rest = "SELECT 1 /* a /* b */ ; c */ AS a; SELECT 2" };
    try t.expectEqualStrings("SELECT 1 /* a /* b */ ; c */ AS a", it.next().?);
    try t.expectEqualStrings(" SELECT 2", it.next().?);
    try t.expectEqual(null, it.next());
}

test "1.5.1: a $ after a name is part of the name (a$$), not the start of a $$ text" {
    var it: Statements = .{ .rest = "SELECT 1 AS a$$; SELECT 2" };
    try t.expectEqualStrings("SELECT 1 AS a$$", it.next().?);
    try t.expectEqualStrings(" SELECT 2", it.next().?);
    try t.expectEqual(null, it.next());
}

test "1.5.1: the statements of a SQL text, one at a time; a semicolon in text, a name or a comment does not cut" {
    const sql = "SELECT ';' AS \"a;b\", $$x;y$$, $t$;$t$ -- n;ota\n;; /* c;c */ ;\n SELECT $1 ; -- fim;\n";
    var it: Statements = .{ .rest = sql };
    try t.expectEqualStrings("SELECT ';' AS \"a;b\", $$x;y$$, $t$;$t$ -- n;ota\n", it.next().?);
    try t.expectEqualStrings("\n SELECT $1 ", it.next().?);
    try t.expectEqual(null, it.next());
    it = .{ .rest = " \n-- so um comentario" };
    try t.expectEqual(null, it.next());
    it = .{ .rest = "SELECT 'aberto; SELECT 2" }; // texto que nao fecha: um pedaco so (o DuckDB da o erro)
    try t.expectEqualStrings("SELECT 'aberto; SELECT 2", it.next().?);
    try t.expectEqual(null, it.next());
    // E'...': a barra escapa o caractere seguinte (o \' nao fecha o texto); sem o E, a barra e so uma barra
    it = .{ .rest = "SELECT E'it\\'s; ok' AS x" };
    try t.expectEqualStrings("SELECT E'it\\'s; ok' AS x", it.next().?);
    try t.expectEqual(null, it.next());
    it = .{ .rest = "SELECT 'a\\'; SELECT 2" };
    try t.expectEqualStrings("SELECT 'a\\'", it.next().?);
    try t.expectEqualStrings(" SELECT 2", it.next().?);
    try t.expectEqual(null, it.next());
}

test "1.5.0: SQL templates with the table and its first column quoted; the box keeps its text, the template after a blank line" {
    const words: TemplateWords = .{ .table = "a\"b", .column = "c d", .text = "texto", .empty = "vazios" };
    const alone = try withTemplate(t.allocator, " \n", sql_templates[1][1], words);
    defer t.allocator.free(alone);
    try t.expectEqualStrings("SELECT * FROM \"a\"\"b\" WHERE CAST(\"c d\" AS VARCHAR) ILIKE '%texto%' LIMIT 100;", alone);
    // o SQL que ja estava sem ponto e virgula ganha um: os dois comandos rodam (1.5.1; dava erro de sintaxe)
    const after = try withTemplate(t.allocator, "SELECT 1 \n", sql_templates[6][1], words);
    defer t.allocator.free(after);
    try t.expectEqualStrings("SELECT 1;\n\nSELECT COUNT(*) AS total, COUNT(*) FILTER (WHERE \"c d\" IS NULL OR trim(CAST(\"c d\" AS VARCHAR)) = '') AS vazios FROM \"a\"\"b\";", after);
    // depois de um comentario "--" no fim, o ponto e virgula vai na linha de baixo (na mesma linha o comentario o engoliria)
    const commented = try withTemplate(t.allocator, "SELECT 1; -- a;", sql_templates[0][1], words);
    defer t.allocator.free(commented);
    try t.expectEqualStrings("SELECT 1; -- a;\n;\n\nSELECT * FROM \"a\"\"b\" LIMIT 100;", commented);
    try t.expectEqual(7, sql_templates.len);
    for (sql_templates) |tp| { // so leitura e nenhuma palavra sem trocar
        const sql = try withTemplate(t.allocator, "", tp[1], words);
        defer t.allocator.free(sql);
        try t.expect(std.mem.startsWith(u8, sql, "SELECT ") and std.mem.indexOfAny(u8, sql, "{}") == null);
    }
}

test "search, criteria, sort and paging" {
    const b = try buildSelect(t.allocator, .{
        .table = "RANGER_SOACCU",
        .tables = &t_tables,
        .columns = &t_cols,
        .search = "acao",
        .criteria = &.{
            .{ .column = "ID", .op = .greater, .value = "10" },
            .{ .column = "NAME", .op = .is_null },
            .{ .column = "NAME", .op = .equals, .value = "" }, // incompleto: ignorado
        },
        .match_any = true,
        .sort_column = "NAME",
        .sort_desc = true,
        .limit = 50,
        .offset = 150,
    });
    defer b.deinit(t.allocator);
    const n = "strip_accents(lower(CAST(\"NAME\" AS VARCHAR)))";
    const i = "strip_accents(lower(CAST(\"ID\" AS VARCHAR)))";
    const p = "strip_accents(lower(CAST(? AS VARCHAR)))";
    try t.expectEqualStrings("SELECT * FROM \"RANGER_SOACCU\" WHERE ((contains(" ++ i ++ ", " ++ p ++ ")) OR (contains(" ++ n ++ ", " ++ p ++ ")))" ++
        " AND (CASE WHEN TRY_CAST(? AS DOUBLE) IS NOT NULL THEN TRY_CAST(\"ID\" AS DOUBLE) > TRY_CAST(? AS DOUBLE) ELSE " ++ i ++ " > " ++ p ++ " END" ++
        " OR \"NAME\" IS NULL) ORDER BY \"NAME\" DESC NULLS LAST LIMIT 50 OFFSET 150", b.sql);
    try t.expectEqual(5, b.params.len);
    try t.expectEqualStrings("acao", b.params[1]);
    try t.expectEqualStrings("10", b.params[4]);
    // o numero de '?' sempre bate com o numero de parametros
    try t.expectEqual(b.params.len, std.mem.count(u8, b.sql, "?"));
}

test "search words: all of them in the same column, any order; blank search filters nothing" {
    const b = try buildCount(t.allocator, .{ .table = "RANGER_SOACCU", .tables = &t_tables, .columns = &t_cols, .search = " campo\ttensao " });
    defer b.deinit(t.allocator);
    const n = "strip_accents(lower(CAST(\"NAME\" AS VARCHAR)))";
    const i = "strip_accents(lower(CAST(\"ID\" AS VARCHAR)))";
    const p = "strip_accents(lower(CAST(? AS VARCHAR)))";
    try t.expectEqualStrings("SELECT COUNT(*) FROM \"RANGER_SOACCU\" WHERE ((contains(" ++ i ++ ", " ++ p ++ ") AND contains(" ++ i ++ ", " ++ p ++ "))" ++
        " OR (contains(" ++ n ++ ", " ++ p ++ ") AND contains(" ++ n ++ ", " ++ p ++ ")))", b.sql);
    try t.expectEqualSlices(u8, "campo", b.params[0]);
    try t.expectEqualSlices(u8, "tensao", b.params[3]);
    try t.expectEqual(4, b.params.len);
    const blank = try buildCount(t.allocator, .{ .table = "RANGER_SOACCU", .tables = &t_tables, .columns = &t_cols, .search = "  " });
    defer blank.deinit(t.allocator);
    try t.expectEqualStrings("SELECT COUNT(*) FROM \"RANGER_SOACCU\"", blank.sql);
}

test "marked rows: only them in table order, or the rest of the search without them; the identity as first column" {
    const marks = [_][]const u8{ "7", "42" };
    const rid = "mdb2sql_row.rowid";
    const in = "(CAST(? AS BIGINT), CAST(? AS BIGINT))";
    // so as marcadas: a busca, os filtros e a ordenacao da tela nao valem; ordem da tabela
    const top = try buildSelect(t.allocator, .{ .table = "RANGER_SOACCU", .tables = &t_tables, .columns = &t_cols, .search = "x", .sort_column = "NAME", .limit = 0, .key = .rowid, .with_key = true, .marks = &marks, .marked = .only });
    defer top.deinit(t.allocator);
    try t.expectEqualStrings("SELECT " ++ rid ++ " AS mdb2sql_key, * FROM \"RANGER_SOACCU\" AS mdb2sql_row WHERE " ++ rid ++ " IN " ++ in ++ " ORDER BY " ++ rid, top.sql);
    try t.expectEqualStrings("42", top.params[1]);
    // o resto da busca, sem repetir as marcadas (tabela sem rowid: o texto da linha inteira)
    const rest = try buildCount(t.allocator, .{ .table = "RANGER_SOACCU", .tables = &t_tables, .columns = &t_cols, .search = "x", .key = .hash, .marks = &marks, .marked = .without });
    defer rest.deinit(t.allocator);
    try t.expect(std.mem.endsWith(u8, rest.sql, ")) AND md5(CAST(mdb2sql_row AS VARCHAR)) NOT IN (?, ?)"));
    try t.expectEqual(4, rest.params.len);
    try t.expectEqual(rest.params.len, std.mem.count(u8, rest.sql, "?"));
    const plain = try buildCount(t.allocator, .{ .table = "RANGER_SOACCU", .tables = &t_tables, .columns = &t_cols, .key = .rowid, .marks = &marks, .marked = .without });
    defer plain.deinit(t.allocator);
    try t.expectEqualStrings("SELECT COUNT(*) FROM \"RANGER_SOACCU\" AS mdb2sql_row WHERE " ++ rid ++ " NOT IN " ++ in, plain.sql);
    // nenhuma marcada: "so as marcadas" nao traz linha nenhuma, e a busca fica como era
    const none = try buildCount(t.allocator, .{ .table = "RANGER_SOACCU", .tables = &t_tables, .columns = &t_cols, .key = .rowid, .marked = .only });
    defer none.deinit(t.allocator);
    try t.expectEqualStrings("SELECT COUNT(*) FROM \"RANGER_SOACCU\" AS mdb2sql_row WHERE 1 = 0", none.sql);
    const same = try buildSelect(t.allocator, .{ .table = "RANGER_SOACCU", .tables = &t_tables, .columns = &t_cols, .key = .rowid, .marked = .without });
    defer same.deinit(t.allocator);
    try t.expectEqualStrings("SELECT * FROM \"RANGER_SOACCU\" AS mdb2sql_row LIMIT 100 OFFSET 0", same.sql);
    try t.expect(hasRowidColumn(&.{ "ID", "RowId" }) and !hasRowidColumn(&t_cols));
}

test "count shares the filter and has no paging" {
    const b = try buildCount(t.allocator, .{
        .table = "RANGER_SOACCU",
        .tables = &t_tables,
        .columns = &t_cols,
        .criteria = &.{ .{ .column = "NAME", .op = .starts_with, .value = "ab" }, .{ .column = "ID", .op = .not_equals, .value = "3" } },
    });
    defer b.deinit(t.allocator);
    try t.expect(std.mem.startsWith(u8, b.sql, "SELECT COUNT(*) FROM \"RANGER_SOACCU\" WHERE (starts_with("));
    try t.expect(std.mem.indexOf(u8, b.sql, ") AND strip_accents(") != null);
    try t.expect(std.mem.indexOf(u8, b.sql, "LIMIT") == null);
    try t.expectEqual(2, b.params.len);
}

test "exact value filter: quoted identifier, bound value, NULL, empty text, AND with the search" {
    const cols = [_][]const u8{ "si\"gla", "ID" };
    const evil = "U9A' OR '1'='1\" --";
    const b = try buildCount(t.allocator, .{
        .table = "odd\"name",
        .tables = &t_tables,
        .columns = &cols,
        .search = "x",
        .criteria = &.{
            .{ .column = "si\"gla", .op = .exact, .value = evil },
            .{ .column = "ID", .op = .is_null },
            .{ .column = "ID", .op = .exact, .value = "" }, // texto vazio e um valor, nao um criterio incompleto
        },
    });
    defer b.deinit(t.allocator);
    try t.expect(std.mem.endsWith(u8, b.sql, " AND (CAST(\"si\"\"gla\" AS VARCHAR) = ? AND \"ID\" IS NULL AND CAST(\"ID\" AS VARCHAR) = ?)"));
    try t.expect(std.mem.startsWith(u8, b.sql, "SELECT COUNT(*) FROM \"odd\"\"name\" WHERE (("));
    // o valor nunca entra no SQL: so como parametro, byte a byte
    try t.expect(std.mem.indexOf(u8, b.sql, "U9A") == null);
    try t.expectEqual(4, b.params.len); // 2 da busca + 2 dos filtros
    try t.expectEqualStrings(evil, b.params[2]);
    try t.expectEqualStrings("", b.params[3]);
    try t.expectEqual(b.params.len, std.mem.count(u8, b.sql, "?"));
    try t.expectError(error.ColumnNotFound, buildSelect(t.allocator, .{
        .table = "RANGER_SOACCU",
        .tables = &t_tables,
        .columns = &t_cols,
        .criteria = &.{.{ .column = "NAME\" = 1 OR \"x", .op = .exact, .value = "1" }},
    }));
}
