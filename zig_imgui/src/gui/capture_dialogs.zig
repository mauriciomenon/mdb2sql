// --capture (auxiliar de teste): a geometria de cada dialogo nos 3 idiomas (passo x_dialogs, pedido do dono 01/12: o
// Go tinha o Cancelar da pergunta de exportar metade fora da caixa e a comparacao de pixels nao pegou). Cada dialogo
// chama geoBegin depois do BeginPopupModal, geoButton depois de cada botao e geoEnd antes do EndPopup; no quadro em
// que geo_on esta ligado eles conferem (screen.dialogProblems) que nada sai da caixa e que os botoes de uma linha tem
// o mesmo tamanho. step() abre um dialogo por vez, espera assentar, confere e fecha com Esc.

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const i18n = dbm.i18n;
const App = @import("app.zig").App;
const Capture = @import("capture_steps.zig").Capture;
const widgets = @import("widgets.zig");
const page = std.heap.page_allocator;

pub var geo_on = false; // o desenho deste quadro confere
pub var geo_problems: std.ArrayList(u8) = .empty; // do page_allocator; capture_frames.check passa para as notas
pub var geo_lost = false; // alguma nota nao coube na memoria
pub var geo_seen: ?[]const u8 = null; // o dialogo conferido no quadro (capture_frames.after grava a foto dele)
var geo_vtx: c_int = 0;
var geo_buttons: [8]dbm.screen.Named = undefined;
var geo_n: usize = 0;

pub fn geoBegin() void {
    if (!geo_on) return;
    geo_n = 0;
    geo_vtx = ig.igGetWindowDrawList().*.VtxBuffer.Size;
}

pub fn geoButton(name: []const u8) void {
    if (!geo_on or geo_n == geo_buttons.len) return;
    const a = ig.igGetItemRectMin();
    const b = ig.igGetItemRectMax();
    geo_buttons[geo_n] = .{ .name = name, .r = .{ .x0 = a.x, .y0 = a.y, .x1 = b.x, .y1 = b.y } };
    geo_n += 1;
}

// A caixa da janela, o que ela desenhou (os vertices da lista de desenho desde geoBegin) e os botoes
pub fn geoEnd(dialog: []const u8) void {
    if (!geo_on) return;
    const pos = ig.igGetWindowPos();
    const size = ig.igGetWindowSize();
    const box: dbm.screen.Rect = .{ .x0 = pos.x, .y0 = pos.y, .x1 = pos.x + size.x, .y1 = pos.y + size.y };
    const v = ig.igGetWindowDrawList().*.VtxBuffer;
    var drawn: ?dbm.screen.Rect = null;
    if (v.Size > geo_vtx) for (v.Data[@intCast(geo_vtx)..@intCast(v.Size)]) |vert| {
        const d = drawn orelse dbm.screen.Rect{ .x0 = vert.pos.x, .y0 = vert.pos.y, .x1 = vert.pos.x, .y1 = vert.pos.y };
        drawn = .{ .x0 = @min(d.x0, vert.pos.x), .y0 = @min(d.y0, vert.pos.y), .x1 = @max(d.x1, vert.pos.x), .y1 = @max(d.y1, vert.pos.y) };
    };
    var nb: [64]u8 = undefined;
    const name = std.fmt.bufPrint(&nb, "{s} ({t})", .{ dialog, i18n.lang }) catch dialog;
    const vp = ig.igGetMainViewport();
    const window: dbm.screen.Rect = .{ .x0 = vp.*.Pos.x, .y0 = vp.*.Pos.y, .x1 = vp.*.Pos.x + vp.*.Size.x, .y1 = vp.*.Pos.y + vp.*.Size.y };
    // decisao 15: a 20 px das bordas, 8 px entre os botoes; dono 16/12 (pedido 108): o corpo abaixo da faixa de titulo,
    // `dialog_gap` depois da linha (title_h: o que fica acima da margem), em toda caixa (dono 16/12 16h30: as de sair tambem)
    const edge = widgets.px(widgets.dialog_edge);
    const m: dbm.screen.Margins = .{ .title_h = widgets.dialog_top - edge, .edge = edge, .gap = widgets.px(8) };
    // sem memoria para as notas: a captura falha (capture_frames.check), nunca sai certa sem elas (PR 35)
    dbm.screen.dialogProblems(page, &geo_problems, name, window, box, drawn, geo_buttons[0..geo_n], m) catch {
        geo_lost = true;
    };
    // spec_x_prefs (dono 16/12): o x da amostra aprovada no lugar dela, com o clique de 24 px
    const xs: dbm.screen.XSizes = .{ .right = widgets.px(widgets.dialog_x_right), .middle = widgets.px(widgets.dialog_x_middle), .hit = widgets.px(widgets.dialog_x_hit), .border = ig.igGetStyle().*.WindowBorderSize };
    if (widgets.dialog_x) |x| dbm.screen.xProblems(page, &geo_problems, name, box, x[0], x[1], xs) catch {
        geo_lost = true;
    };
    // Configuracoes > Preferencias: a aba Pesquisa Avancada do mesmo tamanho da Geral (decisao 14); spec_x_prefs: as duas
    // dentro da area da janela de 1280 x 800 das outras 3 (page), com a margem de 20 px, sem rolar
    if (std.mem.eql(u8, dialog, "prefs_general")) prefs_size[0] = size;
    if (std.mem.eql(u8, dialog, "prefs_terms")) prefs_size[1] = size;
    if (std.mem.startsWith(u8, dialog, "prefs_")) dbm.screen.fitsPage(page, &geo_problems, name, .{ .x = size.x, .y = size.y }, .{ .x = widgets.px(page_w), .y = widgets.px(page_h) }, edge) catch {
        geo_lost = true;
    };
    // dono 16/12 16h30: a pergunta do Access nao salvo numa linha da caixa de 580 px, com o nome longo da captura
    if (std.mem.eql(u8, dialog, "exit_unsaved")) {
        var qb: [600]u8 = undefined;
        const q = i18n.fmt(&qb, "exit_text", .{std.fs.path.stem(dbm.capture.exit_source)});
        dbm.screen.oneLine(page, &geo_problems, name, widgets.textWidth(q), widgets.px(@import("dialogs.zig").exit_text_w)) catch {
            geo_lost = true;
        };
    }
    geo_seen = dialog;
}

