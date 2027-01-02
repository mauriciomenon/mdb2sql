// Pesquisa de termos (aba Pesquisa Avancada): uma lista colada, um termo por linha, procurada em todas as colunas das
// tabelas do escopo. Generica: vale para qualquer banco e qualquer tabela.
// !T: Term search. The pasted list goes into a temporary table of the engine (temp.main.mdb2sql_terms) and each
// table of the scope is matched against it by a join, never row by row in the UI: every column as text (CAST AS
// VARCHAR), equal to the term without the spaces at the ends (whole value) or holding it (contains), ignoring case.
// A row found by two terms counts and shows twice, once per term, in the order of the pasted list. Several steps ("In
// results"): each one looks only at the rows the one before it found.

const std = @import("std");
const dbm = @import("db.zig");
const query = dbm.query;
const exporter = @import("exporter.zig");
const gridtools = @import("gridtools.zig");
const Progress = exporter.Progress;
const Marks = dbm.marks.Marks;
const Allocator = std.mem.Allocator;
const Db = dbm.Db;

pub const Match = @import("settings.zig").TermMatch; // whole | contains

const terms_table = "temp.main.mdb2sql_terms"; // step, ord, term, k (o termo em minusculas)
const row = query.row_alias;

// Termos da caixa: cada linha sem espacos nas pontas (a linha inteira e um termo, com os espacos de dentro); o
// repetido vale uma vez (a primeira). A quebra no fim da colagem do Excel nao abre outra linha
pub const List = struct {
    terms: []const []const u8, // fatias do texto, na ordem colada
    repeated: usize, // linhas que repetem um termo anterior
};

// Preferencias: linha em branco e linha so com "-" (" - " tambem; "TAG-1" fica) nao viram termo;
// desligadas, viram: o termo vazio acha celula vazia, "-" e um termo comum
pub const Ignore = struct { blank: bool = true, dash: bool = true };

// Pedido 102 (dono 16/12; ~14h: pelo menos 2 encontradas e 2 nao): os exemplos da caixa vazia da Pesquisa Avancada e do
// "Como a pesquisa compara", os mesmos das outras 3 (os do Rust, 4d68aa4, TERM_EXAMPLES), iguais nos 3 idiomas e
// conferidos no motor (teste "request 102: ..."): o termo, as celulas que ele encontra e as que nao encontra (", " entre
// elas); `text`: a ultima que nao encontra e de uma coluna de texto (os numeros sem ela sao de colunas numericas).
// Dono 16/12 ~14h58: 2 por modo, para caberem no espacamento padrao; a linha do numero saiu (a regra dele fica no "Como
// a pesquisa compara"); Exato ABC-123 nao encontra "ABC-1234, AB"
pub const Example = struct { match: Match, term: []const u8, finds: []const u8, misses: []const u8, text: bool = false };

pub const examples = [_]Example{
    .{ .match = .whole, .term = "ABC-123", .finds = "ABC-123, abc-123", .misses = "ABC-1234, AB" },
    .{ .match = .whole, .term = "ação", .finds = "Ação, ACAO", .misses = "reação, ações" },
    .{ .match = .whole, .term = "U9A", .finds = "U9A, u9a", .misses = "U19A, U9A1" }, // dono 17/12: 3 por modo
    .{ .match = .contains, .term = "ABC", .finds = "ABC-123, xabcx", .misses = "AB-C, A BC" },
    .{ .match = .contains, .term = "ação", .finds = "Reação, ACAO 1", .misses = "aça, ações" },
    .{ .match = .contains, .term = "U9", .finds = "U9A, XU9", .misses = "U19A, U 9" },
};

// As linhas da caixa (\r\n, \n ou \r, como nas outras 3): a quebra no fim da colagem do Excel nao abre linha e a caixa
// vazia nao tem linha. "N linhas de entrada" e quantas sao (secao 22: nao muda com as Preferencias)
pub const Lines = struct {
    rest: ?[]const u8,

    pub fn init(text: []const u8) Lines {
        if (text.len == 0) return .{ .rest = null };
        const cut: usize = if (std.mem.endsWith(u8, text, "\r\n")) 2 else if (text[text.len - 1] == '\n' or text[text.len - 1] == '\r') 1 else 0;
        return .{ .rest = text[0 .. text.len - cut] };
    }

    pub fn next(self: *Lines) ?[]const u8 {
        const s = self.rest orelse return null;
        const i = std.mem.indexOfAny(u8, s, "\r\n") orelse {
            self.rest = null;
            return s;
        };
        const step: usize = if (s[i] == '\r' and i + 1 < s.len and s[i + 1] == '\n') 2 else 1;
        self.rest = s[i + step ..];
        return s[0..i];
    }
};

pub fn lineCount(text: []const u8) usize {
    var lines = Lines.init(text);
    var n: usize = 0;
    while (lines.next()) |_| n += 1;
    return n;
}

// Minuscula de uma letra nos alfabetos dos bancos (ASCII, Latin-1, Latin Extended-A, grego e cirilico basicos), o que
// str.lower, toLowerCase e strings.ToLower das outras 3 fazem neles; outras letras comparam como escritas
pub fn lowerRune(c: u21) u21 {
    return switch (c) {
        'A'...'Z', 0xC0...0xD6, 0xD8...0xDE, 0x391...0x3A1, 0x3A3...0x3AB, 0x410...0x42F => c + 32,
        0x100...0x12F, 0x132...0x137, 0x14A...0x177 => c | 1, // maiuscula par, minuscula impar
        0x139...0x148, 0x179...0x17E => if (c % 2 == 1) c + 1 else c, // maiuscula impar
        0x178 => 0xFF,
        0x400...0x40F => c + 80,
        else => c,
    };
}

// A minuscula sem acento, como o strip_accents do motor (NFD sem as marcas); as letras sem decomposicao (ø, æ, ł, đ, ß)
// ficam como estao (dono 16/12: "acao" e "ação" sao o mesmo termo)
// shortcut: only Latin-1 and Latin Extended-A letters lose the accent here (the engine strips every script); widen this
// table if a database needs another one
fn baseRune(c: u21) u21 {
    return switch (c) {
        0xE0...0xE5, 0x101, 0x103, 0x105 => 'a',
        0xE7, 0x107, 0x109, 0x10B, 0x10D => 'c',
        0x10F => 'd',
        0xE8...0xEB, 0x113, 0x115, 0x117, 0x119, 0x11B => 'e',
        0x11D, 0x11F, 0x121, 0x123 => 'g',
        0x125 => 'h',
        0xEC...0xEF, 0x129, 0x12B, 0x12D, 0x12F => 'i',
        0x135 => 'j',
        0x137 => 'k',
        0x13A, 0x13C, 0x13E => 'l',
        0xF1, 0x144, 0x146, 0x148 => 'n',
        0xF2...0xF6, 0x14D, 0x14F, 0x151 => 'o',
        0x155, 0x157, 0x159 => 'r',
        0x15B, 0x15D, 0x15F, 0x161 => 's',
        0x163, 0x165 => 't',
        0xF9...0xFC, 0x169, 0x16B, 0x16D, 0x16F, 0x171, 0x173 => 'u',
        0x175 => 'w',
        0xFD, 0xFF, 0x177 => 'y',
        0x17A, 0x17C, 0x17E => 'z',
        else => c,
    };
}

// A chave do repetido: o texto em minusculas e, nos termos, sem acentos, como a comparacao (UTF-8 invalido: so as letras ASCII)
pub fn foldKey(a: Allocator, text: []const u8, fold: enum { case, accents }) Allocator.Error![]u8 {
    const view = std.unicode.Utf8View.init(text) catch return std.ascii.allocLowerString(a, text);
    var out: std.ArrayList(u8) = .empty;
    errdefer out.deinit(a);
    var it = view.iterator();
    while (it.nextCodepoint()) |c| {
        var buf: [4]u8 = undefined;
        const lower = lowerRune(c);
        const n = std.unicode.utf8Encode(if (fold == .accents) baseRune(lower) else lower, &buf) catch unreachable; // so letras validas
        try out.appendSlice(a, buf[0..n]);
    }
    return out.toOwnedSlice(a);
}

// A linha sem os espacos das pontas, tambem os do Unicode, como o strip do Python (UTF-8 invalido: so os ASCII)
fn trimLine(line: []const u8) []const u8 {
    const view = std.unicode.Utf8View.init(line) catch return std.mem.trim(u8, line, &std.ascii.whitespace);
    var it = view.iterator();
    var start = line.len;
    var end: usize = 0;
    var at: usize = 0; // onde comeca a letra lida
    while (it.nextCodepoint()) |c| : (at = it.i) switch (c) {
        0x09...0x0D, 0x1C...0x20, 0x85, 0xA0, 0x1680, 0x2000...0x200A, 0x2028, 0x2029, 0x202F, 0x205F, 0x3000 => {},
        else => {
            start = @min(start, at);
            end = it.i;
        },
    };
    return line[@min(start, end)..end];
}

// Termos da caixa e repetidos ("8 termos, 1 repetido"; o Pesquisar so com algum termo): refeitos quando o texto ou
// as Preferencias mudam
pub fn countBox(a: Allocator, text: []const u8, ignore: Ignore) Allocator.Error![2]usize {
    const list = try parse(a, text, ignore);
    defer a.free(list.terms);
    return .{ list.terms.len, list.repeated };
}

pub fn parse(a: Allocator, text: []const u8, ignore: Ignore) Allocator.Error!List {
    var seen: std.StringHashMapUnmanaged(void) = .empty;
    defer {
        var keys = seen.keyIterator();
        while (keys.next()) |k| a.free(k.*);
        seen.deinit(a);
    }
    var terms: std.ArrayList([]const u8) = .empty;
    errdefer terms.deinit(a);
    var repeated: usize = 0;
    var lines = Lines.init(text);
    while (lines.next()) |raw| {
        const term = trimLine(raw);
        if ((ignore.blank and term.len == 0) or (ignore.dash and std.mem.eql(u8, term, "-"))) continue;
        // repetido sem diferenciar maiusculas, acentuadas tambem (Tensao/TENSAO), como nas outras 3 e como a comparacao
        const key = try foldKey(a, term, .accents);
        const slot = try seen.getOrPut(a, key);
        if (slot.found_existing) {
            a.free(key);
            repeated += 1;
        } else try terms.append(a, term);
    }
    return .{ .terms = try terms.toOwnedSlice(a), .repeated = repeated };
}

// Uma etapa da pesquisa como a tela a guarda: a lista colada, os termos dela (fatias do texto), o modo e as linhas que as
// Preferencias deixaram de fora. Tudo do gpa de init
pub const Step = struct {
    text: []const u8,
    list: List,
    match: Match = .whole,
    ignore: Ignore = .{},

    pub fn init(gpa: Allocator, text: []const u8, match: Match, ignore: Ignore) Allocator.Error!Step {
        const own = try gpa.dupe(u8, text);
        errdefer gpa.free(own);
        return .{ .text = own, .list = try parse(gpa, own, ignore), .match = match, .ignore = ignore };
    }

    pub fn deinit(s: *const Step, gpa: Allocator) void {
        gpa.free(s.list.terms);
        gpa.free(s.text);
    }
};

pub const Pair = struct { term: usize, table: usize, rows: u64 }; // term: o indice na ultima etapa

// Tabela com acerto: indice em db.table_names, linhas achadas (cada linha uma vez, item 19 d), identidade de linha e
// as colunas (do arena do resultado). numeric: quais colunas sao numericas (o Exato com numero as compara pelo valor)
pub const Table = struct {
    table: usize,
    rows: u64 = 0,
    key: query.RowKey,
    columns: []const []const u8,
    numeric: []const bool,
    from: ?[]const u8 = null, // a SELECT com chave da tabela (Db.keyed), so com key .rowid; copia do resultado
};

