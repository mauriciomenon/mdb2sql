// Ferramentas das grades: copiar linha separada por TAB e filtrar as linhas carregadas
// !T: Grid tools: TAB-separated row copy (pastes into Excel) and a filter over the loaded rows

const std = @import("std");
const Writer = std.Io.Writer;
const Allocator = std.mem.Allocator;
const query = @import("query.zig");

// Mesmo formato que o Excel poe na area de transferencia: um valor com TAB, quebra de linha ou
// aspas vai entre aspas, com as aspas dobradas; assim ele volta inteiro para uma unica celula.
// NULL vira celula vazia.
pub fn writeTsvField(w: *Writer, cell: ?[]const u8) Writer.Error!void {
    const s = cell orelse return;
    if (std.mem.indexOfAny(u8, s, "\t\r\n\"") == null) return w.writeAll(s);
    try w.writeByte('"');
    for (s) |ch| {
        if (ch == '"') try w.writeByte('"');
        try w.writeByte(ch);
    }
    try w.writeByte('"');
}

// Uma linha da grade; com `header` a linha de nomes das colunas vem antes (separadas por CRLF)
pub fn writeRow(w: *Writer, columns: []const [:0]const u8, row: []const ?[]const u8, header: bool) Writer.Error!void {
    if (header) {
        for (columns, 0..) |name, i| {
            if (i > 0) try w.writeByte('\t');
            try writeTsvField(w, name);
        }
        try w.writeAll("\r\n");
    }
    for (row[0..columns.len], 0..) |cell, i| {
        if (i > 0) try w.writeByte('\t');
        try writeTsvField(w, cell);
    }
}

// !T: Longest start of `s` whose width fits in `max`, cut on a whole UTF-8 character (`width` measures a text and
// grows with its length). Used to end a long status line with "..." instead of drawing under the right side.
pub fn fitPrefix(s: []const u8, max: f32, comptime width: fn ([]const u8) f32) []const u8 {
    if (width(s) <= max) return s;
    var lo: usize = 0; // s[0..lo] cabe
    var hi: usize = s.len; // s[0..hi] nao cabe
    while (hi - lo > 1) {
        const mid = lo + (hi - lo) / 2;
        if (width(s[0..mid]) <= max) lo = mid else hi = mid;
    }
    while (lo > 0 and (s[lo] & 0xC0) == 0x80) lo -= 1; // nao corta no meio de um caractere
    return s[0..lo];
}

// !T: One line in `max` (dialog standard, decision 7, the 4 stacks): what does not fit ends with "…"; the whole text goes
// to the tooltip and the Log.
pub fn fitLine(buf: []u8, s: []const u8, max: f32, comptime width: fn ([]const u8) f32) []const u8 {
    const dots = "\u{2026}";
    if (width(s) <= max) return s;
    return std.fmt.bufPrint(buf, "{s}" ++ dots, .{fitPrefix(s, max - width(dots), width)}) catch s;
}

// !T: Width of the Data tab search box. The line is [search][Current table | All tables][Rows ...][Columns]: the box
// takes what is left, at least `min`. When the tail does not fit beside a box of `min` it goes down a line (the box
// grows again); when the scope selector does not fit either, it goes down too and the box takes the whole line.
// `scope_w` and `tail_w` include their gaps. Nothing is cut and there is no sideways scrolling (Go at 720 px).
pub fn searchWidth(avail: f32, min: f32, scope_w: f32, tail_w: f32) f32 {
    if (avail - scope_w - tail_w >= min) return avail - scope_w - tail_w;
    if (avail - scope_w >= min) return avail - scope_w;
    return avail;
}

// Lista de tabelas da esquerda, a mesma regra nas 4 (dono 14/12): ao abrir o arquivo, a largura do nome mais longo e da
// coluna Linhas, entre tables_list_min px e tables_list_max da janela; a janela redimensionada volta a lista para dentro
// desses limites; o arraste da borda vai de tables_drag_min px a tables_drag_max da janela e vale ate abrir outro
// arquivo (nada gravado). Nome maior rola de lado, inteiro.
pub const tables_list_min: f32 = 262;
pub const tables_list_max: f32 = 0.35;
pub const tables_drag_min: f32 = 160;
pub const tables_drag_max: f32 = 0.5;
pub const tables_rows_sample = "0.000.000"; // a coluna Linhas guarda uma contagem de 7 digitos antes das contagens (as 4)

pub fn tablesListWidth(needed: f32, win_w: f32) f32 {
    return @round(std.math.clamp(needed, tables_list_min, @max(tables_list_min, win_w * tables_list_max)));
}

// numa janela estreita a metade nunca fica abaixo de tables_list_min (a largura com que o arquivo abre; cubic 14/12, as 4)
pub fn tablesDragWidth(w: f32, win_w: f32) f32 {
    return @round(std.math.clamp(w, tables_drag_min, @max(tables_list_min, win_w * tables_drag_max)));
}

