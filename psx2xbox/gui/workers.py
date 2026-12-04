"""Ejecución de tareas largas en segundo plano sin congelar la interfaz.

El trabajo corre en un QThread; las señales llegan a un receptor que vive en el
hilo de la interfaz (conexión en cola), así la GUI solo se toca desde su hilo."""
import traceback
from PySide6.QtCore import QObject, QThread, Signal, Slot


class _Worker(QObject):
    log = Signal(str)
    progress = Signal(float, str)
    done = Signal(object)
    failed = Signal(str)

    def __init__(self, fn, args, cancel_flag):
        super().__init__()
        self.fn, self.args, self.cancel_flag = fn, args, cancel_flag

    @Slot()
    def run(self):
        try:
            res = self.fn(*self.args, log=self.log.emit,
                          progress=lambda p, m="": self.progress.emit(float(p), str(m)),
                          cancel=lambda: self.cancel_flag[0])
            self.done.emit(res)
        except Exception as e:  # noqa: BLE001 — se muestra al usuario
            self.log.emit(traceback.format_exc())
            self.failed.emit(str(e))


class Task(QObject):
    """Receptor en el hilo de la interfaz. Señales públicas: log, progress, done, failed."""
    log = Signal(str)
    progress = Signal(float, str)
    done = Signal(object)
    failed = Signal(str)
    finished = Signal()

    def __init__(self, fn, *args, parent=None):
        super().__init__(parent)
        self._cancel = [False]
        self.thread = QThread()
        self.worker = _Worker(fn, args, self._cancel)
        self.worker.moveToThread(self.thread)
        self.thread.started.connect(self.worker.run)
        self.worker.log.connect(self._on_log)
        self.worker.progress.connect(self._on_progress)
        self.worker.done.connect(self._on_done)
        self.worker.failed.connect(self._on_failed)
        self.thread.finished.connect(self.finished.emit)

    def cancel(self):
        self._cancel[0] = True

    def start(self):
        self.thread.start()

    @Slot(str)
    def _on_log(self, s):
        self.log.emit(s)

    @Slot(float, str)
    def _on_progress(self, p, m):
        self.progress.emit(p, m)

    @Slot(object)
    def _on_done(self, r):
        self.thread.quit()
        self.thread.wait()
        self.done.emit(r)

    @Slot(str)
    def _on_failed(self, m):
        self.thread.quit()
        self.thread.wait()
        self.failed.emit(m)
