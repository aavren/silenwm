#!/usr/bin/env python3
"""GTK3 Wayland fixture with Nocturne's upstream application identity."""
import gi
gi.require_version("Gtk", "3.0")
from gi.repository import Gtk

app = Gtk.Application(application_id="io.instantos.nocturne.launcher")


def activate(application):
    window = Gtk.ApplicationWindow(application=application)
    window.set_title("nocturne launcher")
    window.set_decorated(False)
    window.set_default_size(360, 240)
    window.add(Gtk.Entry())
    window.show_all()


app.connect("activate", activate)
app.run()
