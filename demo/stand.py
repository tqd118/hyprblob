#!/usr/bin/env python3
"""hyprblob showcase stand: hover a tile and the cursor switches to that shape.

GTK4 asks the compositor for named cursors through cursor-shape-v1, which is exactly
what hyprblob listens to. Run: python3 demo/stand.py
"""
import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Gdk", "4.0")
from gi.repository import Gdk, Gtk  # noqa: E402

SECTIONS = [
  ("Basics", [
    ("default", "Default", "the resting blob"),
    ("text", "Text", "squeezes into a caret"),
    ("pointer", "Pointer", "hollows into a ring"),
    ("help", "Help", "a tiny satellite"),
    ("context-menu", "Context menu", "three dots pop out"),
    ("cell", "Cell", "hollow rounded square"),
  ]),
  ("Busy", [
    ("wait", "Wait", "five drops orbit and come home"),
    ("progress", "Progress", "two moons spin around"),
    ("not-allowed", "Not allowed", "ring with a cross"),
  ]),
  ("Grab & drag", [
    ("grab", "Grab", "rounded square"),
    ("grabbing", "Grabbing", "same, a bit tighter"),
    ("move", "Move", "four soft lobes"),
    ("copy", "Copy", "a droplet sticks to it"),
    ("alias", "Alias", "a little ring sticks to it"),
    ("crosshair", "Crosshair", "precise cross"),
  ]),
  ("Resize, both ways", [
    ("ew-resize", "↔ ew", "splits into two chevrons"),
    ("ns-resize", "↕ ns", ""),
    ("nesw-resize", "⤢ nesw", ""),
    ("nwse-resize", "⤡ nwse", ""),
    ("col-resize", "col", ""),
    ("row-resize", "row", ""),
  ]),
  ("Resize, one way", [
    ("n-resize", "n", "one chevron, one dot"),
    ("e-resize", "e", ""),
    ("s-resize", "s", ""),
    ("w-resize", "w", ""),
    ("ne-resize", "ne", ""),
    ("nw-resize", "nw", ""),
    ("se-resize", "se", ""),
    ("sw-resize", "sw", ""),
  ]),
]

CSS = """
window { background: #1f1f28; color: #dcd7ba; }
.title { font-size: 26px; font-weight: 800; color: #dcd7ba; }
.subtitle { font-size: 13px; color: #727169; }
.section { font-size: 12px; font-weight: 700; color: #7e9cd8; letter-spacing: 2px; margin-top: 10px; }
.tile { background: #2a2a37; border-radius: 16px; border: 1px solid #363646; min-width: 150px; min-height: 92px; }
.tile:hover { background: #363646; border-color: #7e9cd8; }
.name { font-size: 15px; font-weight: 700; }
.css { font-family: monospace; font-size: 11px; color: #98bb6c; }
.hint { font-size: 11px; color: #727169; }
"""


def tile(css_name, label, hint):
  box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=3)
  box.add_css_class("tile")
  box.set_valign(Gtk.Align.FILL)
  inner = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=3, margin_top=14,
                  margin_bottom=14, margin_start=16, margin_end=16)
  name = Gtk.Label(label=label, xalign=0)
  name.add_css_class("name")
  code = Gtk.Label(label=css_name, xalign=0)
  code.add_css_class("css")
  inner.append(name)
  inner.append(code)
  if hint:
    h = Gtk.Label(label=hint, xalign=0, wrap=True, max_width_chars=22)
    h.add_css_class("hint")
    inner.append(h)
  box.append(inner)
  box.set_cursor(Gdk.Cursor.new_from_name(css_name, None))
  return box


def build(app):
  prov = Gtk.CssProvider()
  prov.load_from_string(CSS)
  Gtk.StyleContext.add_provider_for_display(Gdk.Display.get_default(), prov,
                                            Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION)
  win = Gtk.ApplicationWindow(application=app, title="hyprblob stand")
  win.set_default_size(1100, 820)
  root = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=8, margin_top=28,
                 margin_bottom=28, margin_start=32, margin_end=32)
  t = Gtk.Label(label="hyprblob", xalign=0)
  t.add_css_class("title")
  s = Gtk.Label(xalign=0, wrap=True,
                label="A liquid cursor for Hyprland. One shader, one set of springs: "
                      "hover any tile and the blob morphs into that cursor shape.")
  s.add_css_class("subtitle")
  root.append(t)
  root.append(s)
  for title, items in SECTIONS:
    sec = Gtk.Label(label=title.upper(), xalign=0)
    sec.add_css_class("section")
    root.append(sec)
    flow = Gtk.FlowBox(selection_mode=Gtk.SelectionMode.NONE, row_spacing=10,
                       column_spacing=10, homogeneous=True, max_children_per_line=8)
    for it in items:
      flow.append(tile(*it))
    root.append(flow)
  scroll = Gtk.ScrolledWindow(child=root)
  win.set_child(scroll)
  win.present()


if __name__ == "__main__":
  app = Gtk.Application(application_id="dev.tqd118.hyprblob.stand")
  app.connect("activate", build)
  app.run(None)