// A area da janela de 1280 x 800 no Windows, onde as outras 3 medem (spec_x_prefs: Preferencias cabem nela)
const page_w: f32 = 1264;
const page_h: f32 = 761;

var prefs_size: [2]ig.ImVec2 = @splat(.{ .x = 0, .y = 0 }); // Configuracoes > Preferencias: Geral e Pesquisa Avancada

const State = enum { lang, about, how, prefs_general, prefs_terms, prefs_search, columns, export_scope, terms_copy, terms_export, replace, wide, exit_unsaved, exit_export, display, progress, save_progress, cancel_open };
const langs = [_]i18n.Lang{ .en, .pt_br, .es };
const states = std.enums.values(State);

// Um quadro do passo x_dialogs, antes do update: 0 abre, 2 completa (Preferencias e Colunas depois da aba trocar), 6
// confere (o desenho deste quadro), 7 fecha com Esc, a partir de 10 passa ao proximo (com trabalho rodando, espera)
pub fn step(c: *Capture, app: *App) void {
    if (c.dlg >= langs.len * states.len) {
        c.dlg_done = true;
        return;
    }
    const st = states[c.dlg % states.len];
    const f = c.dlg_frame;
    var nb: [96]u8 = undefined;
    if (geo_on) { // o quadro conferido acabou
        geo_on = false;
        if (geo_seen == null) c.note(app.gpa, std.fmt.bufPrint(&nb, "{t} ({t}) did not open", .{ st, i18n.lang }) catch "a dialog did not open");
    }
    if (st == .lang) {
        if (f == 0) app.want_lang = langs[c.dlg / states.len];
        if (f >= 3) return next(c);
        c.dlg_frame += 1;
        return;
    }
    // as perguntas das marcadas da Pesquisa Avancada: um resultado com uma linha marcada antes delas
    if ((st == .terms_copy or st == .terms_export) and f == 0) {
        if (!Capture.ready(app)) return;
        if (app.terms_res == null) return if (c.terms_file.len == 0) next(c) else searchList(c, app);
        if (app.terms_grid == null) {
            c.note(app.gpa, std.fmt.bufPrint(&nb, "{t} ({t}): no row found to mark", .{ st, i18n.lang }) catch "no row found to mark");
            return next(c);
        }
        if (app.term_marks.total() == 0) {
            app.want_term_mark = 0;
            return;
        }
    }
    // progresso: so com a pesquisa (ou o Salvar) rodando ha meio segundo (a janela abre aos 0,15 s)
    if ((st == .progress or st == .save_progress) and f == 3 and !(app.slot.busyWith(if (st == .progress) .terms else .export_) and ig.igGetTime() - app.busy_since > 0.5)) {
        if (app.slot.busy()) return;
        c.note(app.gpa, std.fmt.bufPrint(&nb, "progress ({t}): the search ended before the check", .{i18n.lang}) catch "progress");
        return next(c);
    }
    // a pergunta do Esc na abertura (decisao 5; so com Access: a conversao demora): abre de novo o arquivo e, com a
    // abertura rodando ha 0,3 s, aperta Esc; depois os quadros dos outros dialogos (6 confere, 7 Esc = Nao)
    if (st == .cancel_open and f == 0) {
        if (c.dlg_open_at == 0) {
            if (app.converted == null) return next(c); // so antes do pedido: abrir de novo descarta o convertido
            c.dlg_open_at = ig.igGetTime();
            app.setPath(widgets.zstr(&app.loaded_path));
            app.want_open = true;
            return;
        }
        if (!app.slot.busyWith(.open)) {
            // ainda nao comecou (a contagem das linhas para antes): espera ate 10 s
            if (ig.igGetTime() - c.dlg_open_at < 10) return;
            c.dlg_open_at = 0;
            c.note(app.gpa, std.fmt.bufPrint(&nb, "cancel_open ({t}): no opening to ask about in 10 s", .{i18n.lang}) catch "cancel_open");
            return next(c);
        }
        if (ig.igGetTime() - app.busy_since < 0.3) return;
        c.dlg_open_at = 0;
        c.press(false, ig.ImGuiKey_Escape);
        c.dlg_frame = 1;
        return;
    }
    // o Esc do quadro 7 foi o Nao: a pergunta fechou e a abertura continua (o quadro 10 espera ela terminar)
    if (st == .cancel_open and f == 9 and (app.ask_cancel_open or app.slot.progress.cancel.load(.monotonic)))
        c.note(app.gpa, std.fmt.bufPrint(&nb, "cancel_open ({t}): Esc (No) did not keep the opening", .{i18n.lang}) catch "cancel_open");
    if (st == .cancel_open and f >= 10 and !Capture.ready(app)) return;
    // Configuracoes > Preferencias: a aba Pesquisa Avancada do mesmo tamanho da Geral (decisao 14)
    const ps = prefs_size;
    if (st == .prefs_terms and f == 7 and (@abs(ps[0].x - ps[1].x) > 0.5 or @abs(ps[0].y - ps[1].y) > 0.5)) c.note(app.gpa, std.fmt.bufPrint(&nb, "prefs_terms ({t}): {d:.0}x{d:.0}, the General tab {d:.0}x{d:.0}", .{ i18n.lang, ps[1].x, ps[1].y, ps[0].x, ps[0].y }) catch "prefs size");
    // a aba pedida no quadro 0 ja e a da tela: so entao o dialogo dela abre (em 03/12 a troca levou um quadro a mais que
    // em 01/12, com o mesmo codigo: Preferencias abria na aba Geral e Colunas nao abria)
    if (f == 2) switch (st) {
        .prefs_terms, .prefs_search => if (app.tab != .terms) return,
        .prefs_general, .columns => if (app.tab != .data) return,
        else => {},
    };
    switch (f) {
        0 => open(c, app, st),
        2 => switch (st) {
            .prefs_general, .prefs_terms => app.want_prefs = .settings,
            .prefs_search => app.want_prefs = .terms,
            .columns => app.data_sel.open_columns = true,
            else => {},
        },
        6 => {
            geo_on = true;
            geo_seen = null;
            // a medida e do conteudo (decisao 15): o anel de foco do botao padrao (4 px em volta dele) fica fora. Em
            // 01/12 ele nao aparecia no quadro conferido; em 03/12, com o mesmo codigo, aparecia (16 px da borda)
            ig.igSetNavCursorVisible(false);
        },
        7 => c.press(false, ig.ImGuiKey_Escape),
        8 => if (st == .exit_export) app.slot.cancel(), // o Esc foi o Voltar; a exportacao para
        else => if (f >= 10) {
            if (app.slot.busy()) return;
            // pedido 102: o Esc do quadro 7 fecha o "Como a pesquisa compara"
            if (st == .how and app.how_open) c.note(app.gpa, std.fmt.bufPrint(&nb, "how ({t}): Esc did not close it", .{i18n.lang}) catch "how");
            app.about_open = false;
            app.how_open = false;
            app.prefs_open = null;
            app.ask_export = null;
            app.ask_terms = null;
            app.ask_replace = null;
            app.ask_wide = null;
            app.exit_ask = null;
            app.display_warning = null;
            if (st == .export_scope) app.found = c.dlg_total;
            if (st == .columns) app.scope = app.prefs.search_scope;
            return next(c);
        },
    }
    c.dlg_frame += 1;
}

