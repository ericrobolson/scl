#!/usr/bin/env bash
set -euo pipefail

VENDOR_DIR="vendor"
mkdir -p "$VENDOR_DIR"

echo "==> Downloading Lua 5.4.7..."
LUA_VERSION="5.4.7"
LUA_TAR="lua-${LUA_VERSION}.tar.gz"
mkdir -p "$VENDOR_DIR/lua"
curl -sL "https://www.lua.org/ftp/$LUA_TAR" -o "/tmp/$LUA_TAR"
tar xzf "/tmp/$LUA_TAR" -C /tmp
cp /tmp/lua-${LUA_VERSION}/src/*.c "$VENDOR_DIR/lua/"
cp /tmp/lua-${LUA_VERSION}/src/*.h "$VENDOR_DIR/lua/"
rm -f "$VENDOR_DIR/lua/lua.c" "$VENDOR_DIR/lua/luac.c"
rm -rf "/tmp/lua-${LUA_VERSION}" "/tmp/$LUA_TAR"

echo "==> Downloading replxx..."
REPLXX_TAG="release-0.0.4"
mkdir -p "$VENDOR_DIR/replxx/src" "$VENDOR_DIR/replxx/include"
REPLXX_BASE="https://raw.githubusercontent.com/AmokHuginnworksLLC/replxx/$REPLXX_TAG"
curl -sL "$REPLXX_BASE/include/replxx.hxx" -o "$VENDOR_DIR/replxx/include/replxx.hxx"
curl -sL "$REPLXX_BASE/include/replxx.h" -o "$VENDOR_DIR/replxx/include/replxx.h"
for f in replxx.cxx replxx_impl.cxx conversion.cxx escape.cxx history.cxx prompt.cxx util.cxx wcwidth.cpp terminal.cxx inputbuffer.cxx; do
    curl -sL "$REPLXX_BASE/src/$f" -o "$VENDOR_DIR/replxx/src/$f" 2>/dev/null || true
done

echo "==> Done. Vendor deps downloaded to $VENDOR_DIR/"