// !T: What the list needs: the longest name, the Rows column (`rows_w`), both cells' padding, the 3 px of lines and the
// scrollbar lane, always kept, so Table and Rows show whole with the thin bar.
pub fn tablesListNeeded(longest: f32, rows_w: f32, cell_pad_x: f32, scrollbar: f32) f32 {
    return longest + rows_w + 4 * cell_pad_x + 3 + scrollbar;
}

test "table list width: Table and Rows whole with the thin bar (no sideways bar), never under 262 nor over 35% of the window" {
    // nomes medios (~150 px) e "4,460": cabe com a folga da barra fina (12 px) e das 2 colunas
    const need = 150 + 40 + 4 * 6 + 3 + 12; // nome + Linhas + respiros das celulas + bordas + faixa da barra
    try std.testing.expect(tablesListWidth(tablesListNeeded(150, 56, 6, 12), 944) >= need);
    try std.testing.expectEqual(@as(f32, 262), tablesListWidth(tablesListNeeded(40, 56, 6, 12), 944)); // nomes curtos: o minimo
    try std.testing.expectEqual(@as(f32, 330), tablesListWidth(tablesListNeeded(600, 56, 6, 12), 944)); // nome enorme: 35% (rola de lado)
}

test "table list drag: 160 px to half the window, never capped under the 262 px of the list (cubic 14/12, the 4)" {
    try std.testing.expectEqual(@as(f32, 160), tablesDragWidth(100, 944));
    try std.testing.expectEqual(@as(f32, 472), tablesDragWidth(600, 944));
    try std.testing.expectEqual(@as(f32, 262), tablesDragWidth(300, 400)); // janela estreita: a metade seria 200
}

test "Data search box: fills the line; the tail, then the scope selector go down instead of being cut" {
    // 1280 px: tudo numa linha, a caixa com o resto
    try std.testing.expectEqual(@as(f32, 500), searchWidth(1000, 186, 260, 240));
    // ~430 px (janela de 720): Linhas e Colunas descem, a caixa fica com o que sobra ao lado do seletor
    try std.testing.expectEqual(@as(f32, 190), searchWidth(450, 186, 260, 240));
    // mais estreito: o seletor desce tambem e a caixa ocupa a linha inteira
    try std.testing.expectEqual(@as(f32, 300), searchWidth(300, 186, 260, 240));
    // Todas as tabelas (sem Linhas nem Colunas)
    try std.testing.expectEqual(@as(f32, 740), searchWidth(1000, 186, 260, 0));
}

fn byteWidth(s: []const u8) f32 {
    return @floatFromInt(s.len);
}

test "status line cut: longest start that fits, never in the middle of a UTF-8 character" {
    try std.testing.expectEqualStrings("Aberto", fitPrefix("Aberto", 6, byteWidth));
    try std.testing.expectEqualStrings("Abe", fitPrefix("Aberto", 3, byteWidth));
    try std.testing.expectEqualStrings("", fitPrefix("Aberto", 0, byteWidth));
    try std.testing.expectEqualStrings("", fitPrefix("Aberto", -5, byteWidth));
    // "Medições": o "ç" tem 2 bytes (C3 A7); com 5 bytes de espaco o corte volta para "Medi"
    try std.testing.expectEqualStrings("Medi", fitPrefix("Medições", 5, byteWidth));
    try std.testing.expectEqualStrings("Mediç", fitPrefix("Medições", 6, byteWidth));
    // a linha que nao cabe termina em "…" (3 bytes), nunca em "..."
    var b: [32]u8 = undefined;
    try std.testing.expectEqualStrings("Aberto", fitLine(&b, "Aberto", 6, byteWidth));
    try std.testing.expectEqualStrings("Abe\u{2026}", fitLine(&b, "Aberto e lido", 6, byteWidth));
}

// Letra base de U+00C0..U+00FF (UTF-8 C3 80..C3 BF); 0 = sem letra base (Æ Ð × Ø Þ ß æ ð ÷ ø þ)
const latin1_base = "aaaaaa\x00ceeeeiiii\x00nooooo\x00\x00uuuuy\x00\x00" ++ "aaaaaa\x00ceeeeiiii\x00nooooo\x00\x00uuuuy\x00y";
comptime {
    std.debug.assert(latin1_base.len == 64);
}

