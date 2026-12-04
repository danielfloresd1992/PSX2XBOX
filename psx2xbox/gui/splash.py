"""Pantalla de arranque con el logo, barra de carga y créditos."""
from PySide6.QtCore import Qt, QRectF, QTimer
from PySide6.QtGui import QPixmap, QPainter, QColor, QFont, QLinearGradient, QRadialGradient, QPen, QPainterPath
from PySide6.QtWidgets import QSplashScreen
from PySide6.QtSvg import QSvgRenderer

from .. import resources
from ..core.project import APP_NAME, APP_VERSION, APP_AUTHOR


class Splash(QSplashScreen):
    W, H = 720, 420

    def __init__(self):
        super().__init__(QPixmap(self.W, self.H))
        self.setWindowFlag(Qt.WindowStaysOnTopHint)
        self.setAttribute(Qt.WA_TranslucentBackground)
        self.progress = 0.0
        self.message = "Iniciando…"
        self.renderer = QSvgRenderer(resources.path("logo.svg"))
        self.phase = 0
        self.timer = QTimer(self)
        self.timer.timeout.connect(self._tick)
        self.timer.start(30)
        self._redraw()

    def _tick(self):
        self.phase = (self.phase + 1) % 1000
        self._redraw()

    def set_progress(self, p: float, msg: str):
        self.progress = max(0.0, min(1.0, p))
        self.message = msg
        self._redraw()

    def _redraw(self):
        pm = QPixmap(self.W, self.H)
        pm.fill(Qt.transparent)
        p = QPainter(pm)
        p.setRenderHint(QPainter.Antialiasing)
        # fondo con bordes redondeados
        path = QPainterPath()
        path.addRoundedRect(QRectF(4, 4, self.W - 8, self.H - 8), 26, 26)
        g = QRadialGradient(self.W * 0.78, self.H * 0.2, self.W)
        g.setColorAt(0, QColor("#1a3d1f"))
        g.setColorAt(0.5, QColor("#0b110c"))
        g.setColorAt(1, QColor("#050706"))
        p.fillPath(path, g)
        p.setPen(QPen(QColor(125, 255, 58, 150), 2.5))
        p.drawPath(path)
        # líneas de "escaneo" animadas estilo pantalla CRT
        p.setPen(QPen(QColor(125, 255, 58, 14), 1))
        off = self.phase % 6
        for y in range(10 + off, self.H - 10, 6):
            p.drawLine(20, y, self.W - 20, y)
        # logo
        self.renderer.render(p, QRectF(40, 60, 290, 290))
        # textos
        f = QFont("Orbitron", 34, QFont.Black)
        p.setFont(f)
        x0 = 360
        for text, col in (("PSX", "#d7d9de"), ("2", "#ff4d5e"), ("XBOX", "#7dff3a")):
            p.setPen(QColor(col))
            p.drawText(x0, 150, text)
            x0 += p.fontMetrics().horizontalAdvance(text) + 2
        p.setFont(QFont("Segoe UI", 12))
        p.setPen(QColor("#a7b0ba"))
        p.drawText(362, 182, "Recompilador PlayStation → Xbox clásico")
        p.setPen(QColor("#6f7a84"))
        p.setFont(QFont("Segoe UI", 10))
        p.drawText(362, 206, f"Versión {APP_VERSION}")
        # puntos de colores
        for i, c in enumerate(("#3ddc97", "#ff4d5e", "#5b8cff", "#ff7ad9")):
            p.setBrush(QColor(c))
            p.setPen(Qt.NoPen)
            p.drawEllipse(364 + i * 22, 222, 11, 11)
        # créditos
        p.setFont(QFont("Orbitron", 12, QFont.Bold))
        p.setPen(QColor("#7dff3a"))
        p.drawText(362, 290, f"Desarrollado por {APP_AUTHOR}")
        # barra de progreso
        bar = QRectF(362, 330, self.W - 362 - 40, 14)
        p.setPen(QPen(QColor("#2a4a30"), 1))
        p.setBrush(QColor("#0c110e"))
        p.drawRoundedRect(bar, 7, 7)
        if self.progress > 0:
            fill = QRectF(bar.x() + 2, bar.y() + 2, (bar.width() - 4) * self.progress, bar.height() - 4)
            lg = QLinearGradient(fill.topLeft(), fill.topRight())
            lg.setColorAt(0, QColor("#2f9e12"))
            lg.setColorAt(1, QColor("#b6ff6a"))
            p.setPen(Qt.NoPen)
            p.setBrush(lg)
            p.drawRoundedRect(fill, 5, 5)
        p.setFont(QFont("Segoe UI", 9))
        p.setPen(QColor("#8d96a0"))
        p.drawText(362, 366, self.message)
        p.end()
        self.setPixmap(pm)
