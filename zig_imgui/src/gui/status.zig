// Log da sessao e barra de baixo: as linhas do Log (com a hora), o alerta (erro ou aviso ainda nao lido), a mensagem
// de status (Msg), o painel do Log e a barra de status com o trabalho em andamento

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const query = dbm.query;
const i18n = dbm.i18n;
const tr = i18n.tr;
const App = @import("app.zig").App;
const widgets = @import("widgets.zig");
const style = @import("style.zig");
const rawWidth = widgets.rawWidth;
const fitLine = widgets.fitLine;
const textSlice = widgets.textSlice;
const button = widgets.button;
const tooltip = widgets.tooltip;
const itemTooltip = widgets.itemTooltip;
const buttonWidth = widgets.buttonWidth;
const zstr = widgets.zstr;
const setClipboard = widgets.setClipboard;
const errorColor = style.errorColor;
const warnColor = style.warnColor;
const pushTextColor = style.pushTextColor;

pub var session_log: dbm.log.Log = .{};
pub const log_pad_y: f32 = 4; // margem vertical do painel de Log

pub fn logLine(s: []const u8) void {
    logEvent(.info, s);
}

// Com o Log recolhido a barra de status mostra a linha mais importante ainda nao vista no Log: ultimo erro >
// ultimo aviso > o status normal (ultima acao). Abrir o Log zera os contadores; um SQL certo tira os erros do SQL.
const Level = dbm.log.Level;
pub var alert: dbm.log.Alert = .{};

pub fn logEvent(level: Level, s: []const u8) void {
    logEventShort(level, s, s, false);
}

// `full` vai para o log (texto inteiro do motor, sem cortar); `short` e a linha da barra de status; `from_sql`: erro
// da aba SQL (sai da barra quando um SQL roda certo)
pub fn logEventShort(level: Level, full: []const u8, short: []const u8, from_sql: bool) void {
    var hb: [8]u8 = undefined;
    session_log.add(widgets.log_gpa, dbm.log.localTime(&hb), full);
    alert.add(level, short, from_sql);
}

// O que acabou de ir para a area de transferencia: o aviso sai na barra de baixo e no Log no fim do quadro (App.draw)
pub var copied: ?dbm.screen.Copied = null;

pub fn markLogRead() void {
    alert.markRead();
}

// Linha do Log (a do Go): temporarios de uma sessao anterior (programa que caiu) apagados ao iniciar
pub fn logStale(n: usize) void {
    if (n == 0) return;
    var b: [200]u8 = undefined;
    logLine(i18n.fmtCount(&b, "log_stale_removed", n, .{n}));
}

pub const Msg = struct {
    buf: [1024]u8 = undefined,
    len: usize = 0,
    is_err: bool = false,
    loaded: bool = false, // e a mensagem "Aberto: ..." (refeita ao trocar o idioma)
    sql: bool = false, // a linha do botao Executar: os erros dela saem da barra de baixo quando um SQL roda certo

    // Texto do catalogo com argumentos; vai tambem para o log da sessao
    pub fn set(m: *Msg, is_err: bool, comptime key: []const u8, args: anytype) void {
        m.setText(is_err, i18n.fmt(&m.buf, key, args));
    }

    // Texto pronto (mensagem do banco ou de outro texto ja traduzido)
    pub fn setText(m: *Msg, is_err: bool, s: []const u8) void {
        m.replace(is_err, s);
        logEventShort(if (is_err) .err else .info, m.buf[0..m.len], m.buf[0..m.len], m.sql);
    }

    // So troca o texto (sem nova linha no log): a mesma mensagem refeita em outro idioma
    pub fn replace(m: *Msg, is_err: bool, s: []const u8) void {
        m.is_err = is_err;
        m.loaded = false;
        const n = @min(s.len, m.buf.len);
        if (@intFromPtr(s.ptr) != @intFromPtr(&m.buf)) std.mem.copyForwards(u8, m.buf[0..n], s[0..n]);
        m.len = n;
    }

    pub fn text(m: *const Msg) []const u8 {
        return m.buf[0..m.len];
    }

    pub fn draw(m: *const Msg) void {
        if (m.is_err) pushTextColor(errorColor());
        ig.igPushTextWrapPos(0);
        textSlice(m.text());
        ig.igPopTextWrapPos();
        if (m.is_err) ig.igPopStyleColor(1);
    }
};

