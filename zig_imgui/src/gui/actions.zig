// Acoes de arquivo e de saida (Salvar, Salvar como..., Fechar, Sair, a pasta e as preferencias gravadas) e update: os
// pedidos da tela executados no inicio de cada quadro, um trabalho por vez

const std = @import("std");
const ig = @import("cimgui");
const dbm = @import("db");
const dialog = @import("../dialog.zig");
const settings = dbm.settings;
const access = dbm.access;
const i18n = dbm.i18n;
const tr = i18n.tr;
const App = @import("app.zig").App;
const SaveMode = @import("app.zig").SaveMode;
const style = @import("style.zig");
const widgets = @import("widgets.zig");
const status = @import("status.zig");
const grid = @import("grid.zig");
const applyTheme = style.applyTheme;
const zstr = widgets.zstr;
const copyZ = widgets.copyZ;
const localizeImGui = widgets.localizeImGui;
const localizeSchema = grid.localizeSchema;
const logLine = status.logLine;

// Pasta usada por ultimo (abrir ou salvar), gravada para a proxima execucao
pub fn rememberDir(app: *App, file_path: []const u8) void {
    const dir = std.fs.path.dirname(file_path) orelse return;
    if (std.mem.eql(u8, dir, app.prefs.lastDir())) return;
    app.prefs.setLastDir(dir);
    app.savePrefs();
}

pub fn savePrefs(app: *App) void {
    if (app.prefs_path.len == 0) return;
    app.prefs.save(app.io, app.prefs_path) catch |e| app.status.set(true, "err_settings", .{i18n.errText(e)});
}

// Sair do programa (X da janela, Arquivo > Sair, Ctrl+Q, Alt+F4). Antes de tudo, com uma exportacao em andamento,
// pergunta (Voltar / Sair); busca ou outro trabalho e cancelado sem perguntar. So com Access convertido e nao salvo
// vem a pergunta Salvar / Voltar / Sair.
pub fn requestExit(app: *App) void {
    if (app.exit_ask != null) return;
    if (app.slot.busyWith(.export_)) {
        app.exit_ask = .export_running;
        return;
    }
    // a contagem da coluna Linhas continua quando a pergunta Salvar / Voltar / Sair vai abrir (o Voltar deixava a coluna
    // vazia e "Cancelado" em vermelho); os outros trabalhos param
    const unsaved = if (app.converted) |cv| !cv.saved else false;
    if (dbm.screen.exitCancels(unsaved, app.slot.busyWith(.counts))) app.slot.cancel();
    app.exitUnlessUnsaved();
}

pub fn exitUnlessUnsaved(app: *App) void {
    const unsaved = if (app.converted) |cv| !cv.saved else false;
    if (unsaved) app.exit_ask = .unsaved else app.quit = true;
}

// F5 e o mesmo arquivo aberto de novo: guarda a tela (keepView) e abre o arquivo outra vez sem fechar antes; a
// abertura que falha ou e cancelada deixa o aberto e o convertido do Access na tela, como nas outras 3 (revisao
// 15/12; antes o closeFile daqui apagava o convertido nao salvo). O arquivo sumiu (apagado, movido): so o erro.
// true: a abertura comeca no mesmo quadro (update), sem um quadro com os filtros fora da tela (revisao 16/12)
fn reopenLoaded(app: *App) bool {
    const gone = if (std.Io.Dir.cwd().statFile(app.io, zstr(&app.loaded_path), .{})) |st| st.kind != .file else |_| true;
    if (gone) {
        app.status.set(true, "err_file_not_found", .{zstr(&app.loaded_path)});
        return false;
    }
    app.keepView();
    app.setPath(zstr(&app.loaded_path));
    return true;
}

// O arquivo aberto e `path`: o original, o SQLite salvo que o substitui ou o SQLite temporario do Access
pub fn isOpenFile(app: *const App, path: []const u8) bool {
    if (dbm.settings.samePath(path, zstr(&app.loaded_path)) or dbm.settings.samePath(path, zstr(&app.opened_file))) return true;
    return if (app.converted) |cv| dbm.settings.samePath(path, cv.tmp.slice()) else false;
}

