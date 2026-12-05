# 0038 — Voice messages: AAC through gst-droid's encoder (amends 0007)

**Amended by 0039**: where this fails or `droidaenc` is missing, and always in Lite, the message
goes as MP3 (LAME in the core), not Opus; read "Opus" below as the fallback of that time.

## Context
An iPhone user received our voice messages as plain audio files. Threema iOS shows a voice
message only for a file message rendered as media (or sticker) whose media type is one of
`audio/aac`, `audio/aiff`, `audio/flac`, `audio/m4a`, `audio/mp4`, `audio/mpeg`, `audio/mpegurl`,
`audio/vnd.wave`, `audio/wav`, `audio/x-m4a` (`UTIConverter.swift`, `renderingAudioMimeTypes`;
`FileMessageEntity+rendering.swift`). It plays it with `AVAudioPlayer` from a temporary file
named after the media type, and writes `audio/aac` as an MP4 file ("AVAudioPlayer can not handle
aac files"), so the bytes have to be AAC in MP4/M4A, not ADTS. Our Opus fallback is `audio/ogg`.

ADR 0007 assumed that a phone's AAC would reach us through Qt's recorder. On the maintainer's
phone (SFOS 5.2, gst-droid 0.20260508.1) `QAudioRecorder` offers neither AAC nor MP4 (vorbis,
speex, PCM, FLAC, opus; matroska, ogg, wav, avi, flv, raw), so every message went as Opus. Yet
the phone's GStreamer has `droidaenc` (gst-droid's encoder over the Android media codecs),
`aacparse` and `mp4mux`: the platform can encode AAC, Qt just doesn't offer it.

What gst-droid's source says (sailfishos/gst-droid master, 7335ebca, 2026-11-02;
droidmedia master): see `docs/protocol-notes.md` → Voice messages.

## Decision
- **Full:** Qt's AAC where it is offered (as before); else the recording is the in-memory PCM of
  the fallback, and at sending the bridge drives `appsrc → droidaenc (32 kbit/s) → aacparse →
  mp4mux → fdsink` into a memfd (`bridge/voicetranscoder.cpp`, on a worker thread like
  FilePreparer). A complete MP4 goes as `audio/aac` named `voice-….aac` with its duration, like
  Qt's file would. If anything fails (no element, an error, no output for 10 s, longer than 30 s
  plus half the recording, the app ending, a file that isn't a complete MP4), that one message
  goes as Opus, as before. A voice message is never lost to the AAC step.
- **Lite:** unchanged: Qt's AAC, else Opus. Lite may not link GStreamer (Jolla Store rules), and
  we bundle no AAC encoder (below).

Rejected (one line each):
- Bundling an AAC encoder: Via LA still licenses AAC-LC encoders, with no exemption for free
  software; FDK AAC's licence is GPL-incompatible (FSF).
- Opus in MP4: no evidence that `AVAudioPlayer` plays it; only `AVPlayer` on iOS 17+ is known to.
- FLAC (iOS lists `audio/flac`): four to six times the size of AAC at 32 kbit/s.

Left open (the maintainer has not decided): MP3 through LAME, now patent-free and in iOS's list
(`audio/mpeg`), as the answer for Lite and for phones without `droidaenc`. Decided 2026-11-29:
ADR 0039.

## Consequences
- On phones with `droidaenc`, the same format as Threema Android; iOS shows it as a voice
  message. Elsewhere (Lite, the emulator, phones without it) Opus as before, which iOS shows as a
  file.
- The plaintext stays off the flash: PCM in memory, the MP4 in a memfd (a regular file, so
  `fdsink` reports it seekable and mp4mux can go back to finish the `mdat` and write the
  `moov`). Our copies are wiped (the PCM given to GStreamer when its last buffer goes, the
  memfd, the bytes read from it); GStreamer's internal buffers and the Android codec's are freed
  but not cleared, as for the call engines' DTLS keys (ADR 0012). A codec that hangs is torn down
  on a thread of its own (stopping it may hang too); then its pipeline, and the memfd it may
  still write to, can stay in memory until the process ends.
- The encoder drops what it has not given out when its input ends (Android's `MediaCodecSource`,
  made for recorders; docs/protocol-notes.md), so the recording gets 170 ms of silence behind it
  and its end is announced only once the recording itself has come out: the sent audio can be
  that much longer than what was recorded. Seen and fixed on the first phone (2026-11-29).
- The file carries mp4mux's minimum: `ftyp`, the creation and modification times (the moment of
  sending, which the message says anyway), the handler name `SoundHandler`, empty `udta` boxes.
  No tags: tag events are dropped before the muxer.
- Whether the sender can play their own AAC message back depends on the phone's AAC decoder for
  `QMediaPlayer`, as for AAC from Android and iOS; Opus is always playable (the core decodes it).
- Only a phone can test `droidaenc` (docs/voice-video-device-checklist.md, section "AAC voice
  messages"); the SDK test (`tests/voicetranscoder`) runs the same code with `opusenc`.