// !T: Search form: lower case without accents (ASCII + UTF-8 Latin-1 letters, no ICU); other bytes are kept.
// dst needs src.len bytes; the output is never longer than the input. Invalid UTF-8 is copied as is.
pub fn fold(dst: []u8, src: []const u8) []u8 {
    var n: usize = 0;
    var i: usize = 0;
    while (i < src.len) : (i += 1) {
        const c = src[i];
        if (c == 0xC3 and i + 1 < src.len and src[i + 1] >= 0x80 and src[i + 1] <= 0xBF) {
            i += 1;
            const lo = src[i];
            const base = latin1_base[lo - 0x80];
            if (base != 0) {
                dst[n] = base;
                n += 1;
                continue;
            }
            dst[n] = 0xC3;
            // Æ Ð Ø Þ (C3 86/90/98/9E) viram æ ð ø þ; × e ß ficam
            dst[n + 1] = if (lo <= 0x9E and lo != 0x97) lo + 0x20 else lo;
            n += 2;
            continue;
        }
        dst[n] = std.ascii.toLower(c);
        n += 1;
    }
    return dst[0..n];
}

// !T: One cell of the row holds every word of `words` (already folded), in any order; NULL never matches.
// No words = every row. `scratch` keeps the folded cell and is reused between calls.
pub fn rowMatches(gpa: Allocator, scratch: *std.ArrayList(u8), row: []const ?[]const u8, words: []const u8) Allocator.Error!bool {
    if (std.mem.indexOfNone(u8, words, &std.ascii.whitespace) == null) return true;
    for (row) |cell| {
        const s = cell orelse continue;
        scratch.clearRetainingCapacity();
        try scratch.ensureUnusedCapacity(gpa, s.len);
        scratch.items.len = fold(scratch.unusedCapacitySlice(), s).len;
        if (hasAll(scratch.items, words)) return true;
    }
    return false;
}

// !T: Order of the table list (item 34): the favorite tables the open file has come first, alphabetical (case
// ignored), then the other tables in file order; the filter words apply to both; a favorite name the file does not
// have is ignored. `out` gets indices into `names`.
pub fn tableOrder(gpa: Allocator, out: *std.ArrayList(usize), scratch: *std.ArrayList(u8), names: []const []const u8, favorites: []const []const u8, words: []const u8) Allocator.Error!void {
    out.clearRetainingCapacity();
    for (favorites) |f| for (names, 0..) |n, i| if (std.mem.eql(u8, n, f)) {
        if (try rowMatches(gpa, scratch, &.{n}, words)) try out.append(gpa, i);
        break;
    };
    std.mem.sort(usize, out.items, names, struct {
        fn less(ns: []const []const u8, a: usize, b: usize) bool {
            return lessFolded(ns[a], ns[b]);
        }
    }.less);
    for (names, 0..) |n, i| {
        if (isFavorite(favorites, n) or !try rowMatches(gpa, scratch, &.{n}, words)) continue;
        try out.append(gpa, i);
    }
}

// A ordem das favoritas nas 4 (cubic 14/12): o nome em minusculas, comparado codigo a codigo, como o toLowerCase do Go
// e do Rust e o lower do Python. Aqui: o ASCII e as maiusculas Latin-1 (UTF-8 C3 80..C3 9E, menos o C3 97 do sinal de
// vezes); o C3 so comeca um caractere, nunca vem no meio de outro.
// shortcut: maiusculas fora do ASCII e do Latin-1 (grego, cirilico) nao viram minusculas; tabelas usam ASCII e Latin-1
fn lessFolded(a: []const u8, b: []const u8) bool {
    const lower = struct {
        fn at(s: []const u8, i: usize) u8 {
            const c = s[i];
            return if (i > 0 and s[i - 1] == 0xC3 and c >= 0x80 and c <= 0x9E and c != 0x97) c + 0x20 else std.ascii.toLower(c);
        }
    }.at;
    for (0..@min(a.len, b.len)) |i| if (lower(a, i) != lower(b, i)) return lower(a, i) < lower(b, i);
    return a.len < b.len;
}

pub fn isFavorite(favorites: []const []const u8, name: []const u8) bool {
    for (favorites) |f| if (std.mem.eql(u8, f, name)) return true;
    return false;
}

test "table list order (item 34): favorites first and alphabetical, the filter applies, a missing name is ignored" {
    const names = [_][]const u8{ "orders_acc", "orders_stat", "orders_eq", "orders_text", "Outra" };
    const favs = [_][]const u8{ "orders_text", "orders_stat", "NAO_EXISTE", "orders_eq" };
    var order: std.ArrayList(usize) = .empty;
    defer order.deinit(std.testing.allocator);
    var scratch: std.ArrayList(u8) = .empty;
    defer scratch.deinit(std.testing.allocator);
    try tableOrder(std.testing.allocator, &order, &scratch, &names, &favs, "");
    try std.testing.expectEqualSlices(usize, &.{ 2, 1, 3, 0, 4 }, order.items);
    // o filtro vale para as favoritas tambem ("st": so orders_stat)
    try tableOrder(std.testing.allocator, &order, &scratch, &names, &favs, "st");
    try std.testing.expectEqualSlices(usize, &.{1}, order.items);
    // sem favoritas: a ordem do arquivo
    try tableOrder(std.testing.allocator, &order, &scratch, &names, &.{}, "");
    try std.testing.expectEqualSlices(usize, &.{ 0, 1, 2, 3, 4 }, order.items);
    // a maiuscula com acento vira minuscula, como nas outras 3: "ác" depois de "áb" (era antes: so o ASCII; cubic 14/12)
    const accented = [_][]const u8{ "Ác", "áb", "b" };
    try tableOrder(std.testing.allocator, &order, &scratch, &accented, &accented, "");
    try std.testing.expectEqualSlices(usize, &.{ 2, 1, 0 }, order.items);
}