// Caixa de salvar de Arquivo > Salvar e Salvar como...: nome do original, tipos SQLite, DuckDB e Excel, ja marcado
// o tipo do arquivo aberto (Access e SQLite: SQLite; DuckDB: DuckDB). Salvar abre na pasta do original; Salvar
// como, na ultima pasta em que o usuario salvou ou exportou (sem ela, a do original).
pub fn startSave(app: *App, mode: SaveMode) void {
    if (!app.db.isOpen()) return;
    const loaded = zstr(&app.loaded_path);
    const first: dialog.SaveType = if (app.source == .duckdb) .duckdb else .sqlite;
    var dir = std.fs.path.dirname(loaded) orelse "";
    if (mode == .save_as and app.save_dir[0] != 0) dir = zstr(&app.save_dir);
    if (dir.len > 0) std.Io.Dir.cwd().access(app.io, dir, .{}) catch {
        dir = "";
    };
    const stem = std.fs.path.stem(loaded);
    var name_buf: [600]u8 = undefined;
    var sugg_buf: [settings.path_max]u8 = undefined;
    var initial = settings.suggest(&sugg_buf, dir, settings.fileName(&name_buf, stem, first.ext()));
    // o nome sugerido e o do proprio arquivo aberto: "<nome> (copia)"
    if (app.isOpenFile(initial)) {
        var cb: [400]u8 = undefined;
        initial = settings.suggest(&sugg_buf, dir, settings.fileName(&name_buf, i18n.fmt(&cb, "copy_name", .{stem}), first.ext()));
    }
    var path_buf: dialog.PathBuf = undefined;
    const picked = dialog.pickSave(app.io, app.hwnd, tr("save_title"), initial, first, &path_buf) orelse {
        if (dialog.unavailable) app.status.set(true, "err_no_dialog", .{});
        // caixa cancelada: veio da pergunta de saida, ela volta
        if (app.exit_save) app.exit_ask = .unsaved;
        app.exit_save = false;
        return;
    };
    app.saveTo(picked.path, picked.type);
}