// Uma etapa pesquisada: os termos sem os repetidos, na ordem colada; numbers: Exato com algum termo que e numero
pub const StepTerms = struct { match: Match, terms: []const []const u8 = &.{}, numbers: bool = false };

pub const Result = struct {
    arena: std.heap.ArenaAllocator,
    steps: []const StepTerms = &.{}, // na ordem em que foram pesquisadas; as linhas achadas sao as da ultima
    terms: []const []const u8 = &.{}, // os termos de todas as etapas, cada um uma vez, na ordem delas e da lista colada
    repeated: usize = 0, // na lista da ultima etapa
    pairs: []const Pair = &.{}, // da ultima etapa, na ordem das tabelas; dentro da tabela, na ordem dos termos
    tables: []const Table = &.{}, // na ordem da lista de tabelas
    only: ?usize = null, // pesquisou so esta tabela ("Tabela atual"); null = todas
    found: usize = 0, // termos com pelo menos uma linha
    rows: u64 = 0,
    not_found: [:0]const u8 = "", // os termos sem acerto na etapa deles, um por linha (a caixa copiavel da tela)

    pub fn deinit(r: *Result) void {
        r.arena.deinit();
    }
};

// Pesquisa de uma etapa so
pub fn search(db: *Db, gpa: Allocator, text: []const u8, match: Match, only: ?usize, ignore: Ignore, progress: *Progress) !Result {
    const step = try Step.init(gpa, text, match, ignore);
    defer step.deinit(gpa);
    return searchSteps(db, gpa, &.{step}, only, progress);
}

// Pesquisa as etapas em todas as tabelas (only = null) ou so na tabela `only`: uma linha fica quando toda etapa a acha.
// Cancelar: error.Canceled (ou o erro do DuckDB interrompido); nada pela metade e devolvido.
pub fn searchSteps(db: *Db, gpa: Allocator, steps: []const Step, only: ?usize, progress: *Progress) !Result {
    var res: Result = .{ .arena = .init(gpa), .only = only };
    errdefer res.deinit();
    const a = res.arena.allocator();
    const names = db.table_names;
    const first: usize = @min(only orelse 0, names.len);
    const last: usize = if (only != null) @min(first + 1, names.len) else names.len;
    progress.begin(last - first);

    const searched = try a.alloc(StepTerms, steps.len);
    const found = try a.alloc([]bool, steps.len); // por etapa e termo
    for (steps, searched) |step, *s| {
        const own = try a.alloc([]const u8, step.list.terms.len);
        for (step.list.terms, own) |term, *o| o.* = try a.dupe(u8, term);
        s.* = .{ .match = step.match, .terms = own };
        res.repeated = step.list.repeated;
    }
    const keys = try loadTerms(db, a, searched, &res.repeated);
    var any = searched.len > 0;
    for (searched, found) |s, *f| {
        f.* = try a.alloc(bool, s.terms.len);
        @memset(f.*, false);
        any = any and s.terms.len > 0;
    }
    try findNumbers(db, searched);
    res.steps = searched;

    var cols = try db.runMax(columns_sql, &.{}, std.math.maxInt(usize));
    defer cols.deinit();
    var pairs: std.ArrayList(Pair) = .empty;
    var tables: std.ArrayList(Table) = .empty;
    var parts: std.ArrayList(Table) = .empty;
    defer parts.deinit(gpa);
    var i = first;
    while (i < last) {
        try progress.check();
        const end = @min(i + batch, last);
        parts.clearRetainingCapacity();
        if (any) for (i..end) |ti| {
            if (db.isBroken(names[ti])) continue; // 412: sem colunas, como o Rust; o schema dela daria o erro
            const tc = try tableColumns(db, a, &cols, names[ti]);
            if (tc.names.len == 0) continue;
            const key: query.RowKey = if (query.hasRowidColumn(tc.names)) .hash else .rowid;
            try parts.append(gpa, .{ .table = ti, .columns = tc.names, .numeric = tc.numeric, .key = key, .from = if (key == .rowid) db.keyed.get(names[ti]) else null });
        };
        if (parts.items.len > 0) {
            // as tabelas do lote numa consulta so; se ela falhar (view sem rowid), uma por uma
            if (countRows(db, gpa, names, parts.items, searched)) |grid| {
                var g = grid;
                defer g.deinit();
                for (g.rows) |r| {
                    const p = std.fmt.parseInt(usize, r[0] orelse continue, 10) catch continue;
                    if (p < parts.items.len) try addCount(a, &pairs, found, &parts.items[p], r);
                }
            } else |e| {
                if (e != error.DuckDb or progress.cancel.load(.monotonic)) return e;
                for (parts.items) |*part| {
                    var g = try countAlone(db, gpa, names, part, searched, progress);
                    defer g.deinit();
                    for (g.rows) |r| try addCount(a, &pairs, found, part, r);
                }
            }
            for (parts.items) |part| if (part.rows > 0) {
                var hit = part;
                if (part.from) |f| hit.from = try a.dupe(u8, f);
                try tables.append(a, hit);
                res.rows += part.rows;
            };
        }
        progress.add(end - i);
        i = end;
    }
    try progress.check(); // Cancelar durante a ultima tabela tambem e cancelar
    res.pairs = pairs.items;
    res.tables = tables.items;
    try listMissing(a, &res, keys, found);
    return res;
}

// Os termos de todas as etapas e os que nao acharam nada na etapa deles, cada um uma vez (o mesmo termo em duas etapas e um
// so: `keys`, de loadTerms), na ordem das etapas
fn listMissing(a: Allocator, res: *Result, keys: []const []const usize, found: []const []const bool) Allocator.Error!void {
    var total: usize = 0;
    for (res.steps) |s| total += s.terms.len;
    const listed = try a.alloc(bool, total);
    const lost = try a.alloc(bool, total);
    @memset(listed, false);
    @memset(lost, false);
    var terms: std.ArrayList([]const u8) = .empty;
    var missing: std.ArrayList(u8) = .empty;
    var n_missing: usize = 0;
    for (res.steps, keys, found) |s, step_keys, hits| for (s.terms, step_keys, hits) |term, key, hit| {
        if (!listed[key]) try terms.append(a, term);
        listed[key] = true;
        if (hit or lost[key]) continue;
        lost[key] = true;
        if (n_missing > 0) try missing.append(a, '\n');
        try missing.appendSlice(a, term);
        n_missing += 1;
    };
    res.terms = terms.items;
    res.found = terms.items.len - n_missing;
    res.not_found = try missing.toOwnedSliceSentinel(a, 0);
}

// As marcas das linhas que continuam no resultado; as outras saem
pub fn survivingMarks(db: *Db, gpa: Allocator, res: *const Result, marks: *const Marks, progress: *Progress) !Marks {
    var kept = try Marks.init(gpa, marks.tables.len);
    errdefer kept.deinit(gpa);
    for (res.tables) |hit| {
        const keys = marks.of(hit.table);
        if (keys.len == 0) continue;
        try progress.check();
        var sql: std.ArrayList(u8) = .empty;
        defer sql.deinit(gpa);
        var params: std.ArrayList([]const u8) = .empty;
        defer params.deinit(gpa);
        try sql.appendSlice(gpa, "WITH ");
        try writeSteps(&sql, gpa, db.table_names[hit.table], hit, res.steps, 0, false);
        try sql.print(gpa, " SELECT DISTINCT m.k FROM " ++ step_name ++ " m WHERE m.k IN ", .{ 0, res.steps.len - 1 });
        try query.writeKeys(&sql, &params, gpa, hit.key, keys);
        try sql.append(gpa, 0);
        var g = try db.runMax(sql.items[0 .. sql.items.len - 1 :0], params.items, std.math.maxInt(usize));
        defer g.deinit();
        for (g.rows) |r| try kept.add(gpa, hit.table, r[0] orelse continue);
    }
    try progress.check(); // Cancelar durante a ultima tabela tambem e cancelar
    return kept;
}

const columns_sql = "SELECT table_name, column_name, data_type FROM duckdb_columns() WHERE database_name = current_database() " ++
    "AND schema_name = current_schema() ORDER BY table_name, column_index";

// Coluna numerica (inteiro, decimal, double): em Exato com numeros vale o valor dela
fn isNumericType(ty: []const u8) bool {
    if (std.mem.startsWith(u8, ty, "DECIMAL")) return true;
    for ([_][]const u8{ "TINYINT", "SMALLINT", "INTEGER", "BIGINT", "HUGEINT", "UTINYINT", "USMALLINT", "UINTEGER", "UBIGINT", "UHUGEINT", "FLOAT", "DOUBLE" }) |n|
        if (std.mem.eql(u8, ty, n)) return true;
    return false;
}

// !T: Whole value with numbers (items 13 a and 20): the loose reading is for the TERM only, compared by value with the
// columns that are numeric in the schema (a text column compares as text). A term has up to two readings, as the Python
// version (python_pyqt6/src/backend/terms.py, _DOT and _COMMA): n1 = "." decimal with "," thousands, n2 = ","
// decimal with "." thousands; a thousands mark only before groups of exactly 3 digits. So 1.234,5 and 1,234.5 =
// 1234.5, 1.234.567 = 1234567, 1,234 = 1.234 or 1234, 216,0 = 216 (never 2160), 0,1 = 0.1 (never 1). A cell of a
// numeric column (integer, decimal, double) reads as its value. Each reading is the key chr(1) || the DOUBLE as text (chr(1)
// never equals a text key; + 0 turns -0 into 0). The first character filters out most text before the regex.
const number_macros = [_][:0]const u8{
    "CREATE OR REPLACE TEMP MACRO mdb2sql_n1(s) AS CASE WHEN left(s, 1) BETWEEN '+' AND '9' THEN " ++
        "CASE WHEN regexp_full_match(s, '[+-]?(?:\\d+|\\d{1,3}(?:,\\d{3})+)(?:\\.\\d+)?') THEN chr(1) || " ++
        "CAST(TRY_CAST(replace(s, ',', '') AS DOUBLE) + 0 AS VARCHAR) END END",
    "CREATE OR REPLACE TEMP MACRO mdb2sql_n2(s) AS CASE WHEN left(s, 1) BETWEEN '+' AND '9' THEN " ++
        "CASE WHEN regexp_full_match(s, '[+-]?(?:\\d+|\\d{1,3}(?:\\.\\d{3})+)(?:,\\d+)?') THEN chr(1) || " ++
        "CAST(TRY_CAST(replace(replace(s, '.', ''), ',', '.') AS DOUBLE) + 0 AS VARCHAR) END END",
};

// Chaves de Exato com numeros: o termo em minusculas sem acentos e as leituras dele como numero
const number_keys = "(SELECT step, ord, term, k FROM " ++ terms_table ++ " UNION ALL SELECT step, ord, term, n FROM (SELECT step, ord, term, " ++
    "unnest([mdb2sql_n1(trim(term)), mdb2sql_n2(trim(term))]) AS n FROM " ++ terms_table ++ ") WHERE n IS NOT NULL)";

// As etapas Exato em que algum termo se le como numero (so entao as celulas ganham as leituras: sem numero, a pesquisa e a
// de texto). As duas leituras: "1045,50" so tem a da virgula decimal (dono 16/12, pedido 102: sozinho ele nao achava o
// 1045.5 numerico, como acha no Python e no Go)
fn findNumbers(db: *Db, steps: []StepTerms) !void {
    var g = try db.runMax("SELECT DISTINCT step FROM " ++ terms_table ++ " WHERE coalesce(mdb2sql_n1(trim(term)), mdb2sql_n2(trim(term))) IS NOT NULL", &.{}, std.math.maxInt(usize));
    defer g.deinit();
    for (g.rows) |r| {
        const s = &steps[try std.fmt.parseInt(usize, r[0] orelse return error.DuckDb, 10)];
        s.numbers = s.match == .whole;
    }
}