fn hasAll(text: []const u8, words: []const u8) bool {
    var it = std.mem.tokenizeAny(u8, words, &std.ascii.whitespace);
    while (it.next()) |w| if (std.mem.indexOf(u8, text, w) == null) return false;
    return true;
}

// Indices das linhas que casam com a busca (todas as palavras, qualquer ordem, sem caixa nem acentos),
// na ordem original. O chamador libera com gpa.free.
pub fn filterRows(gpa: Allocator, rows: []const []?[]const u8, search: []const u8) Allocator.Error![]usize {
    const buf = try gpa.alloc(u8, search.len);
    defer gpa.free(buf);
    const words = fold(buf, search);
    var scratch: std.ArrayList(u8) = .empty;
    defer scratch.deinit(gpa);
    var out: std.ArrayList(usize) = .empty;
    errdefer out.deinit(gpa);
    for (rows, 0..) |row, i| {
        if (try rowMatches(gpa, &scratch, row, words)) try out.append(gpa, i);
    }
    return out.toOwnedSlice(gpa);
}

// Soma um filtro do clique direito (coluna = valor exato; valor null = IS NULL) a lista. O valor (do gpa)
// passa a ser da lista; se o filtro ja existe ou falta memoria, e liberado aqui.
pub fn addFilter(gpa: Allocator, list: *std.ArrayList(query.Criterion), column: []const u8, value: ?[]u8) void {
    const v: []const u8 = value orelse "";
    const op: query.Op = if (value == null) .is_null else .exact;
    for (list.items) |old| {
        if (old.op == op and std.mem.eql(u8, old.column, column) and std.mem.eql(u8, old.value, v)) break;
    } else if (list.append(gpa, .{ .column = column, .op = op, .value = v })) |_| return else |_| {}
    gpa.free(v);
}

// F5: os filtros guardados passam a ter o nome da coluna em memoria propria (o do schema some ao fechar o arquivo);
// o que nao copia sai da lista
pub fn ownColumns(gpa: Allocator, list: *std.ArrayList(query.Criterion)) void {
    var i: usize = 0;
    while (i < list.items.len) {
        if (gpa.dupe(u8, list.items[i].column)) |c| {
            list.items[i].column = c;
            i += 1;
        } else |_| gpa.free(list.orderedRemove(i).value);
    }
}

// F5: cada filtro guardado volta para `list` com o nome da coluna de mesmo nome da tabela reaberta; o de coluna que
// sumiu sai. `kept` fica vazia
pub fn takeKept(gpa: Allocator, kept: *std.ArrayList(query.Criterion), columns: []const []const u8, list: *std.ArrayList(query.Criterion)) void {
    for (kept.items) |*f| {
        for (columns) |col| {
            if (!std.mem.eql(u8, col, f.column)) continue;
            if (list.append(gpa, .{ .column = col, .op = f.op, .value = f.value })) |_| f.value = "" else |_| {}
            break;
        }
    }
    freeKept(gpa, kept);
}

// Solta uma lista guardada pelo F5: os nomes de coluna e os valores (do gpa)
pub fn freeKept(gpa: Allocator, kept: *std.ArrayList(query.Criterion)) void {
    for (kept.items) |f| {
        gpa.free(f.column);
        gpa.free(f.value);
    }
    kept.deinit(gpa);
    kept.* = .empty;
}

// Corta em ate `max` bytes sem partir um caractere UTF-8
fn cutUtf8(s: []const u8, max: usize) []const u8 {
    var end = @min(s.len, max);
    while (end > 0 and end < s.len and (s[end] & 0xC0) == 0x80) end -= 1;
    return s[0..end];
}

