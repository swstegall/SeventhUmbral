#!/usr/bin/env bash
# Builds the Windows XP (x86) release of the launcher into dist/.
# Run it from a host with Docker: it builds docker/Dockerfile and re-runs itself inside.
#
#   SU_BUILD_DIR  build tree, relative to the repository root (default build/xp)
#   SU_IMAGE      tag for the build image (default seventhumbral-xp-build)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${SU_BUILD_DIR:-build/xp}"

if [ "${SU_IN_CONTAINER:-}" != "1" ]; then
	IMAGE="${SU_IMAGE:-seventhumbral-xp-build}"
	docker build -t "$IMAGE" "$ROOT/docker"
	exec docker run --rm --init --user "$(id -u):$(id -g)" \
		-e SU_IN_CONTAINER=1 -e SU_BUILD_DIR="$BUILD" -e HOME=/tmp \
		-v "$ROOT:/src" "$IMAGE" bash /src/tools/build-release.sh
fi

cd "$ROOT"
export PYTHONDONTWRITEBYTECODE=1

echo "== Checker self test"
python3 tools/test_check_xp_compat.py

echo "== Build"
cmake -S . -B "$BUILD" -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/toolchain-i686-w64-mingw32.cmake" \
	-DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD"

echo "== Windows XP compatibility"
python3 tools/check_xp_compat.py "$BUILD/Launcher.exe"

echo "== Package"
VERSION="$(sed -n 's/^#define APP_VERSIONSTR _T("\([^"]*\)").*/\1/p' launcher/AppDef.h)"
[ -n "$VERSION" ] || { echo "APP_VERSIONSTR not found in launcher/AppDef.h" >&2; exit 1; }

DIST="$ROOT/dist"
STAGE="$DIST/SeventhUmbralLauncher"
ZIP="SeventhUmbralLauncher-$VERSION-xp-x86.zip"
rm -rf "$DIST"
mkdir -p "$STAGE/licenses"
cp "$BUILD/Launcher.exe" launcher/changelog.html launcher/servers.xml "$STAGE/"

# CRLF so XP's Notepad can read them.
text() { local out="$1"; shift; sed 's/\r*$/\r/' "$@" > "$out"; }
text "$STAGE/License.txt" License.txt
# Everything under licenses/ is linked into Launcher.exe.
license() { local name="$1"; shift; text "$STAGE/licenses/$name.txt" "$@"; }
license Play-Framework "$BUILD/framework/License.txt"
license Boost "$BUILD/_deps/boost-src/LICENSE_1_0.txt"
license zlib "$BUILD/_deps/zlib-src/LICENSE"
license mbedTLS "$BUILD/_deps/mbedtls-src/LICENSE"
license mingw-w64-runtime "$BUILD/_deps/mingww64-src/COPYING.MinGW-w64-runtime/COPYING.MinGW-w64-runtime.txt"
license winpthreads "$BUILD/_deps/mingww64-src/mingw-w64-libraries/winpthreads/COPYING"
# libgcc and libstdc++: Debian's notice (with the Runtime Library Exception) and the GPL it refers to.
license GCC-runtime /usr/share/doc/gcc-mingw-w64-base/copyright /usr/share/common-licenses/GPL-3

makensis -V2 -DSTAGE_DIR="$STAGE" -DOUT_DIR="$DIST" launcher/installer.nsi
INSTALLER="sumlauncher-$VERSION.exe"
python3 tools/check_xp_compat.py "$DIST/$INSTALLER"

cd "$DIST"
zip -qr "$ZIP" SeventhUmbralLauncher
sha256sum "$ZIP" "$INSTALLER" > SHA256SUMS.txt

echo "== Done"
ls -l "$DIST/$ZIP" "$DIST/$INSTALLER" "$DIST/SHA256SUMS.txt"
cat SHA256SUMS.txt
