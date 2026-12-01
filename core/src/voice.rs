// SPDX-License-Identifier: AGPL-3.0-only
//! Voice messages for phones without a platform AAC encoder: the bridge records raw audio and the
//! core makes MP3 of it here (ADR 0039: Threema iOS shows `audio/mpeg` as a voice message, our
//! earlier Ogg Opus only as a file). Opus is still decoded, for playback where no platform player
//! exists: received Opus voice messages and our own older ones. Opus is encoded only for the
//! emulator's demo chats and the tests.

use std::num::NonZeroU32;

use mp3lame_encoder::{Bitrate, Builder, FlushGap, Mode, MonoPcm, Quality, VbrMode};
#[cfg(any(test, feature = "demo"))]
use opus_pure::{Application, MAX_PACKET_BYTES, OggOpusWriter, OpusEncoder, OpusHead};
use opus_pure::{MAX_PACKET_SAMPLES, OggOpusReader, Trim};
use zeroize::Zeroizing;

/// The bridge records (and plays) 16-bit mono PCM at this rate.
pub const SAMPLE_RATE: i32 = 48_000;
/// Speech at Threema Android's AAC bitrate is more than enough for Opus.
#[cfg(any(test, feature = "demo"))]
const BITRATE: i32 = 24_000;

/// What we send (ADR 0039): MPEG-2 Layer III, mono, 24 kHz (half the recording's rate, which
/// LAME resamples to itself), 48 kbit/s constant: 144-byte frames of 576 samples, 6 kB a second.
pub const MP3_SAMPLE_RATE: u32 = 24_000;
const MP3_BITRATE: Bitrate = Bitrate::Kbps48;
const MP3_BYTES_PER_SECOND: usize = 48_000 / 8;
/// Recorded samples handed to LAME at once (96 ms), each converted into a wiped buffer of ours.
const MP3_CHUNK_SAMPLES: usize = 4_608;
/// LAME's worst case for one call (lame.h: 1.25 × samples + 7200 bytes).
const fn lame_output_bound(samples: usize) -> usize {
    samples * 5 / 4 + 7_200
}

