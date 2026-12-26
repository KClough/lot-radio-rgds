#!/bin/bash
# Makes dist/Lot-Radio-v<version>-rgds.zip: unzip it into the top folder of the BananaOS card.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
APP=${BA_BUILD:-/tmp/lot-radio-build}/aarch64/app
STAGE=$ROOT/dist/stage
rm -rf "$STAGE"; mkdir -p "$STAGE"/store/tiles/media/box "$STAGE"/store/apps/lotradio/{bin,lib,licenses}
P=$STAGE/store/tiles; G=$STAGE/store/apps/lotradio
cp "$ROOT/packaging/store/The Lot Radio.sh" "$P/"
cp "$ROOT/assets/launcher/The Lot Radio.png" "$P/media/box/"
cp "$ROOT/packaging/store/run.sh" "$ROOT/VERSION" "$ROOT/README.md" "$G/"
cp "$APP/bin/lot-radio" "$G/bin/"
# The AirPlay sender: see packaging/licenses/cliairplay-build.sh. Its license files must come with it
cp "$ROOT/.deps/aarch64/bin/cliairplay" "$G/bin/"
cp "$ROOT"/.deps/aarch64/lib/lib{avformat.so.61,avcodec.so.61,avutil.so.59,swresample.so.5,swscale.so.8} "$ROOT/.deps/aarch64/lib/libprojectM-4.so.4" "$G/lib/"
strip --strip-unneeded "$G"/bin/* "$G"/lib/*
cp -r "$APP/share" "$G/share"; rm -f "$G/share/.stamp"
cp "$ROOT"/packaging/licenses/* "$ROOT"/assets/fonts/*LICENSE* "$G/licenses/"
cp -r "$ROOT/assets/fonts/fusion-pixel-licenses" "$G/licenses/"
cp "$ROOT/LICENSE" "$G/licenses/Banana-Air-LICENSE.txt"
cp "$ROOT/scripts/build-deps.sh" "$G/licenses/FFmpeg-build.sh"
# The full license texts, from the sources
tar -xOf "$ROOT/.deps/dl/ffmpeg-7.1.3.tar.xz" ffmpeg-7.1.3/COPYING.LGPLv3 > "$G/licenses/FFmpeg-COPYING.LGPLv3.txt"
tar -xOf "$ROOT/.deps/dl/ffmpeg-7.1.3.tar.xz" ffmpeg-7.1.3/COPYING.GPLv3 > "$G/licenses/FFmpeg-COPYING.GPLv3.txt"
tar -xOf "$ROOT/.deps/dl/mbedtls-3.6.8.tar.bz2" mbedtls-3.6.8/LICENSE > "$G/licenses/MbedTLS-LICENSE.txt"
tar -xOf "$ROOT/.deps/dl/libprojectM-4.1.8.tar.gz" libprojectM-4.1.8/LICENSE.txt > "$G/licenses/projectM-LICENSE.txt"
cp "$ROOT/packaging/projectm-fbo.patch" "$G/licenses/projectM-changes.patch"
# Nothing may be needed that the handheld does not have
for n in $(readelf -d "$G"/bin/* "$G"/lib/* | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p' | sort -u); do
	[ -f "$G/lib/$n" ] || case $n in libc.so.6|libm.so.6|ld-linux-aarch64.so.1|libSDL2-2.0.so.0|libfreetype.so.6|libz.so.1|libEGL.so.1|libGLESv2.so.2) ;; *) echo "unexpected library: $n"; exit 1 ;; esac
done
chmod 755 "$P"/*.sh "$G"/*.sh "$G"/bin/* "$G"/lib/*
OUT=$ROOT/dist/Lot-Radio-v$(cat "$ROOT/VERSION")-rgds.zip
rm -f "$OUT"; (cd "$STAGE" && python3 -m zipfile -c "$OUT" store)
ls -la "$OUT"