// Texto do botao de um filtro ativo: "SIGLA = 'U9A'  x" / "SIGLA IS NULL  x", inteiro como nas outras 3 (1.5.3: o
// valor era cortado em 40 bytes com "..."). E texto, nao rotulo do ImGui: a aba Dados o desenha por cima de um botao
// sem rotulo, e um "##" do valor aparece (num rotulo ele cortava o resto).
// shortcut: a value past `buf` is cut to fit it on a whole UTF-8 character, no "..." (the Data tab gives 1 KiB: a chip
// wider than any screen); a bigger buffer if a screen ever shows the end
pub fn filterLabel(buf: []u8, f: query.Criterion) [:0]const u8 {
    const fixed = " IS NULL  x".len + 1; // o texto fixo mais longo e o 0 do fim
    const column = cutUtf8(f.column, buf.len / 2);
    const value = cutUtf8(f.value, buf.len -| (column.len + fixed));
    return (if (f.op == .is_null)
        std.fmt.bufPrintSentinel(buf, "{s} IS NULL  x", .{column}, 0)
    else
        std.fmt.bufPrintSentinel(buf, "{s} = '{s}'  x", .{ column, value }, 0)) catch "filter  x";
}

// Texto na tela de um DOUBLE/FLOAT inteiro sem a parte decimal ("2316.0" -> "2316"), igual a stack Go; o resto
// (2.5, 1e+20, inf, nan) fica como veio. So para desenhar: copia, filtro e exportacao usam o valor original.
pub fn wholeFloatText(s: []const u8) []const u8 {
    if (!std.mem.endsWith(u8, s, ".0")) return s;
    const int = s[0 .. s.len - 2];
    const digits = if (std.mem.startsWith(u8, int, "-")) int[1..] else int;
    if (digits.len == 0) return s;
    for (digits) |ch| if (!std.ascii.isDigit(ch)) return s;
    return int;
}

// !T: Single-button dialogs (Columns, About, display warning): Esc always closes; Enter closes only when no item has
// the focus (with focus the item keeps the Enter: a focused button runs itself). The search box of Columns closes by
// its own Enter (grid.zig, 1.5.3, as the other 3).
pub fn dialogCloses(esc: bool, enter: bool, item_has_focus: bool) bool {
    return esc or (enter and !item_has_focus);
}

test "Single-button dialog keys: Enter with a focused item is the item's, Esc always closes" {
    try t.expect(!dialogCloses(false, true, true)); // Enter com o foco num botao: o botao age
    try t.expect(dialogCloses(false, true, false)); // Enter sem item com foco: botao padrao (Fechar)
    try t.expect(dialogCloses(true, false, true)); // Esc fecha mesmo com um item em foco
    try t.expect(!dialogCloses(false, false, false));
}

// Dialogo Colunas: a coluna aparece se o nome tem todas as palavras da busca, sem caixa nem acento: a regra da lista
// de tabelas (1.5.3, como as outras 3; era o texto inteiro, so sem caixa)
// shortcut: a name or search past 256 bytes is matched on its first 256 bytes; fold into a scratch list if one ever is
pub fn columnListed(name: []const u8, needle: []const u8) bool {
    var nb: [256]u8 = undefined;
    var wb: [256]u8 = undefined;
    return hasAll(fold(&nb, name[0..@min(name.len, nb.len)]), fold(&wb, needle[0..@min(needle.len, wb.len)]));
}

// Mostrar todas / Ocultar todas: so as colunas listadas pela busca do dialogo mudam. A ultima coluna visivel nunca
// some: com todas ocultas, a primeira listada volta.
pub fn setListed(hidden: anytype, names: []const [:0]const u8, needle: []const u8, hide: bool) void {
    for (names, 0..) |name, c| if (columnListed(name, needle)) hidden.setValue(c, hide);
    if (hide and hidden.count() >= names.len) for (names, 0..) |name, c| if (columnListed(name, needle)) {
        hidden.unset(c);
        break;
    };
}

// !T: Search debounce: the search runs `delay` seconds after the last edit (Enter runs it at once, in the caller)
pub const Debounce = struct {
    due: ?f64 = null,
    delay: f64 = 0.3, // s; Ajustar a janela espera menos (App.fit_wait, como Python e Go)

    pub fn edited(d: *Debounce, now: f64) void {
        d.due = now + d.delay;
    }

    // true uma vez, quando o prazo passou
    pub fn fire(d: *Debounce, now: f64) bool {
        const due = d.due orelse return false;
        if (now < due) return false;
        d.due = null;
        return true;
    }
};

test "search debounce: 300 ms after the last edit, once" {
    var d: Debounce = .{};
    try t.expect(!d.fire(10));
    d.edited(1.0);
    try t.expect(!d.fire(1.29));
    try t.expect(d.fire(1.3));
    try t.expect(!d.fire(1.4)); // uma vez so
    // cada tecla adia o prazo
    d.edited(2.0);
    d.edited(2.2);
    try t.expect(!d.fire(2.4));
    try t.expect(d.fire(2.5));
    // Enter: o chamador cancela o prazo e busca na hora
    d.edited(3.0);
    d.due = null;
    try t.expect(!d.fire(3.5));
}

