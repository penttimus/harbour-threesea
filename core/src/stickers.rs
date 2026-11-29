// SPDX-License-Identifier: AGPL-3.0-only
//! Whether a picked picture may go as a sticker (rendering type 2: shown without a bubble). Like
//! Android's keyboard stickers (`ContentCommitComposeEditText.isSticker`): only a picture that
//! really has transparent pixels, as a sticker on an opaque square would just be a photo without
//! its bubble. Here a single still PNG or WebP; an animation is not offered (APNG, animated WebP),
//! as the sticker leaves as one PNG (`FilePreparer`, as on Android). The bridge asks before it
//! offers "Send as sticker"; the user's choice decides, this only says where it makes sense.

use std::io::{Cursor, Read};
use std::path::Path;

use image::{DynamicImage, ImageDecoder, ImageFormat, ImageReader};

/// A larger file is no sticker (and isn't read whole to find out).
const FILE_MAX: u64 = 16 * 1024 * 1024;
/// A larger picture isn't decoded to look at its pixels: a sticker is a few hundred pixels wide
/// (Android's are drawn at most 512 px), and this runs before anything is sent.
const PIXELS_MAX: u64 = 2048 * 2048;

const PNG_SIGNATURE: &[u8] = b"\x89PNG\r\n\x1a\n";

/// What a PNG's chunks before its pixels say: whether it can hold transparency at all (an alpha
/// channel or a `tRNS` chunk), and whether it is an animation (`acTL`). `None`: not a PNG.
fn png_head(data: &[u8]) -> Option<(bool, bool)> {
    let mut rest = data.strip_prefix(PNG_SIGNATURE)?;
    let mut alpha = None;
    let mut animated = false;
    loop {
        let (length, after) = rest.split_first_chunk::<4>()?;
        let (name, after) = after.split_first_chunk::<4>()?;
        let length = usize::try_from(u32::from_be_bytes(*length)).ok()?;
        let content = after.get(..length)?;
        match name {
            b"IHDR" => {
                // Grey with alpha (4) or colour with alpha (6).
                alpha = Some(matches!(content.get(9)?, 4 | 6));
            }
            b"tRNS" => alpha = Some(true),
            b"acTL" => animated = true,
            b"IDAT" => return Some((alpha?, animated)),
            _ => {}
        }
        // The chunk's checksum after its content.
        rest = after.get(length.checked_add(4)?..)?;
    }
}

/// Whether some pixel of a decoded picture isn't opaque.
fn has_transparent_pixel(image: &DynamicImage) -> bool {
    match image {
        DynamicImage::ImageRgba8(image) => image.pixels().any(|pixel| pixel.0[3] < u8::MAX),
        DynamicImage::ImageLumaA8(image) => image.pixels().any(|pixel| pixel.0[1] < u8::MAX),
        DynamicImage::ImageRgba16(image) => image.pixels().any(|pixel| pixel.0[3] < u16::MAX),
        DynamicImage::ImageLumaA16(image) => image.pixels().any(|pixel| pixel.0[1] < u16::MAX),
        DynamicImage::ImageRgba32F(image) => image.pixels().any(|pixel| pixel.0[3] < 1.0),
        _ => false,
    }
}

fn png_is_transparent_still(data: &[u8]) -> bool {
    let Some((alpha, animated)) = png_head(data) else {
        return false;
    };
    if !alpha || animated {
        return false;
    }
    let Ok(decoder) = ImageReader::with_format(Cursor::new(data), ImageFormat::Png).into_decoder()
    else {
        return false;
    };
    let (width, height) = decoder.dimensions();
    if u64::from(width) * u64::from(height) > PIXELS_MAX {
        return false;
    }
    DynamicImage::from_decoder(decoder).is_ok_and(|image| has_transparent_pixel(&image))
}

/// Whether a picture, by its bytes (whatever its name says), may go as a sticker.
#[must_use]
pub fn can_be_sticker(data: &[u8]) -> bool {
    if data.starts_with(PNG_SIGNATURE) {
        png_is_transparent_still(data)
    } else {
        crate::webp::is_transparent_still(data)
    }
}