pub fn setLogOpen(app: *App, open: bool) void {
    if (open) markLogRead();
    if (app.prefs.log_open == open) return;
    app.prefs.log_open = open;
    app.savePrefs();
}

// Painel de Log embaixo: cabecalho (seta para recolher, titulo, Copiar tudo, Limpar) e as mensagens da sessao
// com a hora, em fonte monoespacada um passo menor; texto selecionavel (Ctrl+C). Rola sozinho para a ultima linha.
pub fn drawLogPanel(app: *App, h: f32) void {
    markLogRead(); // aberto: tudo esta a vista
    defer ig.igEndChild();
    ig.igPushStyleVar_Vec2(ig.ImGuiStyleVar_WindowPadding, .{ .x = 8, .y = log_pad_y }); // painel enxuto
    widgets.pushPanelBorder();
    const visible = ig.igBeginChild_Str("##logpanel", .{ .x = 0, .y = h }, ig.ImGuiChildFlags_Borders, ig.ImGuiWindowFlags_NoScrollbar);
    ig.igPopStyleColor(1);
    ig.igPopStyleVar(1);
    if (!visible) return;
    // a seta de recolher como a da barra de baixo: apagada, sem caixa (relatorio 07/12), a do Python (dono 10/12)
    const fh = ig.igGetFrameHeight();
    const close = ig.igInvisibleButton("##logclose", .{ .x = fh, .y = fh }, ig.ImGuiButtonFlags_EnableNav);
    const close_col = ig.igGetColorU32_Col(if (ig.igIsItemHovered(0)) ig.ImGuiCol_Text else ig.ImGuiCol_TextDisabled, 1);
    widgets.chevron(ig.igGetWindowDrawList(), ig.igGetItemRectMin(), ig.igGetItemRectMax(), false, close_col);
    if (close) app.setLogOpen(false);
    itemTooltip(tr("log_hide"));
    ig.igSameLine(0, -1);
    ig.igAlignTextToFramePadding();
    textSlice(tr("log_title"));
    const copy_l = tr("copy_all");
    const clear_l = tr("terms_clear"); // o da Pesquisa Avancada, com a medida do Copiar tudo (1.5.11, as 5)
    const w = @max(buttonWidth(copy_l), buttonWidth(clear_l));
    const right = 2 * w + ig.igGetStyle().*.ItemSpacing.x;
    ig.igSameLine(0, -1);
    ig.igSetCursorPosX(ig.igGetCursorPosX() + @max(0, ig.igGetContentRegionAvail().x - right));
    if (widgets.sizedButton(copy_l, w, false)) copyLog();
    ig.igSameLine(0, -1);
    if (widgets.sizedButton(clear_l, w, false)) session_log.clear();
    // somente leitura: o ImGui seleciona e copia (Ctrl+C) sem mudar o texto
    const empty = struct {
        var z: [1:0]u8 = .{0};
    };
    const buf: [*]u8 = if (session_log.text.items.len > 0) session_log.text.items.ptr else &empty.z;
    const len = if (session_log.text.items.len > 0) session_log.text.items.len else 1;
    if (len != app.log_seen) ig.igSetNextWindowScroll(.{ .x = 0, .y = 1e9 }); // linha nova: vai para o fim
    app.log_seen = len;
    // a mesma fonte e o mesmo tamanho de toda a tela (item 18 e)
    _ = ig.igInputTextMultiline("##logtext", @ptrCast(buf), len, .{ .x = -1, .y = -1 }, ig.ImGuiInputTextFlags_ReadOnly, null, null);
}

pub fn copyLog() void {
    setClipboard(session_log.slice());
    copied = .log;
}

