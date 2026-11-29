// SPDX-License-Identifier: AGPL-3.0-only
//! Favourite GIFs and stickers: pictures the user keeps to send again (from a chat, or from the
//! device), each kind in its own tab of the emoji panel. Both are ours: Threema for Android has
//! neither (its only sticker list is the photo editor's bundled one). A favourite and its
//! thumbnail are encrypted in the media store like pictures (`gif:<id>`, `gif-thumb:<id>`;
//! `sticker:<id>`, `sticker-thumb:<id>`); the table only knows the kind, sizes and a content
//! hash, so the same picture is kept once.
//!
//! A sticker is kept as it will leave: made fit to leave when it is added (from the device by
//! the bridge's FilePreparer, as "Send as sticker" makes it; from a message here, as a forward
//! would), so sending one needs nothing more than a GIF does.

use data_encoding::HEXLOWER;
use rusqlite::{OptionalExtension as _, params};
use serde_json::{Value, json};
use sha2::{Digest as _, Sha256};
use zeroize::Zeroizing;

use crate::{
    app::{ApiError, App},
    app_media::OutgoingFile,
    media::MediaPart,
    store::{Store, StoreError},
    web::images,
};

/// Schema (store migration 21).
pub(crate) const MIGRATION: &str = "
    CREATE TABLE gif_favourites (
        id        INTEGER PRIMARY KEY,
        hash      TEXT NOT NULL UNIQUE,
        width     INTEGER,
        height    INTEGER,
        size      INTEGER NOT NULL,
        added_at  INTEGER NOT NULL
    );";

/// Stickers beside the GIFs (store migration 49). The hash stays unique over both kinds: a GIF
/// favourite is a GIF and a sticker a PNG or WebP, so the same bytes can't be both.
pub(crate) const MIGRATION_KINDS: &str =
    "ALTER TABLE gif_favourites ADD COLUMN kind TEXT NOT NULL DEFAULT 'gif';";

/// Which tab a favourite is in.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum FavouriteKind {
    Gif,
    Sticker,
}

impl FavouriteKind {
    fn as_str(self) -> &'static str {
        match self {
            Self::Gif => "gif",
            Self::Sticker => "sticker",
        }
    }
}

/// One favourite, newest first in [`Store::favourites`].
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Favourite {
    pub id: i64,
    pub width: Option<u32>,
    pub height: Option<u32>,
}

/// Media store names of a favourite's parts.
#[must_use]
pub fn picture_name(kind: FavouriteKind, id: i64, part: MediaPart) -> String {
    match part {
        MediaPart::File => format!("{}:{id}", kind.as_str()),
        MediaPart::Thumbnail => format!("{}-thumb:{id}", kind.as_str()),
    }
}

impl Store {
    pub fn favourites(&self, kind: FavouriteKind) -> Result<Vec<Favourite>, StoreError> {
        let mut statement = self.conn.prepare(
            "SELECT id, width, height FROM gif_favourites WHERE kind = ?1
             ORDER BY added_at DESC, id DESC",
        )?;
        let rows = statement.query_map([kind.as_str()], |row| {
            Ok(Favourite {
                id: row.get(0)?,
                width: row.get(1)?,
                height: row.get(2)?,
            })
        })?;
        Ok(rows.collect::<Result<_, _>>()?)
    }

    pub fn favourite(&self, kind: FavouriteKind, id: i64) -> Result<Option<Favourite>, StoreError> {
        Ok(self
            .conn
            .query_row(
                "SELECT id, width, height FROM gif_favourites WHERE id = ?1 AND kind = ?2",
                params![id, kind.as_str()],
                |row| {
                    Ok(Favourite {
                        id: row.get(0)?,
                        width: row.get(1)?,
                        height: row.get(2)?,
                    })
                },
            )
            .optional()?)
    }