// Grava o banco aberto em `dest`. Access convertido para SQLite: o temporario e copiado. O resto usa a exportacao
// do banco inteiro (gravacao segura em .part, progresso, Cancelar).
pub fn saveTo(app: *App, dest: []const u8, ty: dialog.SaveType) void {
    if (app.isOpenFile(dest)) {
        app.exit_save = false;
        return app.status.set(true, "err_choose_other", .{});
    }
    copyZ(&app.save_dir, std.fs.path.dirname(dest) orelse "");
    if (app.converted) |cv| if (ty == .sqlite) {
        // Atomic staging via a freshly-created exclusive sibling temp file (never overwrites/deletes
        // an existing <dest>.part or symlink).
        const S = struct {
            var seq: u64 = 0;
        };
        const dir_name = std.fs.path.dirname(dest);
        const base_name = std.fs.path.basename(dest);
        var part_buf: [1088]u8 = undefined;
        var part: []u8 = &.{};
        var out_file: ?std.Io.File = null;
        for (0..32) |_| {
            S.seq +%= 1;
            const stamp: u64 = @bitCast(@intFromPtr(app) ^ (S.seq *% 0x9E3779B97F4A7C15));
            part = (if (dir_name) |d|
                std.fmt.bufPrint(&part_buf, "{s}{c}.{s}.{x}.tmp", .{ d, std.fs.path.sep, base_name, stamp })
            else
                std.fmt.bufPrint(&part_buf, ".{s}.{x}.tmp", .{ base_name, stamp })) catch {
                app.exit_save = false;
                return app.status.set(true, "err_save_sqlite", .{i18n.errText(error.NameTooLong)});
            };
            out_file = std.Io.Dir.cwd().createFile(app.io, part, .{ .exclusive = true }) catch |e| switch (e) {
                error.PathAlreadyExists => continue,
                else => {
                    app.exit_save = false;
                    return app.status.set(true, "err_save_sqlite", .{i18n.errText(e)});
                },
            };
            break;
        }
        const f = out_file orelse {
            app.exit_save = false;
            return app.status.set(true, "err_save_sqlite", .{i18n.errText(error.PathAlreadyExists)});
        };
        // copia direto pelo descritor exclusivo aberto (sem janela TOCTOU de symlink entre create e copy)
        const in_file = std.Io.Dir.cwd().openFile(app.io, cv.tmp.slice(), .{}) catch |e| {
            f.close(app.io);
            std.Io.Dir.cwd().deleteFile(app.io, part) catch {};
            app.exit_save = false;
            return app.status.set(true, "err_save_sqlite", .{i18n.errText(e)});
        };
        defer in_file.close(app.io);
        var rbuf: [64 * 1024]u8 = undefined;
        var wbuf: [64 * 1024]u8 = undefined;
        var reader = in_file.reader(app.io, &rbuf);
        var writer = f.writer(app.io, &wbuf);
        const copy_err: ?anyerror = blk: {
            _ = reader.interface.streamRemaining(&writer.interface) catch |e| break :blk e;
            writer.end() catch |e| break :blk e;
            break :blk null;
        };
        f.close(app.io);
        if (copy_err) |e| {
            std.Io.Dir.cwd().deleteFile(app.io, part) catch {};
            app.exit_save = false;
            return app.status.set(true, "err_save_sqlite", .{i18n.errText(e)});
        }
        std.Io.Dir.cwd().rename(part, std.Io.Dir.cwd(), dest, app.io) catch |e| {
            std.Io.Dir.cwd().deleteFile(app.io, part) catch {};
            app.exit_save = false;
            return app.status.set(true, "err_save_sqlite", .{i18n.errText(e)});
        };
        // so o nome do arquivo na linha de status (o caminho inteiro quebraria a linha); a pasta vai para o log
        logLine(dest);
        app.status.set(false, "converted_saved", .{std.fs.path.basename(dest)});
        return app.saved(dest, ty);
    };
    const r = &app.slot.req;
    r.setDest(dest);
    // so as tabelas contadas: a view sem contagem (412, Db.uncounted) somada passava do u64, como no export (3c1a45d)
    r.total_hint = if (ty == .xlsx) dbm.Db.countedRows(app.counts) else 0;
    r.export_kind = switch (ty) {
        .sqlite => .db_sqlite,
        .duckdb => .db_duckdb,
        .xlsx => .db_xlsx,
    };
    app.saving = true;
    app.start(.export_);
}

// O banco aberto foi salvo em `dest`. Access: a pergunta ao sair some e, salvo em SQLite ou DuckDB, a conversao
// fica lembrada (o mesmo Access, sem mudanca, abre o arquivo salvo, tambem em outra execucao). Veio da pergunta
// de saida: o programa fecha.
pub fn saved(app: *App, dest: []const u8, ty: dialog.SaveType) void {
    if (app.converted) |*cv| {
        cv.saved = true;
        if (ty != .xlsx) {
            app.prefs.rememberSaved(app.io, zstr(&cv.source), dest);
            app.savePrefs();
        }
    }
    if (app.exit_save) app.quit = true;
    app.exit_save = false;
}

// Solta o arquivo aberto (so sem trabalho rodando) e apaga o SQLite temporario, se houver. Fechar, abrir outro e
// Reabrir passam por aqui sem perguntar: o convertido que nao foi salvo e descartado e o Log diz
// O SQLite convertido do Access que estava aberto (ja fora do ATTACH) e apagado; se nao foi salvo, o Log diz que saiu
pub fn dropConverted(app: *App) void {
    const cv = app.converted orelse return;
    access.deleteTemp(app.io, cv.tmp.slice(), zstr(&cv.source));
    if (!cv.saved) {
        var lb: [1200]u8 = undefined;
        logLine(i18n.fmt(&lb, "log_discarded", .{std.fs.path.basename(zstr(&cv.source))}));
    }
    app.converted = null;
}

