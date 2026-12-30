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
# The AirPlay sender: see build-sender.sh. Its license files must come with it
[ -f "$ROOT/.deps/aarch64/bin/cliairplay" ] || { echo "no cliairplay. Run scripts/build-sender.sh first" >&2; exit 1; }
cp "$ROOT/.deps/aarch64/bin/cliairplay" "$G/bin/"
cp "$ROOT"/.deps/aarch64/lib/lib{avformat.so.61,avcodec.so.61,avutil.so.59,swresample.so.5,swscale.so.8} "$ROOT/.deps/aarch64/lib/libprojectM-4.so.4" "$G/lib/"
strip --strip-unneeded "$G"/bin/* "$G"/lib/*
cp -r "$APP/share" "$G/share"; rm -f "$G/share/.stamp"
cp "$ROOT"/packaging/licenses/* "$ROOT"/assets/fonts/*LICENSE* "$G/licenses/"
cp -r "$ROOT/assets/fonts/fusion-pixel-licenses" "$G/licenses/"
cp "$ROOT/LICENSE" "$G/licenses/Banana-Air-LICENSE.txt"
cp "$ROOT/scripts/build-deps.sh" "$G/licenses/FFmpeg-build.sh"
cp "$ROOT/scripts/build-sender.sh" "$G/licenses/cliairplay-build.sh"
[ ! -f "$ROOT/.deps/aarch64/openssl-version" ] || sed -i "s/3\.0\.13-0ubuntu[0-9.]*/$(cat "$ROOT/.deps/aarch64/openssl-version")/g" "$G/licenses/NOTICE.txt"
# The full license texts, from the sources
tar -xOf "$ROOT/.deps/dl/ffmpeg-7.1.3.tar.xz" ffmpeg-7.1.3/COPYING.LGPLv3 > "$G/licenses/FFmpeg-COPYING.LGPLv3.txt"
tar -xOf "$ROOT/.deps/dl/ffmpeg-7.1.3.tar.xz" ffmpeg-7.1.3/COPYING.GPLv3 > "$G/licenses/FFmpeg-COPYING.GPLv3.txt"
tar -xOf "$ROOT/.deps/dl/mbedtls-3.6.8.tar.bz2" mbedtls-3.6.8/LICENSE > "$G/licenses/MbedTLS-LICENSE.txt"
tar -xOf "$ROOT/.deps/dl/libprojectM-4.1.8.tar.gz" libprojectM-4.1.8/LICENSE.txt > "$G/licenses/projectM-LICENSE.txt"
cat "$ROOT/packaging/projectm-fbo.patch" "$ROOT/packaging/projectm-speed.patch" > "$G/licenses/projectM-changes.patch"
# Nothing may be needed that the handheld does not have
for n in $(readelf -d "$G"/bin/* "$G"/lib/* | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p' | sort -u); do
	[ -f "$G/lib/$n" ] || case $n in libc.so.6|libm.so.6|ld-linux-aarch64.so.1|libSDL2-2.0.so.0|libfreetype.so.6|libz.so.1|libEGL.so.1|libGLESv2.so.2) ;; *) echo "unexpected library: $n"; exit 1 ;; esac
done
chmod 755 "$P"/*.sh "$G"/*.sh "$G"/bin/* "$G"/lib/*
OUT=$ROOT/dist/Lot-Radio-v$(cat "$ROOT/VERSION")-rgds.zip
rm -f "$OUT"
# The same files give the same ZIP
python3 - "$STAGE" "$OUT" <<'PY'
import os, sys, zipfile
root, out = sys.argv[1:]
with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for d, dirs, files in os.walk(root):
        dirs.sort()
        for f in sorted(files):
            p = os.path.join(d, f)
            rel = os.path.relpath(p, root)
            i = zipfile.ZipInfo(rel, (2026, 1, 1, 0, 0, 0))
            i.compress_type = zipfile.ZIP_DEFLATED
            i.create_system = 3
            i.external_attr = (0o100755 if rel.endswith(".sh") or "/bin/" in rel or "/lib/" in rel else 0o100644) << 16
            with open(p, "rb") as s:
                z.writestr(i, s.read())
PY
python3 -m zipfile -t "$OUT" > /dev/null
ls -la "$OUT"; (cd "$ROOT/dist" && sha256sum "${OUT##*/}")