// Tabelas por consulta (UNION ALL), como a busca em todas as tabelas: uma consulta por tabela custava mais que a
// leitura dela (em bancos SQLite grandes, centenas de COUNT(*) separados levam varios segundos)
const batch = 32;

const TableColumns = struct { names: []const []const u8, numeric: []const bool };

// Colunas da tabela e quais sao numericas, copiadas para `a`: as do catalogo; view: o catalogo so as tem depois de
// usada, o DESCRIBE da aba Schema sempre tem
fn tableColumns(db: *Db, a: Allocator, cols: *const dbm.Grid, table: []const u8) !TableColumns {
    var names: std.ArrayList([]const u8) = .empty;
    var numeric: std.ArrayList(bool) = .empty;
    // a coluna sem nome de um SQLite fica fora: query.writeFromWhere
    for (cols.rows) |r| if (std.mem.eql(u8, r[0] orelse "", table) and r[1] != null and r[1].?.len > 0) {
        try names.append(a, try a.dupe(u8, r[1] orelse ""));
        try numeric.append(a, isNumericType(r[2] orelse ""));
    };
    if (names.items.len == 0) {
        var g = try db.schema(table);
        defer g.deinit();
        for (g.rows) |r| {
            try names.append(a, try a.dupe(u8, r[0] orelse ""));
            try numeric.append(a, isNumericType(r[1] orelse ""));
        }
    }
    return .{ .names = names.items, .numeric = numeric.items };
}

// Uma linha da contagem (tabela do lote, etapa, termo, n, d): o termo conta como achado na etapa dele e, na ultima, o par
// entra no resultado. A linha sem termo (ord NULL, o total) da as linhas achadas da tabela, as da ultima etapa, cada linha
// uma vez (d = linhas distintas)
fn addCount(a: Allocator, pairs: *std.ArrayList(Pair), found: []const []bool, part: *Table, r: []const ?[]const u8) Allocator.Error!void {
    const step = std.fmt.parseInt(usize, r[1] orelse return, 10) catch return;
    if (step >= found.len) return;
    const is_last = step + 1 == found.len;
    const ord_s = r[2] orelse {
        if (is_last) part.rows = std.fmt.parseInt(u64, r[4] orelse "0", 10) catch 0;
        return;
    };
    const ord = std.fmt.parseInt(usize, ord_s, 10) catch return;
    const n = std.fmt.parseInt(u64, r[3] orelse "0", 10) catch 0;
    if (ord >= found[step].len or n == 0) return;
    if (is_last) try pairs.append(a, .{ .term = ord, .table = part.table, .rows = n });
    found[step][ord] = true;
}

// Linhas por termo de cada etapa em varias tabelas, numa consulta: (tabela do lote, etapa, ord, n, d), na ordem das
// tabelas, das etapas e dos termos; os totais de cada etapa pelo GROUPING SETS (a tabela e lida uma vez)
fn countRows(db: *Db, gpa: Allocator, names: []const []const u8, parts: []const Table, steps: []const StepTerms) !dbm.Grid {
    var sql: std.ArrayList(u8) = .empty;
    defer sql.deinit(gpa);
    for (parts, 0..) |part, p| {
        try sql.appendSlice(gpa, if (p == 0) "WITH " else ", ");
        try writeSteps(&sql, gpa, names[part.table], part, steps, p, false);
    }
    for (0..parts.len) |p| for (0..steps.len) |i| {
        try sql.appendSlice(gpa, if (p + i == 0) " " else " UNION ALL ");
        try sql.print(gpa, "SELECT {d} AS p, {d} AS s, m.ord, COUNT(*) AS n, COUNT(DISTINCT m.k) AS d FROM " ++ step_name ++ " m GROUP BY GROUPING SETS ((m.ord), ())", .{ p, i, p, i });
    };
    try sql.appendSlice(gpa, " ORDER BY 1, 2, 3");
    try sql.append(gpa, 0);
    return db.runMax(sql.items[0 .. sql.items.len - 1 :0], &.{}, std.math.maxInt(usize));
}

// A mesma contagem de uma tabela so. A identidade de linha e o rowid do motor; a tabela sem rowid (view, ou com uma coluna
// chamada rowid) usa o texto da linha inteira.
fn countAlone(db: *Db, gpa: Allocator, names: []const []const u8, part: *Table, steps: []const StepTerms, progress: *Progress) !dbm.Grid {
    return countRows(db, gpa, names, part[0..1], steps) catch |e| {
        if (part.key == .hash or e != error.DuckDb or progress.cancel.load(.monotonic)) return e;
        part.key = .hash;
        part.from = null;
        return countRows(db, gpa, names, part[0..1], steps);
    };
}

// As partes da consulta de uma tabela: a tabela do lote e, nas de etapa, a etapa. As linhas que a 1a etapa achou (so quando
// alguem as le: buildRows), os textos das linhas que a etapa le e os pares (linha, termo) dela
const rows_name = "mdb2sql_r{d}";
const cells_name = "mdb2sql_s{d}_{d}";
const step_name = "mdb2sql_h{d}_{d}";
const key_col = "mdb2sql_k"; // a identidade da linha em rows_name
const term_col = "mdb2sql_o"; // o primeiro termo da 1a etapa que a achou
const place_col = "mdb2sql_n"; // a posicao dela na tabela (so sem rowid)
const text_col = "mdb2sql_x"; // o texto que a etapa compara com os termos
const found_col = "c{d}"; // em rows_name, a coluna da tabela pela posicao: o nome dela pode ser um dos de cima

const From = enum { table, rows }; // as celulas da linha lidas da tabela ou de rows_name

// !T: The steps in one table as CTEs: cells_name of step 0, each row of the table with its identity and all its cells in
// one list (as text, and the numeric ones also by value when a step needs it); of each other step, the rows the one before
// it found; and step_name, the pairs of each step, each once (DISTINCT ON: a term in two columns of the same row counts
// once). `rows`: the rows step 0 finds come first (writeFound) and the rest reads only them. One list, not one expression per
// column and step, nor the row as a struct: three steps on tables of 1,800 columns took minutes, and seconds on the 255 of an
// Access table.
fn writeSteps(out: *std.ArrayList(u8), a: Allocator, table: []const u8, hit: Table, steps: []const StepTerms, n: usize, rows: bool) Allocator.Error!void {
    const from: From = if (rows) .rows else .table;
    if (rows) try writeFound(out, a, table, hit, steps, n);
    try out.print(a, cells_name ++ " AS {s}MATERIALIZED (SELECT {s} AS k, ", .{ n, 0, if (steps.len > 1) "" else "NOT ", if (rows) row ++ "." ++ key_col else query.idExpr(hit.key, hit.from) });
    try writeTexts(out, a, hit, from);
    try out.appendSlice(a, " AS v");
    if (byValue(hit, steps)) {
        try out.appendSlice(a, ", ");
        try writeValues(out, a, hit, from);
        try out.appendSlice(a, " AS w");
    }
    if (rows) try out.print(a, " FROM " ++ rows_name ++ " AS " ++ row, .{n}) else try writeSource(out, a, table, hit);
    try out.append(a, ')');
    for (steps, 0..) |step, i| {
        if (i > 0) try out.print(a, ", " ++ cells_name ++ " AS (SELECT * FROM " ++ cells_name ++ " WHERE k IN (SELECT k FROM " ++ step_name ++ "))", .{ n, i, n, i - 1, n, i - 1 });
        try out.print(a, ", " ++ step_name ++ " AS (", .{ n, i });
        if (rows and i == 0) {
            try out.print(a, "SELECT " ++ key_col ++ " AS k, " ++ term_col ++ " AS ord FROM " ++ rows_name ++ ")", .{n});
            continue;
        }
        const text = compared(step.match);
        try out.print(a, "SELECT DISTINCT ON (c.k, t.ord) c.k, t.ord FROM (SELECT k, {s}{s}{s} AS " ++ text_col ++ " FROM " ++ cells_name ++ ") c", .{ text[0], if (byValue(hit, steps[i..][0..1])) "v || w" else "v", text[1], n, i });
        try writeJoin(out, a, step, i);
        try out.append(a, ')');
    }
}

// !T: The rows step 0 finds, each once, with its identity, the first term that found it and its columns, which follow the
// cells up to the match (any_value: they are the same in every match of the row). The table is read once and only the rows
// found are kept. Not read again by rowid: on 2026-11-26 that join gave no rows at random on three converted SQLite files (the
// counts were right); generated files did not repeat it.
fn writeFound(out: *std.ArrayList(u8), a: Allocator, table: []const u8, hit: Table, steps: []const StepTerms, n: usize) Allocator.Error!void {
    const once = hit.key == .hash; // linhas iguais de uma view sao uma so, no lugar da primeira
    try out.print(a, rows_name ++ " AS MATERIALIZED (SELECT " ++ key_col ++ ", MIN(t.ord) AS " ++ term_col ++ "{s}", .{ n, if (once) ", MIN(" ++ place_col ++ ") AS " ++ place_col else "" });
    for (0..hit.columns.len) |c| {
        try writeCell(out, a, hit, c, .rows, ", any_value(", ")");
        try out.print(a, " AS " ++ found_col, .{c});
    }
    try out.print(a, " FROM (SELECT {s} AS " ++ key_col ++ "{s}", .{ query.idExpr(hit.key, hit.from), if (once) ", row_number() OVER () AS " ++ place_col else "" });
    for (0..hit.columns.len) |c| {
        try writeCell(out, a, hit, c, .table, ", ", "");
        try out.print(a, " AS " ++ found_col, .{c});
    }
    const text = compared(steps[0].match);
    try out.print(a, ", {s}", .{text[0]});
    try writeTexts(out, a, hit, .table);
    if (byValue(hit, steps[0..1])) {
        try out.appendSlice(a, " || ");
        try writeValues(out, a, hit, .table);
    }
    try out.print(a, "{s} AS " ++ text_col, .{text[1]});
    try writeSource(out, a, table, hit);
    try out.appendSlice(a, ") AS " ++ row);
    try writeJoin(out, a, steps[0], 0);
    try out.appendSlice(a, " GROUP BY " ++ key_col ++ "), ");
}

// Exato com numeros: a coluna numerica do schema entra tambem pelo valor; a de texto, so pelo texto
fn byValue(hit: Table, steps: []const StepTerms) bool {
    for (steps) |s| if (s.numbers) return std.mem.indexOfScalar(bool, hit.numeric, true) != null;
    return false;
}

fn writeCell(out: *std.ArrayList(u8), a: Allocator, hit: Table, c: usize, from: From, before: []const u8, after: []const u8) Allocator.Error!void {
    try out.print(a, "{s}" ++ row ++ ".", .{before});
    if (from == .rows) try out.print(a, found_col, .{c}) else try query.writeIdent(out, a, hit.columns[c]);
    try out.appendSlice(a, after);
}

// As celulas da linha numa lista, como texto
fn writeTexts(out: *std.ArrayList(u8), a: Allocator, hit: Table, from: From) Allocator.Error!void {
    for (0..hit.columns.len) |c| try writeCell(out, a, hit, c, from, if (c > 0) ", CAST(" else "[CAST(", " AS VARCHAR)");
    try out.append(a, ']');
}

// As numericas pelo valor, na forma das leituras do termo (number_macros)
fn writeValues(out: *std.ArrayList(u8), a: Allocator, hit: Table, from: From) Allocator.Error!void {
    var before: []const u8 = "[chr(1) || CAST(TRY_CAST(";
    for (hit.numeric, 0..) |numeric, c| if (numeric) {
        try writeCell(out, a, hit, c, from, before, " AS DOUBLE) + 0 AS VARCHAR)");
        before = ", chr(1) || CAST(TRY_CAST(";
    };
    try out.append(a, ']');
}

