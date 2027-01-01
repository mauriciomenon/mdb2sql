# Exportar e Salvar da janela principal: a caixa de salvar, as perguntas (inteira ou encontradas, substituir), o
# trabalho longo com progresso e Cancelar, e quais itens de Exportar valem agora
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

import threading
from functools import partial
from pathlib import Path
from typing import Callable

from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import QAbstractButton, QFileDialog, QMessageBox

from backend.access import quote
from backend.db_manager import ACCESS_EXT
from backend.export import (
    MAX_CELL_TEXT, Cancelled, Sheet, WideIntegers, csv_names, default_save_dir, export_csv_folder,
    export_database, export_result, export_sheets, int64_limit, schema_export_query,
)
from backend.terms import report_sheets
from shared.i18n import counted, every_language, num, tr
from ui.dialogs import ProgressDialog, message_margins, same_size, widest_text

# o maior total de linhas que a caixa de andamento reserva na exportacao por linhas (uma tabela, o SQL, as marcadas): o
# item dela e "N linhas", que pode ser mais largo que o nome de tabela mais longo (PR 36: a linha cortada)
ROWS_WIDEST = 999_999_999
CANCEL = "button.cancel"
WIDE_SHOWN = 5  # colunas mostradas na pergunta dos inteiros que nao cabem no SQLite


def file_type(suffix: str) -> str:
    return tr(f"filter{suffix}") + f" (*{suffix})"


