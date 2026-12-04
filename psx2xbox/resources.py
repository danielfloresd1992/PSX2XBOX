"""Rutas a los recursos (logo, fuente, ícono) tanto en desarrollo como instalado."""
import os

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "assets")


def path(name: str) -> str:
    return os.path.join(HERE, name)