// A tabela, ou a SELECT com chave dela (Db.keyed)
fn writeSource(out: *std.ArrayList(u8), a: Allocator, table: []const u8, hit: Table) Allocator.Error!void {
    try out.appendSlice(a, " FROM ");
    if (hit.from) |f| try out.print(a, "({s})", .{f}) else try query.writeIdent(out, a, table);
    try out.appendSlice(a, " AS " ++ row);
}

// O que se compara com os termos, em volta da lista de celulas. Exato: uma celula por vez, pela juncao. Contem: as da linha num
// texto so, separadas por um caractere que nenhum termo tem (200 termos em 255 colunas: uma comparacao por linha e termo)
fn compared(match: Match) [2][]const u8 {
    return switch (match) {
        .whole => .{ "strip_accents(lower(trim(unnest(", "))))" },
        .contains => .{ "strip_accents(lower(array_to_string(", ", chr(31))))" },
    };
}

// Os termos da etapa `i` que casam com text_col. Contem com o termo vazio (linha em branco mantida pelas Preferencias): a
// celula vazia, como no valor inteiro, nunca toda celula; um termo so de acento (a chave fica vazia) nao acha nada, como
// Python, Go e Rust (9f918f8)
fn writeJoin(out: *std.ArrayList(u8), a: Allocator, step: StepTerms, i: usize) Allocator.Error!void {
    try out.print(a, " JOIN {s} t ON t.step = {d} AND {s}", .{ if (step.numbers) number_keys else terms_table, i, switch (step.match) {
        .whole => text_col ++ " = t.k",
        .contains => "CASE WHEN t.term = '' THEN regexp_matches(" ++ text_col ++ ", '(^|\\x1f)\\p{Zs}*(\\x1f|$)') ELSE t.k <> '' AND contains(" ++ text_col ++ ", t.k) END",
    } });
}

// Quais linhas achadas de uma tabela: as primeiras `limit` (0 = todas) e, com `marks`, so as destas identidades
pub const Rows = struct { limit: u32 = 0, marks: []const []const u8 = &.{} };

// !T: The rows found in a table (item 19 d): only the table's columns, with their names, order and types, each row once,
// in the order of the first term (of the last step) that found it and then the table's.
// `with_key`: the row identity as the first column (the grid and the marked rows). The caller frees it.
fn buildRows(a: Allocator, table: []const u8, hit: Table, steps: []const StepTerms, which: Rows, with_key: bool) Allocator.Error!query.Built {
    var out: std.ArrayList(u8) = .empty;
    errdefer out.deinit(a);
    var params: std.ArrayList([]const u8) = .empty;
    errdefer params.deinit(a);
    try out.appendSlice(a, "WITH ");
    try writeSteps(&out, a, table, hit, steps, 0, true);
    try out.appendSlice(a, if (with_key) " SELECT r." ++ key_col else " SELECT ");
    for (hit.columns, 0..) |col, c| {
        try out.print(a, "{s}r." ++ found_col ++ " AS ", .{ if (c > 0 or with_key) ", " else "", c });
        try query.writeIdent(&out, a, col);
    }
    try out.print(a, " FROM (SELECT k, MIN(ord) AS ord FROM " ++ step_name, .{ 0, steps.len - 1 });
    if (which.marks.len > 0) {
        try out.appendSlice(a, " WHERE k IN ");
        try query.writeKeys(&out, &params, a, hit.key, which.marks);
    }
    try out.print(a, " GROUP BY k) m JOIN " ++ rows_name ++ " r ON r." ++ key_col ++ " = m.k ORDER BY m.ord, r.{s}", .{ 0, if (hit.key == .hash) place_col else key_col });
    if (which.limit > 0) try out.print(a, " LIMIT {d}", .{which.limit});
    return query.finish(&out, &params, a);
}

// A tabela de um resultado com a SELECT com chave de agora: as views do arquivo podem ter sido feitas depois da pesquisa
// (Db.fitStored)
fn current(db: *const Db, hit: Table) Table {
    var h = hit;
    if (h.key == .rowid) h.from = db.keyed.get(db.table_names[h.table]);
    return h;
}

// As linhas achadas da tabela para a grade: so com as colunas dela e a identidade de cada uma em Grid.keys
pub fn page(db: *Db, gpa: Allocator, res: *const Result, hit: Table, which: Rows) !dbm.Grid {
    const built = try buildRows(gpa, db.table_names[hit.table], current(db, hit), res.steps, which, true);
    defer built.deinit(gpa);
    var g = try db.runMax(built.sql, built.params, std.math.maxInt(usize));
    errdefer g.deinit();
    try g.splitKeys();
    return g;
}

// !T: "Copy the rows found in this table": every row found (with `marks`, only these), with the header, TAB separated,
// without the term column and with no line in between (pasting into Excel gives exactly the rows found); the rows are
// counted in `progress`. The caller frees the text.
pub fn copyText(db: *Db, gpa: Allocator, res: *const Result, hit: Table, marks: []const []const u8, progress: *Progress) ![]u8 {
    const built = try buildRows(gpa, db.table_names[hit.table], current(db, hit), res.steps, .{ .marks = marks }, false);
    defer built.deinit(gpa);
    progress.begin(0);
    var rows = try db.stream(built.sql, built.params, .{});
    defer rows.deinit();
    var out: std.Io.Writer.Allocating = .init(gpa);
    errdefer out.deinit();
    const w = &out.writer;
    for (0..rows.n_cols) |i| {
        if (i > 0) try w.writeByte('\t');
        try gridtools.writeTsvField(w, rows.name(i));
    }
    var buf: [64]u8 = undefined;
    while (try rows.next()) {
        try progress.check();
        for (0..rows.size) |r| {
            try w.writeAll("\r\n");
            for (0..rows.n_cols) |col| {
                if (col > 0) try w.writeByte('\t');
                try gridtools.writeTsvField(w, rows.cell(col, r, &buf));
            }
        }
        progress.add(rows.size);
    }
    return out.toOwnedSlice();
}

// !T: Report of the term search, as a list of (name, query) for exporter.bundle (item 19 d): one item per table with
// rows found (with `marks`, per table with marked rows, and only those rows), named after the table, with only its own
// columns, each row once in the order of the terms. No summary sheet, no term column. Everything is allocated in `a` (an
// arena).
pub fn reportItems(a: Allocator, db: *const Db, res: *const Result, marks: ?*const Marks) Allocator.Error![]exporter.Select {
    const names = db.table_names;
    var items: std.ArrayList(exporter.Select) = .empty;
    for (res.tables) |hit| {
        const keys: []const []const u8 = if (marks) |m| m.of(hit.table) else &.{};
        if (marks != null and keys.len == 0) continue;
        const built = try buildRows(a, names[hit.table], current(db, hit), res.steps, .{ .marks = keys }, false);
        try items.append(a, .{ .sql = built.sql, .params = built.params, .sheet = names[hit.table] });
    }
    return items.items;
}

// A tabela temporaria da pesquisa sai com o arquivo: o SHOW TABLES do proximo arquivo a listaria
pub fn dropTables(db: *Db) void {
    db.exec("DROP TABLE IF EXISTS " ++ terms_table) catch {};
}

fn exec(db: *Db, gpa: Allocator, sql: *std.ArrayList(u8)) !void {
    try sql.append(gpa, 0);
    defer sql.clearRetainingCapacity();
    try db.exec(sql.items[0 .. sql.items.len - 1 :0]);
}

// Os termos das etapas na tabela do motor, cada etapa sem os repetidos pela regra da comparacao em todo o Unicode
// (strip_accents do motor), como Python, Go e Rust: o parse (e a contagem ao vivo da caixa) so tira os acentos do Latin.
// Sobra o primeiro de cada chave, na ordem colada, e a tabela e refeita com os indices novos (os acertos voltam pelo indice
// na etapa). A chave vazia (so marcas de acento) fica o proprio termo: nao e a linha em branco (PR 35, como o foldKey do
// parse). Devolve o numero da chave de cada termo: o mesmo numero em duas etapas e o mesmo termo. `repeated`: os
// repetidos da ultima etapa que o parse nao viu somam aqui
fn loadTerms(db: *Db, a: Allocator, steps: []StepTerms, repeated: *usize) ![]const []const usize {
    try storeTerms(db, a, steps);
    var g = try db.runMax("SELECT dense_rank() OVER (ORDER BY coalesce(nullif(k, ''), term)) - 1 FROM " ++ terms_table ++ " ORDER BY step, ord", &.{}, std.math.maxInt(usize));
    defer g.deinit();
    const out = try a.alloc([]const usize, steps.len);
    const last_step = try a.alloc(?usize, g.rows.len); // por chave: a ultima etapa que a teve
    @memset(last_step, null);
    var at: usize = 0;
    var dropped = false;
    for (steps, out, 0..) |*s, *step_keys, i| {
        const terms = try a.alloc([]const u8, s.terms.len);
        const keys = try a.alloc(usize, s.terms.len);
        var n: usize = 0;
        for (s.terms) |term| {
            const key = try std.fmt.parseInt(usize, g.rows[at][0] orelse return error.DuckDb, 10);
            at += 1;
            if (last_step[key] == i) continue;
            last_step[key] = i;
            terms[n] = term;
            keys[n] = key;
            n += 1;
        }
        dropped = dropped or n < s.terms.len;
        if (i + 1 == steps.len) repeated.* += s.terms.len - n;
        s.terms = terms[0..n];
        step_keys.* = keys[0..n];
    }
    if (dropped) try storeTerms(db, a, steps);
    return out;
}

// As listas de termos viram uma tabela temporaria do motor (em lotes: o SQL nao cresce sem limite)
fn storeTerms(db: *Db, gpa: Allocator, steps: []const StepTerms) !void {
    try db.exec("CREATE OR REPLACE TEMP TABLE mdb2sql_terms (step INTEGER, ord INTEGER, term VARCHAR, k VARCHAR)");
    for (number_macros) |m| try db.exec(m);
    var sql: std.ArrayList(u8) = .empty;
    defer sql.deinit(gpa);
    for (steps, 0..) |s, step| {
        var first: usize = 0;
        while (first < s.terms.len) : (first += 500) {
            try sql.print(gpa, "INSERT INTO " ++ terms_table ++ " SELECT {d}, ord, term, strip_accents(lower(term)) FROM (VALUES ", .{step});
            for (s.terms[first..@min(first + 500, s.terms.len)], first..) |term, ord| {
                try sql.print(gpa, "{s}({d}, ", .{ if (ord > first) ", " else "", ord });
                try query.writeLiteral(&sql, gpa, term);
                try sql.append(gpa, ')');
            }
            try sql.appendSlice(gpa, ") v(ord, term)");
            try exec(db, gpa, &sql);
        }
    }
}

// -------------------------------------------------------------------- tests

const t = std.testing;

