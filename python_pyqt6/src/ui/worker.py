# Trabalho de banco fora da thread da tela: a tarefa roda no QThreadPool e o resultado, o erro e o progresso voltam
# por sinal (MainWindow._run)

import time
from typing import Callable

from PyQt6.QtCore import QObject, QRunnable, pyqtSignal


def paced(emit: Callable[[int, int, str], None], clock: Callable[[], float] = time.monotonic) -> Callable[[int, int, str], None]:
    """No maximo um aviso de andamento a cada 200 ms (5 por segundo, como o Go), sempre o primeiro e o ultimo: cada
    aviso redesenha a barra de baixo na thread da tela, e um por tabela a ocupa sem mostrar nada a mais."""
    last: float | None = None

    def progress(done: int, total: int, text: str) -> None:
        nonlocal last
        now = clock()
        if done > 1 and (total == 0 or done < total) and last is not None and now - last < 0.2:
            return
        last = now
        emit(done, total, text)

    return progress


class WorkerSignals(QObject):
    success = pyqtSignal(int, object)
    error = pyqtSignal(int, str)
    progress = pyqtSignal(int, int, str)
    finished = pyqtSignal()


class DatabaseWorker(QRunnable):
    # request_id volta junto com o resultado para descartar respostas antigas
    # task recebe a funcao de progresso (feitas, total, texto), que chega a UI por sinal
    def __init__(self, request_id: int, task: Callable[[Callable[[int, int, str], None]], object]):
        super().__init__()
        self.request_id = request_id
        self.task = task
        self.signals = WorkerSignals()

    def run(self) -> None:
        try:
            result = self.task(paced(self.signals.progress.emit))
        except Exception as exc:  # borda da thread: todo erro vai para quem pediu (sinal error), nunca se perde
            self.signals.error.emit(self.request_id, str(exc) or type(exc).__name__)
        else:
            self.signals.success.emit(self.request_id, result)
        finally:
            self.signals.finished.emit()
