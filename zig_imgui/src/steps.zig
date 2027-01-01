// As etapas da Pesquisa Avancada ("No resultado"), sem tela nem banco: o que Pesquisar, o alvo, Voltar e um clique na
// faixa de uma etapa fazem com elas, com a caixa dos termos e com o modo
// !T: The steps of the Advanced Search. `New search | In results` is the target of the next search: in the results it is
// one more step over the ones already searched. Back, editing and removing a step change the steps at once and search
// again; canceling that search does not bring the old ones back (the 5 versions).

const std = @import("std");
const terms = @import("terms.zig");
const Allocator = std.mem.Allocator;
const Step = terms.Step;

// O que a tela faz depois do clique: pesquisar as etapas de novo ou limpar (era a unica etapa)
pub const Next = enum { none, search, clear };

pub const Steps = struct {
    // as pesquisadas; durante uma pesquisa nova (`searching`) a ultima e a que esta sendo pesquisada, so das que valem se
    // ela terminar: cancelada, ficam as de antes
    items: std.ArrayList(Step) = .empty,
    searching: ?enum { new, more } = null,
    in_results: bool = false, // o alvo: No resultado
    only: ?usize = null, // a tabela da primeira etapa (Tabela atual), a de todas as outras; null: todas

    pub fn deinit(s: *Steps, gpa: Allocator) void {
        s.clear(gpa);
        s.items.deinit(gpa);
    }

    pub fn clear(s: *Steps, gpa: Allocator) void {
        for (s.items.items) |*step| step.deinit(gpa);
        s.items.clearRetainingCapacity();
        s.searching = null;
        s.in_results = false;
        s.only = null;
    }

    // As que ja valem
    pub fn done(s: *const Steps) []const Step {
        return s.items.items[0 .. s.items.items.len - @intFromBool(s.searching != null)];
    }

    // As que a pesquisa pedida procura: a nova sozinha, ou todas
    pub fn wanted(s: *const Steps) []const Step {
        return s.items.items[if (s.searching == .new) s.items.items.len - 1 else 0..];
    }

    // As faixas dentro da caixa: com uma etapa so, apenas quando a proxima pesquisa e no resultado dela
    pub fn shown(s: *const Steps) []const Step {
        const all = s.done();
        return if (s.in_results or all.len > 1) all else &.{};
    }

    pub fn canBack(s: *const Steps) bool {
        const n = s.done().len;
        return n > 1 or (n == 1 and s.in_results);
    }

    // Pesquisar: a caixa vira uma etapa, sozinha ou depois das que ja valem
    pub fn begin(s: *Steps, gpa: Allocator, text: []const u8, match: terms.Match, ignore: terms.Ignore) Allocator.Error!void {
        const step = try Step.init(gpa, text, match, ignore);
        errdefer step.deinit(gpa);
        try s.items.append(gpa, step);
        s.searching = if (s.in_results and s.items.items.len > 1) .more else .new;
    }

    // A pesquisa terminou (`ok`) ou nao (cancelada, erro); devolve se a caixa fica vazia: a lista dela virou uma faixa.
    // Numa pesquisa de novo das mesmas etapas (Voltar, editar, tirar) elas ja mudaram no clique
    pub fn settle(s: *Steps, gpa: Allocator, ok: bool, only: ?usize) bool {
        const kind = s.searching orelse return false;
        s.searching = null;
        const last = s.items.items.len - 1;
        if (!ok) {
            s.items.items[last].deinit(gpa);
            s.items.shrinkRetainingCapacity(last);
            return false;
        }
        if (kind == .more) return true;
        for (s.items.items[0..last]) |*step| step.deinit(gpa);
        s.items.items[0] = s.items.items[last];
        s.items.shrinkRetainingCapacity(1);
        s.only = only;
        return false;
    }

    // Nova pesquisa | No resultado. Com uma etapa so, a lista dela sai da caixa quando vira faixa e volta a caixa vazia
    pub fn pickTarget(s: *Steps, in_results: bool, box: []u8) void {
        const all = s.done();
        s.in_results = in_results and all.len > 0;
        if (all.len != 1) return;
        const text = std.mem.sliceTo(box, 0);
        if (s.in_results) {
            if (std.mem.eql(u8, text, all[0].text)) box[0] = 0;
        } else if (text.len == 0) fill(box, all[0].text);
    }

    // Voltar: com uma etapa, a lista e o modo dela voltam a caixa; com mais, a ultima sai e a caixa fica com a lista e o
    // modo dela (ou com os da primeira, quando so ela sobra)
    pub fn back(s: *Steps, gpa: Allocator, box: []u8, match: *terms.Match) Next {
        if (!s.canBack() or s.searching != null) return .none;
        const last = s.items.items.len - 1;
        if (last == 0) {
            s.in_results = false;
            fill(box, s.items.items[0].text);
            match.* = s.items.items[0].match;
            return .none;
        }
        s.in_results = last > 1;
        const from = &s.items.items[if (last > 1) last else 0];
        fill(box, from.text);
        match.* = from.match;
        s.items.items[last].deinit(gpa);
        s.items.shrinkRetainingCapacity(last);
        return .search;
    }

    // Tira a etapa `i`; as que ficam sao pesquisadas de novo
    pub fn remove(s: *Steps, gpa: Allocator, i: usize) Next {
        if (i >= s.items.items.len or s.searching != null) return .none;
        if (s.items.items.len == 1) return .clear;
        const step = s.items.orderedRemove(i);
        step.deinit(gpa);
        s.in_results = true;
        return .search;
    }

    // A lista e o modo da etapa `i` voltam para a caixa e ela sai das pesquisadas
    pub fn edit(s: *Steps, gpa: Allocator, i: usize, box: []u8, match: *terms.Match) Next {
        if (i >= s.items.items.len or s.searching != null) return .none;
        fill(box, s.items.items[i].text);
        match.* = s.items.items[i].match;
        return s.remove(gpa, i);
    }

    // F5, outro arquivo e Fechar com a caixa vazia: a lista colada so esta na primeira etapa e volta para a caixa (true)
    pub fn giveBack(s: *const Steps, box: []u8) bool {
        if (s.done().len == 0 or box[0] != 0) return false;
        fill(box, s.items.items[0].text);
        return true;
    }
};