test "terms of the box: one per non-empty line, trimmed, a repeated one counts once, in the pasted order" {
    const list = try parse(t.allocator, "PNTNAM\r\n  Bomba 1 \r\n\r\n\tbomba 1\nBomba 1\n   \nZ\tY\nPNTNAM", .{});
    defer t.allocator.free(list.terms);
    // repetido sem diferenciar maiusculas (como nas outras 3 e na comparacao): bomba 1 e Bomba 1 sao o mesmo termo
    try t.expectEqual(3, list.terms.len);
    try t.expectEqualStrings("PNTNAM", list.terms[0]);
    try t.expectEqualStrings("Bomba 1", list.terms[1]);
    try t.expectEqualStrings("Z\tY", list.terms[2]);
    try t.expectEqual(3, list.repeated);
    // revisao 29/11: a caixa vazia nao tem linha, mesmo mantendo as em branco (pesquisava o termo vazio)
    const empty = try parse(t.allocator, "", .{ .blank = false, .dash = false });
    defer t.allocator.free(empty.terms);
    try t.expect(empty.terms.len == 0 and empty.repeated == 0);
    // revisao 30/11: maiusculas acentuadas sao o mesmo termo (como str.lower, toLowerCase e strings.ToLower)
    const accents = try parse(t.allocator, "Tensão\nTENSÃO\nÁÉÍÓÚÇÑ\náéíóúçñ\nŁÓDŹ\nłódź\nΣΩ\nσω\nДА\nда", .{});
    defer t.allocator.free(accents.terms);
    try t.expectEqual(@as(usize, 5), accents.terms.len);
    try t.expectEqual(@as(usize, 5), accents.repeated);
    // dono 16/12 (pedido 98): sem acentos tambem, como a comparacao do motor; ø e ł nao tem acento a tirar
    const bare = try parse(t.allocator, "acao\nAÇÃO\nreacao\nreação\nø\no\nlodz\nŁÓDŹ", .{});
    defer t.allocator.free(bare.terms);
    try t.expectEqual(@as(usize, 6), bare.terms.len);
    try t.expectEqual(@as(usize, 2), bare.repeated);
    // \r\n, \n ou \r quebram a linha; a quebra no fim nao abre linha; um \r no fim sai uma vez so (era trimEnd)
    try t.expectEqual(@as(usize, 0), lineCount(""));
    try t.expectEqual(@as(usize, 1), lineCount("\n"));
    try t.expectEqual(@as(usize, 1), lineCount("a\r\n"));
    try t.expectEqual(@as(usize, 4), lineCount("a\r\n\nb\rc\n"));
    try t.expectEqual(@as(usize, 5), lineCount("a\n - \n\nb\na\n")); // a em branco, " - " e a repetida contam
    const crs = try parse(t.allocator, "a\r\r", .{ .blank = false });
    defer t.allocator.free(crs.terms);
    try t.expectEqual(@as(usize, 2), crs.terms.len); // "a" e a linha em branco do primeiro \r
    const none = try parse(t.allocator, " \r\n\n", .{});
    defer t.allocator.free(none.terms);
    try t.expect(none.terms.len == 0 and none.repeated == 0);
}

// secao 22: " - " e a linha em branco saem por padrao, "CGS-1" fica; desligadas, viram termo (o vazio uma vez so).
// O termo vazio acha a celula vazia (sem espacos nas pontas), nunca toda linha, nos 2 modos; "-" e um termo comum
test "preferences: blank lines and lines with only a dash" {
    const text = "a\n - \n\nCGS-1\n  \n-\n";
    const cases = [_]struct { ignore: Ignore, want: []const []const u8, rep: usize }{
        .{ .ignore = .{}, .want = &.{ "a", "CGS-1" }, .rep = 0 },
        .{ .ignore = .{ .dash = false }, .want = &.{ "a", "-", "CGS-1" }, .rep = 1 },
        .{ .ignore = .{ .blank = false }, .want = &.{ "a", "", "CGS-1" }, .rep = 1 },
    };
    for (cases) |c| {
        const list = try parse(t.allocator, text, c.ignore);
        defer t.allocator.free(list.terms);
        try t.expectEqual(c.want.len, list.terms.len);
        for (c.want, list.terms) |w, got| try t.expectEqualStrings(w, got);
        try t.expectEqual(c.rep, list.repeated);
    }
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    const duck = dbm.tmpPath(&b1, &tmp, "blank.duckdb");
    var db = dbm.testDb();
    defer db.close();
    try db.open(duck, false);
    try db.exec("CREATE TABLE b AS SELECT * FROM (VALUES (1, ''), (2, '  '), (3, '-'), (4, 'CGS-1'), (5, NULL), (6, 'x')) v(id, txt)");
    try db.open(":memory:", false);
    try db.openReadOnly(duck);
    // o vazio acha 1 e 2; "-" acha 3 (e 4 no Contem): cada linha uma vez
    for ([_]Match{ .whole, .contains }, [_]u64{ 3, 4 }) |m, rows| {
        var p: Progress = .{};
        var res = try search(&db, t.allocator, "\n-", m, null, .{ .blank = false, .dash = false }, &p);
        defer res.deinit();
        try t.expectEqual(2, res.found);
        try t.expectEqual(rows, res.rows);
    }
    // um termo so de acento no Contem nao acha nada, nem as celulas vazias (revisao 5; P/G/R em 9f918f8)
    var p: Progress = .{};
    var accent = try search(&db, t.allocator, "\u{301}", .contains, null, .{ .blank = false, .dash = false }, &p);
    defer accent.deinit();
    try t.expectEqual(0, accent.found);
    try t.expectEqual(0, accent.rows);
    // repetido pelo motor, em todo o Unicode, como P/G/R: "ά" e "α" sao o mesmo termo (o parse so conhece o Latin)
    var greek = try search(&db, t.allocator, "ά\nα\nx", .contains, null, .{}, &p);
    defer greek.deinit();
    try t.expectEqual(2, greek.terms.len);
    try t.expectEqualStrings("ά", greek.terms[0]);
    try t.expectEqualStrings("x", greek.terms[1]);
    try t.expectEqual(1, greek.repeated);
    try t.expectEqual(1, greek.found);
    try t.expectEqual(1, greek.rows);
    // Contem compara a linha num texto so: o vazio acha a celula vazia do meio e a so com espacos, nao a NULL nem a linha toda
    // NULL; um termo nao passa de uma celula para a outra
    try db.open(":memory:", false);
    try db.open(duck, false);
    try db.exec("CREATE OR REPLACE TABLE b AS SELECT * FROM (VALUES ('a', '', 'b'), ('a', NULL, 'b'), (NULL, NULL, NULL), ('a', 'b', '\u{a0}')) v(x, y, z)");
    try db.open(":memory:", false);
    try db.openReadOnly(duck);
    for ([_][]const u8{ "\nq", "ab\nq", "a\nb" }, [_]u64{ 2, 0, 3 }) |list, rows| {
        var res = try search(&db, t.allocator, list, .contains, null, .{ .blank = false }, &p);
        defer res.deinit();
        try t.expectEqual(rows, res.rows);
    }
}

// PR 35 (item C de 16/12 22h3x): uma linha so com uma marca de acento solta (U+0301) e a linha em branco mantida davam a
// mesma chave no motor ("": o strip_accents tira a marca) e a em branco saia como repetida: a chave vazia fica o proprio
// termo. Os 2 termos, nenhum repetido; o vazio acha as 2 celulas vazias (Contem), o de acento nada
test "a line with only a lone accent mark does not drop the kept blank line" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    const duck = dbm.tmpPath(&b1, &tmp, "accent.duckdb");
    var db = dbm.testDb();
    defer db.close();
    try db.open(duck, false);
    try db.exec("CREATE TABLE b AS SELECT * FROM (VALUES (1, ''), (2, '  '), (3, 'x')) v(id, txt)");
    try db.open(":memory:", false);
    try db.openReadOnly(duck);
    var p: Progress = .{};
    var res = try search(&db, t.allocator, "\u{301}\n\n", .contains, null, .{ .blank = false, .dash = false }, &p);
    defer res.deinit();
    try t.expectEqual(2, res.terms.len);
    try t.expectEqual(0, res.repeated);
    try t.expectEqual(1, res.found);
    try t.expectEqual(2, res.rows);
}

// O texto copiado da web ou do Word traz espacos do Unicode (U+00A0, o mais comum): nas pontas saem, como o trim do motor tira
// os da celula; no meio ficam
test "the Unicode spaces at the ends of a term go, as the other four do; a line with only them is a blank line" {
    const text = "\u{A0}bomba\u{A0}1\u{2003}\u{A0}\r\n\u{A0}\u{3000}\n-\u{202F}\nbomba\u{A0}1\n\u{85}x\u{2028}";
    const list = try parse(t.allocator, text, .{});
    defer t.allocator.free(list.terms);
    try t.expectEqual(2, list.terms.len);
    try t.expectEqualStrings("bomba\u{A0}1", list.terms[0]);
    try t.expectEqualStrings("x", list.terms[1]);
    try t.expectEqual(1, list.repeated);
    const kept = try parse(t.allocator, text, .{ .blank = false, .dash = false });
    defer t.allocator.free(kept.terms);
    try t.expectEqual(4, kept.terms.len);
    try t.expect(kept.terms[1].len == 0 and std.mem.eql(u8, kept.terms[2], "-"));
}

// Uma coluna da tabela com o nome de uma das que a consulta acrescenta: os valores dela, nao o rowid nem a posicao do termo
test "a table with columns named as the helper columns of the search keeps its own values, one step and two, table and view" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b: [256]u8 = undefined;
    const duck = dbm.tmpPath(&b, &tmp, "helpers.duckdb");
    var db = dbm.testDb();
    defer db.close();
    try db.open(duck, false);
    try db.exec("CREATE TABLE h AS SELECT * FROM (VALUES ('x', 'o1', 'n1', 'q', 'c1'), ('a', 'o2', 'n2', 'x', 'c2')) v(mdb2sql_k, mdb2sql_o, mdb2sql_n, mdb2sql_x, c0)");
    try db.exec("CREATE VIEW hv AS SELECT * FROM h");
    try db.open(":memory:", false);
    try db.openReadOnly(duck);
    var p: Progress = .{};
    for ([_][]const []const u8{ &.{"q\nx"}, &.{ "q\nx", "c2\nc1" } }, [_][]const u8{ "x|o1|n1|q|c1; a|o2|n2|x|c2; ", "a|o2|n2|x|c2; x|o1|n1|q|c1; " }) |texts, want| {
        var res = try searchTexts(&db, texts, ([_]Match{ .whole, .whole })[0..texts.len], null, &p);
        defer res.deinit();
        try t.expectEqual(2, res.tables.len);
        for (res.tables) |hit| {
            try t.expectEqual(2, hit.rows);
            var g = try page(&db, t.allocator, &res, hit, .{});
            defer g.deinit();
            for (g.columns, hit.columns) |got, name| try t.expectEqualStrings(name, got);
            var cells: std.ArrayList(u8) = .empty;
            defer cells.deinit(t.allocator);
            for (g.rows) |r| for (r, 0..) |cell, c| try cells.print(t.allocator, "{s}{s}", .{ cell orelse "NULL", if (c + 1 < r.len) "|" else "; " });
            try t.expectEqualStrings(want, cells.items);
        }
    }
}

const sample_ddl = [_][:0]const u8{
    // nome com espacos nas pontas e em outra caixa; numero e data como texto; NULL; texto que so contem o termo
    "CREATE TABLE points AS SELECT * FROM (VALUES (1, 'BOMBA 1', 'U9A', DATE '2026-07-14'), (2, '  bomba 1  ', 'U9A', NULL), " ++
        "(3, 'BOMBA 10', NULL, NULL), (4, 'Válvula', 'u02', NULL), (5, 'U9A', 'U9A', NULL), (6, NULL, '238', NULL)) v(id, name, sub, d)",
    "CREATE TABLE other AS SELECT * FROM (VALUES (238, 'x'), (7, 'bomba 1')) v(n, note)",
    "CREATE TABLE empty_one (a VARCHAR)",
    "CREATE VIEW seen AS SELECT name, name AS again FROM points WHERE id IN (1, 2, 2)",
};