pub fn closeFile(app: *App) void {
    if (!app.db.isOpen() and app.converted == null) return;
    const name = std.fs.path.basename(zstr(&app.loaded_path));
    var nb: [256]u8 = undefined;
    const shown = nb[0..@min(name.len, nb.len)];
    @memcpy(shown, name[0..shown.len]);
    app.clearTable();
    app.clearResult();
    app.clearGlobal();
    app.clearTerms();
    app.list_pick = null; // a seta de voltar a lista de Todas as tabelas sai com o arquivo (pedido 100)
    // a tabela pedida antes do Fechar nao abre depois dele (revisao 15/12: dava erro sem arquivo aberto)
    app.want_select = null;
    app.want_reload = false;
    // nem a pesquisa, o SQL, a exportacao ou a copia pedidos com outro trabalho rodando (revisao 16/12)
    app.want_terms = false;
    app.want_terms_copy = false;
    app.want_run = false;
    app.want_global = false;
    app.want_export = null;
    app.start_export = null;
    app.sql_msg.len = 0;
    app.db.closeSource();
    app.gpa.free(app.counts);
    app.counts = &.{};
    app.counts_due = false;
    app.freeMarks();
    app.source = null;
    app.loaded_path = @splat(0);
    app.opened_file = @splat(0);
    app.dropConverted();
    app.updateTitle();
    if (shown.len > 0) app.status.set(false, "status_closed", .{shown});
}