fn fill(box: []u8, text: []const u8) void {
    const n = @min(text.len, box.len - 1);
    @memcpy(box[0..n], text[0..n]);
    box[n] = 0;
}

// -------------------------------------------------------------------- tests

const t = std.testing;

fn expectBox(want: []const u8, box: []const u8) !void {
    try t.expectEqualStrings(want, std.mem.sliceTo(box, 0));
}

// Digita `text` e pesquisa ate o fim
fn searched(s: *Steps, box: []u8, text: []const u8, match: terms.Match, only: ?usize) !void {
    fill(box, text);
    try s.begin(t.allocator, text, match, .{});
    if (s.settle(t.allocator, true, only)) box[0] = 0;
}

test "steps: in the results each search is one more step, a new one replaces them all and a canceled one changes nothing" {
    var s: Steps = .{};
    defer s.deinit(t.allocator);
    var box: [32]u8 = @splat(0);
    s.pickTarget(true, &box); // nada pesquisado: o alvo fica Nova pesquisa
    try t.expect(!s.in_results and !s.canBack() and s.shown().len == 0);
    try searched(&s, &box, "a\nb", .contains, 3);
    try t.expect(s.done().len == 1 and s.shown().len == 0 and !s.canBack());
    try t.expectEqual(3, s.only.?);

    // No resultado: a lista da caixa vira faixa; de volta a Nova pesquisa com a caixa vazia, ela volta
    s.pickTarget(true, &box);
    try expectBox("", &box);
    try t.expect(s.shown().len == 1 and s.canBack());
    s.pickTarget(false, &box);
    try expectBox("a\nb", &box);
    fill(&box, "c"); // o texto novo fica na caixa
    s.pickTarget(true, &box);
    try expectBox("c", &box);

    // pesquisando: a faixa nova so aparece no fim; cancelada, a caixa e as etapas ficam
    try s.begin(t.allocator, "c", .whole, .{});
    try t.expect(s.done().len == 1 and s.wanted().len == 2);
    try t.expectEqual(Next.none, s.remove(t.allocator, 0)); // um clique durante a pesquisa nao mexe no que ela le
    try t.expect(!s.settle(t.allocator, false, null));
    try t.expectEqual(1, s.done().len);
    // a segunda etapa fica com a tabela da primeira, qualquer que seja o escopo agora
    try searched(&s, &box, "c", .whole, null);
    try expectBox("", &box);
    try t.expect(s.done().len == 2 and s.only.? == 3);

    // Nova pesquisa com etapas: pesquisa so a nova; cancelada, as de antes ficam; certa, sai tudo
    s.pickTarget(false, &box);
    try expectBox("", &box); // com mais de uma etapa a caixa nao muda
    try s.begin(t.allocator, "z", .whole, .{});
    try t.expectEqual(1, s.wanted().len);
    try t.expectEqualStrings("z", s.wanted()[0].text);
    _ = s.settle(t.allocator, false, null);
    try t.expect(s.done().len == 2 and s.only.? == 3);
    try searched(&s, &box, "z", .whole, null);
    try t.expect(s.done().len == 1 and s.only == null);
    try expectBox("z", &box);
}

