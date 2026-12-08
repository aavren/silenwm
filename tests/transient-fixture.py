#!/usr/bin/env python3
"""A real XDG toplevel and modal transient for the window stacking smoke test."""
import gi
gi.require_version("Gtk", "3.0")
from gi.repository import GLib, Gtk

parent = Gtk.Window(title="SilenWM floating probe")
parent.set_default_size(360, 240)
parent.connect("destroy", Gtk.main_quit)
parent.show_all()


def show_dialog():
    dialog = Gtk.Dialog(title="SilenWM transient probe", transient_for=parent, modal=True)
    dialog.set_default_size(220, 130)
    dialog.show_all()
    return False


GLib.timeout_add(200, show_dialog)
Gtk.main()