class Exporting:
    """Arquivo > Salvar / Salvar como... e Exportar."""

    def _update_export_actions(self) -> None:
        # abrindo outro arquivo: o banco de antes segue na tela, mas salvar e exportar esperam (a troca o fecha)
        opened = self.manager is not None and self._opening is None
        for action in (self.save_action, self.save_as_action, *self.export_db_schema_actions, *self.export_database_actions):
            action.setEnabled(opened)
        self.export_all_csv_action.setEnabled(opened and bool(self.table_list.topLevelItemCount()))
        for action in (*self.export_table_actions, *self.export_table_schema_actions):
            action.setEnabled(opened and self.loaded_table is not None)
        for action in self.export_sql_actions:
            action.setEnabled(opened and self.sql_query is not None)
        # a lista da busca em todas as tabelas na tela, com alguma tabela
        self.export_search_action.setEnabled(
            opened and self.data_stack.currentWidget() is self.found_list and bool(self.found_list.count())
        )
        marked = self.manager is not None and self.loaded_table is not None and bool(self.marks.get(self.loaded_table[0]))
        for action in self.export_marked_actions:
            action.setEnabled(marked and opened)
        for action in (self.unmark_all_action, self.only_marked_action):
            action.setEnabled(marked)
        self.marked_menu.setEnabled(marked)
        self.mark_action.setEnabled(self.manager is not None and self.loaded_table is not None)
        self.favorite_action.setEnabled(self.manager is not None and self.loaded_table is not None)
        self.templates_action.setEnabled(self.manager is not None)  # sem banco a aba SQL nao esta na tela: a lista abria solta
        report = opened and self.terms_result is not None and bool(self.terms_result["hits"])
        for action in (*self.export_terms_actions, self.copy_hits_action):
            action.setEnabled(report)
        if hasattr(self, "terms_mark_action"):
            idle = not getattr(self, "terms_loading", "")
            self.terms_mark_action.setEnabled(report and idle and self.terms_model.rowCount() > 0)
            self.terms_unmark_all_action.setEnabled(idle and bool(self.terms_marks.get(self._term_table())))
        for name in ("terms_export_button", "terms_copy_rows_button", "terms_save_button"):
            if hasattr(self, name):  # acoes do resultado da Pesquisa Avancada: so com resultado
                getattr(self, name).setEnabled(report)
        for submenu in (*self.export_submenus, self.terms_cell_menu):  # submenu sem nenhum item valendo: desabilitado
            submenu.setEnabled(any(action.isEnabled() for action in submenu.actions()))
        self._update_run_actions()
        # sem banco nada a exportar, fechar, copiar, procurar, filtrar, nem colunas e lista de tabelas (como no Tauri)
        for item in (self.export_button, self.export_menu, self.close_db_action, self.copy_action, self.copy_row_action,
                     self.copy_row_header_action, self.find_action, self.filter_value_action, self.tables_action):
            item.setEnabled(self.manager is not None)

    def _ask_save_path(self, title: str, name: str, suffixes: tuple[str, ...], chosen: str = "",
                       folder: Path | None = None) -> Path | None:
        """Caixa de salvar nativa: os tipos de `suffixes` com `chosen` ja marcado (o primeiro, sem ele) e o nome
        sugerido em `folder` (a pasta do arquivo aberto; sem ele, a ultima usada). None = cancelada."""
        chosen = chosen or suffixes[0]
        folder = folder or default_save_dir(self.current_db_path, self.settings.value("last_dir"))
        target = folder / f"{name}{chosen}"
        reading = {self.current_db_path, Path(self.manager.current_db) if self.manager and self.manager.current_db else None}
        if target in reading:
            target = folder / (tr("save.copy_name", name=name) + chosen)  # nunca sugerir o proprio banco aberto
        types = {file_type(suffix): suffix for suffix in suffixes}
        while True:
            file_name, picked = QFileDialog.getSaveFileName(self, title, str(target), ";;".join(types), file_type(chosen))
            if not file_name:
                return None
            path = Path(file_name)
            picked = types.get(picked, chosen)
            if path.suffix.lower() not in suffixes:
                path = path.with_name(path.name + picked)
            elif path.suffix.lower() == chosen != picked:
                # !T: The Windows dialog renames the file when the type changes; Qt's own dialog (Linux) keeps the
                # !T: suggested extension, and the type the user picked is the one that counts
                path = path.with_suffix(picked)
            if path == Path(file_name) or not path.exists():
                break
            target = path  # o nome mudou para um arquivo que ja existe: a caixa pergunta de novo, com ele
        self._remember_dir(path)
        self.settings.setValue("save_dir", str(path.parent))
        return path

    def save_database(self, save_as: bool = False, then: Callable[[], object] | None = None) -> bool:
        """Arquivo > Salvar / Salvar como...: o banco aberto inteiro em SQLite, DuckDB ou Excel (uma aba por tabela),
        ja marcado o tipo do aberto. Salvar comeca na pasta do arquivo original; Salvar como... na ultima pasta em que
        o usuario salvou ou exportou. `then` roda depois de gravado. False = caixa cancelada."""
        manager, source, source_key = self.manager, self.current_db_path, self.current_db_key
        if manager is None or source is None:
            return False
        access = source.suffix.lower() in ACCESS_EXT
        chosen = ".duckdb" if manager.reader == "DuckDB" and not access else ".sqlite"
        last = str(self.settings.value("save_dir", "") or "")  # sem ela: "" (Path("") seria a pasta de trabalho)
        folder = Path(last) if save_as and last and Path(last).is_dir() else default_save_dir(source, None)
        out = self._ask_save_path(tr("save.title"), source.stem, (".sqlite", ".duckdb", ".xlsx"), chosen, folder)
        if out is None:
            return False

        def saved() -> None:
            # Access gravado: nada mais a perguntar ao sair; em SQLite ou DuckDB, o mesmo Access sem mudanca abre
            # direto o arquivo salvo (nesta e nas proximas execucoes)
            if manager is self.manager:
                self.converted_saved = True
            if access and out.suffix.lower() != ".xlsx" and out.is_file():
                self._remember_conversion(source, source_key, out)
            if then is not None:
                then()

        self._start_export(out, lambda report, cancel, **wide: export_database(manager, out, report, cancel, **wide),
                           "tables", saved, saving=True)
        return True

    def export_database_as(self, suffix: str) -> None:
        """Exportar > Banco inteiro: a mesma gravacao do Salvar, mas so uma copia (a conversao de um Access continua por
        salvar e o arquivo aberto e o mesmo)."""
        if self.manager is None or self.current_db_path is None:
            return
        manager = self.manager
        out = self._ask_save_path(tr("export.database"), self.current_db_path.stem, (suffix,))
        if out is not None:
            self._start_export(
                out, lambda report, cancel, **wide: export_database(manager, out, report, cancel, **wide), "tables")

    def export_table_as(self, suffix: str) -> None:
        # a tabela atual inteira; com a grade mostrando parte dela (pesquisa ou filtro por valor) pergunta: inteira ou
        # so as linhas encontradas (pesquisa e filtros, o que a grade conta)
        if self.manager is None or self.loaded_table is None:
            return
        # o que a grade conta, lido antes da pergunta (a tela pode mudar enquanto ela esta aberta)
        table, filters, search, sort = self.loaded_table[0], list(self.loaded_filters), self.loaded_search, self.loaded_sort
        found = self.ask_found_rows(self.matched_rows) if search.split() or filters else False
        if found is None:
            return
        if not found:
            filters, search = [], ""
        out = self._ask_save_path(tr("export.table"), table, (suffix,))
        if out is not None:
            manager = self.manager

            def task(report, cancel, **wide):
                query, params = manager.select_table(table, filters, search, sort=sort)  # na ordem da grade (dono 31/12)
                return export_result(manager, query, table, out, report, cancel, params, **wide)

            self._start_export(out, task, "rows")

    def export_marked_as(self, suffix: str) -> None:
        # as marcadas da tabela atual, todas as colunas, na ordem da tabela: <tabela>_marcadas
        if self.manager is None or self.loaded_table is None or not self.marks.get(self.loaded_table[0]):
            return
        table, manager = self.loaded_table[0], self.manager
        query, params = manager.marked_query(table, list(self.marks[table]))
        out = self._ask_save_path(tr("export.marked"), f"{table}_marcadas", (suffix,))
        if out is not None:
            self._start_export(out, lambda report, cancel, **wide: export_result(
                manager, query, table, out, report, cancel, params, **wide), "rows")

    def export_sql_as(self, suffix: str) -> None:
        # o resultado inteiro da ultima consulta da aba SQL que deu certo, em query.csv / query.xlsx (nas 4 versoes)
        if self.manager is None or self.sql_query is None:
            return
        query = self.sql_query
        out = self._ask_save_path(tr("export.sql"), "query", (suffix,))
        if out is not None:
            manager = self.manager
            self._start_export(out, lambda report, cancel, **wide: export_result(
                manager, query, "query", out, report, cancel, **wide), "rows")

    def export_table_schema_as(self, suffix: str) -> None:
        # as colunas da aba Schema: <tabela>_schema
        if self.manager is None or self.loaded_table is None:
            return
        table, manager = self.loaded_table[0], self.manager
        query, params = schema_export_query(manager, [table], by_table=False, key="key" in self.loaded_schema[0])
        out = self._ask_save_path(tr("export.table_schema"), f"{table}_schema", (suffix,))
        if out is not None:
            self._start_export(out, lambda report, cancel: export_result(
                manager, query, f"{table}_schema", out, report, cancel, params), "rows")

    def export_db_schema_as(self, suffix: str) -> None:
        # Tabela, Coluna, Tipo, Aceita nulo de todas as tabelas: <banco>_schema
        if self.manager is None or self.current_db_path is None:
            return
        manager, name = self.manager, f"{self.current_db_path.stem}_schema"
        query, params = schema_export_query(manager, self.table_names())
        out = self._ask_save_path(tr("export.db_schema"), name, (suffix,))
        if out is not None:
            self._start_export(out, lambda report, cancel: export_result(
                manager, query, name, out, report, cancel, params), "rows")

    def export_all_csv(self) -> None:
        # seletor de PASTA; <tabela>.csv de cada tabela inteira
        sheets: list[Sheet] = [(table, f"SELECT * FROM {quote(table)}", ()) for table in self.table_names()]
        self._export_csv_folder(self.export_all_csv_action.text().replace("&", "").removesuffix("..."), sheets)

    def export_search_all(self) -> None:
        # uma aba por tabela com acerto da busca em todas as tabelas, as linhas que a busca acha, todas as colunas
        if self.manager is None or self.current_db_path is None or self._found_summary is None:
            return
        manager, search = self.manager, self._found_summary[1]
        tables = [self.found_list.item(i).data(Qt.ItemDataRole.UserRole) for i in range(self.found_list.count())]
        sheets: list[Sheet] = [(table, *manager.select_table(table, (), search)) for table in tables]
        out = self._ask_save_path(self.export_search_action.text().replace("&", "").removesuffix("..."),
                                  f"{self.current_db_path.stem}_busca", (".xlsx",))
        if out is not None:
            self._start_export(out, lambda report, cancel: export_sheets(manager, sheets, out, report, cancel), "tables")

    def export_terms_as(self, suffix: str) -> None:
        # o relatorio: uma aba por tabela com acerto; CSV = uma pasta, um arquivo por tabela. Nome sugerido
        # "<banco> - Pesquisa Avancada" (BRIEF 19 e). Com linhas marcadas na Pesquisa Avancada, pergunta sempre
        if self.manager is None or self.terms_result is None or self.current_db_path is None:
            return
        marked_total = self.terms_marked_count()
        only_marked = False
        if marked_total:
            choice = self.ask_terms_marked("export.title", "terms.ask_export", marked_total)
            if choice is None:
                return
            only_marked = choice
        manager = self.manager
        sheets = report_sheets(self.terms_result, manager, self.terms_marks if only_marked else None)
        if suffix == ".csv":
            self._export_csv_folder(tr("export.terms"), sheets)
            return
        out = self._ask_save_path(tr("export.terms"), f"{self.current_db_path.stem} - {tr('tab.terms')}", (suffix,))
        if out is not None:
            self._start_export(
                out, lambda report, cancel, **wide: export_sheets(manager, sheets, out, report, cancel, **wide), "tables")

    def _export_csv_folder(self, title: str, sheets: list[Sheet]) -> None:
        # seletor de PASTA nativo; um <nome>.csv por item; os que ja existem: uma pergunta so
        if self.manager is None:
            return
        start = default_save_dir(self.current_db_path, self.settings.value("last_dir"))
        chosen = QFileDialog.getExistingDirectory(self, title, str(start))
        if not chosen:
            return
        folder, manager = Path(chosen), self.manager
        existing = sum((folder / file).exists() for file in csv_names([name for name, _query, _params in sheets]))
        if existing and not self.ask_overwrite_many(existing):
            return
        self.settings.setValue("last_dir", str(folder))
        self.settings.setValue("save_dir", str(folder))
        self._start_export(folder, lambda report, cancel: export_csv_folder(manager, sheets, folder, report, cancel), "tables")

    def _choice_box(self, title_key: str, ask_key: str, all_key: str, subset_key: str,
                    count: int) -> tuple[QMessageBox, QAbstractButton, QAbstractButton]:
        one = "_one" if count == 1 else ""
        title = tr(title_key).replace("&", "")  # o texto de um item de menu tem o & da letra sublinhada
        box = QMessageBox(QMessageBox.Icon.NoIcon, title, tr(f"{ask_key}{one}", count=num(count)),
                          QMessageBox.StandardButton.NoButton, self)
        first = box.addButton(tr(all_key), QMessageBox.ButtonRole.AcceptRole)
        second = box.addButton(tr(f"{subset_key}{one}", count=num(count)), QMessageBox.ButtonRole.AcceptRole)
        cancel = box.addButton(tr(CANCEL), QMessageBox.ButtonRole.RejectRole)
        box.setDefaultButton(first)
        box.setEscapeButton(cancel)
        same_size([first, second, cancel], every_language(all_key)
                  + every_language(f"{subset_key}{one}", count=num(count)) + every_language(CANCEL))
        message_margins(box)
        return box, first, second

    def found_rows_box(self, count: int) -> tuple[QMessageBox, QAbstractButton, QAbstractButton]:
        """A pergunta da exportacao (tabela inteira, so as `count` encontradas, Cancelar), sem abrir."""
        return self._choice_box("export.title", "export.ask", "export.whole_table", "export.found_rows", count)

    def terms_marked_box(self, title_key: str, ask_key: str,
                         count: int) -> tuple[QMessageBox, QAbstractButton, QAbstractButton]:
        """A pergunta da Pesquisa Avancada (todas as encontradas, so as `count` marcadas, Cancelar), sem abrir."""
        return self._choice_box(title_key, ask_key, "terms.all_found", "terms.marked_rows", count)

    def wide_box(self, columns: list[tuple[str, str, int, int]]) -> tuple[QMessageBox, QAbstractButton, QAbstractButton]:
        """Inteiros que nao cabem no SQLite, sem abrir: cada coluna com o valor e o que seria gravado (dono 28/12)."""
        lines = [f"{table}.{column}\n{value}\u00a0\u2192\u00a0{int64_limit(value)}" for table, column, _count, value in columns[:WIDE_SHOWN]]
        if len(columns) > WIDE_SHOWN:
            lines.append(counted("wide.more", len(columns) - WIDE_SHOWN))
        box = QMessageBox(QMessageBox.Icon.NoIcon, tr("wide.title"),
                          "\n".join([counted("wide.ask", sum(each[2] for each in columns)), "", *lines]),
                          QMessageBox.StandardButton.NoButton, self)
        limit = box.addButton(tr("wide.limit"), QMessageBox.ButtonRole.AcceptRole)
        text = box.addButton(tr("wide.text"), QMessageBox.ButtonRole.AcceptRole)
        cancel = box.addButton(tr(CANCEL), QMessageBox.ButtonRole.RejectRole)
        box.setDefaultButton(limit)
        box.setEscapeButton(cancel)
        same_size([limit, text, cancel], every_language("wide.limit") + every_language("wide.text"))
        message_margins(box)
        return box, limit, text

    def ask_wide(self, columns: list[tuple[str, str, int, int]]) -> str | None:
        """O maior valor aceito ("limit", o padrao), o texto exato ("text") ou None = cancelar a gravacao."""
        box, limit, text = self.wide_box(columns)
        box.exec()
        return {limit: "limit", text: "text"}.get(box.clickedButton())

    def ask_terms_marked(self, title_key: str, ask_key: str, count: int) -> bool | None:
        """Com linhas marcadas na Pesquisa Avancada: todas as encontradas (False), so as marcadas (True) ou None."""
        box, all_btn, marked_btn = self.terms_marked_box(title_key, ask_key, count)
        box.exec()
        return {all_btn: False, marked_btn: True}.get(box.clickedButton())

    def ask_found_rows(self, count: int) -> bool | None:
        """A grade mostra parte da tabela (pesquisa ou filtro por valor): exportar a tabela inteira (False) ou so as
        `count` linhas encontradas (True)? None = Cancelar. Igual nas 4 versoes."""
        box, whole, found = self.found_rows_box(count)
        box.exec()
        return {whole: False, found: True}.get(box.clickedButton())

    def overwrite_box(self, count: int) -> QMessageBox:
        """A pergunta dos arquivos que ja existem na pasta (sem abrir), igual nas 4: titulo Exportar."""
        return self.yes_no_box(tr("export.title"), counted("export.overwrite_many", count))

    def yes_no_box(self, title: str, text: str) -> QMessageBox:
        """Uma pergunta Sim / Nao (sem abrir), igual nas 4: sem icone, Sim / Nao do catalogo do mesmo tamanho (3 idiomas)."""
        box = QMessageBox(QMessageBox.Icon.NoIcon, title, text,
                          QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No, self)
        yes, no = box.button(QMessageBox.StandardButton.Yes), box.button(QMessageBox.StandardButton.No)
        yes.setText(tr("button.yes"))
        no.setText(tr("button.no"))
        box.setDefaultButton(no)  # Enter, Esc e o X: Nao (o seguro: nada e substituido nem cancelado)
        box.setEscapeButton(no)
        same_size([yes, no], every_language("button.yes") + every_language("button.no"))
        message_margins(box)
        return box

    def ask_overwrite_many(self, count: int) -> bool:
        """Uma pergunta so para os arquivos que ja existem na pasta escolhida: substituir (True) ou nao gravar nada."""
        box = self.overwrite_box(count)
        box.exec()
        return box.clickedButton() is box.button(QMessageBox.StandardButton.Yes)  # Enter, Esc e X: Nao

    def _start_export(self, out: Path, task: Callable, unit: str, done: Callable[[], object] | None = None,
                      saving: bool = False) -> None:
        # task(report, cancel) grava em out (arquivo ou pasta) e devolve quantas tabelas ou linhas (unit); done()
        # roda depois de gravado. saving: Arquivo > Salvar, com titulo "Salvar" e "Salvando em" (decisao 10, nas 4)
        title, running = ("button.save", "save.running") if saving else ("export.title", "export.running")

        def run(report, cancel):
            try:
                return task(lambda count, total, item: report(
                    count, total, tr(f"{running}_item", name=out.name, item=item) if item else ""), cancel)
            except WideIntegers as wide:
                return wide

        def finished(count: object) -> None:
            if isinstance(count, WideIntegers):  # nada foi gravado: a pessoa escolhe e a gravacao recomeca
                choice = self.ask_wide(count.columns)
                if choice is None:
                    self._set_message(self.status_label, tr("export.cancelled", name=out.name), error=True)
                else:
                    self._start_export(out, partial(task, wide=choice), unit, done, saving)
                return
            text = counted(f"export.done_{unit}", count, path=out)  # type: ignore[arg-type]
            cut = getattr(count, "cut", 0)
            if cut:
                text += f" ({counted('export.cut', cut, limit=num(MAX_CELL_TEXT))})"
            self._set_message(self.status_label, text, warning=bool(cut))
            if done is not None:
                done()

        # o item mais largo: o nome de tabela mais longo ou, so na exportacao por linhas, o maior total delas (PR 36:
        # a exportacao por tabelas nunca mostra "N linhas")
        longest = widest_text([*self.table_names(), *([counted("export.rows", ROWS_WIDEST)] if unit == "rows" else [])])
        self._start_job(tr(title), tr(running, name=out.name), run, finished, tr("export.cancelled", name=out.name),
                        "export.failed", exporting=out.name, widest=tr(f"{running}_item", name=out.name, item=longest))

    def _start_job(self, title: str, label: str, task: Callable, done: Callable[[object], None], cancelled: str,
                   failed: str = "status.error", exporting: str = "", widest: str = "") -> None:
        """Trabalho longo em thread, com dialogo de progresso e Cancelar. task(report, cancel) devolve o resultado
        entregue a done(); Cancelled (o Cancelar do dialogo) mostra `cancelled`, erro mostra o texto de `failed`.

        Enquanto ele roda a janela nao aceita mais nada, menos sair (X, Alt+F4, Ctrl+Q): closeEvent pergunta antes
        quando e uma exportacao (`exporting` = nome do arquivo). `widest`: o texto mais largo do trabalho (a caixa nao muda de
        tamanho, dono 17/12)."""
        cancel = threading.Event()
        dialog = ProgressDialog(label, self, widest)
        dialog.setWindowTitle(title)
        dialog.setMinimumDuration(0)
        dialog.setAutoClose(False)
        dialog.setAutoReset(False)
        dialog.canceled.connect(cancel.set)
        dialog.show()
        job = self._job = (cancel, exporting)
        self._set_working(True)

        def progress(count: int, total: int, text: str) -> None:
            if total:
                dialog.setRange(0, total)
                dialog.setValue(count)
            if text:
                dialog.setLabelText(text)

        def close_dialog() -> None:
            if self._job is job:  # nao o de um trabalho mais novo (Salvar pedido ao sair, logo depois de cancelar)
                self._job = None
                self._set_working(False)
            dialog.canceled.disconnect(cancel.set)
            dialog.close()
            dialog.deleteLater()  # nao acumula dialogos escondidos

        def succeeded(_request_id: int, result: object) -> None:
            close_dialog()
            if result is None:
                if cancelled:
                    self._set_message(self.status_label, cancelled, warning=True)
            else:
                done(result)

        def errored(_request_id: int, message: str) -> None:
            close_dialog()
            self._set_message(self.status_label, tr(failed, message=message), error=True)

        def run(report):
            try:
                return task(report, cancel)
            except Cancelled:
                return None

        self._run(0, run, succeeded, errored, progress)

    def _set_working(self, working: bool) -> None:
        for widget in (self.menuBar(), self.top_bar, self.centralWidget(), self.tables_dock, self.log_dock):
            widget.setEnabled(not working)