    /// Add a favourite with this content hash; `(id, new)`: an existing one moves to the front.
    pub fn add_favourite(
        &self,
        kind: FavouriteKind,
        hash: &str,
        width: Option<u32>,
        height: Option<u32>,
        size: usize,
    ) -> Result<(i64, bool), StoreError> {
        let now = crate::messages::now_ms();
        if let Some(id) = self
            .conn
            .query_row(
                "SELECT id FROM gif_favourites WHERE hash = ?1 AND kind = ?2",
                params![hash, kind.as_str()],
                |row| row.get::<_, i64>(0),
            )
            .optional()?
        {
            self.conn.execute(
                "UPDATE gif_favourites SET added_at = ?2 WHERE id = ?1",
                params![id, now],
            )?;
            return Ok((id, false));
        }
        self.conn.execute(
            "INSERT INTO gif_favourites (hash, width, height, size, added_at, kind)
             VALUES (?1, ?2, ?3, ?4, ?5, ?6)",
            params![
                hash,
                width,
                height,
                i64::try_from(size).unwrap_or(i64::MAX),
                now,
                kind.as_str()
            ],
        )?;
        Ok((self.conn.last_insert_rowid(), true))
    }

    pub fn remove_favourite(&self, kind: FavouriteKind, id: i64) -> Result<(), StoreError> {
        self.conn.execute(
            "DELETE FROM gif_favourites WHERE id = ?1 AND kind = ?2",
            params![id, kind.as_str()],
        )?;
        Ok(())
    }
}

/// A sticker's media type, by its bytes (it was made a PNG or WebP when it was added).
fn sticker_media_type(data: &[u8]) -> &'static str {
    if data.starts_with(b"RIFF") {
        "image/webp"
    } else {
        "image/png"
    }
}

impl App {
    /// `gifFavourites` / `stickerFavourites`: `{favourites: [{id, width, height}]}`, newest first.
    pub(crate) fn favourites_json(&self, kind: FavouriteKind) -> Result<Value, ApiError> {
        let favourites: Vec<Value> = self
            .store
            .favourites(kind)?
            .into_iter()
            .map(|f| json!({ "id": f.id, "width": f.width, "height": f.height }))
            .collect();
        Ok(json!({ "favourites": favourites }))
    }