#[derive(Debug, thiserror::Error)]
pub enum VoiceError {
    #[error("opus: {0}")]
    Opus(#[from] opus_pure::Error),
    #[error("mp3: {0}")]
    Mp3(String),
    #[error("no audio")]
    Empty,
    #[error("longer than we decode")]
    TooLong,
}

/// Longest voice message decoded (to PCM in memory: 20 minutes are 115 MB). Opus expands
/// about a hundredfold, so the file's size doesn't bound it (security audit 2026-10-27, S06).
const MAX_DECODED_SECONDS: usize = 20 * 60;
/// Room for ten seconds of decoded audio to begin with, the buffer doubles from there.
const INITIAL_DECODED_BYTES: usize = 10 * SAMPLE_RATE as usize * 2;

/// Room for all of an MP3 of `samples` recorded samples from the start: a constant bitrate's
/// bytes plus a second and LAME's worst case twice (a growing `Vec` would leave copies behind).
fn mp3_capacity(samples: usize) -> usize {
    samples / SAMPLE_RATE.unsigned_abs() as usize * MP3_BYTES_PER_SECOND
        + MP3_BYTES_PER_SECOND
        + 2 * lame_output_bound(MP3_CHUNK_SAMPLES)
}

/// Encode 16-bit mono PCM at [`SAMPLE_RATE`] (little endian bytes) into an MP3 file as we send
/// it (see [`MP3_SAMPLE_RATE`]); returns the file and the recording's exact duration in seconds.
/// No ID3 tag and no Xing/Info frame: a constant bitrate needs none for its duration, and the
/// message carries it anyway. Our copies of the audio are wiped; LAME's own buffers are freed by
/// `lame_close` without being cleared (ADR 0039).
pub fn encode_mp3(pcm_le: &[u8]) -> Result<(Zeroizing<Vec<u8>>, f64), VoiceError> {
    fn mp3(error: impl std::fmt::Display) -> VoiceError {
        VoiceError::Mp3(error.to_string())
    }
    let total = pcm_le.len() / 2;
    if total == 0 {
        return Err(VoiceError::Empty);
    }
    let mut builder = Builder::new().ok_or_else(|| VoiceError::Mp3("no encoder".into()))?;
    builder.set_num_channels(1).map_err(mp3)?;
    builder
        .set_sample_rate(SAMPLE_RATE.unsigned_abs())
        .map_err(mp3)?;
    builder
        .set_output_sample_rate(NonZeroU32::new(MP3_SAMPLE_RATE))
        .map_err(mp3)?;
    builder.set_mode(Mode::Mono).map_err(mp3)?;
    builder.set_vbr_mode(VbrMode::Off).map_err(mp3)?;
    builder.set_brate(MP3_BITRATE).map_err(mp3)?;
    builder.set_quality(Quality::NearBest).map_err(mp3)?;
    builder.set_to_write_vbr_tag(false).map_err(mp3)?;
    let mut encoder = builder.build().map_err(mp3)?;

    let seconds = total as f64 / f64::from(SAMPLE_RATE);
    let mut out = Zeroizing::new(Vec::with_capacity(mp3_capacity(total)));
    let mut block = Zeroizing::new(vec![0_i16; MP3_CHUNK_SAMPLES]);
    for chunk in pcm_le.chunks(MP3_CHUNK_SAMPLES * 2) {
        let samples = chunk.len() / 2;
        for (sample, bytes) in block.iter_mut().zip(chunk.chunks_exact(2)) {
            *sample = i16::from_le_bytes([bytes[0], bytes[1]]);
        }
        reserve_wiped(&mut out, lame_output_bound(samples));
        encoder
            .encode_to_vec(MonoPcm(&block[..samples]), &mut out)
            .map_err(mp3)?;
    }
    reserve_wiped(&mut out, lame_output_bound(0));
    encoder.flush_to_vec::<FlushGap>(&mut out).map_err(mp3)?;
    Ok((out, seconds))
}

/// Encode 16-bit mono PCM at [`SAMPLE_RATE`] (little endian bytes) into an Ogg Opus file;
/// returns the file and the duration in seconds. Gapless: decodes back to exactly the input.
/// Not sent any more (ADR 0039): the demo chats' voice messages and the decoder's tests.
#[cfg(any(test, feature = "demo"))]
pub fn encode(pcm_le: &[u8]) -> Result<(Vec<u8>, f64), VoiceError> {
    let pcm: Vec<f32> = pcm_le
        .chunks_exact(2)
        .map(|s| f32::from(i16::from_le_bytes([s[0], s[1]])) / 32768.0)
        .collect();
    if pcm.is_empty() {
        return Err(VoiceError::Empty);
    }
    let frame = usize::try_from(SAMPLE_RATE / 50).unwrap_or(960); // 20 ms
    let mut encoder = OpusEncoder::new(SAMPLE_RATE, 1, Application::Voip)?;
    encoder.bitrate_bps = BITRATE;
    let head = OpusHead::for_encoder(&encoder, SAMPLE_RATE.unsigned_abs());
    let total = pcm.len();
    // Feed the encoder delay as silence, then state where the audio ends (RFC 7845 §4.4).
    let frames = (total + usize::from(head.pre_skip)).div_ceil(frame);
    let final_granule = u64::from(head.pre_skip) + total as u64;
    let mut writer = OggOpusWriter::new(Vec::new(), head)?;
    let mut packet = vec![0_u8; MAX_PACKET_BYTES];
    let mut block = vec![0.0_f32; frame];
    for i in 0..frames {
        let start = (i * frame).min(total);
        let end = (start + frame).min(total);
        block[..end - start].copy_from_slice(&pcm[start..end]);
        block[end - start..].fill(0.0);
        let n = encoder.encode(&block, frame, &mut packet)?;
        if i + 1 == frames {
            let written = u64::try_from(writer.granule()).unwrap_or(0);
            let duration = u32::try_from(final_granule.saturating_sub(written)).unwrap_or(0);
            writer.write_packet_with_duration(&packet[..n], duration)?;
        } else {
            writer.write_packet(&packet[..n])?;
        }
    }
    let file = writer.finish()?;
    Ok((file, total as f64 / f64::from(SAMPLE_RATE)))
}

/// Make room for `additional` more bytes. A `Vec` growing by itself leaves its old buffer, the
/// audio so far, unwiped in freed memory; here it moves to a larger one and the old one is wiped.
fn reserve_wiped(buffer: &mut Zeroizing<Vec<u8>>, additional: usize) {
    if buffer.capacity() - buffer.len() >= additional {
        return;
    }
    let capacity = (buffer.len() + additional)
        .max(buffer.capacity() * 2)
        .max(INITIAL_DECODED_BYTES);
    let mut larger = Zeroizing::new(Vec::with_capacity(capacity));
    larger.extend_from_slice(buffer);
    *buffer = larger;
}

/// Decode an Ogg Opus file to 16-bit mono PCM at [`SAMPLE_RATE`] (little endian bytes).
pub fn decode(file: &[u8]) -> Result<Zeroizing<Vec<u8>>, VoiceError> {
    let mut reader = OggOpusReader::new(std::io::Cursor::new(file))?;
    let channels = usize::from(reader.head().channel_count).max(1);
    let mut decoder = reader.head().decoder(SAMPLE_RATE)?;
    let mut trim = Trim::new(reader.head(), SAMPLE_RATE, channels)?;
    let mut block = Zeroizing::new(vec![0.0_f32; MAX_PACKET_SAMPLES * channels]);
    let mut out = Zeroizing::new(Vec::new());
    while let Some(mut packet) = reader.read_packet()? {
        let data = Zeroizing::new(std::mem::take(&mut packet.data));
        let n = decoder.decode(&data, MAX_PACKET_SAMPLES, &mut block)?;
        reserve_wiped(&mut out, n * 2);
        for frame in trim
            .keep(&packet, &block[..n * channels])
            .chunks_exact(channels)
        {
            // Down-mix to mono.
            let sample = frame.iter().sum::<f32>() / channels as f32;
            #[expect(clippy::cast_possible_truncation, reason = "clamped to the i16 range")]
            let sample = (sample * 32767.0).clamp(-32768.0, 32767.0) as i16;
            out.extend_from_slice(&sample.to_le_bytes());
        }
        if out.len() > MAX_DECODED_SECONDS * SAMPLE_RATE as usize * 2 {
            return Err(VoiceError::TooLong);
        }
    }
    if out.is_empty() {
        return Err(VoiceError::Empty);
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn growing_keeps_the_audio_in_a_new_buffer() {
        let mut buffer = Zeroizing::new(Vec::new());
        reserve_wiped(&mut buffer, 3);
        assert_eq!(buffer.capacity(), INITIAL_DECODED_BYTES);
        buffer.extend_from_slice(&[1, 2, 3]);
        let start = buffer.as_ptr();
        // Room enough: the same buffer.
        reserve_wiped(&mut buffer, INITIAL_DECODED_BYTES - 3);
        assert_eq!(buffer.as_ptr(), start);
        // Too small: a larger one with the same content, so nothing ever reallocates in place.
        reserve_wiped(&mut buffer, INITIAL_DECODED_BYTES);
        assert_ne!(buffer.as_ptr(), start);
        assert!(buffer.capacity() >= INITIAL_DECODED_BYTES + 3);
        assert_eq!(&buffer[..], &[1, 2, 3]);
    }

    #[test]
    fn roundtrip_keeps_length_and_sound() {
        // 1.3 s of a 440 Hz tone.
        let samples = 62_400;
        let pcm: Vec<u8> = (0..samples)
            .flat_map(|i| {
                let t = f64::from(i) / f64::from(SAMPLE_RATE);
                #[expect(clippy::cast_possible_truncation, reason = "test tone")]
                let s = ((t * 440.0 * std::f64::consts::TAU).sin() * 12_000.0) as i16;
                s.to_le_bytes()
            })
            .collect();
        let (file, duration) = encode(&pcm).unwrap();
        assert!((duration - 1.3).abs() < 1e-9);
        assert_eq!(&file[..4], b"OggS");
        // About 24 kbit/s.
        assert!(file.len() < 6_000, "{} bytes", file.len());
        let back = decode(&file).unwrap();
        assert_eq!(back.len(), pcm.len(), "gapless");
        let energy = |b: &[u8]| {
            b.chunks_exact(2)
                .map(|s| f64::from(i16::from_le_bytes([s[0], s[1]])).powi(2))
                .sum::<f64>()
        };
        let ratio = energy(&back) / energy(&pcm);
        assert!((0.5..1.5).contains(&ratio), "energy ratio {ratio}");
    }

    #[test]
    fn rejects_garbage_and_empty() {
        assert!(encode(&[]).is_err());
        assert!(decode(b"not an ogg file").is_err());
    }

    /// Speech-like test audio at [`SAMPLE_RATE`]: a sweep from 150 Hz to 3.5 kHz, in syllables,
    /// with some noise from a fixed generator. No recording of anyone.
    fn speechlike(samples: usize) -> Vec<u8> {
        let length = samples as f64 / f64::from(SAMPLE_RATE);
        let mut noise = 0x1234_5678_u32;
        (0..samples)
            .flat_map(|i| {
                let t = i as f64 / f64::from(SAMPLE_RATE);
                let frequency = 150.0 + 3_350.0 * (t / length.max(1e-9));
                let syllable = (t * 4.0 * std::f64::consts::TAU).sin().abs();
                noise = noise.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
                let hiss = f64::from(noise >> 16) / 65_536.0 - 0.5;
                let s = (t * frequency * std::f64::consts::TAU).sin() * syllable * 9_000.0
                    + hiss * 1_500.0;
                #[expect(clippy::cast_possible_truncation, reason = "test audio, in range")]
                (s as i16).to_le_bytes()
            })
            .collect()
    }

    /// One MPEG audio frame header, as a player reads it.
    #[derive(Debug)]
    struct FrameHeader {
        /// 0b11 MPEG-1, 0b10 MPEG-2, 0b00 MPEG-2.5.
        version: u8,
        /// 0b01 Layer III.
        layer: u8,
        bitrate_kbps: u32,
        sample_rate: u32,
        mono: bool,
        length: usize,
    }

    /// Parse the header at the start of `bytes` ourselves (ISO/IEC 13818-3 for MPEG-2).
    fn frame_header(bytes: &[u8]) -> Option<FrameHeader> {
        // MPEG-2 (and 2.5) Layer III bitrates by index.
        const BITRATES: [u32; 16] = [
            0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0,
        ];
        let [b0, b1, b2, b3] = *bytes.get(..4)? else {
            return None;
        };
        if b0 != 0xFF || b1 & 0xE0 != 0xE0 {
            return None;
        }
        let version = (b1 >> 3) & 3;
        let layer = (b1 >> 1) & 3;
        let bitrate_kbps = BITRATES[usize::from(b2 >> 4)];
        let sample_rate = match (version, (b2 >> 2) & 3) {
            (0b10, 0) => 22_050,
            (0b10, 1) => 24_000,
            (0b10, 2) => 16_000,
            _ => return None,
        };
        let padding = usize::from((b2 >> 1) & 1);
        let mono = b3 >> 6 == 3;
        // MPEG-2 Layer III: 576 samples, 72 × bitrate / rate bytes.
        let length = usize::try_from(72_000 * bitrate_kbps / sample_rate).ok()? + padding;
        Some(FrameHeader {
            version,
            layer,
            bitrate_kbps,
            sample_rate,
            mono,
            length,
        })
    }

    /// Every frame of `file`, which must be MPEG audio and nothing else.
    fn frames(file: &[u8]) -> Vec<FrameHeader> {
        let mut at = 0;
        let mut frames = Vec::new();
        while at < file.len() {
            let header = frame_header(&file[at..])
                .unwrap_or_else(|| panic!("no frame header at byte {at} of {}", file.len()));
            assert!(header.length > 4, "{header:?}");
            at += header.length;
            frames.push(header);
        }
        assert_eq!(at, file.len(), "the frames add up to the file");
        frames
    }

    #[test]
    fn mp3_is_mono_mpeg2_layer3_at_48_kbps() {
        // 2.5 s.
        let samples = 120_000;
        let (file, duration) = encode_mp3(&speechlike(samples)).unwrap();
        assert!((duration - 2.5).abs() < 1e-9, "exact, from the recording");
        assert_ne!(&file[..3], b"ID3", "no ID3v2 tag");
        let frames = frames(&file);
        for frame in &frames {
            assert_eq!(
                (
                    frame.version,
                    frame.layer,
                    frame.bitrate_kbps,
                    frame.sample_rate
                ),
                (0b10, 0b01, 48, MP3_SAMPLE_RATE),
                "MPEG-2 Layer III, 48 kbit/s CBR, 24 kHz: {frame:?}"
            );
            assert!(frame.mono);
            assert_eq!(frame.length, 144, "no padding at 24 kHz");
        }
        // No Xing/Info frame in front (its tag sits in the first frame) and no ID3v1 behind.
        assert!(!file[..144].windows(4).any(|w| w == b"Xing" || w == b"Info"));
        assert_ne!(&file[file.len() - 128..file.len() - 125], b"TAG");
        // The recording at 24 kHz, behind LAME's delay (576 + 529 samples), filled to whole
        // frames and flushed: at most that and two frames more than the audio.
        let audio = samples / 2;
        let coded = frames.len() * 576;
        assert!(
            (audio..=audio + 1_105 + 2 * 576).contains(&coded),
            "{coded} samples coded for {audio}"
        );
    }

    #[test]
    fn mp3_needs_audio() {
        assert!(matches!(encode_mp3(&[]), Err(VoiceError::Empty)));
        assert!(
            matches!(encode_mp3(&[1]), Err(VoiceError::Empty)),
            "half a sample"
        );
        // A single sample is a valid, short file.
        let (file, _) = encode_mp3(&[1, 0]).unwrap();
        assert!(!frames(&file).is_empty());
    }

    /// The longest recording (15 minutes, bridge/voicerecorder.cpp `MaxDurationMs`): 86 MB of
    /// PCM become 5.4 MB, in the buffer reserved up front (no copy left behind by growing).
    #[test]
    fn mp3_of_the_longest_recording_fits_its_buffer() {
        let samples = 15 * 60 * SAMPLE_RATE as usize;
        let (file, duration) = encode_mp3(&speechlike(samples)).unwrap();
        assert!((duration - 900.0).abs() < 1e-9);
        assert_eq!(file.capacity(), mp3_capacity(samples), "never grown");
        let per_second = file.len() as f64 / duration;
        assert!(
            (per_second - 6_000.0).abs() < 10.0,
            "{per_second} bytes a second"
        );
    }
}

#[cfg(test)]
mod fuzz_seeds {
    /// Writes core/fuzz/seeds/voice_decode/: a voice message as the app sends it, so the
    /// fuzzer starts inside the Ogg/Opus decoder instead of at its header check.
    /// `cargo test -p threesea-core --lib write_voice_seed -- --ignored`
    #[test]
    #[ignore = "writes fuzzing seeds"]
    fn write_voice_seed() {
        let pcm: Vec<u8> = (0..48_000_u32 / 2)
            .flat_map(|i| {
                let sample = (f64::from(i) * 0.05).sin() * 8000.0;
                #[expect(clippy::cast_possible_truncation, reason = "a test tone")]
                (sample as i16).to_le_bytes()
            })
            .collect();
        let (ogg, _) = super::encode(&pcm).unwrap();
        let dir = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("fuzz/seeds/voice_decode");
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("half-second-tone.ogg"), ogg).unwrap();
    }
}
