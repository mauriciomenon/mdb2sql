# Abrir, reabrir e fechar o banco na janela principal: a caixa de abrir, o caminho digitado, a abertura em segundo
# plano, o Access convertido e salvo lembrado entre execucoes, e a tela vazia ao fechar
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

import json
import threading
from pathlib import Path

from PyQt6.QtCore import QStandardPaths
from PyQt6.QtWidgets import QFileDialog, QMessageBox

from backend import temp_store
from backend.access import CONVERTER_VERSION
from backend.database_tasks import open_database
from backend.db_manager import ACCESS_EXT
from backend.export import Cancelled, default_open_dir
from shared.about import app_title
from shared.i18n import counted, num, tr
from ui import theme


def open_filter() -> str:
    # Access primeiro, SQLite segundo, DuckDB por ultimo
    return ";;".join(
        (
            tr("filter.databases") + " (*.accdb *.mdb *.sqlite *.sqlite3 *.db *.duckdb)",
            "Access (*.accdb *.mdb)",
            "SQLite (*.sqlite *.sqlite3 *.db)",
            "DuckDB (*.duckdb)",
            tr("filter.all") + " (*)",
        )
    )


def path_key(path: Path) -> str:
    """Chave do arquivo nas configuracoes: caminho absoluto, sem diferenca de maiusculas (Windows)."""
    return str(path.resolve()).lower()


def file_key(path: Path) -> str:
    """Versao do arquivo: tamanho e data de modificacao ('' se nao der para ler)."""
    try:
        info = path.stat()
    except OSError:
        return ""
    return f"{info.st_size}|{info.st_mtime_ns}"


