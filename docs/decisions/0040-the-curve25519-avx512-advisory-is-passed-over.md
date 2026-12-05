# 0040 — The curve25519 AVX-512 advisory is passed over

## Context
RUSTSEC-2026-0620 (2026-11-29): the AVX-512 backend of `curve25519-dalek` 1.1.0 to 5.0.0 can
give wrong results for a scalar multiplication with an Edwards or Ristretto point an attacker
chose. The other backends (serial, fiat, AVX2) are not affected, and neither is the x-only
multiplication `x25519-dalek` uses. `ed25519-dalek` may be: at worst a valid signature under an
attacker's public key is taken for invalid. Fixed in 5.1.0.

We have `curve25519-dalek` 4.1.3 through libthreema's `x25519-dalek` 2 and `ed25519-dalek` 2.
Since the advisory `cargo audit` fails, and with it `scripts/check.sh` and CI on every push:
`main` went red without a change of ours, between two runs of the same commit.

Whether it reaches us, by the advisory's own table: with 4.0.0 to 4.1.3 the AVX-512 backend
exists only in a build by a nightly compiler, for x86_64, and is picked at run time on a CPU with
`avx512ifma` and `avx512vl`.

- What we ship is built by the pinned stable compiler (`rust-toolchain.toml`) for aarch64 and
  armv7hl, and for the emulator's i486. None of the three conditions holds.
- The tests on a development machine and in CI are x86_64 and stable: the backend is not built.
- Two things are built by nightly for x86_64: the C ABI's tests under AddressSanitizer
  (`scripts/test-ffi-asan.sh`, a CI job) and the fuzz targets (`core/fuzz`, by hand). On a CPU
  with AVX-512 those could pick the backend. Both look for memory faults, not at what a
  multiplication returns.

The upgrade `cargo audit` names is not ours to make alone: 5.1.0 comes with `x25519-dalek` 3 and
`ed25519-dalek` 3, which libthreema would have to move to (its upstream pins 2, and so do we, as
for the other cryptography it uses, ADR 0006).

## Decision
The advisory is passed over in `.cargo/audit.toml`, alone and with its reason beside it, so that
`cargo audit` goes on failing for every other advisory (decided with the merge of this change,
2026-11-29).

The AddressSanitizer run is built with `--cfg curve25519_dalek_backend="serial"`, the advisory's
own workaround for these versions, so that no run of ours uses the backend at all.

It comes out of that file with the libthreema that is on `x25519-dalek` 3 and `ed25519-dalek` 3.

Not chosen: moving the vendored libthreema to the new major versions ourselves, a change to the
cryptography under every message for a fault that no build of ours contains.

## Consequences
- The checks pass again. This file and the comment in `.cargo/audit.toml` are what remembers the
  advisory: look at it with every update of libthreema and before every release.
- Someone who builds the app with a nightly compiler for an x86_64 device would have the backend.
  We build no such package.
- `cargo audit --file third_party/libthreema/Cargo.lock` reads the same file and passes over it
  there too.
- A fuzz run on a CPU with AVX-512 can still pick the backend; that changes nothing the fuzz
  targets look at.
