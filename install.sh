#!/usr/bin/env bash
# Build and install hyprblob. Does not edit Hyprland configuration files.
set -euo pipefail

# A leaked LD_LIBRARY_PATH (for example from an AppImage) can hide CMAKE_ROOT
# and the system compiler libraries.
unset LD_LIBRARY_PATH

usage() {
  cat <<'USAGE'
Usage: install.sh [options]

Build hyprblob in Release and install the plugin .so.

Options:
  --prefix DIR    Directory to place hyprblob.so in
                  (default: ${XDG_DATA_HOME:-$HOME/.local/share}/hyprblob)
  --load          After install, unload any already-loaded hyprblob (using
                  the path it was loaded from) and hyprctl plugin load the
                  new .so. Does not edit your config.
  --uninstall     Unload the plugin if it is loaded from the install path,
                  then remove the installed .so.
  -h, --help      Show this help.

hyprpm is an alternative if you prefer it:

  hyprpm add /path/to/hyprblob
  hyprpm enable hyprblob

This script does not edit Hyprland configuration files. After a first
install it prints Lua and hyprlang autostart snippets you can add yourself.
USAGE
}

ROOT=$(cd "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
PREFIX="${XDG_DATA_HOME:-$HOME/.local/share}/hyprblob"
DO_LOAD=0
DO_UNINSTALL=0

while [[ $# -gt 0 ]]; do
  case $1 in
    --prefix)
      if [[ $# -lt 2 ]]; then
        echo "install.sh: --prefix needs a directory" >&2
        exit 2
      fi
      PREFIX=$2
      shift 2
      ;;
    --load)
      DO_LOAD=1
      shift
      ;;
    --uninstall)
      DO_UNINSTALL=1
      shift
      ;;
    -h | --help)
      usage
      exit 0
      ;;
    *)
      echo "install.sh: unknown option: $1" >&2
      usage >&2
      exit 2
      ;;
  esac
done

if [[ $DO_LOAD -eq 1 && $DO_UNINSTALL -eq 1 ]]; then
  echo "install.sh: --load and --uninstall cannot be used together" >&2
  exit 2
fi