fn expectSample(db: *Db) !void {
    var p: Progress = .{};
    const text = "PNTNAM\nbomba 1\nU9A\n238\nVALVULA\nbomba 1\n2026-07-14\n";
    var res = try search(db, t.allocator, text, .whole, null, .{}, &p);
    defer res.deinit();
    // repetido uma vez; acento nao conta (dono 16/12: VALVULA acha Válvula); a 1a linha colada (cabecalho) cai em nao
    // encontrados
    try t.expectEqual(6, res.terms.len);
    try t.expectEqual(1, res.repeated);
    try t.expectEqual(5, res.found);
    try t.expectEqualStrings("PNTNAM", res.not_found);
    try t.expectEqual(db.table_names.len, p.done.load(.monotonic));
    // tabelas na ordem da lista: other, points, seen (a view; a tabela vazia nao aparece)
    try t.expectEqual(3, res.tables.len);
    const names = db.table_names;
    try t.expectEqualStrings("other", names[res.tables[0].table]);
    try t.expectEqualStrings("points", names[res.tables[1].table]);
    try t.expectEqualStrings("seen", names[res.tables[2].table]);
    try t.expectEqual(2, res.tables[0].rows); // 238 (numero) e bomba 1
    // points, cada linha uma vez (item 19 d): 1 (bomba 1, U9A e a data), 2 (bomba 1, U9A), 5 (U9A em duas colunas),
    // 6 (238) e 4 (Válvula); "BOMBA 10" nao e o valor inteiro
    try t.expectEqual(5, res.tables[1].rows);
    try t.expectEqual(2, res.tables[2].rows); // a view: as duas linhas com bomba 1 (em duas colunas cada)
    try t.expectEqual(9, res.rows);
    // por termo: U9A em 3 linhas da points (1, 2 e 5)
    for (res.pairs) |pair| if (pair.term == 2 and pair.table == res.tables[1].table) try t.expectEqual(3, pair.rows);
    try t.expectEqual(query.RowKey.rowid, res.tables[1].key);
    try t.expectEqual(query.RowKey.hash, res.tables[2].key); // view nao tem rowid

    // grade (item 19 d): so as colunas da tabela, com os titulos dela; cada linha uma vez, na ordem do 1o termo que a
    // achou e depois na da tabela
    var g = try page(db, t.allocator, &res, res.tables[1], .{ .limit = 100 });
    defer g.deinit();
    try t.expectEqual(4, g.columns.len);
    try t.expectEqualStrings("id", g.columns[0]);
    try t.expectEqualStrings("d", g.columns[3]);
    try t.expectEqual(5, g.rows.len);
    for (g.rows, [_][]const u8{ "1", "2", "5", "6", "4" }) |r, id| try t.expectEqualStrings(id, r[0].?);
    try t.expectEqualStrings("  bomba 1  ", g.rows[1][1].?); // a celula como esta no banco
    var cut = try page(db, t.allocator, &res, res.tables[1], .{ .limit = 3 }); // limite de linhas da grade
    defer cut.deinit();
    try t.expectEqual(3, cut.rows.len);

    // copiar as linhas achadas: cabecalho + linhas, TAB, sem a coluna do termo, sem linha no meio nem no fim
    const copied = try copyText(db, t.allocator, &res, res.tables[0], &.{}, &p);
    defer t.allocator.free(copied);
    try t.expectEqualStrings("n\tnote\r\n7\tbomba 1\r\n238\tx", copied);
    try t.expectEqual(2, p.done.load(.monotonic)); // "2 linhas copiadas"

    // contem: BOMBA 10 entra; "a" acha muito; termo de outra caixa acha igual
    var c = try search(db, t.allocator, "BOMBA 1\nxyz", .contains, null, .{}, &p);
    defer c.deinit();
    try t.expectEqualStrings("xyz", c.not_found);
    try t.expectEqual(1 + 3 + 2, c.rows); // other 1, points 3 (linhas 1, 2, 3), seen 2
    // so uma tabela
    const points = res.tables[1].table;
    var one = try search(db, t.allocator, "bomba 1\n238", .whole, points, .{}, &p);
    defer one.deinit();
    try t.expect(one.tables.len == 1 and one.tables[0].table == points and one.rows == 3);
    try t.expectEqual(1, p.done.load(.monotonic));
    // nada colado: nada achado, sem erro
    var blank = try search(db, t.allocator, "\n \n", .whole, null, .{}, &p);
    defer blank.deinit();
    try t.expect(blank.terms.len == 0 and blank.tables.len == 0 and blank.not_found.len == 0);
}

// sample_ddl num arquivo DuckDB e num SQLite
fn sampleFiles(db: *Db, duck: [:0]const u8, lite: [:0]const u8) !void {
    try db.open(duck, false);
    for (sample_ddl) |sql| try db.exec(sql);
    try db.open(":memory:", false);
    try db.loadSqlite();
    var sb: [400]u8 = undefined;
    try db.exec(try std.fmt.bufPrintSentinel(&sb, "ATTACH '{s}' AS w (TYPE sqlite)", .{lite}, 0));
    try db.exec("USE w");
    for (sample_ddl) |sql| try db.exec(sql);
    try db.exec("USE memory");
    try db.exec("DETACH w");
}

// A pesquisa por etapas do texto: uma lista e um modo por etapa
fn searchTexts(db: *Db, texts: []const []const u8, matches: []const Match, only: ?usize, p: *Progress) !Result {
    var steps: [4]Step = undefined;
    var n: usize = 0;
    defer for (steps[0..n]) |*s| s.deinit(t.allocator);
    for (texts, matches) |text, match| {
        steps[n] = try Step.init(t.allocator, text, match, .{});
        n += 1;
    }
    return searchSteps(db, t.allocator, steps[0..n], only, p);
}

fn expectSteps(db: *Db) !void {
    var p: Progress = .{};
    const names = db.table_names;
    // 1a etapa, Contem: points 1, 2, 3 (bomba) e 6 (238); other as duas; seen (view sem rowid) as duas
    var one = try searchTexts(db, &.{"bomba\nnada\n238"}, &.{.contains}, null, &p);
    defer one.deinit();
    try t.expectEqual(8, one.rows);
    // 2a, Exato, so nas linhas da 1a: o U9A da linha 5 nao conta; a 3 (BOMBA 10) e a 6 saem
    var two = try searchTexts(db, &.{ "bomba\nnada\n238", "U9A\nBOMBA 1\nu02\nNADA" }, &.{ .contains, .whole }, null, &p);
    defer two.deinit();
    try t.expectEqual(3, two.tables.len);
    for (two.tables, [_][]const u8{ "other", "points", "seen" }, [_]u64{ 1, 2, 2 }) |hit, name, rows| {
        try t.expectEqualStrings(name, names[hit.table]);
        try t.expectEqual(rows, hit.rows);
    }
    try t.expectEqual(5, two.rows);
    // os termos das duas etapas, cada um uma vez (NADA e nada sao o mesmo); nao encontrados na ordem das etapas
    try t.expectEqual(6, two.terms.len);
    try t.expectEqual(4, two.found);
    try t.expectEqualStrings("nada\nu02", two.not_found);
    // os pares sao da ultima etapa: U9A (0) em 2 linhas da points, BOMBA 1 (1) em outras 2
    for (two.pairs) |pair| if (pair.table == two.tables[1].table) try t.expect(pair.term <= 1 and pair.rows == 2);
    var g = try page(db, t.allocator, &two, two.tables[1], .{ .limit = 100 });
    defer g.deinit();
    try t.expectEqual(4, g.columns.len); // a identidade sai da grade
    for (g.rows, [_][]const u8{ "1", "2" }) |r, id| try t.expectEqualStrings(id, r[0].?);

    // marcas da 1a etapa: points 2 e 6 e a 1a da view; na 2a a linha 6 saiu e a marca dela tambem
    const points = one.tables[1];
    var first = try page(db, t.allocator, &one, points, .{});
    defer first.deinit();
    var view = try page(db, t.allocator, &one, one.tables[2], .{});
    defer view.deinit();
    // a identidade de cada linha e a da aba Dados (rowid; na view, o md5 da linha)
    for ([_]Table{ points, one.tables[2] }, [_]*const dbm.Grid{ &first, &view }) |hit, found| {
        const cols = if (hit.key == .rowid) hit.columns else hit.columns[0..1];
        var data = try db.page(.{ .table = names[hit.table], .tables = names, .columns = cols, .key = hit.key, .with_key = true, .limit = 0 });
        defer data.deinit();
        for (found.keys, found.rows) |key, r| for (data.rows, data.keys) |d, k| {
            if (std.mem.eql(u8, k, key)) break try t.expectEqualStrings(d[0].?, r[0].?);
        } else return error.KeyNotInDataTab;
    }
    var marks = try Marks.init(t.allocator, names.len);
    defer marks.deinit(t.allocator);
    for (first.rows, first.keys) |r, key| if (std.mem.eql(u8, r[0].?, "2") or std.mem.eql(u8, r[0].?, "6")) try marks.add(t.allocator, points.table, key);
    try marks.add(t.allocator, one.tables[2].table, view.keys[0]);
    var kept = try survivingMarks(db, t.allocator, &two, &marks, &p);
    defer kept.deinit(t.allocator);
    try t.expectEqual(1, kept.of(points.table).len);
    try t.expectEqual(1, kept.of(one.tables[2].table).len);
    try t.expectEqualStrings(view.keys[0], kept.of(one.tables[2].table)[0]);
    // so as marcadas: a consulta as traz mesmo alem do limite de linhas da grade
    for ([_]usize{ 1, 2 }, [_][]const u8{ "2", "BOMBA 1" }) |i, cell| {
        var only = try page(db, t.allocator, &two, two.tables[i], .{ .limit = 1, .marks = kept.of(two.tables[i].table) });
        defer only.deinit();
        try t.expectEqual(1, only.rows.len);
        try t.expectEqualStrings(cell, only.rows[0][0].?);
    }
    const copied = try copyText(db, t.allocator, &two, two.tables[1], kept.of(points.table), &p);
    defer t.allocator.free(copied);
    try t.expectEqualStrings("id\tname\tsub\td\r\n2\t  bomba 1  \tU9A\t", copied);
    // relatorio so das marcadas: uma tabela por tabela com marcas (a other nao tem)
    var arena: std.heap.ArenaAllocator = .init(t.allocator);
    defer arena.deinit();
    const items = try reportItems(arena.allocator(), db, &two, &kept);
    try t.expectEqual(2, items.len);
    try t.expectEqualStrings("points", items[0].sheet);
    try t.expectEqualStrings("seen", items[1].sheet);

    // Exato com numero so na etapa dele (7,0 acha o 7 de other.n); tres etapas; uma tabela so
    var three = try searchTexts(db, &.{ "bomba", "7,0", "BOMBA 1" }, &.{ .contains, .whole, .whole }, null, &p);
    defer three.deinit();
    try t.expect(!three.steps[0].numbers and three.steps[1].numbers and !three.steps[2].numbers);
    try t.expectEqual(1, three.rows);
    var scoped = try searchTexts(db, &.{ "bomba", "U9A" }, &.{ .contains, .whole }, points.table, &p);
    defer scoped.deinit();
    try t.expect(scoped.tables.len == 1 and scoped.rows == 2 and scoped.only.? == points.table);
    // uma etapa sem termo nao acha nada; cancelar nao devolve nada pela metade
    var none = try searchTexts(db, &.{ "bomba", "\n" }, &.{ .contains, .whole }, null, &p);
    defer none.deinit();
    try t.expect(none.rows == 0 and none.tables.len == 0);
    p.cancel.store(true, .monotonic);
    try t.expectError(error.Canceled, searchTexts(db, &.{ "bomba", "U9A" }, &.{ .contains, .whole }, null, &p));
    // nem as marcas: nenhuma tabela com marca a conferir, como depois da ultima
    var unmarked = try Marks.init(t.allocator, names.len);
    defer unmarked.deinit(t.allocator);
    try t.expectError(error.Canceled, survivingMarks(db, t.allocator, &two, &unmarked, &p));
}

