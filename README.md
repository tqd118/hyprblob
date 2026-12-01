# hyprblob

An elastic cursor for [Hyprland](https://hypr.land). It replaces the stock pointer with a soft blob that stretches along the direction of motion, springs back when you stop, squeezes on a click, and morphs into a different shape for every cursor type the application asks for.

![All cursor shapes at rest](assets/preview.png)

The hot spot is the centre of the body in every shape, so click accuracy does not change. When the cursor is hidden (by an app, a game, `cursor:invisible`, hide-on-typing) the blob is hidden too.

## Requirements

- **Hyprland 0.57.2** (Lua or hyprlang config). The plugin is compiled against the Hyprland ABI of the machine you build it on, so rebuild it when you upgrade Hyprland.
- Build dependencies: a C++26 compiler, CMake ≥ 3.21, pkg-config, the Hyprland development package (`hyprland.pc` and headers), `pixman-1`, `libdrm`, GLES 2/3 (`glesv2`).
- The showcase stand needs Python 3 with GTK 4 (`python-gobject` and GTK 4).

## Install

From the repository root:

```sh
./install.sh          # build Release and install
./install.sh --load   # also load it into the running session
```

The default install path is `${XDG_DATA_HOME:-~/.local/share}/hyprblob/hyprblob.so`. Use `--prefix DIR` to install `DIR/hyprblob.so` instead, and `--uninstall` to remove it. The script checks for the build dependencies, unsets a leaked `LD_LIBRARY_PATH` so CMake can find the system libraries, and does not edit your Hyprland config.

Alternatively, [hyprpm](https://wiki.hypr.land/Plugins/Using-Plugins/#hyprpm):

```sh
hyprpm add /path/to/hyprblob      # or a git URL once the repo is public
hyprpm enable hyprblob
```

### Manual build

```sh
env -u LD_LIBRARY_PATH cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
env -u LD_LIBRARY_PATH cmake --build build -j"$(nproc)"   # -> build/hyprblob.so
hyprctl plugin load "$PWD/build/hyprblob.so"
```

Load the plugin **after** the session is up (`plugin =` / `hl.plugin.load` during config parse is a no-op until the plugin exists). Unload first if you overwrite a `.so` that is already loaded (`hyprctl plugin unload` needs the same path it was loaded with).

### Autostart (Lua)

```lua
hl.exec_cmd("hyprctl plugin load ~/.local/share/hyprblob/hyprblob.so")

if hl.plugin and hl.plugin.hyprblob then
  hl.config({
    plugin = {
      hyprblob = {
        enabled = true,
        -- see hyprblob.lua.example for every key
      },
    },
  })
end

hl.bind("SUPER + B", function() hl.plugin.hyprblob.toggle() end)
```

Guard the settings block with `if hl.plugin and hl.plugin.hyprblob then ... end` so the first parse (before the plugin exists) is silent. The plugin reloads the config on load, and the block is applied then.

### Autostart (hyprlang)

```ini
exec-once = hyprctl plugin load ~/.local/share/hyprblob/hyprblob.so

plugin {
  hyprblob {
    enabled = true
    # see hyprblob.conf.example for every key
  }
}

bind = SUPER, B, exec, hyprctl hyprblob toggle
```

The same settings also work from a shell: `hyprctl hyprblob toggle|on|off|status`.

## Configuration

`plugin:hyprblob:*` keys, applied on config reload, no rebuild. Defaults match the table.

| Key | Default | Meaning |
| --- | --- | --- |
| `enabled` | `true` | master switch |
| `fill_color` | `0xffffffff` | fill, `0xAARRGGBB` |
| `stroke_color` | `0xf01e1e1e` | outline, `0xAARRGGBB` |
| `stroke_width` | `1.0` | outline width in logical px (drawn inside the edge) |
| `radius` | `7` | rest radius in logical px (outer edge), so a 14 px circle |
| `max_stretch` | `3.5` | upper bound of the long-axis factor |
| `sensitivity` | `1.0` | extra stretch per 1000 px/s of smoothed speed |
| `drop` | `1.0` | shape while moving: `0` a plain ellipse, `1` a teardrop (full head at the pointer, tapered tail) |
| `taper` | `1.0` | how thin the teardrop tail gets: tail radius = width / stretch^taper |
| `squash` | `1.2` | how deep the blob squashes in the bounce after a stop: `1` is the plain spring, more is flatter |
| `thinning` | `0.05` | how much the circle narrows while stretched: `0` keeps the width, `1` keeps the area |
| `smoothing` | `60` | ms, time constant of the velocity smoothing |
| `stiffness` | `600` | motion spring stiffness |
| `damping` | `18` | motion spring damping. Roughly `2*sqrt(stiffness)` is critical (no bounce); lower bounces more |
| `shapes` | `true` | follow the requested cursor shape; `false` = always the default blob |
| `layer_crosshair` | `true` | treat a client image cursor on the layer-shell surface `selection` (slurp's region picker) as the crosshair |
| `morph_stiffness` | `420` | spring stiffness of every shape parameter. With the damping below, a transition takes ~135 ms |
| `morph_damping` | `25` | spring damping of the shape parameters (`2*sqrt(stiffness)` ≈ 41 is critical; 25 gives ~10% overshoot) |
| `wait_period` | `1600` | ms of one cycle of the `wait` shape (balls fly out, orbit once, come back) |
| `progress_period` | `1200` | ms of one revolution of the `progress` shape |
| `click_strength` | `0.25` | `0` disables; fraction the circle shrinks by on press |
| `click_duration` | `140` | ms of the click squeeze |

Full annotated copies of the defaults: [`hyprblob.lua.example`](hyprblob.lua.example), [`hyprblob.conf.example`](hyprblob.conf.example).

Debug: force a shape by name, or give control back to applications:

```sh
hyprctl hyprblob shape ew-resize
hyprctl hyprblob shape auto
```

## Supported shapes

The plugin listens to named cursor requests (`cursor-shape-v1` and Hyprland's own xcursor-style names). Anything not listed, and most client-drawn image cursors, is the default blob.

| Shape | Names (among others) | Look |
| --- | --- | --- |
| Default | `default`, `left_ptr`, `arrow`, `zoom-in`, `zoom-out`, `vertical-text`, `dnd-ask` | the resting blob |
| Text | `text`, `xterm`, `ibeam` | a vertical pill (the caret) |
| Pointer | `pointer`, `hand`, `hand1`, `hand2`, `pointing_hand` | a slightly smaller hollow ring |
| Grab / grabbing | `grab` / `openhand`, `grabbing` / `closedhand` | a rounded square; grabbing is a little tighter |
| Wait | `wait`, `watch` | five small balls fly out, orbit, and return |
| Progress | `progress`, `left_ptr_watch` | two smaller balls orbit in opposite directions |
| Not allowed | `not-allowed`, `no-drop`, `crossed_circle`, `dnd-none` | a ring with a cross inside |
| Crosshair | `crosshair`, `cross` | a thin cross |
| Move | `move`, `all-scroll`, `all-resize`, `fleur`, `size_all`, `dnd-move` | a body with four soft lobes |
| Resize, both ways | `ew-resize`, `ns-resize`, `nesw-resize`, `nwse-resize`, `col-resize`, `row-resize`, and the matching `*_side` / `*_corner` names | two chevrons |
| Resize, one way | `n-resize`, `e-resize`, `s-resize`, `w-resize`, `ne-resize`, `nw-resize`, `se-resize`, `sw-resize` | one chevron and a smaller ball on the opposite side |
| Help | `help`, `question_arrow` | the body plus a small satellite |
| Context menu | `context-menu` | the body plus three dots |
| Copy | `copy`, `dnd-copy` | the body plus a small droplet |
| Alias | `alias`, `dnd-link` | the body plus a small hollow ring |
| Cell | `cell`, `plus` | a hollow rounded square |

## Demo stand

A small GTK 4 window with a tile for every shape. Hover a tile and the compositor is asked for that cursor name, so you can flip through the morphs without hunting for UI that uses them.

```sh
python3 demo/stand.py
```

Needs GTK 4 and PyGObject.

## This plugin is vibe-coded

This plugin is vibe-coded: most of the code was written by AI agents. Expect rough edges.
