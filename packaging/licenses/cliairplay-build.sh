#!/bin/bash
# How the bin/cliairplay of this app was built (arm64, Ubuntu 24.04 container with build-essential git python3 patch file libssl-dev). Run it there:
#   git clone --recursive https://github.com/music-assistant/airplay-cli /src && git -C /src checkout --recurse-submodules 30e4441fcf5ccaf1f610289d59cf06c98600e62c   # tag v0.5.34
#   git clone https://github.com/philippe44/alac /alac && git -C /alac checkout 30e5265
#   mkdir -p /w /out && bash cliairplay-build.sh
# Builds cliairplay from source: no prebuilt library from the libraop submodules is linked.
# /src = airplay-cli checkout (read only), /alac = philippe44/alac checkout, output in /out
set -e
# /w is a volume, so a second run only rebuilds what changed
[ -f /w/Makefile ] || cp -a /src/. /w/; cd /w
L=libraop; T=$L/libcodecs/targets/linux/aarch64; mkdir -p $T $L/libmdns/targets/linux/aarch64 $L/libopenssl/targets/linux/aarch64
ALAC=$(dirname "$(find /alac -name ALACEncoder.cpp | head -1)")
mkdir -p /tmp/a; cd /tmp/a
for f in "$ALAC"/*.c "$ALAC"/*.cpp; do case $f in *.c) gcc -O2 -fPIC -c "$f";; *) g++ -O2 -fPIC -c "$f";; esac & done; wait
cd /w; ar rcs $T/libcodecs.a /tmp/a/*.o
# Only the legacy Apple TV pairing (--pair) looks speakers up by itself; it is not used here
cat > /tmp/e.c <<'C'
void *mdnssd_init(void) { return 0; }
int mdnssd_query(void) { return 0; }
void mdnssd_close(void) {}
C
gcc -c /tmp/e.c -o /tmp/e.o; ar rcs $L/libmdns/targets/linux/aarch64/libmdns.a /tmp/e.o
ln -sfn /usr/include $L/libopenssl/targets/linux/aarch64/include
cp "$(find /usr/lib -name libcrypto.a)" $L/libopenssl/targets/linux/aarch64/libopenssl.a
cp "$(g++ -print-file-name=libstdc++.a)" /w/   # -L. finds the static one first
make -j"$(nproc)" HOST=linux PLATFORM=aarch64 CC=gcc CXX=g++ STATIC=1 VERSION=0.5.34 EXTRA_LDFLAGS="-static-libstdc++ -static-libgcc" 
cp bin/cliairplay-linux-aarch64 /out/cliairplay
