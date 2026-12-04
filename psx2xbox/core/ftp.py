"""Envío de builds al Xbox por FTP (servidores de UnleashX, XBMC, EvoX, Rocky5…).
En esos dashboards las unidades se ven como carpetas: /E/Games, /F/Games, etc."""
from __future__ import annotations
import ftplib
import os
import posixpath


class XboxFTP:
    def __init__(self, host: str, port: int = 21, user: str = "xbox", password: str = "xbox", timeout: int = 15):
        self.host, self.port, self.user, self.password, self.timeout = host, port, user, password, timeout
        self.ftp: ftplib.FTP | None = None

    def connect(self):
        self.ftp = ftplib.FTP()
        self.ftp.encoding = "latin-1"
        self.ftp.connect(self.host, self.port, timeout=self.timeout)
        self.ftp.login(self.user, self.password)
        self.ftp.set_pasv(True)
        return self.ftp.getwelcome()

    def close(self):
        if self.ftp:
            try:
                self.ftp.quit()
            except Exception:
                try:
                    self.ftp.close()
                except Exception:
                    pass
            self.ftp = None

    def test(self) -> str:
        """Prueba la conexión y devuelve un resumen (bienvenida + unidades)."""
        welcome = self.connect()
        try:
            try:
                drives = self.ftp.nlst("/")
            except ftplib.error_perm:
                drives = []
            drives = [posixpath.basename(d.rstrip("/")) for d in drives]
            return f"{welcome.strip()}\nRaíz: {', '.join(drives) if drives else '(vacía)'}"
        finally:
            self.close()

    def _mkdirs(self, path: str):
        parts = [p for p in path.split("/") if p]
        cur = ""
        for p in parts:
            cur += "/" + p
            try:
                self.ftp.cwd(cur)
            except ftplib.error_perm:
                try:
                    self.ftp.mkd(cur)
                except ftplib.error_perm:
                    pass

    def upload_folder(self, local_dir: str, remote_dir: str, progress=None, log=print, cancel=lambda: False) -> int:
        """Sube el contenido de local_dir a remote_dir (lo crea si hace falta).
        Las memory cards que ya existan en el Xbox NO se sobrescriben."""
        files = []
        for root, _, names in os.walk(local_dir):
            for n in names:
                full = os.path.join(root, n)
                rel = os.path.relpath(full, local_dir).replace(os.sep, "/")
                files.append((full, rel))
        total = sum(os.path.getsize(f) for f, _ in files) or 1
        sent = [0]
        self.connect()
        try:
            remote_dir = "/" + remote_dir.strip("/")
            self._mkdirs(remote_dir)
            existing = set()
            try:
                existing = {posixpath.basename(x) for x in self.ftp.nlst(remote_dir)}
            except ftplib.error_perm:
                pass
            for full, rel in files:
                if cancel():
                    raise RuntimeError("Envío cancelado")
                if rel.lower().endswith(".mcd") and posixpath.basename(rel) in existing:
                    log(f"  {rel}: ya existe en el Xbox, se conserva (partidas guardadas)")
                    sent[0] += os.path.getsize(full)
                    continue
                target = posixpath.join(remote_dir, rel)
                self._mkdirs(posixpath.dirname(target))
                log(f"  enviando {rel} ({os.path.getsize(full) // 1024} KB)")
                with open(full, "rb") as fh:
                    def cb(chunk):
                        sent[0] += len(chunk)
                        if progress:
                            progress(sent[0] / total, rel)
                        if cancel():
                            raise RuntimeError("Envío cancelado")
                    self.ftp.storbinary(f"STOR {target}", fh, blocksize=64 * 1024, callback=cb)
            if progress:
                progress(1.0, "")
            return len(files)
        finally:
            self.close()

    def upload_file(self, local_file: str, remote_dir: str, progress=None, log=print, cancel=lambda: False):
        import tempfile, shutil
        tmp = tempfile.mkdtemp()
        try:
            shutil.copy2(local_file, tmp)
            return self.upload_folder(tmp, remote_dir, progress, log, cancel)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)
