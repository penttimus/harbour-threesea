#!/bin/sh
# SPDX-License-Identifier: AGPL-3.0-only
# Runs the C ABI's tests (core/src/ffi.rs) under AddressSanitizer: a buffer released with another
# length than it was handed out with, or a write past a caller's buffer, is undefined behaviour the
# ordinary tests can't see. Needs the nightly toolchain (development only, docs/build.md).
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
PROTOC=${PROTOC:-$(scripts/fetch-protoc.sh)}
export PROTOC
# The serial backend of curve25519-dalek: nightly would build its AVX-512 one, which gives wrong
# results (RUSTSEC-2026-0620, ADR 0040). Nothing here is about its speed.
RUSTFLAGS="-Zsanitizer=address --cfg curve25519_dalek_backend=\"serial\"" CARGO_TARGET_DIR="$ROOT/target/asan" \
    cargo +nightly test -q -p threesea-core --lib --target x86_64-unknown-linux-gnu -- ffi:: group_call