/// The same for a file: false if it can't be read or is too large. Reads and decodes it, so not
/// for the GUI thread.
#[must_use]
pub fn file_can_be_sticker(path: &Path) -> bool {
    let Ok(file) = std::fs::File::open(path) else {
        return false;
    };
    let mut data = Vec::new();
    // One byte more than allowed tells it is too large.
    if file.take(FILE_MAX + 1).read_to_end(&mut data).is_err() || data.len() as u64 > FILE_MAX {
        return false;
    }
    can_be_sticker(&data)
}

/// Pictures for other modules' tests.
#[cfg(test)]
pub(crate) mod fixture {
    use super::*;

    /// A PNG of 4 x 4, with one transparent pixel or none, written by the image crate.
    pub(crate) fn png(transparent: bool) -> Vec<u8> {
        let mut image = image::RgbaImage::from_pixel(4, 4, image::Rgba([10, 200, 30, 255]));
        if transparent {
            image.put_pixel(1, 1, image::Rgba([0, 0, 0, 0]));
        }
        let mut out = Vec::new();
        DynamicImage::ImageRgba8(image)
            .write_to(&mut Cursor::new(&mut out), ImageFormat::Png)
            .unwrap();
        out
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::web::images::fixture::{png_chunk, png_with_text};

    /// `png` with a chunk put in right after its header chunk.
    fn with_chunk(png: &[u8], chunk: &[u8]) -> Vec<u8> {
        // The signature (8) and the header chunk (4 + 4 + 13 + 4).
        [&png[..33], chunk, &png[33..]].concat()
    }

    #[test]
    fn only_a_transparent_still_picture_is_a_sticker() {
        assert!(can_be_sticker(&fixture::png(true)));
        // An alpha channel isn't enough: every pixel opaque is a photo.
        assert!(!can_be_sticker(&fixture::png(false)));
        assert!(can_be_sticker(&png_with_text(true)), "half transparent");
        assert!(!can_be_sticker(&png_with_text(false)), "no alpha channel");
        // An APNG would leave as its first picture: not offered.
        let animated = with_chunk(
            &fixture::png(true),
            &png_chunk(b"acTL", &[0, 0, 0, 2, 0, 0, 0, 0]),
        );
        assert!(!can_be_sticker(&animated));
        // Cut off before its pixels, or not a picture at all.
        assert!(!can_be_sticker(&fixture::png(true)[..40]));
        assert!(!can_be_sticker(b"\x89PNG\r\n\x1a\n"));
        assert!(!can_be_sticker(b"\xff\xd8\xff\xe0 a JPEG"));
        assert!(!can_be_sticker(b""));
    }

    #[test]
    fn a_large_picture_is_not_decoded_to_find_out() {
        let mut image = image::RgbaImage::new(2049, 2048);
        image.put_pixel(0, 0, image::Rgba([0, 0, 0, 0]));
        let mut out = Vec::new();
        DynamicImage::ImageRgba8(image)
            .write_to(&mut Cursor::new(&mut out), ImageFormat::Png)
            .unwrap();
        assert!(!can_be_sticker(&out));
    }

    #[test]
    fn a_webp_is_told_by_its_header() {
        use crate::webp::fixture::{chunk, file};
        let with_alpha = file(&[
            chunk(b"VP8X", &[0x10, 0, 0, 0, 63, 1, 0, 239, 0, 0]),
            chunk(b"ALPH", b"a"),
            chunk(b"VP8 ", b"PICTURE"),
        ]);
        assert!(can_be_sticker(&with_alpha));
        assert!(!can_be_sticker(&crate::webp::fixture::still()));
        assert!(!can_be_sticker(&crate::webp::fixture::animated()));
    }

    #[test]
    fn a_file_is_read_to_find_out() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("a.png");
        std::fs::write(&path, fixture::png(true)).unwrap();
        assert!(file_can_be_sticker(&path));
        std::fs::write(&path, fixture::png(false)).unwrap();
        assert!(!file_can_be_sticker(&path));
        assert!(!file_can_be_sticker(&dir.path().join("none.png")));
        assert!(!file_can_be_sticker(dir.path()), "a folder");
    }
}
