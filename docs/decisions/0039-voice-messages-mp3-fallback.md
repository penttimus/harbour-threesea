# 0039 — Voice messages: MP3 instead of Opus where there is no AAC (amends 0007, 0038)

## Context
Threema iOS shows a voice message only for a file message rendered as media whose media type is
on its list (`audio/aac`, `audio/aiff`, `audio/flac`, `audio/m4a`, `audio/mp4`, `audio/mpeg`,
`audio/mpegurl`, `audio/vnd.wave`, `audio/wav`, `audio/x-m4a`; ADR 0038) and plays it with
`AVAudioPlayer` from a temporary file named after the media type. Our fallback after Qt's AAC
and (Full) gst-droid's `droidaenc` was Ogg Opus, `audio/ogg`, which iOS shows as a plain file.
So the Lite flavour (Jolla Store rules: no GStreamer of our own, no AAC encoder of Qt's on the
phones seen so far) always reached iPhones as files, and so did Full on phones without
`droidaenc`. Threema Android treats any `audio/*` sent as media as a voice message and plays it
with Media3's ExoPlayer, which plays MP3.

MP3's patents have expired (the Fraunhofer/Technicolor licensing programme ended on
2017-04-23), `audio/mpeg` is on iOS's list, and Signal Desktop records its voice notes as MP3
with LAME. The maintainer decided (2026-11-29) to make MP3 the fallback.

## Decision
The order for sending is Qt's AAC, then (Full) `droidaenc`'s AAC (ADR 0038), then **MP3**, in
both flavours. Opus is no longer made for sending; everything that reads it stays (received Opus
voice messages, our own older ones, `threesea_voice_decode`, the fuzz target, the emulator's demo
chats, which are still Opus so that the emulator can play them).

- The bridge hands the in-memory PCM (48 kHz mono S16LE) to the core with `encode: "mp3"`; the
  core (`voice::encode_mp3`, called from `app_media::prepare_file`) makes the MP3 and sends it as
  `audio/mpeg`, named `voice-….mp3`, with the duration taken exactly from the PCM's length. Any
  other `encode` value is refused (never sent as the raw PCM it is).
- **Encoder: LAME** (libmp3lame 4.0) through the crates `mp3lame-encoder` 0.3.0 (safe wrapper,
  `no_std` + alloc, its own `unsafe` around the C calls) and `mp3lame-sys` 0.2.0 (bindings and
  LAME's C source, compiled by `build.rs` with the `cc` crate: no system library, no autotools,
  no bindgen at build time; a hand-written `config.h`). Both by Douman (DoumanAsh), the most used
  LAME crates (about 1.2 million downloads each), MSRV 1.85 (we are at 1.95), dependencies: `cc`
  only, which the core already builds with (SQLCipher). Pinned `=0.3.0`; `mp3lame-sys` by
  Cargo.lock. Our crate stays `#![deny(unsafe_code)]`: no `unsafe` of ours.
- **Encoder only.** `mp3lame-sys` 0.2.0 builds 19 files of `libmp3lame/` (and on x86_64 only the
  SSE quantiser): not `mpglib_interface.c`, and the package doesn't even contain `mpglib/`;
  `DECODE_ON_THE_FLY` and `HAVE_MPGLIB` are not defined. Checked in the built static library:
  no `hip_*`, `lame_decode*`, `InitMP3`/`decodeMP3` or `mpglib` symbols (`nm` over
  `target/<triple>/release/build/mp3lame-sys-*/out/libmp3lame.a`; the shipped binary is
  stripped), and the archive holds exactly those 19 objects. No C parses audio that others
  send us; received MP3 is played by the platform's player, as received AAC is.
- **Parameters:** MPEG-2 Layer III, **24 kHz, mono, 48 kbit/s CBR**, quality 2 (`-q 2`, LAME's
  "near best"), LAME's own resampler from 48 kHz (an exact 2:1, part of the encoder's input
  stage; no resampler of ours to maintain). At 24 kHz a 48 kbit/s frame is exactly 144 bytes
  (576 samples), so no padding slots and a constant frame length: 6 kB a second, 360 kB a minute,
  5.4 MB for the longest recording (15 minutes, `MaxDurationMs`), far under the blob limit.
  Threema's AAC is 32 kbit/s, but MP3 needs more for the same speech: LAME's lowpass, chosen by
  the bitrate, sits markedly lower at 32 kbit/s (5.5 kHz in its table against 7.5 kHz at 48), and
  MP3 has no tools of AAC's for low rates. MPEG-2 at 24 or 22.05 kHz is the usual choice for
  low-rate mono speech; MPEG-1 starts at 32 kHz with frames twice as long, and the MPEG-2.5 rates
  (8, 11.025, 12 kHz) are not used, players support them less well. Roughly measured on our test
  signal (a sweep with noise, decoded with ffmpeg, aligned): 19.5 dB waveform SNR.
