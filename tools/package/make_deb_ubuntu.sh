#!/usr/bin/env bash
# Build the SDR-Tiouner Ubuntu package: build-linux/sdr-tiouner_<version>_amd64.deb (+ .sha256).
# Runs on Ubuntu x86-64 (a PC, a virtual machine or WSL). The package fits the Ubuntu version it was built on.
#   bash tools/package/make_deb_ubuntu.sh --deps    once: install what is needed to build (asks for the password)
#   bash tools/package/make_deb_ubuntu.sh           build, run the two receiver tests, make the package
set -euo pipefail
export LC_ALL=C.UTF-8
cd "$(dirname "$0")/../.."

if [ "${1:-}" = "--deps" ]; then
  sudo apt-get update
  sudo apt-get install -y build-essential cmake ninja-build pkg-config curl dpkg-dev \
    libhackrf-dev libusb-1.0-0-dev libssl-dev libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev ffmpeg
  exit 0
fi

[ "$(dpkg --print-architecture)" = amd64 ] || { echo "This script makes the 64-bit Intel/AMD (amd64) package only."; exit 1; }
VERSION=$(sed -n 's/^#define SDR_TIOUNER_VERSION "\(.*\)"/\1/p' app/version.h | tr -d '\r')
[ -n "$VERSION" ] || { echo "No version found in app/version.h"; exit 1; }
BUILD=build-linux
MTX_VERSION=v1.21.2   # the same MediaMTX as in the Windows package
MTX_FILE=mediamtx_${MTX_VERSION}_linux_amd64.tar.gz
MTX_SHA256=121be6e00397e473a95d83c75f4fcd3819a6af3b0e1a50889cba43ab4fab6a27

cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release -DDECT2_BUILD_TESTS=ON -DDECT2_WITH_SOAPY=OFF
cmake --build "$BUILD" --target onair_multi test_multi_receiver test_auto_monitor
ctest --test-dir "$BUILD" -R '^(multi_receiver|auto_monitor)$' --output-on-failure

mkdir -p "$BUILD/cache"
if [ ! -f "$BUILD/cache/$MTX_FILE" ]; then
  curl -fL -o "$BUILD/cache/$MTX_FILE.part" "https://github.com/bluenviron/mediamtx/releases/download/$MTX_VERSION/$MTX_FILE"
  mv "$BUILD/cache/$MTX_FILE.part" "$BUILD/cache/$MTX_FILE"
fi
echo "$MTX_SHA256  $BUILD/cache/$MTX_FILE" | sha256sum -c -

# the package tree is made on the Linux file system: on a Windows drive (WSL) the file permissions would be lost
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
ROOT="$WORK/root"
DOC="$ROOT/usr/share/doc/sdr-tiouner"
install -d -m 755 "$ROOT/DEBIAN" "$ROOT/opt/sdr-tiouner" "$ROOT/usr/bin" "$ROOT/usr/share/applications" \
  "$ROOT/usr/share/icons/hicolor/256x256/apps" "$DOC" "$WORK/mtx"
# text files may have Windows line ends in a checkout made on Windows
text() { tr -d '\r' < "$1" > "$2"; chmod "$3" "$2"; }

install -m 755 "$BUILD/onair_multi" "$ROOT/opt/sdr-tiouner/SDR-Tiouner"
strip "$ROOT/opt/sdr-tiouner/SDR-Tiouner"
tar -xzf "$BUILD/cache/$MTX_FILE" -C "$WORK/mtx"
install -m 755 "$WORK/mtx/mediamtx" "$ROOT/opt/sdr-tiouner/mediamtx"
# the clean settings of the source tree, taken from git so that local changes to the file never reach a package
git show HEAD:multi-receiver.ini | tr -d '\r' > "$ROOT/opt/sdr-tiouner/multi-receiver.ini"
chmod 644 "$ROOT/opt/sdr-tiouner/multi-receiver.ini"
# the "Tested radios" page the program serves
install -d -m 755 "$ROOT/opt/sdr-tiouner/tested-devices"
text docs/tested-devices/index.html "$ROOT/opt/sdr-tiouner/tested-devices/index.html" 644
install -m 644 docs/tested-devices/*.jpg docs/tested-devices/*.png "$ROOT/opt/sdr-tiouner/tested-devices/"
text packaging/linux/sdr-tiouner "$ROOT/usr/bin/sdr-tiouner" 755
text packaging/linux/sdr-tiouner.desktop "$ROOT/usr/share/applications/sdr-tiouner.desktop" 644
install -m 644 packaging/linux/sdr-tiouner.png "$ROOT/usr/share/icons/hicolor/256x256/apps/sdr-tiouner.png"
text UBUNTU.md "$DOC/README.md" 644
text LICENSE "$DOC/LICENSE.txt" 644
text packaging/linux/SOURCE-OFFER.txt "$DOC/SOURCE-OFFER.txt" 644
text third_party/bootstrap/LICENSE "$DOC/Bootstrap-LICENSE.txt" 644
text "$WORK/mtx/LICENSE" "$DOC/MediaMTX-LICENSE.txt" 644

# --- dependencies: the linked libraries are read from the program; those it loads while running are listed here
mkdir -p "$WORK/shlibs/debian"
touch "$WORK/shlibs/debian/control"
LINKED=$(cd "$WORK/shlibs" && dpkg-shlibdeps -O "$ROOT/opt/sdr-tiouner/SDR-Tiouner" | sed -n 's/^shlibs:Depends=//p')
[ -n "$LINKED" ] || { echo "Could not read the library dependencies"; exit 1; }
# library package names differ between Ubuntu versions: take the first one this system offers
pick() {
  local p policy
  for p in "$@"; do
    # no pipe into grep -q here: it stops reading early, and with pipefail that counts as a failure
    policy=$(apt-cache policy "$p")
    if grep -q 'Candidate: [^(]' <<< "$policy"; then echo "$p"; return 0; fi
  done
  echo "WARNING: this Ubuntu offers none of: $*" >&2
}
ALSA=$(pick libasound2t64 libasound2)
[ -n "$ALSA" ] || { echo "No ALSA library package: no sound possible"; exit 1; }
RADIOS=""
for names in "librtlsdr2 librtlsdr0" "libairspy0" "libairspyhf1 libairspyhf0" "libiio0 libiio1" \
             "liblimesuite23.11-1 liblimesuite22.09-1" "libbladerf2"; do
  found=$(pick $names)
  if [ -n "$found" ]; then RADIOS="${RADIOS:+$RADIOS, }$found"; fi
done

cat > "$ROOT/DEBIAN/control" <<EOF
Package: sdr-tiouner
Version: $VERSION
Architecture: amd64
Maintainer: HB9IIU <119613286+HB9IIU@users.noreply.github.com>
Installed-Size: $(du -sk --exclude=DEBIAN "$ROOT" | cut -f1)
Depends: $LINKED, ffmpeg, xdg-utils, $ALSA
Recommends: $RADIOS
Section: hamradio
Priority: optional
Homepage: https://github.com/HB9IIU/SDR-Tiouner
Description: multi-channel QO-100 DATV receiver
 One software defined radio receives several DVB-S and DVB-S2 channels at
 once; picture and sound are watched in the web browser.
EOF

DEB="sdr-tiouner_${VERSION}_amd64.deb"
dpkg-deb --root-owner-group --build "$ROOT" "$BUILD/$DEB"
(cd "$BUILD" && sha256sum "$DEB" > "$DEB.sha256")
echo
dpkg-deb --info "$BUILD/$DEB"
echo "Ready: $BUILD/$DEB"
