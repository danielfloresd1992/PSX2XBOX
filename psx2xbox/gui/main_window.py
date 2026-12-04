"""Ventana principal de PSX2XBOX."""
from __future__ import annotations
import os
import sys
import subprocess

from PySide6.QtCore import Qt, QSettings, QSize, QUrl
from PySide6.QtGui import QIcon, QPixmap, QDesktopServices, QFont, QColor, QPainter
from PySide6.QtSvgWidgets import QSvgWidget
from PySide6.QtWidgets import (
    QMainWindow, QWidget, QFrame, QLabel, QPushButton, QVBoxLayout, QHBoxLayout, QGridLayout, QFormLayout,
    QTabWidget, QListWidget, QListWidgetItem, QTreeWidget, QTreeWidgetItem, QTableWidget, QTableWidgetItem,
    QComboBox, QLineEdit, QSpinBox, QCheckBox, QRadioButton, QButtonGroup, QProgressBar, QPlainTextEdit,
    QFileDialog, QMessageBox, QSplitter, QHeaderView, QAbstractItemView, QSizePolicy, QStatusBar,
)

from .. import resources
from ..core import project as P
from ..core.disc import DISC_EXTS
from ..core.toolchain import find_toolchain
from ..core.ftp import XboxFTP
from .workers import Task
from . import theme

FILTER = "Juegos de PS1 (*.cue *.bin *.img *.iso *.mdf *.mds *.ccd *.ecm *.pbp *.chd *.zip *.exe *.psx);;Todos los archivos (*)"

PRESETS = {
    "Clásico (recomendado)": dict(P.DEFAULT_CONTROLS),
    "Gatillos = L1/R1, Blanco/Negro = L2/R2": {**P.DEFAULT_CONTROLS, "l1": "LT", "r1": "RT", "l2": "BLANCO", "r2": "NEGRO"},
    "Disposición japonesa (○ confirma)": {**P.DEFAULT_CONTROLS, "circulo": "A", "cruz": "B"},
}


def card() -> QFrame:
    f = QFrame()
    f.setObjectName("card")
    return f


def h2(text: str) -> QLabel:
    l = QLabel(text)
    l.setObjectName("h2")
    return l


def muted(text: str) -> QLabel:
    l = QLabel(text)
    l.setObjectName("muted")
    l.setWordWrap(True)
    return l


class DropZone(QFrame):
    """Zona para arrastrar y soltar discos de PS1."""

    def __init__(self, on_files):
        super().__init__()
        self.setObjectName("drop")
        self.on_files = on_files
        self.setAcceptDrops(True)
        self.setMinimumHeight(190)
        lay = QVBoxLayout(self)
        lay.setAlignment(Qt.AlignCenter)
        icon = QSvgWidget(resources.path("logo.svg"))
        icon.setFixedSize(84, 84)
        lay.addWidget(icon, 0, Qt.AlignCenter)
        t = QLabel("Arrastra aquí tus juegos de PS1")
        t.setStyleSheet("font-family: Orbitron; font-size: 12pt; font-weight: 800; color: #e9ffe0;")
        lay.addWidget(t, 0, Qt.AlignCenter)
        s = muted(".cue .bin .img .iso .mdf .ccd .ecm .pbp .chd .zip .exe — cualquier región")
        s.setAlignment(Qt.AlignCenter)
        lay.addWidget(s)
        b = QPushButton("Buscar archivos…")
        b.clicked.connect(self.browse)
        lay.addWidget(b, 0, Qt.AlignCenter)

    def browse(self):
        files, _ = QFileDialog.getOpenFileNames(self, "Elegir juegos de PS1", QSettings().value("last_open_dir", ""), FILTER)
        if files:
            QSettings().setValue("last_open_dir", os.path.dirname(files[0]))
            self.on_files(files)

    def _set_hover(self, v):
        self.setProperty("hover", "true" if v else "false")
        self.style().unpolish(self)
        self.style().polish(self)

    def dragEnterEvent(self, e):
        if e.mimeData().hasUrls():
            e.acceptProposedAction()
            self._set_hover(True)

    def dragLeaveEvent(self, e):
        self._set_hover(False)

    def dropEvent(self, e):
        self._set_hover(False)
        files = []
        for u in e.mimeData().urls():
            p = u.toLocalFile()
            if os.path.isdir(p):
                for root, _, names in os.walk(p):
                    for n in names:
                        if os.path.splitext(n)[1].lower() in DISC_EXTS:
                            files.append(os.path.join(root, n))
            elif p:
                files.append(p)
        # si hay .cue, ignorar sus .bin (se abren a través del .cue)
        cues = {os.path.splitext(f)[0].lower() for f in files if f.lower().endswith(".cue")}
        files = [f for f in files if not (f.lower().endswith(".bin") and os.path.splitext(f)[0].lower() in cues)]
        if files:
            self.on_files(files)


