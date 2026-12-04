"""Tema visual: negro y verde neón del Xbox clásico + gris y colores de botones de la PS1."""

GREEN = "#7dff3a"
GREEN_DARK = "#2f9e12"
GREY = "#c9ccd3"
PS_GREEN = "#3ddc97"
PS_RED = "#ff4d5e"
PS_BLUE = "#5b8cff"
PS_PINK = "#ff7ad9"
BG = "#0a0d0b"
PANEL = "#121814"
PANEL2 = "#18201a"
BORDER = "#24402a"

QSS = f"""
* {{ font-family: 'Segoe UI', 'Noto Sans', 'DejaVu Sans', sans-serif; font-size: 10pt; color: #e3e6ea; }}
QMainWindow, QDialog {{ background: {BG}; }}
QWidget#central {{ background: qradialgradient(cx:0.85, cy:0.0, radius:1.2, fx:0.85, fy:0.0,
                   stop:0 #13301a, stop:0.45 {BG}, stop:1 {BG}); }}
QLabel#title {{ font-family: 'Orbitron'; font-size: 22pt; font-weight: 900; letter-spacing: 2px; }}
QLabel#subtitle {{ color: #9aa3ad; font-size: 9.5pt; }}
QLabel#h2 {{ font-family: 'Orbitron'; font-size: 12pt; font-weight: 700; color: {GREEN}; }}
QLabel#muted {{ color: #8d96a0; }}
QLabel#value {{ color: #ffffff; font-weight: 600; }}
QLabel#ok {{ color: {GREEN}; font-weight: 700; }}
QLabel#bad {{ color: {PS_RED}; font-weight: 700; }}

QFrame#card {{ background: {PANEL}; border: 1px solid {BORDER}; border-radius: 14px; }}
QFrame#drop {{ background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #141b16, stop:1 #0f1411);
               border: 2px dashed #3a6b3f; border-radius: 18px; }}
QFrame#drop[hover="true"] {{ border: 2px solid {GREEN}; background: #15261a; }}

QPushButton {{ background: {PANEL2}; border: 1px solid #2d4a33; border-radius: 9px; padding: 8px 16px; font-weight: 600; }}
QPushButton:hover {{ border-color: {GREEN}; background: #1d2b20; }}
QPushButton:pressed {{ background: #0f1a12; }}
QPushButton:disabled {{ color: #5b636b; border-color: #222; background: #101311; }}
QPushButton#primary {{ background: qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #9dff4a, stop:1 #3fbf16);
                       color: #071006; border: 1px solid #c8ff8f; font-family: 'Orbitron'; font-size: 13pt; font-weight: 900;
                       padding: 12px 24px; border-radius: 12px; }}
QPushButton#primary:hover {{ background: qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #c4ff85, stop:1 #52d926); }}
QPushButton#primary:disabled {{ background: #23321f; color: #50604a; border-color: #2d3d2a; }}
QPushButton#danger {{ border-color: #5a2a30; }}
QPushButton#danger:hover {{ border-color: {PS_RED}; }}

QTabWidget::pane {{ border: 1px solid {BORDER}; border-radius: 12px; background: {PANEL}; top: -1px; }}
QTabBar::tab {{ background: transparent; padding: 9px 13px; margin-right: 3px; border-top-left-radius: 10px;
                border-top-right-radius: 10px; color: #9aa3ad; font-weight: 600; }}
QTabBar::tab:selected {{ background: {PANEL}; color: {GREEN}; border: 1px solid {BORDER}; border-bottom: 2px solid {GREEN}; }}
QTabBar::tab:hover {{ color: #ffffff; }}

QLineEdit, QSpinBox, QComboBox, QPlainTextEdit, QTextEdit {{ background: #0c110e; border: 1px solid #2a3b2e;
    border-radius: 8px; padding: 6px 8px; selection-background-color: {GREEN_DARK}; }}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus {{ border-color: {GREEN}; }}
QComboBox::drop-down {{ border: none; width: 22px; }}
QComboBox QAbstractItemView {{ background: #0e1410; border: 1px solid {BORDER}; selection-background-color: #24502c; }}
QPlainTextEdit#log {{ font-family: 'Cascadia Mono', 'Consolas', 'DejaVu Sans Mono', monospace; font-size: 9pt; color: #b9f59a; }}

QProgressBar {{ background: #0c110e; border: 1px solid #2a3b2e; border-radius: 9px; height: 20px; text-align: center; color: #e9ffe0; font-weight: 700; }}
QProgressBar::chunk {{ border-radius: 8px; background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #2f9e12, stop:1 #9dff4a); }}

QListWidget, QTreeWidget, QTableWidget {{ background: #0c110e; border: 1px solid #22352a; border-radius: 10px; alternate-background-color: #0f1612; }}
QListWidget::item, QTreeWidget::item {{ padding: 6px; border-radius: 6px; }}
QListWidget::item:selected, QTreeWidget::item:selected, QTableWidget::item:selected {{ background: #1e4425; color: #ffffff; }}
QHeaderView::section {{ background: {PANEL2}; color: #9aa3ad; border: none; padding: 6px; font-weight: 700; }}

QCheckBox, QRadioButton {{ spacing: 8px; }}
QCheckBox::indicator, QRadioButton::indicator {{ width: 18px; height: 18px; border: 2px solid #3a5a40; background: #0c110e; }}
QCheckBox::indicator {{ border-radius: 5px; }}
QRadioButton::indicator {{ border-radius: 10px; }}
QCheckBox::indicator:checked, QRadioButton::indicator:checked {{ background: {GREEN}; border-color: #c8ff8f; }}

QScrollBar:vertical {{ background: transparent; width: 10px; margin: 2px; }}
QScrollBar::handle:vertical {{ background: #2a4a30; border-radius: 4px; min-height: 30px; }}
QScrollBar::handle:vertical:hover {{ background: {GREEN_DARK}; }}
QScrollBar::add-line, QScrollBar::sub-line {{ height: 0; }}
QScrollBar:horizontal {{ background: transparent; height: 10px; margin: 2px; }}
QScrollBar::handle:horizontal {{ background: #2a4a30; border-radius: 4px; min-width: 30px; }}

QToolTip {{ background: #101a12; color: #e3e6ea; border: 1px solid {GREEN_DARK}; padding: 6px; }}
QStatusBar {{ background: #070a08; color: #8d96a0; }}
QMessageBox {{ background: {PANEL}; }}
"""