    /// `addGifFavourite` / `addStickerFavourite`: from a GIF or sticker message (`message`), or
    /// from the device (the attached picture and thumbnail, or `path`, with `width`/`height`).
    /// Returns `{id}` and the list. A sticker must be one (`stickers.rs`), else `notSticker`.
    pub(crate) fn add_favourite(
        &mut self,
        kind: FavouriteKind,
        message: Option<i64>,
        path: Option<&str>,
        mut width: Option<u32>,
        mut height: Option<u32>,
    ) -> Result<Value, ApiError> {
        let not_one = || match kind {
            FavouriteKind::Gif => ApiError::NotGif,
            FavouriteKind::Sticker => ApiError::NotSticker,
        };
        let mut attachments = std::mem::take(&mut self.attachments).into_iter();
        let mut data = attachments.next().unwrap_or_default();
        let mut thumbnail = attachments.next().filter(|t| !t.is_empty());
        if let Some(message) = message {
            let stored = self.store.message(message)?;
            if let Some(stored) = &stored {
                self.check_readable(&stored.conversation)?;
            }
            let stored = stored
                .filter(|m| m.kind == "file")
                .ok_or_else(|| ApiError::Internal("no such file".into()))?;
            let body: Value = serde_json::from_str(&stored.body).unwrap_or_default();
            let media_type = body["mediaType"].as_str().unwrap_or_default();
            let fits = match kind {
                FavouriteKind::Gif => media_type.eq_ignore_ascii_case("image/gif"),
                FavouriteKind::Sticker => body["rendering"].as_str() == Some("sticker"),
            };
            if !fits {
                return Err(not_one());
            }
            let dimension = |field: &str| body[field].as_u64().and_then(|v| u32::try_from(v).ok());
            width = dimension("width");
            height = dimension("height");
            data = self
                .media
                .read(message, MediaPart::File)
                .map_err(|e| ApiError::Internal(e.to_string()))?
                .ok_or(ApiError::FileNotDownloaded)?;
            thumbnail = self
                .media
                .read(message, MediaPart::Thumbnail)
                .map_err(|e| ApiError::Internal(e.to_string()))?;
            if kind == FavouriteKind::Sticker {
                // Someone else's file: kept as it would be forwarded, without what it says
                // about itself, with a transparent thumbnail of its own.
                if !crate::stickers::can_be_sticker(&data) {
                    return Err(not_one());
                }
                let media_type = media_type.to_ascii_lowercase();
                let sent = images::sent_picture(&mut data, &media_type, None)
                    .map_err(|_| ApiError::PictureKeepsMetadata)?;
                if let Some((w, h)) = sent.and_then(|sent| sent.size) {
                    width = Some(w);
                    height = Some(h);
                }
                thumbnail = images::scaled_png(&data, images::SENT_THUMBNAIL_MAX)
                    .or_else(|| {
                        thumbnail.as_ref().and_then(|thumbnail| {
                            images::scaled_png(thumbnail, images::SENT_THUMBNAIL_MAX)
                        })
                    })
                    .map(Zeroizing::new);
            }
        } else if data.is_empty() {
            let path = path.ok_or_else(|| ApiError::Internal("no file".into()))?;
            let size = std::fs::metadata(path)
                .map_err(|e| ApiError::Internal(e.to_string()))?
                .len();
            if size > crate::media::MAX_BLOB_SIZE as u64 {
                return Err(ApiError::FileTooLarge);
            }
            data =
                Zeroizing::new(std::fs::read(path).map_err(|e| ApiError::Internal(e.to_string()))?);
        }
        let fits = match kind {
            FavouriteKind::Gif => data.starts_with(b"GIF8"),
            FavouriteKind::Sticker => crate::stickers::can_be_sticker(&data),
        };
        if !fits {
            return Err(not_one());
        }
        let hash = HEXLOWER.encode(&Sha256::digest(data.as_slice()));
        let (id, new) = self
            .store
            .add_favourite(kind, &hash, width, height, data.len())?;
        if new {
            let written = (|| {
                self.media
                    .write_picture(&picture_name(kind, id, MediaPart::File), &data)?;
                if let Some(thumbnail) = &thumbnail {
                    self.media
                        .write_picture(&picture_name(kind, id, MediaPart::Thumbnail), thumbnail)?;
                }
                Ok::<_, crate::media::MediaError>(())
            })();
            if let Err(error) = written {
                self.remove_favourite_files(kind, id);
                self.store.remove_favourite(kind, id)?;
                return Err(ApiError::Internal(error.to_string()));
            }
        }
        let mut result = self.favourites_json(kind)?;
        result["id"] = json!(id);
        Ok(result)
    }

    /// `removeGifFavourite` / `removeStickerFavourite`: returns the list.
    pub(crate) fn remove_favourite(
        &mut self,
        kind: FavouriteKind,
        id: i64,
    ) -> Result<Value, ApiError> {
        if self.store.favourite(kind, id)?.is_some() {
            self.store.remove_favourite(kind, id)?;
            self.remove_favourite_files(kind, id);
        }
        self.favourites_json(kind)
    }

    fn remove_favourite_files(&self, kind: FavouriteKind, id: i64) {
        for part in [MediaPart::File, MediaPart::Thumbnail] {
            self.media.remove_picture(&picture_name(kind, id, part));
        }
    }