class MainWindow(QMainWindow):
    def __init__(self):
        super().__init__()
        self.settings = QSettings()
        self.games: dict[str, P.GameInfo] = {}      # ruta -> información
        self.status: dict[str, str] = {}
        self.last_build: dict | None = None
        self.task: Task | None = None
        self.setWindowTitle(f"{P.APP_NAME} {P.APP_VERSION} — desarrollado por {P.APP_AUTHOR}")
        self.setWindowIcon(QIcon(resources.path("psx2xbox.ico")))
        self.resize(1280, 820)
        self.setMinimumSize(1060, 680)

        central = QWidget()
        central.setObjectName("central")
        self.setCentralWidget(central)
        root = QVBoxLayout(central)
        root.setContentsMargins(18, 14, 18, 10)
        root.setSpacing(12)
        root.addLayout(self._header())

        split = QSplitter(Qt.Horizontal)
        split.addWidget(self._left_panel())
        self.tabs = QTabWidget()
        self.tabs.addTab(self._tab_game(), "🎮  Juego")
        self.tabs.addTab(self._tab_controls(), "🕹  Controles")
        self.tabs.addTab(self._tab_build(), "⚙  Compilar")
        self.tabs.addTab(self._tab_ftp(), "📡  Enviar (FTP)")
        self.tabs.addTab(self._tab_assets(), "🖼  Recursos")
        self.tabs.addTab(self._tab_toolchain(), "🔧  Toolchain")
        self.tabs.addTab(self._tab_about(), "★  Créditos")
        split.addWidget(self.tabs)
        split.setSizes([360, 920])
        split.setChildrenCollapsible(False)
        root.addWidget(split, 1)

        sb = QStatusBar()
        self.setStatusBar(sb)
        sb.showMessage(f"Listo — {P.APP_NAME} desarrollado por {P.APP_AUTHOR}")
        self.refresh_toolchain()
        self._update_buttons()

    # ================================================================ cabecera
    def _header(self):
        lay = QHBoxLayout()
        logo = QSvgWidget(resources.path("logo.svg"))
        logo.setFixedSize(64, 64)
        lay.addWidget(logo)
        col = QVBoxLayout()
        col.setSpacing(0)
        t = QLabel('<span style="color:#d7d9de">PSX</span><span style="color:#ff4d5e">2</span>'
                   '<span style="color:#7dff3a">XBOX</span>')
        t.setObjectName("title")
        col.addWidget(t)
        s = QLabel(f"Recompilador PlayStation → Xbox clásico  ·  desarrollado por <b style='color:#7dff3a'>{P.APP_AUTHOR}</b>")
        s.setObjectName("subtitle")
        col.addWidget(s)
        lay.addLayout(col)
        lay.addStretch(1)
        dots = QHBoxLayout()
        for c in (theme.PS_GREEN, theme.PS_RED, theme.PS_BLUE, theme.PS_PINK):
            d = QLabel()
            d.setFixedSize(12, 12)
            d.setStyleSheet(f"background:{c}; border-radius:6px;")
            dots.addWidget(d)
        lay.addLayout(dots)
        lay.addSpacing(16)
        self.tc_pill = QLabel("Compilador: …")
        self.tc_pill.setStyleSheet("padding:6px 12px; border-radius:12px; background:#121814; border:1px solid #24402a;")
        lay.addWidget(self.tc_pill)
        return lay

    # ================================================================ izquierda
    def _left_panel(self):
        w = QWidget()
        lay = QVBoxLayout(w)
        lay.setContentsMargins(0, 0, 8, 0)
        lay.addWidget(DropZone(self.add_files))
        lay.addWidget(h2("Juegos cargados"))
        self.game_list = QListWidget()
        self.game_list.setIconSize(QSize(28, 28))
        self.game_list.currentItemChanged.connect(lambda *_: self.show_game())
        lay.addWidget(self.game_list, 1)
        row = QHBoxLayout()
        self.btn_remove = QPushButton("Quitar")
        self.btn_remove.setObjectName("danger")
        self.btn_remove.clicked.connect(self.remove_game)
        self.btn_build_all = QPushButton("Compilar todos")
        self.btn_build_all.clicked.connect(lambda: self.start_build(all_games=True))
        row.addWidget(self.btn_remove)
        row.addStretch(1)
        row.addWidget(self.btn_build_all)
        lay.addLayout(row)
        return w

    # ================================================================ pestañas
    def _tab_game(self):
        w = QWidget()
        lay = QVBoxLayout(w)
        c = card()
        g = QGridLayout(c)
        g.setContentsMargins(18, 16, 18, 16)
        g.setHorizontalSpacing(18)
        g.addWidget(h2("Información del juego"), 0, 0, 1, 4)
        self.f = {}
        fields = [("id", "ID del disco"), ("region", "Región"), ("exe", "Ejecutable"), ("size", "Tamaño del código"),
                  ("entry", "Punto de entrada"), ("files", "Archivos en el disco"), ("image", "Imagen"),
                  ("funcs", "Funciones encontradas"), ("cov", "Cobertura del análisis"), ("warn", "Avisos")]
        for k, (key, label) in enumerate(fields):
            r, col = 1 + k // 2, (k % 2) * 2
            g.addWidget(muted(label), r, col)
            v = QLabel("—")
            v.setObjectName("value")
            v.setTextInteractionFlags(Qt.TextSelectableByMouse)
            v.setWordWrap(True)
            self.f[key] = v
            g.addWidget(v, r, col + 1)
        g.addWidget(muted("Título en el Xbox"), 7, 0)
        self.title_edit = QLineEdit()
        self.title_edit.setMaxLength(40)
        self.title_edit.setPlaceholderText("Nombre con el que aparecerá en el dashboard")
        self.title_edit.textEdited.connect(self._title_changed)
        g.addWidget(self.title_edit, 7, 1, 1, 3)
        lay.addWidget(c)
        lay.addWidget(h2("Contenido del disco"))
        self.tree = QTreeWidget()
        self.tree.setHeaderLabels(["Archivo", "Tamaño", "Tipo"])
        self.tree.header().setSectionResizeMode(0, QHeaderView.Stretch)
        self.tree.setAlternatingRowColors(True)
        lay.addWidget(self.tree, 1)
        return w

    def _tab_controls(self):
        w = QWidget()
        lay = QVBoxLayout(w)
        top = QHBoxLayout()
        top.addWidget(h2("Mando del Xbox → botones de PS1"))
        top.addStretch(1)
        top.addWidget(QLabel("Preset:"))
        self.preset = QComboBox()
        self.preset.addItems(list(PRESETS))
        self.preset.activated.connect(lambda: self._load_controls(PRESETS[self.preset.currentText()]))
        top.addWidget(self.preset)
        lay.addLayout(top)
        lay.addWidget(muted("La configuración se guarda por juego y viaja dentro del build como controles.ini, "
                            "que también puedes editar después en el disco duro del Xbox."))
        self.ctl_table = QTableWidget(len(P.PS_BUTTONS), 2)
        self.ctl_table.setHorizontalHeaderLabels(["Botón de PlayStation", "Botón del Xbox"])
        self.ctl_table.horizontalHeader().setSectionResizeMode(QHeaderView.Stretch)
        self.ctl_table.verticalHeader().setVisible(False)
        self.ctl_table.setSelectionMode(QAbstractItemView.NoSelection)
        self.ctl_combos = {}
        ps_colors = {"cruz": theme.PS_BLUE, "circulo": theme.PS_RED, "cuadrado": theme.PS_PINK, "triangulo": theme.PS_GREEN}
        for r, (key, label) in enumerate(P.PS_BUTTONS):
            it = QTableWidgetItem(label)
            it.setFlags(Qt.ItemIsEnabled)
            if key in ps_colors:
                it.setForeground(QColor(ps_colors[key]))
                f = it.font(); f.setBold(True); it.setFont(f)
            self.ctl_table.setItem(r, 0, it)
            cb = QComboBox()
            cb.addItems(P.XBOX_BUTTONS)
            cb.currentTextChanged.connect(self._controls_changed)
            self.ctl_combos[key] = cb
            self.ctl_table.setCellWidget(r, 1, cb)
            self.ctl_table.setRowHeight(r, 36)
        lay.addWidget(self.ctl_table, 1)
        c = card()
        form = QFormLayout(c)
        form.setContentsMargins(16, 12, 16, 12)
        self.stick_dpad = QCheckBox("Usar también el stick izquierdo como cruceta")
        self.stick_dpad.toggled.connect(self._controls_changed)
        form.addRow(self.stick_dpad)
        self.exit_combo = QLineEdit()
        self.exit_combo.textEdited.connect(self._controls_changed)
        form.addRow("Volver al dashboard:", self.exit_combo)
        self.mc1 = QLineEdit("memcard1.mcd")
        self.mc2 = QLineEdit("memcard2.mcd")
        self.mc1.textEdited.connect(self._controls_changed)
        self.mc2.textEdited.connect(self._controls_changed)
        form.addRow("Memory card 1 (en el disco duro):", self.mc1)
        form.addRow("Memory card 2 (en el disco duro):", self.mc2)
        lay.addWidget(c)
        self._loading_controls = False
        self._load_controls(P.DEFAULT_CONTROLS)
        return w

    def _tab_build(self):
        w = QWidget()
        lay = QVBoxLayout(w)
        c = card()
        g = QGridLayout(c)
        g.setContentsMargins(18, 16, 18, 16)
        g.addWidget(h2("Formato de salida"), 0, 0, 1, 3)
        self.fmt_group = QButtonGroup(self)
        self.fmt_xbe = QRadioButton("Carpeta con default.xbe")
        self.fmt_iso = QRadioButton("Imagen ISO del Xbox (XISO)")
        self.fmt_both = QRadioButton("Ambas")
        for k, b in enumerate((self.fmt_xbe, self.fmt_iso, self.fmt_both)):
            self.fmt_group.addButton(b, k)
            g.addWidget(b, 1, k)
        fmt = int(self.settings.value("format", 2))
        self.fmt_group.button(fmt).setChecked(True)
        self.fmt_group.idClicked.connect(lambda i: self.settings.setValue("format", i))
        self.chk_assets = QCheckBox("Extraer también texturas (PNG) y sonidos (WAV/MIDI) del disco")
        self.chk_assets.setChecked(self.settings.value("extract_assets", "false") == "true")
        self.chk_assets.toggled.connect(lambda v: self.settings.setValue("extract_assets", "true" if v else "false"))
        g.addWidget(self.chk_assets, 2, 0, 1, 3)
        self.chk_ftp = QCheckBox("Enviar al Xbox por FTP al terminar")
        self.chk_ftp.setChecked(self.settings.value("auto_ftp", "false") == "true")
        self.chk_ftp.toggled.connect(lambda v: self.settings.setValue("auto_ftp", "true" if v else "false"))
        g.addWidget(self.chk_ftp, 3, 0, 1, 3)
        lay.addWidget(c)
        row = QHBoxLayout()
        self.btn_build = QPushButton("COMPILAR PARA XBOX")
        self.btn_build.setObjectName("primary")
        self.btn_build.setMinimumHeight(56)
        self.btn_build.clicked.connect(lambda: self.start_build(all_games=False))
        row.addWidget(self.btn_build, 1)
        self.btn_cancel = QPushButton("Cancelar")
        self.btn_cancel.setObjectName("danger")
        self.btn_cancel.setEnabled(False)
        self.btn_cancel.clicked.connect(self.cancel_task)
        row.addWidget(self.btn_cancel)
        self.btn_open_out = QPushButton("Abrir carpeta del build")
        self.btn_open_out.setEnabled(False)
        self.btn_open_out.clicked.connect(lambda: self.open_path(self.last_build["out"]) if self.last_build else None)
        row.addWidget(self.btn_open_out)
        lay.addLayout(row)
        self.progress = QProgressBar()
        self.progress.setRange(0, 1000)
        self.progress.setFormat("%p %")
        lay.addWidget(self.progress)
        self.progress_label = muted("")
        lay.addWidget(self.progress_label)
        self.log = QPlainTextEdit()
        self.log.setObjectName("log")
        self.log.setReadOnly(True)
        self.log.setMaximumBlockCount(5000)
        lay.addWidget(self.log, 1)
        return w

    def _tab_ftp(self):
        w = QWidget()
        lay = QVBoxLayout(w)
        c = card()
        form = QFormLayout(c)
        form.setContentsMargins(18, 16, 18, 16)
        form.addRow(h2("Conexión con tu Xbox"))
        form.addRow(muted("El Xbox debe tener un dashboard con FTP activo (UnleashX, XBMC, EvoX, Rocky5…). "
                          "Mira su dirección IP en la configuración de red del dashboard."))
        s = self.settings
        self.ftp_host = QLineEdit(s.value("ftp/host", "192.168.1.100"))
        self.ftp_port = QSpinBox(); self.ftp_port.setRange(1, 65535); self.ftp_port.setValue(int(s.value("ftp/port", 21)))
        self.ftp_user = QLineEdit(s.value("ftp/user", "xbox"))
        self.ftp_pass = QLineEdit(s.value("ftp/pass", "xbox")); self.ftp_pass.setEchoMode(QLineEdit.Password)
        self.ftp_path = QLineEdit(s.value("ftp/path", "/E/Games/{titulo}"))
        self.ftp_iso_path = QLineEdit(s.value("ftp/iso_path", "/F/ISOs"))
        form.addRow("IP del Xbox:", self.ftp_host)
        form.addRow("Puerto:", self.ftp_port)
        form.addRow("Usuario:", self.ftp_user)
        form.addRow("Contraseña:", self.ftp_pass)
        form.addRow("Carpeta para el XBE:", self.ftp_path)
        form.addRow("Carpeta para las ISO:", self.ftp_iso_path)
        form.addRow(muted("{titulo} se reemplaza por el título del juego. Las memory cards que ya estén en el Xbox no se sobrescriben."))
        for wdg in (self.ftp_host, self.ftp_user, self.ftp_pass, self.ftp_path, self.ftp_iso_path):
            wdg.editingFinished.connect(self._save_ftp)
        self.ftp_port.valueChanged.connect(self._save_ftp)
        lay.addWidget(c)
        row = QHBoxLayout()
        b = QPushButton("Probar conexión")
        b.clicked.connect(self.ftp_test)
        row.addWidget(b)
        self.btn_ftp_send = QPushButton("Enviar último build")
        self.btn_ftp_send.clicked.connect(lambda: self.ftp_send(self.last_build))
        row.addWidget(self.btn_ftp_send)
        b2 = QPushButton("Enviar otra carpeta…")
        b2.clicked.connect(self.ftp_send_other)
        row.addWidget(b2)
        row.addStretch(1)
        lay.addLayout(row)
        self.ftp_progress = QProgressBar()
        self.ftp_progress.setRange(0, 1000)
        lay.addWidget(self.ftp_progress)
        self.ftp_log = QPlainTextEdit()
        self.ftp_log.setObjectName("log")
        self.ftp_log.setReadOnly(True)
        lay.addWidget(self.ftp_log, 1)
        return w

    def _tab_assets(self):
        w = QWidget()
        lay = QVBoxLayout(w)
        top = QHBoxLayout()
        top.addWidget(h2("Texturas y sonidos del disco"))
        top.addStretch(1)
        self.btn_extract = QPushButton("Extraer recursos…")
        self.btn_extract.clicked.connect(self.extract_assets)
        top.addWidget(self.btn_extract)
        self.btn_open_assets = QPushButton("Abrir carpeta")
        self.btn_open_assets.setEnabled(False)
        self.assets_dest = None
        self.btn_open_assets.clicked.connect(lambda: self.open_path(self.assets_dest) if self.assets_dest else None)
        top.addWidget(self.btn_open_assets)
        lay.addLayout(top)
        lay.addWidget(muted("Busca texturas TIM, sonidos VAG/VAB, audio XA y música SEQ, también dentro de archivos "
                            "empaquetados. Las texturas se guardan en PNG, los sonidos en WAV y la música en MIDI."))
        self.assets_summary = QLabel("")
        self.assets_summary.setObjectName("value")
        lay.addWidget(self.assets_summary)
        self.tex_grid = QListWidget()
        self.tex_grid.setViewMode(QListWidget.IconMode)
        self.tex_grid.setIconSize(QSize(96, 96))
        self.tex_grid.setGridSize(QSize(124, 130))
        self.tex_grid.setResizeMode(QListWidget.Adjust)
        self.tex_grid.setMovement(QListWidget.Static)
        self.tex_grid.itemDoubleClicked.connect(lambda it: self.open_path(it.data(Qt.UserRole)))
        lay.addWidget(self.tex_grid, 1)
        return w

    def _tab_toolchain(self):
        w = QWidget()
        lay = QVBoxLayout(w)
        lay.addWidget(h2("Compilador integrado"))
        lay.addWidget(muted("PSX2XBOX trae su propio compilador: LLVM/clang para Pentium III, el enlazador lld-link, "
                            "las librerías de nxdk (SDL2, libc, kernel del Xbox) y las herramientas cxbe y extract-xiso. "
                            "No hace falta instalar nada más."))
        c = card()
        self.tc_grid = QGridLayout(c)
        self.tc_grid.setContentsMargins(18, 16, 18, 16)
        lay.addWidget(c)
        row = QHBoxLayout()
        b = QPushButton("Volver a verificar")
        b.clicked.connect(self.refresh_toolchain)
        row.addWidget(b)
        b2 = QPushButton("Usar otra carpeta de toolchain…")
        b2.clicked.connect(self.choose_toolchain)
        row.addWidget(b2)
        row.addStretch(1)
        lay.addLayout(row)
        lay.addStretch(1)
        return w

    def _tab_about(self):
        w = QWidget()
        lay = QHBoxLayout(w)
        logo = QSvgWidget(resources.path("logo.svg"))
        logo.setFixedSize(260, 260)
        lay.addWidget(logo, 0, Qt.AlignTop)
        col = QVBoxLayout()
        t = QLabel('<span style="color:#d7d9de">PSX</span><span style="color:#ff4d5e">2</span>'
                   '<span style="color:#7dff3a">XBOX</span>')
        t.setObjectName("title")
        col.addWidget(t)
        col.addWidget(QLabel(f"<b>Versión {P.APP_VERSION}</b>"))
        by = QLabel(f"Desarrollado por <b style='color:#7dff3a; font-size:14pt'>{P.APP_AUTHOR}</b>")
        col.addWidget(by)
        txt = muted(
            "Traduce el código MIPS R3000A de los juegos de PlayStation a C y lo compila como ejecutable nativo "
            "para el Xbox original (Pentium III 733 MHz), junto con un runtime que emula la GPU, el GTE, los DMA, "
            "el mando y la memory card.\n\n"
            "Estado: CPU, GTE, GPU (dibujada por la NV2A del Xbox), CD-ROM (lectura de datos desde disco.bin), "
            "mando y memory card funcionan. El sonido (SPU, CD-DA y XA) y los videos (MDEC) son la siguiente fase, "
            "por lo que muchos juegos comerciales todavía no se ven ni suenan completos.\n\n"
            "Usa solo discos y BIOS que hayas extraído de tus propias copias, y no distribuyas los builds de juegos comerciales.\n\n"
            "Componentes de terceros: nxdk (MIT y otras licencias libres), LLVM/clang (Apache 2.0 con excepción LLVM), "
            "SDL2 (zlib), cxbe y extract-xiso (licencias libres), Qt for Python (LGPL), fuente Orbitron (SIL OFL). "
            "PlayStation y Xbox son marcas de sus respectivos dueños; este proyecto no está afiliado a ellos.")
        col.addWidget(txt)
        col.addStretch(1)
        lay.addLayout(col, 1)
        return w

    # ================================================================ juegos
    def add_files(self, files):
        for f in files:
            if f in self.games or self.task:
                continue
            self.run_task(P.load_game_and_analyze if hasattr(P, "load_game_and_analyze") else _load_and_analyze, f,
                          on_done=lambda info, f=f: self._game_loaded(f, info), label=f"Leyendo {os.path.basename(f)}")
            # se cargan de a uno: el resto queda en cola
            self._pending = [x for x in files if x != f and x not in self.games]
            return

    def _game_loaded(self, path, info: P.GameInfo):
        self.games[path] = info
        saved_title = self.settings.value(f"title/{info.game_id}")
        if saved_title:
            info.title = saved_title
        it = QListWidgetItem(QIcon(resources.path("logo_64.png")), f"{info.game_id}\n{info.title}")
        it.setData(Qt.UserRole, path)
        it.setSizeHint(QSize(0, 52))
        self.game_list.addItem(it)
        self.game_list.setCurrentItem(it)
        pend = getattr(self, "_pending", [])
        self._pending = []
        if pend:
            self.add_files(pend)

    def remove_game(self):
        it = self.game_list.currentItem()
        if not it or self.task:
            return
        path = it.data(Qt.UserRole)
        info = self.games.pop(path, None)
        if info:
            info.disc.close()
        self.game_list.takeItem(self.game_list.row(it))
        self.show_game()

    def current(self) -> P.GameInfo | None:
        it = self.game_list.currentItem()
        return self.games.get(it.data(Qt.UserRole)) if it else None

    def show_game(self):
        info = self.current()
        self._update_buttons()
        if not info:
            for v in self.f.values():
                v.setText("—")
            self.tree.clear()
            self.title_edit.clear()
            return
        d = info.disc
        st = info.analysis.stats if info.analysis else {}
        img = os.path.basename(d.source_path)
        if d.sectors:
            img += f"  ({d.sectors.sector_size} bytes/sector)"
        vals = {
            "id": info.game_id, "region": info.region, "exe": d.boot_path, "size": f"{info.exe_size // 1024} KB",
            "entry": f"0x{info.exe.pc:08X}", "files": str(info.files), "image": img,
            "funcs": f"{st.get('funciones', '—')} funciones / {st.get('instrucciones', '—')} instrucciones",
            "cov": f"{st.get('cobertura', 0):.1f} % del ejecutable" if st else "—",
            "warn": "; ".join(info.analysis.warnings) if info.analysis and info.analysis.warnings else "ninguno",
        }
        for k, v in vals.items():
            self.f[k].setText(v)
        self.title_edit.setText(info.title)
        self.tree.clear()
        dirs = {"": self.tree.invisibleRootItem()}
        for fe in sorted(d.files, key=lambda x: x.path):
            parent_path = os.path.dirname(fe.path).strip("/")
            parent = dirs.get(parent_path, self.tree.invisibleRootItem())
            name = os.path.basename(fe.path)
            if fe.is_dir:
                kind = "carpeta"
            elif d.boot_path and fe.path.strip("/").upper() == d.boot_path.strip("/").upper():
                kind = "Ejecutable PS1 (arranque)"
            elif fe.xa:
                kind = "audio/video XA"
            else:
                kind = os.path.splitext(name)[1].upper().strip(".") or "archivo"
            item = QTreeWidgetItem(parent, [name, "" if fe.is_dir else f"{fe.size / 1024:.1f} KB", kind])
            if fe.is_dir:
                dirs[fe.path.strip("/")] = item
        self.tree.expandToDepth(0)
        saved = self.settings.value(f"controls/{info.game_id}")
        self._load_controls(dict(saved) if saved else P.DEFAULT_CONTROLS)

    def _title_changed(self, text):
        info = self.current()
        if info:
            info.title = text
            self.settings.setValue(f"title/{info.game_id}", text)
            it = self.game_list.currentItem()
            it.setText(f"{info.game_id}\n{text}")

    # ================================================================ controles
    def _load_controls(self, ctl):
        self._loading_controls = True
        for key, cb in self.ctl_combos.items():
            cb.setCurrentText(ctl.get(key, P.DEFAULT_CONTROLS[key]))
        self.stick_dpad.setChecked(str(ctl.get("stick_izquierdo_como_dpad", "si")).lower() in ("si", "sí", "1", "true"))
        self.exit_combo.setText(ctl.get("salir", P.DEFAULT_CONTROLS["salir"]))
        self.mc1.setText(ctl.get("memcard1", "memcard1.mcd"))
        self.mc2.setText(ctl.get("memcard2", "memcard2.mcd"))
        self._loading_controls = False
        self._controls_changed()

    def controls(self) -> dict:
        c = {k: cb.currentText() for k, cb in self.ctl_combos.items()}
        c["stick_izquierdo_como_dpad"] = "si" if self.stick_dpad.isChecked() else "no"
        c["salir"] = self.exit_combo.text().strip() or P.DEFAULT_CONTROLS["salir"]
        c["memcard1"] = self.mc1.text().strip() or "memcard1.mcd"
        c["memcard2"] = self.mc2.text().strip() or "memcard2.mcd"
        return c

    def _controls_changed(self, *_):
        if self._loading_controls:
            return
        info = self.current()
        if info:
            self.settings.setValue(f"controls/{info.game_id}", self.controls())

    # ================================================================ compilación
    def start_build(self, all_games=False):
        targets = list(self.games.values()) if all_games else ([self.current()] if self.current() else [])
        if not targets or self.task:
            return
        tc = find_toolchain(self.settings.value("toolchain_dir") or None)
        if not tc.ok:
            QMessageBox.warning(self, "Compilador incompleto",
                                "Falta algún componente del compilador integrado:\n\n• " + "\n• ".join(tc.problems()) +
                                "\n\nRevisa la pestaña «Compilador».")
            return
        from PySide6.QtCore import QStandardPaths
        docs = QStandardPaths.writableLocation(QStandardPaths.DocumentsLocation) or os.path.expanduser("~")
        start = self.settings.value("out_dir", os.path.join(docs, "PSX2XBOX Builds"))
        os.makedirs(start, exist_ok=True) if not os.path.exists(start) and start.startswith(docs) else None
        out = QFileDialog.getExistingDirectory(self, "¿Dónde quieres guardar los builds para el Xbox?", start)
        if not out:
            return
        self.settings.setValue("out_dir", out)
        fid = self.fmt_group.checkedId()
        jobs = []
        for info in targets:
            ctl = self.settings.value(f"controls/{info.game_id}") or P.DEFAULT_CONTROLS
            ctl = dict(ctl)
            jobs.append((info, P.BuildOptions(out_root=out, make_xbe=fid in (0, 2), make_iso=fid in (1, 2),
                                              extract_assets=self.chk_assets.isChecked(), title=info.title,
                                              controls=ctl, memcard1=ctl.get("memcard1", "memcard1.mcd"),
                                              memcard2=ctl.get("memcard2", "memcard2.mcd"),
                                              toolchain_dir=self.settings.value("toolchain_dir") or None)))
        self.tabs.setCurrentIndex(2)
        self.log.clear()

        def run(log, progress, cancel):
            results = []
            for n, (info, opts) in enumerate(jobs):
                log(f"══════ [{n + 1}/{len(jobs)}] {info.game_id} — {opts.title} ══════")
                r = P.build_game(info, opts, log=log,
                                 progress=lambda p, m: progress((n + p) / len(jobs), f"{info.game_id}: {m}"), cancel=cancel)
                results.append(r)
            return results

        self.run_task(run, on_done=self._build_done, label="Compilando")

    def _build_done(self, results):
        self.last_build = results[-1] if results else None
        self.btn_open_out.setEnabled(bool(self.last_build))
        names = "\n".join(f"• {r['title']}: {r['out']}" for r in results)
        self.statusBar().showMessage("Build terminado ✔", 10000)
        if self.chk_ftp.isChecked():
            self.ftp_send_many(results)
        else:
            QMessageBox.information(self, "¡Listo!", f"Build terminado:\n\n{names}\n\nCopia la carpeta del juego a "
                                    "E:\\Games\\ en tu Xbox (o usa la pestaña «Enviar al Xbox»).")

    # ================================================================ recursos
    def extract_assets(self):
        info = self.current()
        if not info or self.task:
            return
        if info.disc.sectors is None:
            QMessageBox.information(self, "Recursos", "Este juego se cargó como ejecutable suelto: no hay disco del que extraer recursos.")
            return
        start = self.settings.value("assets_dir", self.settings.value("out_dir", os.path.expanduser("~")))
        out = QFileDialog.getExistingDirectory(self, "¿Dónde guardar las texturas y sonidos?", start)
        if not out:
            return
        self.settings.setValue("assets_dir", out)
        dest = os.path.join(out, f"{P.safe_name(info.game_id)}_recursos")
        from ..core.assets import extract_all
        self.tabs.setCurrentIndex(4)

        def run(log, progress, cancel):
            return dest, extract_all(info.disc, dest, log=log, progress=progress, cancel=cancel)

        self.run_task(run, on_done=self._assets_done, label="Extrayendo recursos")

    def _assets_done(self, res):
        dest, counts = res
        self.assets_summary.setText(f"{counts['texturas']} texturas · {counts['sonidos']} sonidos · "
                                    f"{counts['audio_xa']} pistas XA · {counts['musica']} secuencias MIDI")
        self.btn_open_assets.setEnabled(True)
        self.assets_dest = dest
        self.tex_grid.clear()
        tex = os.path.join(dest, "texturas")
        for n in sorted(os.listdir(tex))[:600]:
            p = os.path.join(tex, n)
            pm = QPixmap(p)
            if pm.isNull():
                continue
            pm = pm.scaled(96, 96, Qt.KeepAspectRatio, Qt.FastTransformation)
            it = QListWidgetItem(QIcon(pm), os.path.splitext(n)[0][-18:])
            it.setData(Qt.UserRole, p)
            self.tex_grid.addItem(it)

    # ================================================================ FTP
    def _save_ftp(self):
        s = self.settings
        s.setValue("ftp/host", self.ftp_host.text().strip())
        s.setValue("ftp/port", self.ftp_port.value())
        s.setValue("ftp/user", self.ftp_user.text())
        s.setValue("ftp/pass", self.ftp_pass.text())
        s.setValue("ftp/path", self.ftp_path.text().strip())
        s.setValue("ftp/iso_path", self.ftp_iso_path.text().strip())

    def _ftp(self) -> XboxFTP:
        self._save_ftp()
        return XboxFTP(self.ftp_host.text().strip(), self.ftp_port.value(), self.ftp_user.text(), self.ftp_pass.text())

    def ftp_test(self):
        if self.task:
            return
        x = self._ftp()
        self.ftp_log.appendPlainText(f"Conectando con {x.host}:{x.port}…")

        def run(log, progress, cancel):
            return x.test()

        self.run_task(run, on_done=lambda r: (self.ftp_log.appendPlainText("✔ Conexión correcta\n" + r),
                                              QMessageBox.information(self, "FTP", "Conexión correcta con el Xbox.")),
                      label="Probando FTP", log_widget=self.ftp_log, bar=self.ftp_progress)

    def ftp_send(self, build):
        if not build:
            QMessageBox.information(self, "FTP", "Todavía no hay ningún build en esta sesión. Compila un juego "
                                    "primero o usa «Enviar otra carpeta…».")
            return
        self.ftp_send_many([build])

    def ftp_send_many(self, builds):
        if self.task:
            return
        x = self._ftp()
        tmpl = self.ftp_path.text().strip() or "/E/Games/{titulo}"
        iso_dir = self.ftp_iso_path.text().strip() or "/F/ISOs"
        self.tabs.setCurrentIndex(3)

        def run(log, progress, cancel):
            n = 0
            for b in builds:
                if b.get("xbe_dir"):
                    remote = tmpl.replace("{titulo}", b["title"])
                    log(f"Enviando {b['title']} → {remote}")
                    x.upload_folder(b["xbe_dir"], remote, progress=progress, log=log, cancel=cancel)
                    n += 1
                if b.get("iso"):
                    log(f"Enviando ISO → {iso_dir}")
                    x.upload_file(b["iso"], iso_dir, progress=progress, log=log, cancel=cancel)
                    n += 1
            return n

        self.run_task(run, on_done=lambda n: QMessageBox.information(self, "FTP", "Envío al Xbox completado ✔"),
                      label="Enviando al Xbox", log_widget=self.ftp_log, bar=self.ftp_progress)

    def ftp_send_other(self):
        d = QFileDialog.getExistingDirectory(self, "Carpeta del juego (con default.xbe)", self.settings.value("out_dir", ""))
        if d:
            self.ftp_send_many([{"xbe_dir": d, "title": os.path.basename(d), "iso": None}])

    # ================================================================ toolchain
    def choose_toolchain(self):
        d = QFileDialog.getExistingDirectory(self, "Carpeta 'toolchain'", self.settings.value("toolchain_dir", ""))
        if d:
            self.settings.setValue("toolchain_dir", d)
            self.refresh_toolchain()

    def refresh_toolchain(self):
        tc = find_toolchain(self.settings.value("toolchain_dir") or None)
        while self.tc_grid.count():
            it = self.tc_grid.takeAt(0)
            if it.widget():
                it.widget().deleteLater()
        rows = [("clang (compilador C → Pentium III)", tc.clang), ("lld-link (enlazador)", tc.lld_link),
                ("Librerías nxdk (SDL2, libc, kernel)", os.path.join(tc.nxdk, "lib", "libSDL2.lib") if tc.nxdk else ""),
                ("cxbe (genera el XBE)", tc.cxbe), ("extract-xiso (genera la ISO)", tc.xiso)]
        for r, (name, path) in enumerate(rows):
            ok = bool(path) and os.path.isfile(path)
            st = QLabel("✔" if ok else "✘")
            st.setObjectName("ok" if ok else "bad")
            self.tc_grid.addWidget(st, r, 0)
            self.tc_grid.addWidget(QLabel(name), r, 1)
            pl = muted(path or "no encontrado")
            pl.setTextInteractionFlags(Qt.TextSelectableByMouse)
            self.tc_grid.addWidget(pl, r, 2)
        self.tc_grid.setColumnStretch(2, 1)
        if tc.ok:
            self.tc_pill.setText("●  Compilador listo")
            self.tc_pill.setStyleSheet("padding:6px 12px; border-radius:12px; background:#10240f; border:1px solid #3fbf16; color:#9dff4a; font-weight:700;")
        else:
            self.tc_pill.setText("●  Compilador incompleto")
            self.tc_pill.setStyleSheet("padding:6px 12px; border-radius:12px; background:#2a1014; border:1px solid #ff4d5e; color:#ff8a96; font-weight:700;")

    # ================================================================ tareas
    def run_task(self, fn, *args, on_done=None, label="", log_widget=None, bar=None):
        log_widget = log_widget or self.log
        bar = bar or self.progress
        t = Task(fn, *args, parent=self)
        self.task = t
        t.log.connect(log_widget.appendPlainText)
        t.progress.connect(lambda p, m: (bar.setValue(int(p * 1000)), self.progress_label.setText(m)))
        bar.setValue(0)

        def finished_ok(res):
            self.task = None
            self._update_buttons()
            self.statusBar().showMessage(f"{label}: completado ✔", 8000)
            bar.setValue(1000)
            if on_done:
                on_done(res)

        def finished_err(msg):
            self.task = None
            self._update_buttons()
            self._pending = []
            log_widget.appendPlainText(f"✘ Error: {msg}")
            QMessageBox.critical(self, "Error", msg[:1500])

        t.done.connect(finished_ok)
        t.failed.connect(finished_err)
        self.statusBar().showMessage(label + "…")
        self._update_buttons()
        t.start()

    def cancel_task(self):
        if self.task:
            self.task.cancel()
            self.log.appendPlainText("Cancelando…")

    def _update_buttons(self):
        busy = self.task is not None
        has = self.current() is not None
        self.btn_build.setEnabled(has and not busy)
        self.btn_build_all.setEnabled(len(self.games) > 1 and not busy)
        self.btn_remove.setEnabled(has and not busy)
        self.btn_cancel.setEnabled(busy)
        self.btn_extract.setEnabled(has and not busy)

    def open_path(self, path):
        QDesktopServices.openUrl(QUrl.fromLocalFile(path))

    def closeEvent(self, e):
        if self.task:
            if QMessageBox.question(self, "Salir", "Hay una tarea en curso. ¿Salir de todos modos?") != QMessageBox.Yes:
                e.ignore()
                return
            self.task.cancel()
        for info in self.games.values():
            info.disc.close()
        e.accept()


def _load_and_analyze(path, log, progress, cancel):
    info = P.load_game(path, log=log, progress=lambda p: progress(p * 0.3, "Leyendo disco"))
    progress(0.4, "Analizando código")
    P.analyze(info, log=log)
    progress(1.0, "Listo")
    return info
