"""Punto de entrada de PSX2XBOX: muestra la pantalla de arranque y abre la ventana principal."""
import os
import sys
import time


def main():
    # en Windows: ícono propio en la barra de tareas
    if sys.platform.startswith("win"):
        try:
            import ctypes
            ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID("raterito66.PSX2XBOX")
        except Exception:
            pass
    from PySide6.QtCore import QCoreApplication, Qt
    from PySide6.QtGui import QFontDatabase, QIcon
    from PySide6.QtWidgets import QApplication

    QCoreApplication.setOrganizationName("raterito66")
    QCoreApplication.setApplicationName("PSX2XBOX")
    app = QApplication(sys.argv)
    # diálogos estándar de Qt en español
    from PySide6.QtCore import QTranslator, QLibraryInfo, QLocale
    trs = []
    for name in ("qtbase_es", "qt_es"):
        tr = QTranslator(app)
        if tr.load(name, QLibraryInfo.path(QLibraryInfo.TranslationsPath)):
            app.installTranslator(tr)
            trs.append(tr)
    from . import resources
    QFontDatabase.addApplicationFont(resources.path("Orbitron.ttf"))
    app.setWindowIcon(QIcon(resources.path("psx2xbox.ico")))
    from .gui import theme
    app.setStyleSheet(theme.QSS)

    from .gui.splash import Splash
    splash = Splash()
    splash.show()
    app.processEvents()
    steps = [("Cargando el traductor MIPS → C…", "psx2xbox.core.codegen"),
             ("Cargando lector de discos…", "psx2xbox.core.disc"),
             ("Verificando el compilador integrado…", "psx2xbox.core.toolchain"),
             ("Preparando la interfaz…", "psx2xbox.gui.main_window")]
    import importlib
    for n, (msg, mod) in enumerate(steps):
        splash.set_progress(n / len(steps), msg)
        app.processEvents()
        importlib.import_module(mod)
        for _ in range(12):           # pequeña pausa para que se vea la animación
            time.sleep(0.03)
            app.processEvents()
    splash.set_progress(1.0, "¡Listo!")
    app.processEvents()
    from .gui.main_window import MainWindow
    w = MainWindow()
    if os.environ.get("PSX2XBOX_SCREENSHOT"):
        return w, splash, app
    time.sleep(0.25)
    w.show()
    splash.finish(w)
    # archivos pasados por línea de comandos (o "abrir con…")
    files = [a for a in sys.argv[1:] if os.path.isfile(a)]
    if files:
        w.add_files(files)
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