// Dono 10/12: o texto da barra de status apagado, como o do Go (erro e aviso continuam com as cores deles)
fn pushMuted() void {
    ig.igPushStyleColor_U32(ig.ImGuiCol_Text, ig.igGetColorU32_Col(ig.ImGuiCol_TextDisabled, 1));
}

// Barra de baixo (dentro da caixa que app.zig desenha): a esquerda a seta que abre/recolhe o Log e a mensagem (ou a
// abertura em andamento), depois a barra de espera (e o Cancelar da abertura); a direita, fixos, os erros/avisos nao
// lidos do Log, as colunas ocultas da grade atual e o modo de leitura do arquivo aberto. Com o Log recolhido a mensagem
// e o erro ou aviso ainda nao visto (destacado), senao o status; clicar nela abre o Log. Mensagem longa termina em "…"
// (inteira no tooltip e no Log).
pub fn drawStatus(app: *App) void {
    const open = app.prefs.log_open;
    // dono 10/12: a seta do Log e a do Python ("^" de traco fino), apagada e sem caixa; clara sob o mouse
    const fh = ig.igGetFrameHeight();
    if (ig.igInvisibleButton("##logtoggle", .{ .x = fh, .y = fh }, ig.ImGuiButtonFlags_EnableNav)) app.setLogOpen(!open);
    const toggle_col = ig.igGetColorU32_Col(if (ig.igIsItemHovered(0)) ig.ImGuiCol_Text else ig.ImGuiCol_TextDisabled, 1);
    widgets.chevron(ig.igGetWindowDrawList(), ig.igGetItemRectMin(), ig.igGetItemRectMax(), !open, toggle_col);
    itemTooltip(if (open) tr("log_hide") else tr("log_show"));
    ig.igSameLine(0, -1);

    // a direita, medida antes: a mensagem para onde ela comeca
    const gap = 2 * ig.igGetStyle().*.ItemSpacing.x;
    const unread = if (open) 0 else alert.unread();
    var ub: [24]u8 = undefined;
    var hb: [64]u8 = undefined;
    var sb: [160]u8 = undefined;
    const right = [_][]const u8{
        if (unread > 0) std.fmt.bufPrint(&ub, "{d}", .{unread}) catch "" else "",
        app.hiddenNow(&hb),
        app.sourceText(&sb),
    };
    var right_w: f32 = 0;
    for (right) |s| if (s.len > 0) {
        right_w += gap + rawWidth(s);
    };
    const right_x = ig.igGetCursorPosX() + ig.igGetContentRegionAvail().x - right_w; // x local do bloco
    defer drawStatusRight(&right, right_x, gap, unread);

    // 1.5.3, como as outras 3: abrir mostra na hora "Abrindo: {arquivo}" (ou "Convertendo"), a barra e o Cancelar; os
    // outros trabalhos sem janela de progresso, passado 1 s, so a barra, ao lado da mensagem de sempre (sem os segundos
    // e sem Cancelar; a tabela que carrega fica na linha embaixo da grade: loadingTable). Era "<acao> <s> s" e Cancelar
    // em todo trabalho, e abrir aos 0,15 s.
    const r = &app.slot.req;
    const opening = app.slot.busyWith(.open);
    const waiting = opening or (app.slot.busy() and dbm.screen.progressWindow(r.kind, app.saving) == .none and
        ig.igGetTime() - app.busy_since > dbm.screen.busyShowsAfter(r.kind));
    const cancel_w: f32 = if (opening) buttonWidth(tr("cancel")) + gap else 0;
    const wait_w: f32 = if (waiting) widgets.px(wait_bar_w) + gap + cancel_w else 0;
    ig.igAlignTextToFramePadding();
    // erro em vermelho, aviso em ambar; o resto (e a abertura) apagado
    var wb: [600]u8 = undefined;
    var shown: []const u8 = app.status.text();
    var color: ?[3]f32 = if (app.status.is_err) errorColor() else null;
    if (opening) {
        const name = std.fs.path.basename(zstr(&r.path));
        shown = if (query.sourceKind(zstr(&r.path)) catch .duckdb == .access) i18n.fmt(&wb, "busy_converting", .{name}) else i18n.fmt(&wb, "busy_opening", .{name});
        color = null;
    } else if (unread > 0 and alert.len > 0) {
        shown = alert.text();
        color = if (alert.level == .err) errorColor() else warnColor();
    }
    const empty = shown.len == 0;
    if (empty) shown = tr("no_db");
    var fb: [1100]u8 = undefined;
    const line = fitLine(&fb, shown, right_x - ig.igGetCursorPosX() - gap - wait_w);
    if (color) |c| pushTextColor(c) else pushMuted();
    textSlice(line);
    ig.igPopStyleColor(1);
    if (line.len != shown.len and ig.igIsItemHovered(0)) tooltip(shown);
    const line_clicked = ig.igIsItemClicked(0);
    // clique direito na linha de status: Copiar (o texto inteiro, como aparece) e Log
    widgets.pushMenuBox(); // caixa e itens de 29 px, como os menus da barra (e os do Rust)
    widgets.pushPanelBorder();
    const status_menu = ig.igBeginPopupContextItem("##status_menu", ig.ImGuiPopupFlags_MouseButtonRight);
    widgets.popMenuBox();
    if (status_menu) {
        defer ig.igEndPopup();
        ig.igPushStyleColor_U32(ig.ImGuiCol_NavCursor, 0); // sem o anel do foco, como a barra de menus (item 5)
        defer ig.igPopStyleColor(1);
        widgets.pushMenuItems(false, widgets.copy_menu);
        defer ig.igPopStyleVar(2);
        if (widgets.menuItem(tr("copy"), null, false, !empty)) {
            setClipboard(shown);
            copied = .status;
        }
        if (widgets.menuItem(tr("log_show"), null, false, !open)) app.setLogOpen(true);
    }
    ig.igPopStyleColor(1);
    if (!open and line_clicked) app.setLogOpen(true);
    if (waiting) drawWait(app, right_x - wait_w, gap, opening);
}