test "search in steps on DuckDB and on SQLite: each step looks at the rows of the one before, marks that stay, only the marked rows" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    var b2: [256]u8 = undefined;
    const duck = dbm.tmpPath(&b1, &tmp, "steps.duckdb");
    const lite = dbm.tmpPath(&b2, &tmp, "steps.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try sampleFiles(&db, duck, lite);
    for ([_][:0]const u8{ duck, lite }) |path| {
        try db.openReadOnly(path);
        try expectSteps(&db);
    }
}

test "term search on DuckDB and on SQLite: whole value, contains, case, spaces, repeated, order, not found" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    var b2: [256]u8 = undefined;
    const duck = dbm.tmpPath(&b1, &tmp, "terms.duckdb");
    const lite = dbm.tmpPath(&b2, &tmp, "terms.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try sampleFiles(&db, duck, lite);

    try db.openReadOnly(duck);
    try expectSample(&db);
    try db.openReadOnly(lite); // o Access convertido e lido assim
    // as tabelas temporarias da pesquisa anterior nao entram na lista do arquivo novo
    try t.expect(!query.contains(db.table_names, "mdb2sql_terms") and !query.contains(db.table_names, "mdb2sql_pairs"));
    try expectSample(&db);
}

test "412: the term search in all tables passes the SQLite view over a dropped table and finds in the others" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var buf: [256]u8 = undefined;
    const path = dbm.tmpPath(&buf, &tmp, "view.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try dbm.sqliteFile(&db, path, &.{ "CREATE TABLE boa (nome TEXT)", "INSERT INTO boa VALUES (''bomba 1'')", "CREATE TABLE apagada (id INTEGER)", "CREATE VIEW quebrada AS SELECT * FROM apagada", "DROP TABLE apagada" }, &.{});
    try db.openReadOnly(path);
    var p: Progress = .{};
    var res = try search(&db, t.allocator, "bomba 1", .whole, null, .{}, &p);
    defer res.deinit();
    try t.expectEqual(1, res.found);
    try t.expectEqual(1, res.tables.len);
    try t.expectEqualStrings("boa", db.table_names[res.tables[0].table]);
}

// Banco real (opcional): MDB2SQL_TEST_TERMS_DB aponta para uma COPIA (.sqlite, .duckdb) e MDB2SQL_TEST_TERMS para a
// lista; a grade de cada tabela com acerto traz as linhas que a contagem achou
test "term search on a real database: every table's grid has the rows counted (optional)" {
    const path = t.environ.getAlloc(t.allocator, "MDB2SQL_TEST_TERMS_DB") catch return error.SkipZigTest;
    defer t.allocator.free(path);
    const list = try t.environ.getAlloc(t.allocator, "MDB2SQL_TEST_TERMS");
    defer t.allocator.free(list);
    var buf: [64 * 1024]u8 = undefined;
    const text = try std.Io.Dir.cwd().readFile(t.io, list, &buf);
    var db = dbm.testDb();
    defer db.close();
    try db.openReadOnly(path);
    // tempo: a pesquisa inteira, a contagem uma consulta por tabela (rowid ou md5 da linha) e so ler cada tabela
    {
        var p: Progress = .{};
        const t0 = std.Io.Timestamp.now(t.io, .awake);
        var res = try search(&db, t.allocator, text, .whole, null, .{}, &p);
        res.deinit();
        std.debug.print("search: {d} ms\n", .{t0.durationTo(std.Io.Timestamp.now(t.io, .awake)).toMilliseconds()});
        var cols = try db.runMax(columns_sql, &.{}, std.math.maxInt(usize));
        defer cols.deinit();
        for ([_][]const u8{ "rowid", "hash", "scan" }) |variant| {
            const t1 = std.Io.Timestamp.now(t.io, .awake);
            var of: std.ArrayList([]const u8) = .empty;
            defer of.deinit(t.allocator);
            for (db.table_names) |name| {
                of.clearRetainingCapacity();
                for (cols.rows) |r| if (std.mem.eql(u8, r[0] orelse "", name)) try of.append(t.allocator, r[1] orelse "");
                if (of.items.len == 0) continue;
                const texts = try t.allocator.alloc(bool, of.items.len); // todas como texto: so o tempo de ler importa
                defer t.allocator.free(texts);
                @memset(texts, false);
                var sql: std.ArrayList(u8) = .empty;
                defer sql.deinit(t.allocator);
                if (std.mem.eql(u8, variant, "scan")) {
                    try sql.appendSlice(t.allocator, "SELECT COUNT(*) FROM ");
                    try query.writeIdent(&sql, t.allocator, name);
                } else {
                    try sql.appendSlice(t.allocator, "WITH ");
                    const hit: Table = .{ .table = 0, .key = if (std.mem.eql(u8, variant, "hash")) .hash else .rowid, .columns = of.items, .numeric = texts };
                    try writeSteps(&sql, t.allocator, name, hit, &.{.{ .match = .whole }}, 0, false);
                    try sql.print(t.allocator, " SELECT ord, COUNT(*) FROM " ++ step_name ++ " GROUP BY ord", .{ 0, 0 });
                }
                try sql.append(t.allocator, 0);
                var g = db.runMax(sql.items[0 .. sql.items.len - 1 :0], &.{}, std.math.maxInt(usize)) catch |e| {
                    std.debug.print("{s} {s}: {t} {s}\n", .{ variant, name, e, db.lastError() });
                    break;
                };
                g.deinit();
            }
            std.debug.print("{s}: {d} ms\n", .{ variant, t1.durationTo(std.Io.Timestamp.now(t.io, .awake)).toMilliseconds() });
        }
    }
    // termos colados com CRLF, como o Excel copia, em Todas as tabelas (escopo inicial)
    {
        var crlf: std.ArrayList(u8) = .empty;
        defer crlf.deinit(t.allocator);
        var lines = std.mem.splitScalar(u8, text, '\n');
        _ = lines.next(); // header line of the terms list
        while (lines.next()) |l| {
            const term = std.mem.trim(u8, l, &std.ascii.whitespace);
            if (term.len == 0) continue;
            try crlf.appendSlice(t.allocator, term);
            try crlf.appendSlice(t.allocator, "\r\n");
        }
        var p: Progress = .{};
        var res = try search(&db, t.allocator, crlf.items, .whole, null, .{}, &p);
        defer res.deinit();
        std.debug.print("terms CRLF: {d} of {d}, {d} tables\n", .{ res.found, res.terms.len, res.tables.len });
        if (t.environ.getAlloc(t.allocator, "MDB2SQL_TEST_TERMS_EXPECT") catch null) |exp_s| {
            defer t.allocator.free(exp_s);
            const want_terms = try std.fmt.parseInt(usize, exp_s, 10);
            try t.expectEqual(want_terms, res.terms.len);
            try t.expectEqual(want_terms, res.found);
            if (t.environ.getAlloc(t.allocator, "MDB2SQL_TEST_TERMS_TABLES") catch null) |ts| {
                defer t.allocator.free(ts);
                try t.expectEqual(try std.fmt.parseInt(usize, ts, 10), res.tables.len);
            } else {
                try t.expect(res.tables.len > 0);
            }
            for (res.tables) |hit| try t.expect(hit.rows > 0);
        }
    }
    // varias vezes: com o leitor do SQLite em paralelo, a grade ja veio vazia numa rodada e cheia na outra
    for (0..2) |_| for ([_]Match{ .whole, .contains }) |match| {
        var p: Progress = .{};
        var res = try search(&db, t.allocator, text, match, null, .{}, &p);
        defer res.deinit();
        for (res.tables) |hit| for ([_]u32{ 100, 0 }) |limit| {
            // a grade da tela (Linhas 100) e a de copiar e exportar (todas)
            var g = try page(&db, t.allocator, &res, hit, .{ .limit = limit });
            defer g.deinit();
            std.debug.print("{t} {s} limit {d}: {d} counted, {d} in the grid\n", .{ match, db.table_names[hit.table], limit, hit.rows, g.rows.len });
            try t.expectEqual(@min(hit.rows, if (limit == 0) hit.rows else limit), g.rows.len);
        };
    };
}

// Exato com numeros (itens 13 a e 20): o termo e lido como numero e comparado pelo valor com as colunas
// numericas do schema; coluna de texto compara como texto. 216 acha 216.0 (DOUBLE) e 216 (INTEGER), nao o texto
// "216,0" nem 2160 nem 216.5; 0,1 acha 0.1 (DECIMAL); 1234.5 acha 1234.5 (DECIMAL), nao o texto "1.234,5"; 2160 acha
// 2160.0 e o texto "2160" (texto igual); texto segue como texto
fn expectNumbers(db: *Db) !void {
    var p: Progress = .{};
    var res = try search(db, t.allocator, "216\n0,1\n1234.5\n216.5\n2160\nx", .whole, null, .{}, &p);
    defer res.deinit();
    try t.expectEqual(1, res.tables.len);
    var per: [6]u64 = @splat(0);
    for (res.pairs) |pair| per[pair.term] = pair.rows;
    try t.expectEqualSlices(u64, &.{ 2, 1, 1, 0, 2, 1 }, &per);
    try t.expectEqualStrings("216.5", res.not_found);
    // cada linha uma vez (item 19 d): as linhas 1, 3, 5 (id 216) e 6
    var g = try page(db, t.allocator, &res, res.tables[0], .{});
    defer g.deinit();
    try t.expectEqual(4, g.rows.len);
    try t.expectEqual(4, res.tables[0].rows);
    // as leituras de cada texto, as mesmas do Python (_DOT e _COMMA): ponto decimal | virgula decimal
    var r = try db.run("SELECT replace(coalesce(mdb2sql_n1(s), '-'), chr(1), '') || ' ' || replace(coalesce(mdb2sql_n2(s), '-'), chr(1), '') " ++
        "FROM (VALUES ('216,0'), ('0,1'), ('1,234'), ('1.234,5'), ('1,234.5'), ('1.234.567'), ('216'), ('abc'), ('1,2345')) v(s)", &.{});
    defer r.deinit();
    const want = [_][]const u8{ "- 216.0", "- 0.1", "1234.0 1.234", "- 1234.5", "1234.5 -", "- 1234567.0", "216.0 216.0", "- -", "- 1.2345" };
    try t.expectEqual(want.len, r.rows.len);
    for (r.rows, want) |row_, w| try t.expectEqualStrings(w, row_[0].?);
    // Contem nao muda: 216 esta no texto de 216.0, 216,0, 2160 e 2160.0
    var c = try search(db, t.allocator, "0,1", .contains, null, .{}, &p);
    defer c.deinit();
    try t.expectEqual(0, c.found);
}

test "items 13 a and 20: whole value with numbers: the term by value against numeric columns of the schema, text as text, in DuckDB and SQLite" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    var b2: [256]u8 = undefined;
    const duck = dbm.tmpPath(&b1, &tmp, "num.duckdb");
    const lite = dbm.tmpPath(&b2, &tmp, "num.sqlite");
    var db = dbm.testDb();
    defer db.close();
    try db.open(duck, false);
    try db.exec("CREATE TABLE nums AS SELECT * FROM (VALUES (1, 216.0::DOUBLE, 0.1::DECIMAL(6,1), 'x'), (2, 5.5, 0.2, '216,0'), " ++
        "(3, 7.0, 1234.5, 'abc'), (4, 8.0, 0.3, '1.234,5'), (216, 9.0, 0.4, '2160'), (6, 2160.0, 0.5, 'y')) v(id, d, m, s)");
    try db.open(":memory:", false);
    // o SQLite pelo Salvar como: o schema guarda o tipo de cada coluna (DECIMAL continua DECIMAL)
    try db.openReadOnly(duck);
    var p: Progress = .{};
    try exporter.database(&db, t.io, .sqlite, lite, &p);
    try db.open(":memory:", false);
    try db.openReadOnly(lite);
    var decl = try db.run("SELECT string_agg(name || ' ' || type, ', ' ORDER BY cid) FROM sqlite_query('src', 'SELECT cid, name, type FROM pragma_table_info(''nums'')')", &.{});
    defer decl.deinit();
    try t.expectEqualStrings("id INTEGER, d DOUBLE, m DECIMAL(6,1), s TEXT", decl.rows[0][0].?);
    for ([_][:0]const u8{ duck, lite }) |path| {
        try db.open(":memory:", false);
        try db.openReadOnly(path);
        try expectNumbers(&db);
    }
}

