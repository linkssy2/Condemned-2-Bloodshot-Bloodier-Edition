import tempfile
import unittest
from pathlib import Path
from localization import Localization


class LocalizationTests(unittest.TestCase):
    def test_saved_language_and_fallback(self):
        with tempfile.TemporaryDirectory() as folder:
            root=Path(folder)
            (root/"game").mkdir()
            local=Localization(root)
            for language, play in [(5,"Jugar"),(4,"Jouer"),(6,"Gioca"),(1,"Play")]:
                (root/"game/settings.toml").write_text(f"language = {language}\n[other]\nlanguage = 99\n")
                local.read_language()
                self.assertEqual(local.text("Play"),play)
                self.assertEqual(local.text("85% / user-profile-123"),"85% / user-profile-123")
                self.assertEqual(local.text("READY"),local.text("Ready").upper())
            for row in local.rows.values():
                self.assertEqual(len(row),4)
                self.assertTrue(all(row))

    def test_reversible_display_without_changing_source(self):
        class Label:
            def __init__(self): self.value="Play"
            def get_text(self): return self.value
            def set_text(self,value): self.value=value
        class Container: pass
        class Gtk: pass
        Gtk.Label, Gtk.Container=Label,Container
        with tempfile.TemporaryDirectory() as folder:
            local=Localization(folder);widget=Label()
            for language, expected in [(5,"Jugar"),(4,"Jouer"),(6,"Gioca"),(1,"Play")]:
                local.language=language;local.refresh(widget,Gtk)
                self.assertEqual(widget.value,expected)
            widget.value="Try again";local.language=5;local.refresh(widget,Gtk)
            self.assertEqual(widget.value,"Reintentar")

if __name__=="__main__": unittest.main()