// a barra de espera da barra de baixo (dono 17/12: a linha fina das outras 3, nao a barra larga com "3 / 10 tabelas"): a
// trilha de 120 x 6 px com borda, o indicador de 6 px na cor do traco fino; sem total, um pedaco de 1/4 que corre em 1,5 s
const wait_bar_w: f32 = 120;
const wait_track_h: f32 = 6;
const wait_mark_h: f32 = 6;
const wait_run_part: f32 = 0.25;
const wait_run_period: f64 = 1.5;
// a trilha do <progress> nativo do WebView2 de Go e Rust, medida nas fotos dos exes (17/12, build 20): o miolo e a borda
const wait_track_light: u24 = 0xEFEFEF;
const wait_track_dark: u24 = 0x3B3B3B;
const wait_edge_light: u24 = 0xD0D0D0;
const wait_edge_dark: u24 = 0x5F5F5F;

// A barra de espera a partir de `x` (o fim fica a `gap` do bloco da direita) e, abrindo um arquivo, o Cancelar discreto
// (decisao 5: com cara de texto, na fonte da barra, sem fundo nem borda; o clique cancela na hora, o Esc da abertura
// pergunta antes: drawCancelOpen). Com o total (tabelas convertidas, contadas ou pesquisadas) a fracao; sem ele a barra
// que corre, como as outras 3.
fn drawWait(app: *App, x: f32, gap: f32, opening: bool) void {
    const done = app.slot.progress.done.load(.monotonic);
    const total = app.slot.progress.total.load(.monotonic);
    ig.igSameLine(0, 0);
    ig.igSetCursorPosX(x);
    const w = widgets.px(wait_bar_w);
    const at = ig.igGetCursorScreenPos();
    ig.igDummy(.{ .x = w, .y = ig.igGetFrameHeight() });
    const mid = at.y + ig.igGetFrameHeight() / 2;
    const dl = ig.igGetWindowDrawList();
    const track = widgets.px(wait_track_h) / 2;
    const track_hex: u24 = if (style.light_theme) wait_track_light else wait_track_dark;
    const edge_hex: u24 = if (style.light_theme) wait_edge_light else wait_edge_dark;
    ig.ImDrawList_AddRectFilled(dl, .{ .x = at.x, .y = mid - track }, .{ .x = at.x + w, .y = mid + track }, ig.igGetColorU32_Vec4(style.rgb(track_hex)), track, 0);
    ig.ImDrawList_AddRect(dl, .{ .x = at.x, .y = mid - track }, .{ .x = at.x + w, .y = mid + track }, ig.igGetColorU32_Vec4(style.rgb(edge_hex)), track, 1, 0);
    // com o total a fracao feita; sem ele um pedaco que corre da esquerda para a direita
    const from: f32, const to: f32 = if (total > 0) .{ 0, @floatCast(@as(f64, @floatFromInt(@min(done, total))) / @as(f64, @floatFromInt(total))) } else blk: {
        const t: f32 = @floatCast(@mod(ig.igGetTime(), wait_run_period) / wait_run_period);
        break :blk .{ @max(0, t * (1 + wait_run_part) - wait_run_part), @min(1, t * (1 + wait_run_part)) };
    };
    const mark = widgets.px(wait_mark_h) / 2;
    if (to > from) ig.ImDrawList_AddRectFilled(dl, .{ .x = at.x + from * w, .y = mid - mark }, .{ .x = at.x + to * w, .y = mid + mark }, ig.igGetColorU32_Vec4(style.mark), mark, 0);
    if (!opening) return;
    ig.igSameLine(0, gap);
    ig.igPushStyleColor_U32(ig.ImGuiCol_Button, 0);
    ig.igPushStyleColor_U32(ig.ImGuiCol_Border, 0);
    defer ig.igPopStyleColor(2);
    if (button(tr("cancel"))) app.slot.cancel();
}