// Pedido 102 (dono 16/12): cada exemplo da caixa vazia e do "Como a pesquisa compara" encontra exatamente o que diz e
// nao encontra o resto, no motor (como o teste do Python). Uma tabela por exemplo: as celulas encontradas (na ordem, id
// 0, 1...) e depois as nao encontradas; o que se le como numero numa coluna numerica (a ultima nao encontrada de um
// exemplo `text` na de texto), o resto na de texto
test "request 102: the examples of the empty box and of How the search compares hold in the engine" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    const duck = dbm.tmpPath(&b1, &tmp, "examples.duckdb");
    var db = dbm.testDb();
    defer db.close();
    try db.open(duck, false);
    var sql: std.ArrayList(u8) = .empty;
    defer sql.deinit(t.allocator);
    for (examples, 0..) |e, n| {
        var cb: [64]u8 = undefined;
        try db.exec(try std.fmt.bufPrintSentinel(&cb, "CREATE TABLE e{d} (id INTEGER, txt VARCHAR, num DOUBLE)", .{n}, 0));
        sql.clearRetainingCapacity();
        try sql.print(t.allocator, "INSERT INTO e{d} VALUES ", .{n});
        var id: usize = 0;
        for ([_][]const u8{ e.finds, e.misses }, 0..) |list, k| {
            var cells = std.mem.splitSequence(u8, list, ", ");
            while (cells.next()) |cell| : (id += 1) {
                if (id > 0) try sql.appendSlice(t.allocator, ", ");
                try sql.print(t.allocator, "({d}, ", .{id});
                const text_miss = e.text and k == 1 and cells.peek() == null;
                const numeric = !text_miss and if (std.fmt.parseFloat(f64, cell)) |_| true else |_| false;
                if (numeric) {
                    try sql.print(t.allocator, "NULL, {s})", .{cell});
                } else {
                    try query.writeLiteral(&sql, t.allocator, cell);
                    try sql.appendSlice(t.allocator, ", NULL)");
                }
            }
        }
        // pelo menos 2 encontradas e 2 nao encontradas (dono 16/12 ~14h)
        try t.expect(std.mem.count(u8, e.finds, ", ") >= 1 and std.mem.count(u8, e.misses, ", ") >= 1);
        try sql.append(t.allocator, 0);
        try db.exec(sql.items[0 .. sql.items.len - 1 :0]);
    }
    try db.open(":memory:", false);
    try db.openReadOnly(duck);
    for (examples, 0..) |e, n| {
        errdefer std.debug.print("example {t} \"{s}\"\n", .{ e.match, e.term });
        var nb: [8]u8 = undefined;
        const name = try std.fmt.bufPrint(&nb, "e{d}", .{n});
        const only = for (db.table_names, 0..) |tn, i| {
            if (std.mem.eql(u8, tn, name)) break i;
        } else return error.TableMissing;
        var p: Progress = .{};
        var res = try search(&db, t.allocator, e.term, e.match, only, .{}, &p);
        defer res.deinit();
        const want = std.mem.count(u8, e.finds, ", ") + 1;
        try t.expectEqual(1, res.tables.len);
        try t.expectEqual(want, res.tables[0].rows);
        // as encontradas sao as primeiras linhas (id 0, 1...): nunca as nao encontradas, as ultimas
        var g = try page(&db, t.allocator, &res, res.tables[0], .{});
        defer g.deinit();
        try t.expectEqual(want, g.rows.len);
        for (g.rows, 0..) |r, i| try t.expectEqual(i, try std.fmt.parseInt(usize, r[0].?, 10));
    }
}

test "item 19 f/g: Advanced Search report to Excel read back: the table's titles, numbers as numeric cells, dates as dates, no Term column, column widths" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    var b2: [256]u8 = undefined;
    const duck = dbm.tmpPath(&b1, &tmp, "x.duckdb");
    const out = dbm.tmpPath(&b2, &tmp, "x - Pesquisa Avançada.xlsx");
    var db = dbm.testDb();
    defer db.close();
    try db.open(duck, false);
    try db.exec("CREATE TABLE pts AS SELECT * FROM (VALUES (50::BIGINT, 238::BIGINT, 'GENERADOR CGS VIBRACION ANORMAL 1 CANAL 1', TIMESTAMP '2026-07-14 10:30:00'), " ++
        "(2, 7, 'OUTRO', NULL)) v(RTUNO, PNTNO, PNTNAM, DATEF)");
    try db.open(":memory:", false);
    try db.openReadOnly(duck);
    var p: Progress = .{};
    var res = try search(&db, t.allocator, "GENERADOR CGS VIBRACION ANORMAL 1 CANAL 1\r\n", .whole, null, .{}, &p);
    defer res.deinit();
    var arena: std.heap.ArenaAllocator = .init(t.allocator);
    defer arena.deinit();
    const items = try reportItems(arena.allocator(), &db, &res, null);
    try t.expectEqual(1, try exporter.bundle(&db, t.io, .xlsx, items, out, &p, 0));
    const sheet = try @import("xlsx.zig").readPart(t.allocator, t.io, out, "xl/worksheets/sheet1.xml");
    defer t.allocator.free(sheet);
    // titulos da tabela, na ordem dela; sem coluna Termo
    for ([_][]const u8{ "A1", "B1", "C1", "D1" }, [_][]const u8{ "RTUNO", "PNTNO", "PNTNAM", "DATEF" }) |ref, title| {
        var cb: [160]u8 = undefined;
        try t.expect(std.mem.indexOf(u8, sheet, try std.fmt.bufPrint(&cb, "<c r=\"{s}\" s=\"1\" t=\"inlineStr\"><is><t xml:space=\"preserve\">{s}</t>", .{ ref, title })) != null);
    }
    try t.expect(std.mem.indexOf(u8, sheet, "Termo") == null and std.mem.indexOf(u8, sheet, "E1") == null);
    // RTUNO e PNTNO sao celulas numericas; a data e uma data do Excel (estilo 2); so a linha achada
    try t.expect(std.mem.indexOf(u8, sheet, "<c r=\"A2\"><v>50</v></c><c r=\"B2\"><v>238</v></c>") != null);
    try t.expect(std.mem.indexOf(u8, sheet, "<c r=\"D2\" s=\"2\"><v>46217.4375</v></c>") != null);
    try t.expect(std.mem.indexOf(u8, sheet, "<row r=\"3\"") == null);
    // larguras pelo conteudo: o PNTNAM achado tem 41 letras (+2)
    try t.expect(std.mem.indexOf(u8, sheet, "<col min=\"3\" max=\"3\" width=\"43\" customWidth=\"1\"/>") != null);
    const book = try @import("xlsx.zig").readPart(t.allocator, t.io, out, "xl/workbook.xml");
    defer t.allocator.free(book);
    try t.expectEqual(1, std.mem.count(u8, book, "<sheet name="));
    try t.expect(std.mem.indexOf(u8, book, "<sheet name=\"pts\"") != null);
}

test "a table column named Termo stays as it is in the grid, the copy and the report (no term column is added)" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    var b2: [256]u8 = undefined;
    const duck = dbm.tmpPath(&b1, &tmp, "tc.duckdb");
    const out = dbm.tmpPath(&b2, &tmp, "tc_termos.duckdb");
    var db = dbm.testDb();
    defer db.close();
    try db.open(duck, false);
    try db.exec("CREATE TABLE tt AS SELECT * FROM (VALUES ('bomba 1', 'a'), ('x', 'bomba 1')) v(\"TERMO\", \"Termo (2)\")");
    try db.open(":memory:", false);
    try db.openReadOnly(duck);
    var p: Progress = .{};
    var res = try search(&db, t.allocator, "bomba 1", .whole, null, .{}, &p);
    defer res.deinit();
    try t.expectEqual(1, res.tables.len);
    // so as colunas da tabela, com os titulos dela
    var g = try page(&db, t.allocator, &res, res.tables[0], .{ .limit = 100 });
    defer g.deinit();
    try t.expectEqual(2, g.columns.len);
    try t.expectEqualStrings("TERMO", g.columns[0]);
    try t.expectEqualStrings("Termo (2)", g.columns[1]);
    try t.expectEqual(2, g.rows.len);
    const copied = try copyText(&db, t.allocator, &res, res.tables[0], &.{}, &p);
    defer t.allocator.free(copied);
    try t.expectEqualStrings("TERMO\tTermo (2)\r\nbomba 1\ta\r\nx\tbomba 1", copied);
    var arena: std.heap.ArenaAllocator = .init(t.allocator);
    defer arena.deinit();
    const items = try reportItems(arena.allocator(), &db, &res, null);
    try t.expectEqual(1, try exporter.bundle(&db, t.io, .duckdb, items, out, &p, 0));
}

test "item 19 d: term search report: one table per table with rows found, its own columns and types, each row once, no summary; into a new DuckDB file" {
    var tmp = t.tmpDir(.{});
    defer tmp.cleanup();
    var b1: [256]u8 = undefined;
    var b2: [256]u8 = undefined;
    const duck = dbm.tmpPath(&b1, &tmp, "r.duckdb");
    const out = dbm.tmpPath(&b2, &tmp, "r_termos.duckdb");
    var db = dbm.testDb();
    defer db.close();
    try db.open(duck, false);
    for (sample_ddl) |sql| try db.exec(sql);
    try db.open(":memory:", false);
    try db.openReadOnly(duck);
    var p: Progress = .{};
    var res = try search(&db, t.allocator, "nada\nbomba 1\n238", .whole, null, .{}, &p);
    defer res.deinit();
    var arena: std.heap.ArenaAllocator = .init(t.allocator);
    defer arena.deinit();
    const items = try reportItems(arena.allocator(), &db, &res, null);
    // so as 3 tabelas com acerto (other, points, seen), com o nome delas; sem Resultado Filtro
    try t.expectEqual(3, items.len);
    for (items, [_][]const u8{ "other", "points", "seen" }) |item, name| try t.expectEqualStrings(name, item.sheet);
    try t.expectEqual(3, try exporter.bundle(&db, t.io, .duckdb, items, out, &p, 0));
    var check = dbm.testDb();
    defer check.close();
    try check.openReadOnly(out);
    var all = try check.run("SELECT count(*) FROM duckdb_tables()", &.{});
    defer all.deinit();
    try t.expectEqualStrings("3", all.rows[0][0].?);
    // points: as colunas e os tipos da tabela, sem coluna Termo; bomba 1 (linhas 1 e 2), depois 238 (linha 6)
    var cols = try check.run("SELECT string_agg(column_name || ' ' || data_type, ', ' ORDER BY column_index) FROM duckdb_columns() WHERE table_name = 'points'", &.{});
    defer cols.deinit();
    try t.expectEqualStrings("id INTEGER, name VARCHAR, sub VARCHAR, d DATE", cols.rows[0][0].?);
    var pts = try check.run("SELECT id FROM points", &.{});
    defer pts.deinit();
    try t.expectEqual(3, pts.rows.len);
    for (pts.rows, [_][]const u8{ "1", "2", "6" }) |r, id| try t.expectEqualStrings(id, r[0].?);
}