// Dialogo Columns: ~65% da largura da janela principal, entre 420 e 900 px na escala da tela (ZI-A8), e nunca maior
// que a propria janela
pub fn columnsDialogWidth(main_w: f32, scale: f32) f32 {
    return @max(0, @min(std.math.clamp(main_w * 0.65, 420 * scale, 900 * scale), main_w - 16 * scale));
}

// Colunas da grade de caixas do dialogo: quantas celulas de `cell` px cabem em `avail`, de 1 a 6
pub fn checkboxGridColumns(avail: f32, cell: f32) usize {
    if (!(cell > 0) or !(avail > 0)) return 1;
    return @intFromFloat(std.math.clamp(@floor(avail / cell), 1, 6));
}

// -------------------------------------------------------------------- tests

test "whole DOUBLE values are shown without .0, the rest as it came" {
    try t.expectEqualStrings("2", wholeFloatText("2.0"));
    try t.expectEqualStrings("2316", wholeFloatText("2316.0"));
    try t.expectEqualStrings("-7", wholeFloatText("-7.0"));
    try t.expectEqualStrings("0", wholeFloatText("0.0"));
    for ([_][]const u8{ "2.5", "2.05", "1e+20", "1.0e+20", "inf", "-inf", "nan", ".0", "-.0", "x.0", "", "10" }) |s|
        try t.expectEqualStrings(s, wholeFloatText(s));
}

test "Columns dialog: Show all / Hide all act only on the columns the search lists" {
    const names = [_][:0]const u8{ "DEPT_ID", "ITEM_NAME", "ITEM_NO", "REGION", "dept_alias" };
    var hidden: std.StaticBitSet(8) = .empty;
    setListed(&hidden, &names, "dept", true); // DEPT_ID e dept_alias
    try t.expect(hidden.isSet(0) and hidden.isSet(4) and hidden.count() == 2);
    setListed(&hidden, &names, "item", true);
    try t.expectEqual(4, hidden.count());
    setListed(&hidden, &names, "DEPT_ID", false); // so ela volta
    try t.expect(!hidden.isSet(0) and hidden.isSet(4) and hidden.count() == 3);
    setListed(&hidden, &names, "", false); // sem busca: todas
    try t.expectEqual(0, hidden.count());
    // Ocultar todas deixa uma visivel: a primeira listada
    setListed(&hidden, &names, "", true);
    try t.expect(hidden.count() == 4 and !hidden.isSet(0));
    setListed(&hidden, &names, "", false);
    setListed(&hidden, &names, "item", true);
    setListed(&hidden, &names, "reg", true);
    setListed(&hidden, &names, "dept", true); // so DEPT_ID e dept_alias sobravam: DEPT_ID volta
    try t.expect(hidden.count() == 4 and !hidden.isSet(0));
    // 1.5.3: a regra da lista de tabelas (todas as palavras, qualquer ordem, sem caixa nem acento), como as outras 3
    try t.expect(columnListed("TENSÃO_FASE", "fase tensao") and !columnListed("TENSÃO_FASE", "fase x") and columnListed("ITEM_NAME", ""));
}

test "Columns dialog: width follows the main window within 420..900, grid of 1 to 6 columns" {
    try t.expectEqual(@as(f32, 832), columnsDialogWidth(1280, 1)); // tamanho padrao do app
    try t.expectEqual(@as(f32, 900), columnsDialogWidth(1920, 1)); // maximizada
    try t.expectEqual(@as(f32, 420), columnsDialogWidth(600, 1));
    try t.expectEqual(@as(f32, 630), columnsDialogWidth(900, 1.5)); // 150%: o minimo tambem cresce
    try t.expectEqual(@as(f32, 384), columnsDialogWidth(400, 1)); // janela menor que o minimo: cabe nela
    // celula minima de 11 em (205 px com a fonte de 18.6 px): ~4 colunas no tamanho padrao
    try t.expectEqual(4, checkboxGridColumns(832 - 2 * 10 - 2 * 10 - 14, 176));
    try t.expectEqual(4, checkboxGridColumns(900 - 54, 176));
    try t.expectEqual(2, checkboxGridColumns(420 - 54, 176));
    try t.expectEqual(1, checkboxGridColumns(100, 176));
    try t.expectEqual(6, checkboxGridColumns(5000, 176));
    try t.expectEqual(1, checkboxGridColumns(0, 176));
    try t.expectEqual(1, checkboxGridColumns(500, 0));
}

