#!/bin/bash
# Run inside the existing embedded-dev Ubuntu VM.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEPS="$ROOT/build/libevent"
VERSION=2.1.13-stable
ARCHIVE="$DEPS/libevent-$VERSION.tar.gz"
SOURCE="$DEPS/libevent-$VERSION"
mkdir -p "$DEPS" "$ROOT/build/dht11-receiver"
if [ ! -f "$ARCHIVE" ]; then
    curl -fL --retry 2 "https://github.com/libevent/libevent/releases/download/release-$VERSION/libevent-$VERSION.tar.gz" -o "$ARCHIVE"
fi
echo "f7e9383b8c0baa81b687e5b5eecc01beefaf1b19b64151d95ed61647fe7a315c  $ARCHIVE" | sha256sum -c -
if [ ! -d "$SOURCE" ]; then tar -xzf "$ARCHIVE" -C "$DEPS"; fi
for TARGET in host arm; do
    DEP_BUILD="$DEPS/$TARGET"
    mkdir -p "$DEP_BUILD"
    if [ "$TARGET" = arm ]; then
        COMPILER=arm-linux-gnueabihf-gcc
        CONFIGURE_ARGS=(--host=arm-linux-gnueabihf)
        FLAGS=(-static -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard)
        OUTPUT=collector
    else
        COMPILER=gcc
        CONFIGURE_ARGS=()
        FLAGS=()
        OUTPUT=collector-host
    fi
    if [ ! -f "$DEP_BUILD/.libs/libevent.a" ]; then
        (
            cd "$DEP_BUILD"
            "$SOURCE/configure" "${CONFIGURE_ARGS[@]}" --disable-shared --disable-openssl \
                --disable-samples --disable-libevent-regress --disable-dependency-tracking \
                > configure.log 2>&1
            make include/event2/event-config.h > build.log 2>&1
            make -j4 libevent.la >> build.log 2>&1
        )
    fi
    "$COMPILER" -std=c11 -Wall -Wextra -Werror -g -O1 "${FLAGS[@]}" \
        -I"$DEP_BUILD/include" -I"$SOURCE/include" \
        "$ROOT/apps/dht11-receiver/main.c" "$ROOT/apps/dht11-receiver/serial.c" \
        "$ROOT/apps/dht11-receiver/sample.c" "$ROOT/apps/dht11-receiver/http.c" \
        "$DEP_BUILD/.libs/libevent.a" -pthread -lrt -o "$ROOT/build/dht11-receiver/$OUTPUT"
    file "$ROOT/build/dht11-receiver/$OUTPUT"
done