pub fn update(app: *App) void {
    if (app.slot.poll()) |out| app.apply(out);
    app.keepBack(); // outro termo, escopo ou tabela tira a seta de voltar a lista de Todas as tabelas (pedido 100)
    const now = ig.igGetTime();
    if (app.search_wait.fire(now)) app.runSearch();
    if (app.table_filter_wait.fire(now)) app.table_filter_applied = app.table_filter;
    if (app.fit_wait.fire(now)) app.fitToWindow(); // Ajustar a janela: a grade parou numa altura nova (1.5.4)

    if (app.want_theme) |theme| {
        app.prefs.theme = theme;
        applyTheme(settings.isLight(theme, app.gtk_theme), app.hwnd);
        app.savePrefs();
    }
    app.want_theme = null;
    if (app.want_lang) |l| {
        // os titulos traduzidos do Schema sao outra grade: todas a mostra e medidas de novo, como nas outras 3
        if (l != i18n.lang) {
            app.schema_sel = .{};
            if (app.reopen) |*k| { // um F5 em andamento nao traz de volta o Schema do idioma anterior (revisao)
                k.schema_hidden = .empty;
                k.schema_fresh = true;
            }
        }
        i18n.lang = l;
        localizeImGui();
        app.prefs.lang = l;
        app.savePrefs();
        if (app.status.loaded) app.setLoadedStatus(false);
        if (app.schema) |*g| localizeSchema(g);
    }
    app.want_lang = null;
    if (app.want_browse) {
        var buf: dialog.PathBuf = undefined;
        if (dialog.pick(app.io, .open_db, app.hwnd, tr("open_title"), settings.openDir(app.io, app.prefs.defaultDir(), app.user_dirs.downloads, app.user_dirs.home), &buf)) |p| {
            app.setPath(p);
            app.want_open = true;
        } else if (dialog.unavailable) app.status.set(true, "err_no_dialog", .{});
    }
    app.want_browse = false;
    if (app.want_pick_default_dir) if (app.prefs_open) |*w| {
        var buf: dialog.PathBuf = undefined;
        const start = std.mem.trim(u8, zstr(&w.default_dir), &std.ascii.whitespace);
        if (dialog.pickFolder(app.io, app.hwnd, tr("prefs_default_dir"), start, &buf)) |d| copyZ(&w.default_dir, d) else if (dialog.unavailable) app.status.set(true, "err_no_dialog", .{});
    };
    app.want_pick_default_dir = false;

    // busca global que a tela nao quer mais: para entre uma tabela e outra (o DuckDB interrompe a consulta), para a
    // busca nova ou a outra acao nao esperarem por ela
    if (app.slot.busyWith(.search_all) and !app.slot.progress.cancel.load(.monotonic) and !app.wantsGlobal(&app.slot.req.search))
        app.slot.cancel();
    // a exportacao acabou com a pergunta "Sair cancela a exportacao" aberta: a saida continua (com a dos inteiros do
    // SQLite por responder ela nao acabou)
    if (app.exit_ask == .export_running and !app.slot.busyWith(.export_) and app.ask_wide == null) {
        app.exit_ask = null;
        app.exitUnlessUnsaved();
    }
    if (app.leaving()) app.slot.stopCounts();
    // o que o usuario pede nao espera a contagem inteira: ela para e volta depois do pedido
    if (dbm.screen.userWaits(app) and app.slot.busyWith(.counts)) {
        app.slot.stopCounts();
        app.counts_due = true;
    }
    // um trabalho por vez; os pedidos abaixo ficam para depois (e nenhum antes do DuckDB nascer, depois do 1o quadro)
    if (app.slot.busy() or app.db.conn == null) return;
    if (app.exit_ask != null or app.quit) return; // esperando a resposta da pergunta de saida
    // inteiros que nao cabem no SQLite: nenhum outro trabalho mexe no pedido (slot.req) ate a gravacao recomecar com ele
    if (app.ask_wide != null) return;
    if (app.want_wide != null) return app.start(.export_);
    if (app.want_close) {
        app.want_close = false;
        app.closeFile();
    }
    // F5 (o do Python): abre de novo o arquivo aberto; o SQLite convertido dele e trocado pelo novo, sem pergunta.
    // Sem arquivo aberto (item 14): a caixa de escolher arquivo, nunca um banco padrao relativo
    if (app.want_refresh) {
        app.want_refresh = false;
        switch (dbm.screen.refresh(zstr(&app.loaded_path))) {
            .reopen => { // o mesmo arquivo de novo: o want_open abaixo, neste quadro
                app.setPath(zstr(&app.loaded_path));
                app.want_open = true;
            },
            .browse => app.want_browse = true,
        }
    }
    if (app.want_filter != null or app.want_unfilter != null or app.want_clear_filters) {
        app.editFilters();
        app.reloadFirstPage();
    }
    if (app.want_mark != null or app.want_unmark_all) {
        app.editMarks();
        app.want_reload = true;
    }
    if (app.want_fav) |i| {
        app.want_fav = null;
        app.toggleFavorite(i);
    }
    if (app.start_export != null and app.db.isOpen() and !app.want_open and !app.want_reload and !app.want_run) {
        app.want_export = app.start_export;
        app.start_export = null;
    }
    if (app.want_save) |mode| {
        app.want_save = null;
        app.startSave(mode);
    } else if (app.want_export) |kind| {
        app.want_export = null;
        app.startExport(kind);
    } else if (app.want_open) {
        app.want_open = false;
        // o mesmo arquivo de novo (Abrir, arrastar ou caminho digitado) e o F5: mantem tabela, busca, filtros, ocultas,
        // ordem e escopo, como Go, Rust e Python (dono 15/12). Outro arquivo nao pergunta: o convertido do anterior,
        // se nao foi salvo, e descartado quando o novo abre (jobs.zig, dropConverted); se a abertura falha, ele fica
        // (dono 1.5.2: o anterior fica)
        const again = app.reopen == null and app.db.isOpen() and dbm.settings.samePath(zstr(&app.path), zstr(&app.loaded_path));
        if (!again or reopenLoaded(app)) app.start(.open);
    } else if (app.want_select != null) {
        app.start(.select);
        app.want_select = null;
    } else if (app.want_reload) {
        app.want_reload = false;
        app.start(.reload);
    } else if (app.want_run) {
        app.want_run = false;
        app.start(.sql);
    } else if (app.want_global) {
        app.want_global = false;
        app.start(.search_all);
    } else if (app.want_terms) {
        app.want_terms = false;
        if (app.terms_counted[0] > 0) app.start(.terms);
    } else if (app.want_terms_page != null) {
        app.start(.terms_page);
        app.want_terms_page = null;
    } else if (app.want_terms_copy) {
        app.want_terms_copy = false;
        app.start(.terms_copy);
    } else if (app.counts_due) {
        app.start(.counts); // por ultimo: o que o usuario pede passa na frente
    }
}