test "steps: Back, removing and editing give the list and the mode back to the box and search the steps left" {
    var s: Steps = .{};
    defer s.deinit(t.allocator);
    var box: [32]u8 = @splat(0);
    var match: terms.Match = .whole;
    for ([_][]const u8{ "1", "2", "3" }, [_]terms.Match{ .contains, .whole, .contains }) |text, m| {
        try searched(&s, &box, text, m, null);
        s.pickTarget(true, &box);
    }
    // de 3 para 2: a caixa com a lista que saiu, ainda no resultado; de 2 para 1: a da primeira, em Nova pesquisa
    try t.expectEqual(Next.search, s.back(t.allocator, &box, &match));
    try expectBox("3", &box);
    try t.expect(match == .contains and s.in_results and s.done().len == 2);
    try t.expectEqual(Next.search, s.back(t.allocator, &box, &match));
    try expectBox("1", &box);
    try t.expect(match == .contains and !s.in_results and s.done().len == 1);
    try t.expectEqual(Next.none, s.back(t.allocator, &box, &match)); // nada a desfazer em Nova pesquisa
    // com uma etapa, em No resultado: a lista e o modo dela voltam para a caixa, sem pesquisar
    s.pickTarget(true, &box);
    match = .whole;
    try t.expectEqual(Next.none, s.back(t.allocator, &box, &match));
    try expectBox("1", &box);
    try t.expect(!s.in_results and match == .contains);

    // tirar a primeira deixa a segunda, No resultado; editar a poe na caixa com o modo dela
    fill(&box, "2");
    s.in_results = true;
    try searched(&s, &box, "2", .contains, null);
    try t.expectEqual(Next.search, s.remove(t.allocator, 0));
    try t.expect(s.in_results and s.done().len == 1);
    try t.expectEqualStrings("2", s.done()[0].text);
    try t.expectEqual(Next.none, s.remove(t.allocator, 5));
    // a unica: limpar; editada, a lista dela fica na caixa
    try t.expectEqual(Next.clear, s.edit(t.allocator, 0, &box, &match));
    try expectBox("2", &box);
    try t.expect(match == .contains);

    // F5 e outro arquivo: a caixa vazia recebe a lista da primeira; a caixa com texto fica
    box[0] = 0;
    try t.expect(s.giveBack(&box));
    try expectBox("2", &box);
    fill(&box, "novo");
    try t.expect(!s.giveBack(&box));
    try expectBox("novo", &box);
}
