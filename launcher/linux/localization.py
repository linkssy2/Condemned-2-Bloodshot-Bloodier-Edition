"""Display translations shared with the native game; never change persisted values."""
import json
import locale
from pathlib import Path
import re


# The install location picker is specific to the standalone Linux launcher.
# Keep these strings available with the existing Russian pack.
LOCATION_TEXT = {
    "Install location": ("Ruta de instalación", "Emplacement du jeu", "Percorso di installazione", "Папка установки"),
    "Choose a drive or game folder": ("Elige una unidad o carpeta del juego", "Choisissez un disque ou un dossier de jeu",
                                      "Scegli un'unità o una cartella di gioco", "Выберите диск или папку игры"),
    "Use folder": ("Usar carpeta", "Utiliser ce dossier", "Usa cartella", "Выбрать папку"),
    "Use default": ("Usar ubicación predeterminada", "Par défaut", "Usa predefinita", "По умолчанию"),
    "Browse…": ("Examinar…", "Parcourir…", "Sfoglia…", "Обзор…"),
    "Reconnect": ("Volver a conectar", "Reconnecter", "Riconnetti", "Подключить снова"),
    "Available space": ("Espacio disponible", "Espace disponible", "Spazio disponibile", "Свободно"),
    "Existing installation": ("Instalación existente", "Installation existante", "Installazione esistente", "Игра уже установлена"),
    "New installation": ("Nueva instalación", "Nouvelle installation", "Nuova installazione", "Новая установка"),
    "The launcher will reopen. Existing files and saves stay in their current folder.": (
        "El lanzador se volverá a abrir. Los archivos y partidas guardadas permanecerán en su carpeta actual.",
        "Le lanceur va redémarrer. Vos fichiers et sauvegardes resteront dans leur dossier actuel.",
        "Il programma di avvio si riaprirà. I file e i salvataggi rimarranno nella cartella attuale.",
        "Лаунчер перезапустится. Файлы и сохранения останутся в текущей папке."),
    "Reconnect the drive or choose another folder.": (
        "Vuelve a conectar la unidad o elige otra carpeta.", "Reconnectez le disque ou choisissez un autre dossier.",
        "Ricollega l'unità o scegli un'altra cartella.", "Подключите диск снова или выберите другую папку."),
    "Install folder unavailable": ("Carpeta de instalación no disponible", "Dossier d’installation inaccessible",
                                   "Cartella di installazione non disponibile", "Папка установки недоступна"),
}


class Localization:
    def __init__(self, root, catalog=None):
        self.root = Path(root)
        if catalog is None:
            catalog = Path(__file__).with_name("ui_text.inc")
            if not catalog.is_file():
                catalog = Path(__file__).parents[2] / "src/common/ui_text.inc"
        self.rows = {}
        for line in Path(catalog).read_text(encoding="utf-8").splitlines():
            if line.startswith("{"):
                row = json.loads("[" + line.rstrip(",")[1:-1] + "]")
                self.rows[row[0]] = row
        self.language = 1
        self.labels = {}
        self.tooltips = {}
        self.pack_stamp = None
        self.russian = {}
        self.read_language()

    def read_language(self):
        system = (locale.getlocale()[0] or "en").split("_")[0]
        language = {"es": 5, "fr": 4, "it": 6}.get(system, 1)
        pack = self.root / "launcher/russian/active.json"
        try:
            info = pack.stat()
            if info.st_mtime_ns != self.pack_stamp:
                content = json.loads(pack.read_bytes()) if info.st_size <= 1048576 else {}
                self.russian = content["ui"] if isinstance(content, dict) and isinstance(content.get("ui"), dict) else {}
                self.pack_stamp = info.st_mtime_ns
            if self.russian:
                language = 1
        except (OSError, ValueError):
            self.pack_stamp = None
            self.russian = {}
        file = self.root / "game/settings.toml"
        if not file.is_file():
            file = self.root / "settings.toml"
        try:
            if file.is_file() and file.stat().st_size <= 1048576:
                for line in file.read_text(encoding="utf-8").splitlines():
                    if line.lstrip().startswith("["):
                        break
                    match = re.fullmatch(r"\s*language\s*=\s*(\d+)\s*(?:#.*)?", line)
                    if match and int(match[1]):
                        value = int(match[1])
                        language = value if value in (4, 5, 6) else 1
        except (OSError, UnicodeError):
            return
        self.language = language

    def text(self, value):
        index = {5: 1, 4: 2, 6: 3}.get(self.language, 0)
        if self.russian and not index and value in self.russian:
            return self.russian[value]
        if (index or self.russian) and value in LOCATION_TEXT:
            return LOCATION_TEXT[value][index - 1]
        if value in self.rows:
            return self.rows[value][index]
        if index or self.russian:
            for key, row in self.rows.items():
                if "{}" not in key:
                    continue
                prefix, suffix = key.split("{}")
                if len(value) >= len(prefix)+len(suffix) and value.startswith(prefix) and value.endswith(suffix):
                    return self.text(key).replace("{}", value[len(prefix):len(value)-len(suffix) if suffix else None])
        if len(value) > 2 and value.isupper():
            for key, row in self.rows.items():
                if key.upper() == value:
                    return self.text(key).upper()
        return value

    def refresh(self, widget, Gtk):
        if hasattr(widget, "get_tooltip_text"):
            current = widget.get_tooltip_text()
            source, shown = self.tooltips.get(widget, (current, current))
            if current != shown:
                source = current
            translated = self.text(source) if source else source
            if translated != current:
                widget.set_tooltip_text(translated)
            self.tooltips[widget] = (source, translated)
        if isinstance(widget, Gtk.Label):
            current = widget.get_text()
            source, shown = self.labels.get(widget, (current, current))
            if current != shown:
                source = current
            translated = self.text(source)
            if translated != current:
                widget.set_text(translated)
            self.labels[widget] = (source, translated)
        if isinstance(widget, Gtk.Container):
            for child in widget.get_children():
                self.refresh(child, Gtk)