    /// `sendGifFavourite` / `sendStickerFavourite`: send it to `identity` like a GIF from the
    /// device, or like a picture with "Send as sticker".
    pub(crate) async fn send_favourite(
        &mut self,
        kind: FavouriteKind,
        identity: String,
        id: i64,
    ) -> Result<Value, ApiError> {
        // Before anything of the favourite: the chat decides whether there is anything to do.
        self.readable_conversation(&identity)?;
        let favourite = self
            .store
            .favourite(kind, id)?
            .ok_or_else(|| ApiError::Internal("no such favourite".into()))?;
        let read = |part| {
            self.media
                .read_picture(&picture_name(kind, id, part))
                .map_err(|e| ApiError::Internal(e.to_string()))
        };
        let data =
            read(MediaPart::File)?.ok_or_else(|| ApiError::Internal("favourite missing".into()))?;
        let thumbnail = read(MediaPart::Thumbnail)?.unwrap_or_default();
        let (name, media_type, rendering) = match kind {
            FavouriteKind::Gif => ("favourite.gif", "image/gif", "media"),
            FavouriteKind::Sticker => ("sticker", sticker_media_type(&data), "sticker"),
        };
        self.attachments = vec![data, thumbnail];
        let result = self
            .send_file(OutgoingFile {
                identity,
                path: None,
                name: Some(name.into()),
                media_type: media_type.into(),
                caption: None,
                rendering: rendering.into(),
                width: favourite.width,
                height: favourite.height,
                duration: None,
                encode: None,
                keep_metadata: false,
            })
            .await;
        self.attachments.clear();
        result
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn favourites_are_kept_once_newest_first() {
        let dir = tempfile::tempdir().unwrap();
        let store = Store::open(&dir.path().join("db"), &[7; 32]).unwrap();
        let gif = FavouriteKind::Gif;
        let (a, new_a) = store
            .add_favourite(gif, "aa", Some(10), Some(20), 5)
            .unwrap();
        let (b, new_b) = store.add_favourite(gif, "bb", None, None, 6).unwrap();
        assert!(new_a && new_b);
        let ids = |kind| {
            store
                .favourites(kind)
                .unwrap()
                .iter()
                .map(|f| f.id)
                .collect::<Vec<_>>()
        };
        assert_eq!(ids(gif), [b, a]);
        // The same GIF again: no copy, back to the front.
        std::thread::sleep(std::time::Duration::from_millis(2));
        assert_eq!(
            store.add_favourite(gif, "aa", None, None, 5).unwrap(),
            (a, false)
        );
        assert_eq!(store.favourites(gif).unwrap()[0].id, a);
        assert_eq!(store.favourite(gif, a).unwrap().unwrap().width, Some(10));
        store.remove_favourite(gif, a).unwrap();
        assert_eq!(store.favourites(gif).unwrap().len(), 1);
        assert_eq!(store.favourite(gif, a).unwrap(), None);
    }

    #[test]
    fn stickers_are_a_list_of_their_own() {
        let dir = tempfile::tempdir().unwrap();
        let store = Store::open(&dir.path().join("db"), &[7; 32]).unwrap();
        let (gif, _) = store
            .add_favourite(FavouriteKind::Gif, "aa", None, None, 5)
            .unwrap();
        let (sticker, _) = store
            .add_favourite(FavouriteKind::Sticker, "bb", Some(4), Some(4), 6)
            .unwrap();
        let ids = |kind| {
            store
                .favourites(kind)
                .unwrap()
                .iter()
                .map(|f| f.id)
                .collect::<Vec<_>>()
        };
        assert_eq!(ids(FavouriteKind::Gif), [gif]);
        assert_eq!(ids(FavouriteKind::Sticker), [sticker]);
        // One kind's id names nothing of the other.
        assert_eq!(store.favourite(FavouriteKind::Sticker, gif).unwrap(), None);
        store.remove_favourite(FavouriteKind::Sticker, gif).unwrap();
        assert_eq!(ids(FavouriteKind::Gif), [gif]);
        assert_ne!(
            picture_name(FavouriteKind::Gif, 1, MediaPart::File),
            picture_name(FavouriteKind::Sticker, 1, MediaPart::File)
        );
    }
}