- **No tags, no info frame.** No ID3v1/v2 tag (LAME writes one only when one is set; the tests
  check for neither). No Xing/Info (LAME) frame: `bWriteVbrTag` off. A CBR stream needs none for
  its duration: ExoPlayer's `Mp3Extractor` uses a `ConstantBitrateSeeker` from the first frame's
  bitrate and the file's length when there is no Xing/VBRI/MLLT header (androidx/media, release
  branch); Apple's `AudioFile`/`AVAudioPlayer` estimate a CBR file's duration the same way (not
  re-checked against Apple's closed source, and nothing but a device can show it). The info frame
  would have carried the encoder's name and version and its settings, and gapless trimming that
  a voice message doesn't need; the message's own `duration` is what the bubbles show on every
  side. The cost: 1105 samples of encoder delay (46 ms) in front and up to a frame behind are
  played as silence (ffprobe: 60.048 s for 60 s).
- **What still identifies the encoder:** LAME fills a frame's unused bits (bit reservoir
  drained into ancillary data) with `LAME` and its short version, `LAME4.0`, unconditionally
  (`bitstream.c`, `drain_into_ancillary`; no option turns it off). In a minute of our test audio
  684 of 2500 frames carry it. We accept it: an MP3 voice message says it isn't from Threema's
  own apps anyway (they send AAC), and the app announces itself as a third-party client to the
  server (ADR 0015); it says nothing about the user. Removing it would mean patching LAME
  (vendoring it), which isn't worth it.

### Licence
`mp3lame-sys` and `mp3lame-encoder` say `LGPL-3.0` (their LICENSE is the LGPL 3 text); the
LAME files they bundle carry the notice "GNU Library General Public License … either version 2
of the License, or (at your option) any later version" (LGPL-2.0-or-later; `lame-4.0/COPYING` is
the LGPL 2 text). LGPL-2.0-or-later may be taken under the LGPL 3, and the LGPL 3 is the GPL 3
with extra permissions; the GPL 3's §13 allows combining with AGPL-3.0 code into one work, each
part keeping its own licence. So statically linking LAME into our AGPL-3.0-only binary is
compatible, under LGPL-3.0 as the crates state or under LGPL-2.x's terms. The LGPL's condition
that users can relink a modified library is met because the whole app is free software: its
complete source (this repository, the pinned crates) is published under the AGPL, and anyone can
rebuild it with a changed LAME. LAME's `LICENSE` note asks to acknowledge LAME with a link to its
website, and modifications to go back to the project: we credit it (README Credits, About page,
THIRD-PARTY-NOTICES.txt with both texts and the copyright holders from the files' headers) and
change nothing in it. `fft.c` is Ron Mayer's FHT (1988, 1993), in LAME for 25 years under its
licence; the FHT patents it mentions (Bracewell, Buneman) expired long ago. This is our reading,
not legal advice.

## Rejected
- Bundling an AAC encoder: Via LA still licenses AAC-LC encoders, with no exemption for free
  software; FDK AAC's licence is GPL-incompatible (FSF).
- Opus in MP4 (`audio/mp4`): no evidence that `AVAudioPlayer` plays it; only `AVPlayer` on
  iOS 17 and newer is known to.
- FLAC (`audio/flac` is on iOS's list): four to six times the size of AAC at 32 kbit/s.
- A pure-Rust MP3 encoder: `rusty_mp3` (Apache-2.0) was created in July 2026 and has no track
  record; `shine-rs` (LGPL-2.0, a port of shine) has no psychoacoustic model, which is what
  makes low bitrates bearable for speech. LAME is the reference encoder of 25 years.
- Vendoring LAME's C ourselves with a `build.rs` of our own: what `mp3lame-sys` does already,
  for the same three targets, with nothing we'd change; it would only be ours to maintain.
- 22.05 kHz: no better for speech than 24 kHz, a fractional resampling ratio and padded frames.
- Keeping Opus as a further fallback behind MP3: MP3 encoding has no runtime dependency that
  could be missing; a failure is an error like any other in preparing a file.

## Consequences
- iPhones get voice messages from Lite and from Full phones without `droidaenc`, as voice
  messages (to be confirmed on a device: docs/voice-video-device-checklist.md, "MP3 voice
  messages"). Android plays them with ExoPlayer.
- **Own playback depends on the phone's player.** Opus was always playable by the sender (the
  core decodes it where Qt has no player); MP3, like AAC, is played only by the platform's player
  (`QMediaPlayer` from memory, GStreamer's MP3 decoder; the earpiece route's `decodebin`). On a
  device whose GStreamer has no MP3 decoder the sender can't play back their own sent voice
  message; the bubble fails as for AAC there ("not an Opus message" in the log). In the emulator
  (no Qt media service) our MP3s are not playable, like AAC there. We add no MP3 decoder: a C
  parser for others' audio would be new attack surface. The phone checklist has the check.
- Time: on this machine (x86_64, release build) a minute encodes in 0.24 s, 15 minutes in 3.5 s;
  a phone's ARM core is some times slower, so the longest message takes seconds before it is
  stored, on the core's blocking thread for files, like a video's cleaning.
- Memory: the PCM (86 MB for 15 minutes) stays as before; the MP3 has its whole buffer reserved
  up front (no reallocation leaving copies), our converted samples go through a wiped 4608-sample
  buffer. LAME's internal buffers (its resampler's and the encoder's input, a few hundred kB)
  are freed by `lame_close` without being cleared, as GStreamer's are (ADR 0038). LAME prints
  warnings about its configuration to stderr (fixed texts; none with ours).
- The package grows by LAME's object code: the aarch64 binary by 256 KiB (LAME's objects are
  about 250 kB of code), the RPMs by about 140 kB (Lite aarch64) and 130 kB (Full i486).
- No new fuzz target: no new decoder.