class DatabaseFile:
    """O arquivo aberto."""

    def open_typed_path(self) -> None:
        """O caminho do campo (Enter, Abrir o caminho digitado, arquivo arrastado); vazio, a caixa de abrir."""
        if self._opening is not None:  # abrindo: Enter no caminho e arquivo arrastado esperam, como o Abrir...
            return
        text = self.path_edit.text().strip().strip('"')
        if not text:
            self.choose_database()
            return
        path = Path(text).expanduser()
        # relativo nunca vale (seria contra a pasta de trabalho, a do exe); o banco aberto continua aberto
        if not path.is_absolute() or not path.is_file():
            self._set_message(self.status_label, tr("status.not_found", path=text), error=True)
            return
        self._open_chosen(path)

    _opening: tuple[threading.Event, Path] | None = None  # a abertura em andamento: o cancelar dela e o arquivo
    _cancel_box: QMessageBox | None = None  # a pergunta do Esc, enquanto esta na tela

    def _set_opening(self, opening: bool) -> None:
        # abrindo um arquivo: Abrir..., Ctrl+O e F5 esperam; o Cancelar da barra de baixo e o Esc so valem agora
        for item in (self.open_action, self.reload_action, self.open_button):
            item.setEnabled(not opening)
        self._cancel_text(self.open_cancel.text())  # a largura na fonte da barra, ja na tela
        self.open_cancel.setVisible(opening)
        self.open_esc.setEnabled(opening)
        if self._opening is not None and not opening:
            self._opening[0].set()  # abertura trocada por outra, fechada ou cancelada: a conversao para na proxima tabela
            self._opening = None
        self._update_open_typed()
        self._update_export_actions()  # salvar, exportar e pesquisar termos esperam a abertura (o banco de antes fecha)
        self._update_run_actions()
        if opening:
            return
        self.progress.setRange(0, 0)  # de volta a indeterminado (os outros trabalhos nao informam percentual)
        if self._cancel_box is not None:
            self._cancel_box.reject()  # a abertura terminou com a pergunta na tela: nada mais a cancelar

    def _update_open_typed(self) -> None:
        # Abrir o caminho digitado: so com algo no campo (so aspas e vazio, como para o Enter) e fora de uma abertura
        self.open_typed_action.setEnabled(self._opening is None and bool(self.path_edit.text().strip().strip('"')))

    def cancel_open_box(self, name: str) -> QMessageBox:
        """A pergunta do Esc durante a abertura (sem abrir): Sim cancela; Nao (padrao: Enter, Esc e o X) continua."""
        return self.yes_no_box(tr("dialog.open"), tr("dialog.cancel_open", name=name))

    def ask_cancel_open(self) -> None:
        if self._opening is None or self._cancel_box is not None:
            return
        box = self._cancel_box = self.cancel_open_box(self._opening[1].name)
        box.exec()
        self._cancel_box = None
        box.deleteLater()
        if box.clickedButton() is box.button(QMessageBox.StandardButton.Yes):
            self.cancel_open()

    def _cancel_text(self, text: str) -> None:
        """O texto do Cancelar da espera e a largura dele juntos (o idioma trocado no meio da abertura refaz os dois): o
        texto e o respiro do Go (padding 0 6px), sem a folga que o estilo do Qt poe nos botoes, e o vao ate a linha."""
        self.open_cancel.setText(text)
        width = self.open_cancel.fontMetrics().horizontalAdvance(text) + theme.CANCEL_GAP + 2 * theme.LINK_PAD
        self.open_cancel.setFixedWidth(width)

    def cancel_open(self) -> None:
        """O Cancelar da barra de baixo (direto) ou o Sim da pergunta do Esc: a abertura em andamento para e nada abre."""
        if self._opening is None:
            return
        name = self._opening[1].name
        self._db_request += 1  # o que a abertura ainda devolver e descartado (e o SQLite convertido dela, apagado)
        self._set_opening(False)
        self._set_message(self.status_label, tr("status.open_cancelled", name=name), warning=True)

    def _open_chosen(self, path: Path) -> None:
        # o banco aberto fica ate o novo chegar (_on_database_loaded troca): cancelar ou falhar nao esvazia a tela
        self._remember_dir(path)
        self.open_database(path)

    def _remember_dir(self, path: Path) -> None:
        self.settings.setValue("last_dir", str(path.parent))

    def open_dir(self) -> Path:
        downloads = QStandardPaths.writableLocation(QStandardPaths.StandardLocation.DownloadLocation)
        return default_open_dir(self.settings.value("default_dir"), downloads)

    def choose_database(self) -> None:
        start_dir = self.open_dir()
        file_name, _ = QFileDialog.getOpenFileName(self, tr("dialog.open"), str(start_dir), open_filter())
        if file_name:
            self._open_chosen(Path(file_name))

    def load_database(self):
        # Reabrir (F5): o banco aberto de novo; sem banco aberto, a caixa de escolher arquivo, nunca um banco padrao
        if self.current_db_path is None:
            self.choose_database()
            return
        self.open_database(self.current_db_path)

    def open_database(self, db_path: Path) -> None:
        self.path_edit.setText(str(db_path))  # o caminho no campo desde o inicio (argumento, Abrir..., F5), como nas outras
        if not db_path.is_file():  # uma pasta tambem: o motor daria o texto do sistema
            self._set_message(self.status_label, tr("status.not_found", path=str(db_path)), error=True)
            return

        self._set_opening(False)  # uma abertura ainda em andamento para aqui
        cancel = threading.Event()
        self._opening = (cancel, db_path)
        self._set_opening(True)
        self._set_message(self.status_label, tr("status.loading", name=db_path.name))

        def progress(done: int, total: int, table: str) -> None:
            if total and table and not cancel.is_set():  # cancelada: o que ainda chegar nao volta para a barra
                text = tr("status.converting", name=db_path.name, done=num(done + 1), total=num(total), table=table)
                self._set_message(self.status_label, text, log=False)  # uma linha por tabela: fora do log
                self.progress.setRange(0, total)
                self.progress.setValue(done)

        self._db_request += 1  # abrir outro arquivo invalida a abertura anterior ainda em andamento
        if db_path.suffix.lower() in ACCESS_EXT:
            # a pasta do arquivo e o ultimo lugar do SQLite convertido: sobra de uma sessao que caiu sai agora, e
            # a sessao fica nela so quando nenhuma pasta temporaria deixou criar arquivo
            self._log_stale(temp_store.remove_stale(db_path.parent))
            self.session = self.session or temp_store.open_session([db_path.parent])
        work_dir = self.session.path if self.session else None
        # o mesmo Access (caminho, tamanho, data) ja convertido e salvo: abre o arquivo salvo (SQLite ou DuckDB), sem
        # converter de novo
        saved = self.saved_conversion(db_path)
        def task(report):
            def step(done: int, total: int, table: str) -> None:
                if cancel.is_set():  # Cancelar: a conversao para entre duas tabelas (o SQLite parcial e apagado)
                    raise Cancelled()
                report(done, total, table)

            source_key = file_key(db_path)  # a versao do arquivo que vai ser lida (lembrada se o SQLite for salvo)
            manager, tables = open_database(saved or db_path, step, work_dir)
            return db_path, saved, manager, tables, source_key  # as contagens vem depois (_count_rows)

        self.loading_name = self.terms_loading = ""  # a abertura mostra a espera na hora; a carga anterior nao vale
        self._run(self._db_request, task, self._on_database_loaded, self._on_database_error, progress)

    # Access convertido e salvo: lembrado entre execucoes (igual nas 4 versoes)

    def _saved_conversions(self) -> dict[str, dict[str, str]]:
        try:
            saved = json.loads(str(self.settings.value("converted_files", "{}")))
        except ValueError:
            return {}
        return saved if isinstance(saved, dict) else {}

    def saved_conversion(self, source: Path) -> Path | None:
        """Arquivo salvo (SQLite ou DuckDB) deste Access, se nenhum dos dois mudou desde entao (caminho + tamanho +
        data) e se foi feito pela conversao de agora (um de versao antiga tem os tipos errados: converte de novo)."""
        if source.suffix.lower() not in (".accdb", ".mdb"):
            return None
        entry = self._saved_conversions().get(path_key(source))
        if not isinstance(entry, dict) or not file_key(source) or entry.get("source") != file_key(source):
            return None
        if entry.get("converter") != CONVERTER_VERSION:
            return None
        dest = Path(str(entry.get("dest", "")))
        return dest if entry.get("dest_key") and file_key(dest) == entry.get("dest_key") else None

    def _remember_conversion(self, source: Path, source_key: str, dest: Path) -> None:
        saved = {k: v for k, v in self._saved_conversions().items()
                 if isinstance(v, dict) and Path(str(v.get("dest", ""))).is_file()}  # sem os apagados
        saved[path_key(source)] = {"source": source_key, "dest": str(dest), "dest_key": file_key(dest),
                                   "converter": CONVERTER_VERSION}
        self.settings.setValue("converted_files", json.dumps(saved))

    def _on_database_loaded(self, request_id: int, result: object) -> None:
        db_path, saved, manager, tables, source_key = result  # type: ignore[misc]
        if request_id != self._db_request:
            manager.release()  # abertura antiga terminou depois de outra mais nova: descarta (e o SQLite dela)
            return
        if saved is not None:
            # o formato do arquivo salvo (SQLite ou DuckDB), como o leitor o reconheceu ao abrir
            self.log(tr("log.reused", name=db_path.name, format=manager.reader, path=saved))
        # a tabela escolhida so se mantem ao reabrir o mesmo arquivo; outro arquivo comeca na 1a
        same = db_path == self.current_db_path
        previous = self._table_of(self.table_list.currentItem()) if same and self.table_list.currentItem() else None
        if not same:
            self._reset_view(None)  # outro arquivo: filtros e colunas ocultas nao valem mais
            # nem a pesquisa da aba Data e o filtro da lista; o escopo volta ao padrao de Configuracoes (4 versoes)
            self.search_edit.clear()
            self.table_filter.clear()
            self.search_timer.stop()
            self.table_filter_timer.stop()
            self.scope_actions[self.default_scope()].setChecked(True)
            self.loaded_table = None
            self.loaded_schema = []
            self.table_model.set_rows([])
            self.schema_model.set_rows([])
        try:  # F5: a ordem, os filtros e as ocultas de uma coluna que sumiu do arquivo saem, sem erro (as 4)
            names = set(manager.table_columns().get(previous, ())) if previous else None
        except Exception:  # noqa: BLE001 colunas que nao leem: nada sai (a excecao num slot fecharia o programa)
            names = None
        if names is not None:
            self.filters[:] = [kept for kept in self.filters if kept[0] in names]
            self.hidden_columns &= names
            self.data_sort = self.data_sort if self.data_sort and self.data_sort[0] in names else None
            self._refresh_filter_bar()
        # consultas de tabela e SQL ainda pendentes sao do banco anterior: descartar o que elas devolverem
        self._table_request += 1
        self._sql_request += 1
        # reabrir (F5) o mesmo arquivo: o anterior fecha agora; o SQLite convertido dele, se nao foi salvo, e
        # descartado (Log) e substituido pelo novo, sem pergunta
        self._drop_manager()
        self._reset_marks()
        self.page_offset = 0  # reabrir (F5) tambem volta para a pagina 1
        self._keep_pasted_terms()
        self._clear_terms()  # a lista colada fica; o resultado era do banco anterior
        self.manager = manager
        self.current_db_path = db_path
        self.current_db_key = source_key
        self.converted_saved = False
        self.sql_query = None
        self.sql_model.set_rows([])
        self.sql_info.clear()
        self.setWindowTitle(f"{db_path.name} - {app_title()}")
        self.path_edit.setText(str(db_path))
        self.stack.setCurrentWidget(self.tabs)

        self._fill_tables(tables, {})  # coluna Linhas vazia ate as contagens chegarem
        self._fit_tables_panel(tables)
        self._filter_tables(self.table_filter.text())

        # "Aberto: <arquivo> (N tabelas)"; como foi lido (Access ODBC, mdbtools, SQLite, DuckDB) fica fixo a direita
        # so o arquivo aberto volta depois de um erro de SQL (nao o "Carregando..." de uma abertura cancelada; cubic PR 34)
        self._status_info = counted("status.loaded", len(tables), name=db_path.name)
        self._set_message(self.status_label, self._status_info)
        self._show_reader()
        self._set_opening(False)
        self._update_export_actions()

        if tables:
            # !T: Keep the selected table across a reload; setCurrentItem triggers on_table_selected
            self.table_list.setCurrentItem(self._table_item(previous) or self.table_list.topLevelItem(0))
        else:
            self.loaded_table = None
            self.loaded_schema = []
            self.table_model.set_rows([])
            self.schema_model.set_rows([])
            self._set_message(self.info_label, tr("status.no_tables"), log=False)
        if self.data_stack.currentWidget() is self.found_list:
            self._search_now()  # lista de todas as tabelas: refeita no banco aberto agora
        self._count_rows(manager)

    def _show_reader(self) -> None:
        manager = self.manager
        # sem banco a etiqueta some (17/12, medido no exe: vazia ela ainda tinha 12 px e o vao da barra, e o Cancelar da
        # espera ficava 34 px da borda contra 16 no Go)
        self.reader_label.setVisible(manager is not None)
        if manager is None:
            self.reader_label.clear()
            return
        key = "status.reader_converted" if manager.converted else "status.reader"
        self.reader_label.setText(tr(key, reader=manager.reader))

    def _on_database_error(self, request_id: int, message: str) -> None:
        if request_id != self._db_request:
            return
        # o mesmo prefixo nas 4 versoes (decisao 6): "Nao foi possivel abrir o arquivo: <motor>"
        self._set_message(self.status_label, tr("status.open_failed", message=message), error=True)
        self._set_opening(False)

    def unsaved_conversion(self) -> bool:
        """O banco aberto e um Access convertido que ainda nao foi gravado por Salvar."""
        return self.manager is not None and self.manager.converted is not None and not self.converted_saved

    def _drop_manager(self) -> None:
        # fechar, abrir outro e reabrir (F5) nao perguntam: o convertido que nao foi salvo e apagado, com a linha no Log
        manager, source, discarded = self.manager, self.current_db_path, self.unsaved_conversion()
        self._counts_request += 1  # a contagem da coluna Linhas para antes de fechar (release espera por ela)
        self._set_back(None)  # a lista de Todas as tabelas era deste banco: a seta de voltar a ela sai (pedido 100)
        if manager is None:
            return
        manager.release()
        if discarded and source is not None:
            self.log(tr("log.discarded", name=source.name))

    def release_database(self) -> None:
        """Fecha o banco aberto, sem perguntar."""
        self._drop_manager()
        self._clear_database()

    def _clear_database(self) -> None:
        # tela vazia; respostas pendentes do banco fechado sao descartadas
        self._db_request += 1
        self._table_request += 1
        self._sql_request += 1
        self._found_request += 1
        self.found_list.clear()
        self.table_load_timer.stop()
        self.loading_name = ""  # sem "Carregando <tabela>" do banco fechado (as larguras: _reset_view)
        self.manager = None
        self.current_db_path = None
        self.converted_saved = False
        self._reset_marks()
        self._keep_pasted_terms()
        self._clear_terms()
        self.loaded_table = None
        self.loaded_schema = []
        self.sql_query = None
        self._reset_view(None)
        for model in (self.table_model, self.schema_model, self.sql_model):
            model.set_rows([])
        self.table_list.blockSignals(True)
        self.table_list.clear()
        self.table_list.blockSignals(False)
        self._show_filter_hint()
        self.stack.setCurrentWidget(self.empty_label)
        self.setWindowTitle(app_title())
        self.status_label.clear()
        self.info_label.clear()
        self.sql_info.clear()
        self._apply_search()  # sem tabela: barra da tabela e colunas ocultas vazias
        self._show_reader()
        self._set_opening(False)
        self._update_export_actions()