// 1.5.3, como as outras 3: a tabela que carrega ha mais de 1 s, para "Carregando {tabela}" na linha embaixo da grade:
// a escolhida ou a pagina da aba Dados (`terms` false) ou a tabela da Pesquisa Avancada (`terms` true)
pub fn loadingTable(app: *const App, terms: bool) ?[]const u8 {
    const r = &app.slot.req;
    if (!app.slot.busy() or ig.igGetTime() - app.busy_since <= dbm.screen.busyShowsAfter(r.kind)) return null;
    const table = switch (r.kind) {
        .select, .reload => if (terms) return null else r.table,
        .terms_page => blk: {
            const res = r.terms_res orelse return null;
            if (!terms or r.terms_hit >= res.tables.len) return null;
            break :blk res.tables[r.terms_hit].table;
        },
        else => return null,
    };
    return if (table < app.db.table_names.len) app.db.table_names[table] else null;
}

// Direita da barra de baixo: nao lidos (com a frase no tooltip), colunas ocultas e o modo de leitura. Durante um
// trabalho o bloco so aparece se couber depois do progresso (nunca por cima dele).
fn drawStatusRight(right: []const []const u8, right_x: f32, gap: f32, unread: u32) void {
    const win_x = ig.igGetWindowPos().x - ig.igGetScrollX();
    if (ig.igGetItemRectMax().x - win_x + gap > right_x + 1) return;
    var x = right_x;
    for (right, 0..) |s, i| {
        if (s.len == 0) continue;
        x += gap;
        ig.igSameLine(0, 0);
        ig.igSetCursorPosX(x);
        pushMuted();
        textSlice(s);
        ig.igPopStyleColor(1);
        if (ig.igIsItemHovered(0)) {
            var tb: [96]u8 = undefined;
            if (i == 0) tooltip(i18n.fmtCount(&tb, "log_unread", unread, .{unread}));
            if (i == 2) tooltip(tr("source_tip"));
        }
        x += rawWidth(s);
    }
}