test "right-click filters: exact value or NULL, no repeats, the list owns the values" {
    var list: std.ArrayList(query.Criterion) = .empty;
    defer {
        for (list.items) |f| t.allocator.free(f.value);
        list.deinit(t.allocator);
    }
    addFilter(t.allocator, &list, "SIGLA", try t.allocator.dupe(u8, "U9A"));
    addFilter(t.allocator, &list, "SIGLA", try t.allocator.dupe(u8, "U9A")); // repetido: liberado, nao somado
    addFilter(t.allocator, &list, "SIGLA", null);
    addFilter(t.allocator, &list, "SIGLA", null);
    addFilter(t.allocator, &list, "SIGLA", try t.allocator.dupe(u8, "")); // texto vazio nao e NULL
    addFilter(t.allocator, &list, "N", try t.allocator.dupe(u8, "U9A"));
    try t.expectEqual(4, list.items.len);
    try t.expectEqual(query.Op.exact, list.items[0].op);
    try t.expectEqual(query.Op.is_null, list.items[1].op);
    try t.expectEqual(query.Op.exact, list.items[2].op);
    try t.expectEqualStrings("N", list.items[3].column);
}

test "filter button label: value quoted, NULL, long value cut on a whole UTF-8 character" {
    var buf: [200]u8 = undefined;
    try t.expectEqualStrings("SIGLA = 'U9A'  x", filterLabel(&buf, .{ .column = "SIGLA", .op = .exact, .value = "U9A" }));
    try t.expectEqualStrings("SIGLA IS NULL  x", filterLabel(&buf, .{ .column = "SIGLA", .op = .is_null }));
    try t.expectEqualStrings("S = ''  x", filterLabel(&buf, .{ .column = "S", .op = .exact, .value = "" }));
    // 1.5.3: o valor inteiro, como nas outras 3 (era cortado em 40 bytes com "..."), tambem com "##" (era o fim do rotulo)
    const a39 = "abcdefghijklmnopqrstuvwxyzabcdefghijklm";
    try t.expectEqual(39, a39.len);
    try t.expectEqualStrings("S = '" ++ a39 ++ "Çb'  x", filterLabel(&buf, .{ .column = "S", .op = .exact, .value = a39 ++ "Çb" }));
    try t.expectEqualStrings("S = 'A##B###C'  x", filterLabel(&buf, .{ .column = "S", .op = .exact, .value = "A##B###C" }));
    const e30 = "éééééééééééééééééééééééééééééé"; // 30 x 2 bytes
    try t.expectEqualStrings("S = '" ++ e30 ++ "'  x", filterLabel(&buf, .{ .column = "S", .op = .exact, .value = e30 }));
    // maior que o buffer: cabe nele (200 - 1 - 12 = 187 bytes), cortado entre dois "é", nunca no meio de um
    const e120 = e30 ++ e30 ++ e30 ++ e30;
    try t.expectEqualStrings("S = '" ++ e120[0..186] ++ "'  x", filterLabel(&buf, .{ .column = "S", .op = .exact, .value = e120 }));
}

const t = std.testing;

test "F5: the kept filters own their column names and come back on the columns of the reopened table" {
    const gpa = t.allocator;
    const old_cols = [_][]u8{ try gpa.dupe(u8, "NAME"), try gpa.dupe(u8, "GONE") };
    var kept: std.ArrayList(query.Criterion) = .empty;
    addFilter(gpa, &kept, old_cols[0], try gpa.dupe(u8, "x"));
    addFilter(gpa, &kept, old_cols[1], null);
    ownColumns(gpa, &kept);
    for (old_cols) |c| { // o schema do arquivo fechado some (cubic 1.5.1: os filtros apontavam para ele)
        @memset(c, 'z');
        gpa.free(c);
    }
    const cols = [_][]const u8{ "ID", "NAME" };
    var list: std.ArrayList(query.Criterion) = .empty;
    defer list.deinit(gpa);
    takeKept(gpa, &kept, &cols, &list);
    try t.expectEqual(1, list.items.len); // o filtro da coluna que sumiu sai
    try t.expectEqual(cols[1].ptr, list.items[0].column.ptr);
    try t.expectEqualStrings("x", list.items[0].value);
    gpa.free(list.items[0].value);
    freeKept(gpa, &kept); // takeKept ja soltou: nada de novo
}

fn field(buf: []u8, cell: ?[]const u8) ![]const u8 {
    var w: Writer = .fixed(buf);
    try writeTsvField(&w, cell);
    return w.buffered();
}

test "TSV field: TAB, line break and quote are escaped" {
    var buf: [64]u8 = undefined;
    try t.expectEqualStrings("plain, with comma", try field(&buf, "plain, with comma"));
    try t.expectEqualStrings("\"a\tb\"", try field(&buf, "a\tb"));
    try t.expectEqualStrings("\"line1\nline2\"", try field(&buf, "line1\nline2"));
    try t.expectEqualStrings("\"cr\r\nlf\"", try field(&buf, "cr\r\nlf"));
    try t.expectEqualStrings("\"say \"\"hi\"\"\"", try field(&buf, "say \"hi\""));
    try t.expectEqualStrings("", try field(&buf, ""));
    try t.expectEqualStrings("", try field(&buf, null));
}

