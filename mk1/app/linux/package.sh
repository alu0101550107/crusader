#!/usr/bin/env bash
# Crusader -- genera el AppImage para Linux x86_64.
#
# Uso: ./package.sh <carpeta de build> <carpeta de salida>
#
# El AppImage solo funciona en sistemas con una glibc igual o mas nueva que la
# del que lo genera: los que se publican salen de .github/workflows/desktop.yml.
#
# Requiere qmake en el PATH (o en $QMAKE) y OpenSSL 3 instalado.

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD="$(realpath "$1")"
mkdir -p "$2"
OUT="$(realpath "$2")"
export QMAKE="${QMAKE:-$(command -v qmake)}"
QT_PLUGINS="$("$QMAKE" -query QT_INSTALL_PLUGINS)"
VERSION="$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$BUILD/CMakeCache.txt")"

# --- Herramientas, con la version y el contenido fijados ---
TOOLS="$BUILD/package-tools"
mkdir -p "$TOOLS"
fetch() {  # url sha256
  local file="$TOOLS/$(basename "$1")"
  if ! echo "$2  $file" | sha256sum --check --status 2>/dev/null; then
    curl -fsSL --retry 3 -o "$file" "$1"
    echo "$2  $file" | sha256sum --check --quiet || { sha256sum "$file" >&2; return 1; }
  fi
  chmod +x "$file"
}
fetch https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage \
  c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
fetch https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/1-alpha-20250213-1/linuxdeploy-plugin-qt-x86_64.AppImage \
  15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724
fetch https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
  2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d

# --- Contenido ---
APPDIR="$BUILD/AppDir"
rm -rf "$APPDIR"
mkdir -p "$APPDIR/usr/plugins"
# linuxdeploy-plugin-qt solo copia lo de X11.
for dir in wayland-decoration-client wayland-graphics-integration-client wayland-shell-integration; do
  cp -r "$QT_PLUGINS/$dir" "$APPDIR/usr/plugins/"
done
# Qt carga OpenSSL en tiempo de ejecucion, asi que no sale entre sus
# dependencias. Va dentro porque no todas las distribuciones traen la version 3.
library() { ldconfig -p | awk -v name="$1" '$1 == name && /x86-64/ { print $NF; exit }'; }

export PATH="$TOOLS:$PATH" APPIMAGE_EXTRACT_AND_RUN=1
export QML_SOURCES_PATHS="$HERE/../qml"
export EXTRA_PLATFORM_PLUGINS="libqwayland.so;libqoffscreen.so"
export LDAI_RUNTIME_FILE="$TOOLS/runtime-x86_64"
export LDAI_OUTPUT="$OUT/Crusader-$VERSION-x86_64.AppImage"
linuxdeploy-x86_64.AppImage --appdir "$APPDIR" \
  --executable "$BUILD/app/crusader_app" \
  --desktop-file "$HERE/crusader.desktop" \
  --icon-file "$HERE/crusader.png" \
  --library "$(library libssl.so.3)" \
  --library "$(library libcrypto.so.3)" \
  --deploy-deps-only "$APPDIR/usr/plugins/wayland-decoration-client" \
  --deploy-deps-only "$APPDIR/usr/plugins/wayland-graphics-integration-client" \
  --deploy-deps-only "$APPDIR/usr/plugins/wayland-shell-integration" \
  --plugin qt \
  --output appimage

echo "Listo: $LDAI_OUTPUT"
