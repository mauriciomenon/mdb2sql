# Sair da janela principal: as perguntas ao sair (SQLite convertido do Access nao salvo; exportacao em andamento) e o
# fechamento (closeEvent)
# !T: Mixin of MainWindow: the methods use the window state (self) and are wired in MainWindow.init_ui

from pathlib import Path

from shared.i18n import every_language, tr
from ui.dialogs import ChoiceBox

# respostas das perguntas ao sair (SQLite convertido do Access nao salvo; exportacao em andamento)
SAVE, BACK, EXIT = "save", "back", "exit"


class ExitFlow:
    """Fechar e sair: SQLite convertido do Access e exportacao em andamento."""

    def exit_box(self, source: Path) -> ChoiceBox:
        """A pergunta ao sair com o SQLite convertido nao salvo (sem abrir): Salvar a esquerda; Voltar e Sair a
        direita. Esc e o X da caixa: Voltar. Dono 09/12: o padrao (Enter) e Sair sem salvar."""
        return ChoiceBox(tr("converted.title"), tr("exit.text", name=source.stem), {SAVE: tr("button.save")},
                         {BACK: tr("button.back"), EXIT: tr("button.exit")}, EXIT, BACK, self,
                         every_language("button.save") + every_language("button.back") + every_language("button.exit"))

    def ask_exit(self, source: Path) -> str:
        box = self.exit_box(source)
        box.exec()
        return box.choice

    def export_running_box(self, name: str) -> ChoiceBox:
        """A pergunta ao sair com uma exportacao em andamento (sem abrir): Voltar ou Sair (cancela a exportacao)."""
        return ChoiceBox(tr("export.run_title"), tr("export.run_text", name=name), {},
                         {BACK: tr("button.back"), EXIT: tr("button.exit")}, BACK, BACK, self,
                         every_language("button.back") + every_language("button.exit"))

    def ask_export_running(self, name: str) -> str:
        box = self.export_running_box(name)
        box.exec()
        return box.choice

    def closeEvent(self, event) -> None:  # noqa: N802 (Qt)
        # sair do programa (X, Arquivo > Sair, Ctrl+Q, Alt+F4). Antes de tudo, a exportacao em andamento: Sair
        # cancela (o arquivo parcial e apagado); a pesquisa de termos em andamento e cancelada sem perguntar
        if self._job is not None:
            cancel, exporting = self._job
            if exporting and self.ask_export_running(exporting) != EXIT:
                event.ignore()
                return
            # !T: No wait here: release_database() below interrupts the query still running (a long table would
            # !T: freeze the window until it ended) and the cancelled export removes its temporary file
            cancel.set()
        # a abertura em andamento para aqui, sem perguntar (como no Go): a pergunta abaixo e o Salvar dela valem para o
        # banco aberto, que a abertura trocaria no meio
        self.cancel_open()
        # so com Access convertido e nao salvo: Salvar abre a caixa de salvar (cancelada, a pergunta volta) e o
        # programa fecha depois de gravar; Sair apaga o temporario
        while self.unsaved_conversion() and self.current_db_path is not None:
            choice = self.ask_exit(self.current_db_path)
            if choice == EXIT:
                break
            if choice == BACK or self.save_database(then=self.close):
                event.ignore()
                return
        self.release_database()
        # sobra da sessao (conversao ainda em andamento) some quando as threads terminam
        self.thread_pool.waitForDone()
        if self.session is not None:
            self.session.close()
        super().closeEvent(event)