fn next(c: *Capture) void {
    c.dlg += 1;
    c.dlg_frame = 0;
}

// A lista de MDB2SQL_CAPTURE_TERMS pesquisada de novo
fn searchList(c: *Capture, app: *App) void {
    const text = std.Io.Dir.cwd().readFile(app.io, c.terms_file, app.terms_text[0 .. app.terms_text.len - 1]) catch {
        // as perguntas das marcadas esperavam o resultado para sempre: sem a lista elas sao puladas
        if (c.terms_file.len > 0) c.note(app.gpa, "the file of MDB2SQL_CAPTURE_TERMS could not be read");
        c.terms_file = "";
        return;
    };
    app.terms_text[text.len] = 0;
    app.boxChanged();
    app.want_terms = true;
}

fn open(c: *Capture, app: *App, st: State) void {
    switch (st) {
        .lang, .cancel_open => {},
        .about => app.want_about = true,
        .how => app.want_how = true, // o ? da Pesquisa Avancada (pedido 102)
        .prefs_general => app.want_tab = .data,
        // Colunas e da grade de "Tabela atual" (em "Todas as tabelas", o padrao, a aba mostra a lista dos acertos)
        .columns => {
            app.want_tab = .data;
            app.scope = .table;
        },
        .prefs_terms, .prefs_search => app.want_tab = .terms,
        .export_scope => {
            // "So as 1.234.567 linhas encontradas": o botao com o maior numero
            c.dlg_total = app.found;
            app.found = 1_234_567;
            app.ask_export = .table_csv;
        },
        // a pergunta de substituir da exportacao para pasta (o Esc e o Nao: nada e gravado)
        .replace => app.ask_replace = .{ .kind = .all_csv, .count = 287, .scope = null },
        .terms_copy => app.ask_terms = .copy,
        .terms_export => app.ask_terms = .{ .report = .terms_xlsx },
        // os inteiros que nao cabem no SQLite: os valores mais longos em 7 colunas ("e mais 2 colunas"); o Esc e o Cancelar
        .wide => {
            var w: dbm.exporter.Wide = .{};
            for (0..7) |i| if (i % 2 == 0) w.add("medidores", "serial", 1000, "18446744073709551615") else w.add("medidores", "acumulado", 1, "-170141183460469231731687303715884105728");
            app.ask_wide = w;
        },
        .exit_unsaved => app.exit_ask = .unsaved,
        .exit_export => {
            // uma exportacao de verdade (o banco inteiro em Excel, na pasta das capturas) para a pergunta existir
            const p = std.fs.path.join(app.gpa, &.{ c.out_dir, "x_dialogs_export.xlsx" }) catch return;
            defer app.gpa.free(p);
            app.saveTo(p, .xlsx);
            app.exit_ask = .export_running;
        },
        .display => {
            app.display_warning = dbm.display.warning(dbm.capture.display_os_release, true, &dbm.display.x11_libs);
            app.display_shown = false;
            app.display_dismiss = false;
        },
        .progress => searchList(c, app),
        // Arquivo > Salvar em Excel: a janela "Salvar" com "Salvando em ..." (o Esc cancela)
        .save_progress => {
            const p = std.fs.path.join(app.gpa, &.{ c.out_dir, "x_dialogs_save.xlsx" }) catch return;
            defer app.gpa.free(p);
            app.saveTo(p, .xlsx);
        },
    }
}
