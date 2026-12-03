"""Display translations shared with the native game; never change persisted values."""
import json
import locale
from pathlib import Path
import re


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
        self.read_language()

    def read_language(self):
        system = (locale.getlocale()[0] or "en").split("_")[0]
        language = {"es": 5, "fr": 4, "it": 6}.get(system, 1)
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
        if value in self.rows:
            return self.rows[value][index]
        if index:
            for key, row in self.rows.items():
                if "{}" not in key:
                    continue
                prefix, suffix = key.split("{}")
                if len(value) >= len(prefix)+len(suffix) and value.startswith(prefix) and value.endswith(suffix):
                    return row[index].replace("{}", value[len(prefix):len(value)-len(suffix) if suffix else None])
        if len(value) > 2 and value.isupper():
            for key, row in self.rows.items():
                if key.upper() == value:
                    return row[index].upper()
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