# Expand a leading ~, then make the prefix absolute when possible.
if [[ $PREFIX == ~* ]]; then
  PREFIX=${PREFIX/#\~/"$HOME"}
fi
if [[ -d $PREFIX ]]; then
  PREFIX=$(cd -- "$PREFIX" && pwd)
elif [[ $PREFIX != /* ]]; then
  PREFIX=$(pwd)/$PREFIX
fi

SO="$PREFIX/hyprblob.so"

need_cmd() {
  if ! command -v "$1" >/dev/null 2>&1; then
    echo "install.sh: missing dependency: $1" >&2
    exit 1
  fi
}

check_deps() {
  need_cmd cmake
  need_cmd pkg-config

  local compiler=""
  if [[ -n ${CXX:-} ]] && command -v "$CXX" >/dev/null 2>&1; then
    compiler=$CXX
  else
    local c
    for c in c++ g++ clang++; do
      if command -v "$c" >/dev/null 2>&1; then
        compiler=$c
        break
      fi
    done
  fi
  if [[ -z $compiler ]]; then
    echo "install.sh: missing dependency: a C++ compiler (c++, g++, or clang++)" >&2
    exit 1
  fi

  if ! command -v ninja >/dev/null 2>&1 && ! command -v make >/dev/null 2>&1; then
    echo "install.sh: missing dependency: ninja or make" >&2
    exit 1
  fi

  if ! pkg-config --exists hyprland; then
    echo "install.sh: missing dependency: hyprland (pkg-config 'hyprland' not found;" >&2
    echo "  install the Hyprland development package / headers)" >&2
    exit 1
  fi
}

# PID of the running Hyprland instance, if any.
hyprland_pid() {
  if [[ -z ${HYPRLAND_INSTANCE_SIGNATURE:-} || -z ${XDG_RUNTIME_DIR:-} ]]; then
    return 1
  fi
  local lock="${XDG_RUNTIME_DIR}/hypr/${HYPRLAND_INSTANCE_SIGNATURE}/hyprland.lock"
  if [[ ! -r $lock ]]; then
    return 1
  fi
  local pid
  pid=$(head -n 1 "$lock")
  if [[ ! $pid =~ ^[0-9]+$ ]]; then
    return 1
  fi
  printf '%s' "$pid"
}

# Unique pathnames of hyprblob .so files currently mapped by the compositor.
# hyprctl plugin list does not include the load path; hyprctl plugin unload
# needs the same path that was passed to plugin load.
loaded_hyprblob_paths() {
  local pid
  if ! pid=$(hyprland_pid); then
    return 0
  fi
  if [[ ! -r /proc/$pid/maps ]]; then
    return 0
  fi
  awk '
    $NF ~ /hyprblob[^[:space:]]*\.so$/ || $NF == "hyprblob.so" {
      path = $NF
      print path
    }
    $NF == "(deleted)" && $(NF - 1) ~ /hyprblob[^[:space:]]*\.so$/ {
      print $(NF - 1)
    }
  ' "/proc/${pid}/maps" | sort -u
}

hyprblob_is_loaded() {
  command -v hyprctl >/dev/null 2>&1 || return 1
  [[ -n ${HYPRLAND_INSTANCE_SIGNATURE:-} ]] || return 1
  local json
  json=$(hyprctl -j plugin list 2>/dev/null) || return 1
  # Avoid a naive substring match on other plugins.
  printf '%s' "$json" | grep -q '"name": "hyprblob"'
}

unload_path() {
  local path=$1
  echo "Unloading $path"
  if ! hyprctl plugin unload "$path"; then
    echo "install.sh: warning: failed to unload $path" >&2
    return 1
  fi
}

wait_unmapped() {
  local path=$1
  local i
  for i in $(seq 1 50); do
    path_is_mapped "$path" || return 0
    sleep 0.1
  done
  echo "install.sh: warning: $path is still mapped after unload" >&2
  return 1
}

# Unload every mapped hyprblob (needed before load, or before overwriting).
unload_all_hyprblob() {
  local path found=0
  local had_name=0
  local -a unloaded=()
  if hyprblob_is_loaded; then
    had_name=1
  fi
  while IFS= read -r path; do
    [[ -n $path ]] || continue
    found=1
    unload_path "$path" || true
    unloaded+=("$path")
  done < <(loaded_hyprblob_paths)
  if [[ $had_name -eq 1 && $found -eq 0 ]]; then
    echo "install.sh: hyprblob is loaded but its .so path could not be found;" >&2
    echo "  unload it manually with: hyprctl plugin unload <the path used at load>" >&2
    return 1
  fi
  local p
  for p in "${unloaded[@]+"${unloaded[@]}"}"; do
    wait_unmapped "$p" || true
  done
}

path_is_mapped() {
  local want=$1
  local path
  while IFS= read -r path; do
    if [[ $path == "$want" ]]; then
      return 0
    fi
  done < <(loaded_hyprblob_paths)
  return 1
}

# Paths of a loaded hyprblob that live under our install prefix.
prefix_loaded_paths() {
  local path
  while IFS= read -r path; do
    [[ -n $path ]] || continue
    case $path in
      "$PREFIX"/*)
        printf '%s\n' "$path"
        ;;
    esac
  done < <(loaded_hyprblob_paths)
}

remove_installed_sos() {
  local f
  if [[ -e $SO ]]; then
    rm -f -- "$SO"
    echo "Removed $SO"
  fi
  # Unique --load copies: hyprblob-YYYYMMDDHHMMSS-<pid>.so
  shopt -s nullglob
  for f in "$PREFIX"/hyprblob-*.so; do
    rm -f -- "$f"
    echo "Removed $f"
  done
  shopt -u nullglob
}

build_plugin() {
  local bdir="$ROOT/build"
  mkdir -p "$bdir"
  local generator=()
  if command -v ninja >/dev/null 2>&1; then
    if [[ -f $bdir/CMakeCache.txt ]] && grep -q 'CMAKE_GENERATOR:INTERNAL=Unix Makefiles' "$bdir/CMakeCache.txt"; then
      generator=()
    else
      generator=(-G Ninja)
    fi
  fi
  cmake "${generator[@]}" -S "$ROOT" -B "$bdir" -DCMAKE_BUILD_TYPE=Release
  cmake --build "$bdir" --config Release --target hyprblob
  if [[ ! -f $bdir/hyprblob.so ]]; then
    echo "install.sh: build finished but $bdir/hyprblob.so is missing" >&2
    exit 1
  fi
}

install_so() {
  mkdir -p -- "$PREFIX"
  PREFIX=$(cd -- "$PREFIX" && pwd)
  SO="$PREFIX/hyprblob.so"
  cp -f -- "$ROOT/build/hyprblob.so" "$SO"
  echo "Installed $SO"
}

# Hyprland 0.57 can SEGV in loadPluginInternal if the same .so path is
# loaded again in one session, even after a successful unload. --load
# therefore always uses a fresh unique copy under the prefix. Autostart
# snippets still point at the stable $PREFIX/hyprblob.so.
load_unique() {
  local load_so
  load_so="$PREFIX/hyprblob-$(date +%Y%m%d%H%M%S)-$$.so"
  cp -f -- "$SO" "$load_so"
  echo "Loading $load_so"
  hyprctl plugin load "$load_so"
}

print_snippets() {
  cat <<EOF

This script does not edit your Hyprland config. To load on startup, add one of:

Lua:
  hl.exec_cmd("hyprctl plugin load $SO")

hyprlang:
  exec-once = hyprctl plugin load $SO

To load it into the current session:
  $ROOT/install.sh --prefix $PREFIX --load

To remove this install:
  $ROOT/install.sh --prefix $PREFIX --uninstall
EOF
}

uninstall() {
  local path
  while IFS= read -r path; do
    [[ -n $path ]] || continue
    unload_path "$path" || true
    wait_unmapped "$path" || true
  done < <(prefix_loaded_paths)
  if [[ ! -d $PREFIX ]]; then
    echo "install.sh: nothing to remove at $SO"
    return 0
  fi
  local had=0
  if [[ -e $SO ]] || compgen -G "$PREFIX"/hyprblob-*.so >/dev/null; then
    had=1
  fi
  remove_installed_sos
  if [[ $had -eq 0 ]]; then
    echo "install.sh: nothing to remove at $SO"
  fi
  if [[ -d $PREFIX ]]; then
    rmdir -- "$PREFIX" 2>/dev/null || true
  fi
}

if [[ $DO_UNINSTALL -eq 1 ]]; then
  uninstall
  exit 0
fi

check_deps
build_plugin

if path_is_mapped "$SO" && [[ $DO_LOAD -eq 0 ]]; then
  echo "install.sh: refusing to overwrite $SO while it is loaded by Hyprland." >&2
  echo "  Re-run with --load (unloads first), or --uninstall, or a different --prefix." >&2
  exit 1
fi

if [[ $DO_LOAD -eq 1 ]]; then
  # Unload before copying, so we do not overwrite a mapped file.
  if command -v hyprctl >/dev/null 2>&1 && [[ -n ${HYPRLAND_INSTANCE_SIGNATURE:-} ]]; then
    unload_all_hyprblob || true
  else
    echo "install.sh: warning: no Hyprland session; skipping --load" >&2
    DO_LOAD=0
  fi
fi

install_so

if [[ $DO_LOAD -eq 1 ]]; then
  load_unique
fi

print_snippets