test "row copy: TAB separated, optional header, NULL as empty cell" {
    const row = [_]?[]const u8{ "5.0", null, "VAL\tRATE", "Ação" };
    const cols = [_][:0]const u8{ "DEPT_ID", "OPS", "odd\nname", "ITEM_NAME" };
    var buf: [128]u8 = undefined;
    var w: Writer = .fixed(&buf);
    try writeRow(&w, &cols, &row, false);
    try t.expectEqualStrings("5.0\t\t\"VAL\tRATE\"\tAção", w.buffered());
    // uma linha sem valores especiais tem exatamente colunas-1 TABs
    try t.expectEqual(cols.len - 1, std.mem.count(u8, "5.0\t\t\tAção", "\t"));

    w = .fixed(&buf);
    try writeRow(&w, &cols, &row, true);
    try t.expectEqualStrings("DEPT_ID\tOPS\t\"odd\nname\"\tITEM_NAME\r\n5.0\t\t\"VAL\tRATE\"\tAção", w.buffered());
}

test "filter over the loaded rows looks at every column" {
    var r0 = [_]?[]const u8{ "1", "MOTOR RELE 86E", null };
    var r1 = [_]?[]const u8{ "2", "AGUA_PURA BOMBA 1", "U05" };
    var r2 = [_]?[]const u8{ "3", null, "rele aux" };
    const rows = [_][]?[]const u8{ &r0, &r1, &r2 };
    const hit = try filterRows(t.allocator, &rows, "RELE");
    defer t.allocator.free(hit);
    try t.expectEqualSlices(usize, &.{ 0, 2 }, hit);
    const none = try filterRows(t.allocator, &rows, "nothing here");
    defer t.allocator.free(none);
    try t.expectEqual(0, none.len);
    var scratch: std.ArrayList(u8) = .empty;
    defer scratch.deinit(t.allocator);
    try t.expect(try rowMatches(t.allocator, &scratch, &r1, "u05"));
    try t.expect(!try rowMatches(t.allocator, &scratch, &r0, "null"));
}

fn hits(rows: []const []?[]const u8, search: []const u8) ![]usize {
    return filterRows(t.allocator, rows, search);
}

test "search: every word in one cell, any order, no case or accents" {
    var r0 = [_]?[]const u8{ "1", "EXCITAÇÃO TENSÃO DE CAMPO", null };
    var r1 = [_]?[]const u8{ "2", "TENSÃO", "Campo U05" };
    var r2 = [_]?[]const u8{ "3", "Excitação", "TENSAO" };
    const rows = [_][]?[]const u8{ &r0, &r1, &r2 };
    const cases = [_]struct { []const u8, []const usize }{
        .{ "tensao de campo", &.{0} },
        .{ "campo tensao", &.{0} }, // r1 tem as duas palavras, mas em celulas diferentes: nao casa
        .{ "EXCITACAO", &.{ 0, 2 } },
        .{ "excitação tensão de campo", &.{0} }, // a frase exata continua casando
        .{ "tensao campo u06", &.{} }, // uma palavra que falta exclui a linha
        .{ "u05 CAMPO", &.{1} },
        .{ "  ", &.{ 0, 1, 2 } },
        .{ "", &.{ 0, 1, 2 } },
    };
    for (cases) |c| {
        const got = try hits(&rows, c[0]);
        defer t.allocator.free(got);
        try t.expectEqualSlices(usize, c[1], got);
    }
}

test "fold: Latin-1 letters lose case and accents, other bytes are kept" {
    var buf: [128]u8 = undefined;
    try t.expectEqualStrings("aaaaaa c eeee iiii n ooooo uuuu yy", fold(&buf, "ÀÁÂÃÄÅ Ç ÈÉÊË ÌÍÎÏ Ñ ÒÓÔÕÖ ÙÚÛÜ Ýÿ"));
    try t.expectEqualStrings("aaaaaa c eeee iiii n ooooo uuuu yy", fold(&buf, "àáâãäå ç èéêë ìíîï ñ òóôõö ùúûü ýÿ"));
    try t.expectEqualStrings("æðøþ ×ß €", fold(&buf, "ÆÐØÞ ×ß €"));
    // UTF-8 invalido ou cortado: copiado como esta, sem quebrar
    try t.expectEqualStrings("a\xC3", fold(&buf, "A\xC3"));
    try t.expectEqualStrings("\xC3a\xFF\x80", fold(&buf, "\xC3A\xFF\x80"));
    var r = [_]?[]const u8{ "TENS\xC3", "\xC3\xC3\xC3", "\xE2\x82" };
    const rows = [_][]?[]const u8{&r};
    for ([_][]const u8{ "s\xC3 TENS", "\xC3\xC3", "\xE2", "\xC3" }) |q| {
        const got = try hits(&rows, q);
        defer t.allocator.free(got);
        try t.expectEqualSlices(usize, &.{0}, got);
    }
}
