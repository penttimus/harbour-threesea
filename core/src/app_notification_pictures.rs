// SPDX-License-Identifier: AGPL-3.0-only
//! Pictures for the chat notifications (issue #39, ADR 0037): a smartwatch companion (Amazfish)
//! takes a notification's picture from its `image-path` hint, a file it reads by its path, and
//! sends it to the watch. When the user turned this on (Settings → Notifications; and with the
//! notifications' previews on), the notification of an image message carries the message's
//! thumbnail as such a file.
//!
//! It is a decrypted copy, so it stays in memory only: the folder Share uses (the system's
//! temporary folder or `/dev/shm`, checked to be tmpfs; ADR 0031), owner only, under a random name
//! that names neither the chat nor the sender. One per chat at most, for as long as the chat's
//! notification shows that message. Never for a private chat, nor while the app lock is on; the
//! core decides, the UI only asks and passes the path on.
//!
//! The UI tells us whether it is on (`setNotificationPictures`, at the start and on every change of
//! the setting, the previews or the notifications), asks for a message's picture as it publishes
//! (`notificationPicture`, which also takes the chat's previous picture away) and lets go of it
//! when the notification closes (`dropNotificationPicture`). Here, besides: a chat read, deleted or
//! marked private (from anywhere), the picture's message deleted, the app lock coming on, the
//! setting off, all data deleted, and the process's end and start.

use std::{collections::HashMap, path::PathBuf};

use serde_json::{Value, json};

use crate::{
    app::{ApiError, App, Shared},
    media::MediaPart,
    providers::CoreEvent,
};

/// What these files are called: the prefix, then a random part and the picture's extension.
const PICTURE_PREFIX: &str = "threesea-picture-";

/// The pictures there are, by chat: the message each is of and its file.
#[derive(Default)]
pub(crate) struct NotificationPictures {
    /// The user's setting, with the previews and the notifications on (the UI tells us).
    on: bool,
    /// The app lock was opened since it last came on ([`Shared::app_lock_holds_pictures`]).
    app_open: bool,
    by_chat: HashMap<String, (i64, PathBuf)>,
}

impl Shared {
    /// While the app lock is on, notifications show no chat at all (the UI hides them), so there
    /// is nothing for a picture to go with. Not opened yet since the start counts as on.
    fn app_lock_holds_pictures(&self) -> Result<bool, ApiError> {
        if self.notification_pictures.borrow().app_open {
            return Ok(false);
        }
        Ok(self.store.lock()?.is_some_and(|lock| lock.app_lock))
    }

    /// The app lock was opened (`true`) or came on.
    pub(crate) fn pictures_app_lock(&self, open: bool) {
        self.notification_pictures.borrow_mut().app_open = open;
        if !open && self.app_lock_holds_pictures().unwrap_or(true) {
            self.remove_notification_pictures();
        }
    }

    /// The chat's picture, if it has one.
    pub(crate) fn drop_notification_picture(&self, chat: &str) {
        let removed = self.notification_pictures.borrow_mut().by_chat.remove(chat);
        if let Some((_, path)) = removed {
            remove_picture(&path);
        }
    }

    /// All of ours, also those left from before a restart.
    pub(crate) fn remove_notification_pictures(&self) {
        self.notification_pictures.borrow_mut().by_chat.clear();
        remove_all_notification_pictures();
    }
}

impl App {
    /// `setNotificationPictures`: off takes every picture away.
    pub(crate) fn set_notification_pictures(&self, on: bool) -> Value {
        self.notification_pictures.borrow_mut().on = on;
        if !on {
            self.remove_notification_pictures();
        }
        json!({})
    }

    /// `notificationPicture`: the picture for the chat notification that now shows this message,
    /// `{path}`, or `{}` if it gets none. The chat's previous picture goes in any case, unless it
    /// is this message's. A hidden private chat's message is `locked`, as for every command.
    pub(crate) fn notification_picture(&self, id: i64) -> Result<Value, ApiError> {
        let Some(message) = self.store.message(id)? else {
            return Ok(json!({}));
        };
        self.check_readable(&message.conversation)?;
        let chat = message.conversation.clone();
        let kept = self
            .notification_pictures
            .borrow()
            .by_chat
            .get(&chat)
            .filter(|(of, path)| *of == id && path.is_file())
            .map(|(_, path)| path.clone());
        if let Some(path) = kept
            && self.picture_allowed(&message)?
        {
            return Ok(json!({ "path": path.to_string_lossy() }));
        }
        self.drop_notification_picture(&chat);
        if !self.picture_allowed(&message)? {
            return Ok(json!({}));
        }
        let Some(thumbnail) = self
            .media
            .read(id, MediaPart::Thumbnail)
            .map_err(|error| ApiError::Internal(error.to_string()))?
        else {
            return Ok(json!({}));
        };
        let Some(folder) = crate::app_media::share_folder() else {
            tracing::warn!("no memory-backed folder for notification pictures");
            return Ok(json!({}));
        };
        let path = match write_picture(&folder, &thumbnail) {
            Ok(path) => path,
            Err(error) => {
                tracing::warn!(%error, "writing a notification picture failed");
                return Ok(json!({}));
            }
        };
        self.notification_pictures
            .borrow_mut()
            .by_chat
            .insert(chat, (id, path.clone()));
        Ok(json!({ "path": path.to_string_lossy() }))
    }

    /// Whether this message's notification may carry its thumbnail: on, the app lock open, not a
    /// private chat (§7.8: whether the chats are hidden or not), an image someone sent us.
    fn picture_allowed(&self, message: &crate::messages::Message) -> Result<bool, ApiError> {
        if !self.notification_pictures.borrow().on || self.app_lock_holds_pictures()? {
            return Ok(false);
        }
        if self.store.is_private(&message.conversation)? {
            return Ok(false);
        }
        Ok(!message.outgoing
            && message.kind == "file"
            && matches!(crate::messages::media_kind(&message.body), "image" | "gif"))
    }

    /// What follows an event, from the UI's commands, the connection or a linked device: a chat
    /// marked private, read or deleted, or the message of a picture deleted, takes it away.
    pub(crate) fn follow_notification_pictures(&self, event: &CoreEvent) {
        match event {
            CoreEvent::PrivateChanged {
                conversation,
                private: true,
            } => self.drop_notification_picture(conversation),
            CoreEvent::Call(json)
                if json["event"] == "conversationRead" || json["event"] == "chatDeleted" =>
            {
                if let Some(chat) = json["identity"].as_str() {
                    self.drop_notification_picture(chat);
                }
            }
            CoreEvent::MessagesChanged(messages) => {
                for message in messages {
                    let shown = self
                        .notification_pictures
                        .borrow()
                        .by_chat
                        .get(&message.conversation)
                        .is_some_and(|(of, _)| *of == message.id);
                    if shown && message.kind == "deleted" {
                        self.drop_notification_picture(&message.conversation);
                    }
                }
            }
            _ => {}
        }
    }
}

/// The extension Amazfish and the watch know the picture by: thumbnails are JPEG, or PNG.
fn picture_extension(data: &[u8]) -> &'static str {
    if data.starts_with(b"\x89PNG\r\n\x1a\n") {
        "png"
    } else {
        "jpg"
    }
}

/// Write it under a new random name, owner only; never over anything already there (a link
/// someone put there included).
fn write_picture(folder: &std::path::Path, data: &[u8]) -> std::io::Result<PathBuf> {
    use std::{io::Write as _, os::unix::fs::OpenOptionsExt as _};
    let mut random = [0_u8; 16];
    rand::RngCore::fill_bytes(&mut rand::rngs::OsRng, &mut random);
    let path = folder.join(format!(
        "{PICTURE_PREFIX}{}.{}",
        data_encoding::HEXLOWER.encode(&random),
        picture_extension(data)
    ));
    let written = std::fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .mode(0o600)
        .open(&path)
        .and_then(|mut file| file.write_all(data));
    if let Err(error) = written {
        remove_picture(&path);
        return Err(error);
    }
    Ok(path)
}

fn remove_picture(path: &std::path::Path) {
    match std::fs::remove_file(path) {
        Ok(()) => {}
        Err(error) if error.kind() == std::io::ErrorKind::NotFound => {}
        Err(error) => tracing::warn!(%error, "removing a notification picture failed"),
    }
}

/// Every picture of ours in the folder, also from before a restart (a crash, a kill): at the start
/// before the store is opened, at the end of the process, and when all of them go.
pub(crate) fn remove_all_notification_pictures() {
    // Every folder they may be in: an earlier version wrote into the temporary folder.
    for folder in crate::app_media::share_folders() {
        remove_all_in(&folder);
    }
}

/// Only this user's, and only files (not what a link points at): the folder is everyone's.
fn remove_all_in(folder: &std::path::Path) {
    use std::os::unix::fs::MetadataExt as _;
    let Ok(entries) = std::fs::read_dir(folder) else {
        return;
    };
    let owner = rustix::process::geteuid().as_raw();
    for entry in entries.flatten() {
        let name = entry.file_name();
        if !name
            .to_str()
            .is_some_and(|name| name.starts_with(PICTURE_PREFIX))
        {
            continue;
        }
        let Ok(metadata) = entry.metadata() else {
            continue;
        };
        if metadata.uid() == owner && !metadata.is_dir() {
            remove_picture(&entry.path());
        }
    }
}

#[cfg(test)]
mod tests {
    use std::path::Path;

    use serde_json::json;

    use super::*;
    use crate::app::StartConfig;

    fn app() -> (tempfile::TempDir, App, PathBuf) {
        let dir = tempfile::tempdir().unwrap();
        let app = App::new(
            &StartConfig {
                data_dir: dir.path().to_owned(),
                app_version: "0.1.0".into(),
                language: "en".into(),
                country: "US".into(),
                model: "test".into(),
                os_version: "5.1".into(),
                pictures_dir: None,
                calls: false,
                log_level: None,
                update_check: false,
            },
            &[3; 32],
        )
        .unwrap();
        let folder = dir.path().join("memory");
        std::fs::create_dir(&folder).unwrap();
        crate::app_media::SHARE_FOLDER_FOR_TESTS
            .with(|shared| *shared.borrow_mut() = Some(folder.clone()));
        (dir, app, folder)
    }

    fn call(app: &mut App, request: serde_json::Value) -> serde_json::Value {
        let reply = tokio::runtime::Builder::new_current_thread()
            .build()
            .unwrap()
            .block_on(app.handle(&request.to_string()));
        serde_json::from_str(&reply).unwrap()
    }

    const JPEG: &[u8] = b"\xff\xd8\xff\xe0 a thumbnail";

    /// An image someone sent in this chat, with its thumbnail on the device.
    fn image(app: &App, chat: &str, message_id: u64) -> i64 {
        app.store
            .upsert_contact(&crate::contacts::test_contact(chat))
            .unwrap();
        let body = json!({"mediaType": "image/jpeg", "rendering": "media", "thumbnail": true,
                          "thumbnailState": 2, "fileState": 0})
        .to_string();
        let id = app
            .store
            .insert_incoming(chat, message_id, "file", &body, 1)
            .unwrap()
            .unwrap()
            .id;
        app.media.write(id, MediaPart::Thumbnail, JPEG).unwrap();
        id
    }

    fn on(app: &mut App, on: bool) {
        let reply = call(
            app,
            json!({"id": 1, "cmd": "setNotificationPictures", "on": on}),
        );
        assert_eq!(reply["ok"], true, "{reply}");
    }

    fn picture(app: &mut App, message: i64) -> serde_json::Value {
        call(
            app,
            json!({"id": 2, "cmd": "notificationPicture", "message": message}),
        )
    }

    fn files_in(folder: &Path) -> usize {
        std::fs::read_dir(folder).unwrap().count()
    }

    #[test]
    fn an_image_gets_its_thumbnail_in_memory_owner_only_under_a_random_name() {
        use std::os::unix::fs::PermissionsExt as _;
        let (_dir, mut app, folder) = app();
        on(&mut app, true);
        let message = image(&app, "ABCD1234", 1);
        let reply = picture(&mut app, message);
        let path = reply["result"]["path"].as_str().unwrap().to_owned();
        let path = Path::new(&path);
        assert_eq!(path.parent().unwrap(), folder);
        assert_eq!(std::fs::read(path).unwrap(), JPEG);
        let mode = std::fs::metadata(path).unwrap().permissions().mode();
        assert_eq!(mode & 0o777, 0o600);
        let name = path.file_name().unwrap().to_str().unwrap();
        assert!(name.starts_with(PICTURE_PREFIX) && name.ends_with(".jpg"));
        assert!(
            !name.contains("ABCD1234"),
            "the name says nothing of the chat"
        );
        assert_eq!(
            picture(&mut app, message)["result"]["path"],
            reply["result"]["path"],
            "asked again, the same file"
        );
        assert_eq!(files_in(&folder), 1);
    }

    #[test]
    fn nothing_is_written_with_the_setting_off() {
        let (_dir, mut app, folder) = app();
        let message = image(&app, "ABCD1234", 1);
        assert_eq!(picture(&mut app, message)["result"], json!({}));
        on(&mut app, true);
        on(&mut app, false);
        assert_eq!(picture(&mut app, message)["result"], json!({}));
        assert_eq!(files_in(&folder), 0);
    }

    #[test]
    fn turning_it_off_takes_every_picture() {
        let (_dir, mut app, folder) = app();
        on(&mut app, true);
        let first = image(&app, "ABCD1234", 1);
        let second = image(&app, "EFGH5678", 1);
        picture(&mut app, first);
        picture(&mut app, second);
        assert_eq!(files_in(&folder), 2);
        on(&mut app, false);
        assert_eq!(files_in(&folder), 0);
    }

    #[test]
    fn a_private_chat_never_gets_one_hidden_or_not() {
        let (_dir, mut app, folder) = app();
        on(&mut app, true);
        let set = json!({"id": 1, "cmd": "setLock", "enabled": true, "pin": "2468"});
        assert_eq!(call(&mut app, set)["ok"], true);
        let message = image(&app, "ABCD1234", 1);
        app.store.set_private("ABCD1234", true).unwrap();
        assert_eq!(picture(&mut app, message)["error"]["kind"], "locked");
        let unlock = json!({"id": 2, "cmd": "unlock", "pin": "2468", "privateChats": true});
        assert_eq!(call(&mut app, unlock)["ok"], true);
        assert_eq!(picture(&mut app, message)["result"], json!({}));
        assert_eq!(files_in(&folder), 0);
    }

    #[test]
    fn marking_the_chat_private_takes_its_picture_at_once() {
        let (_dir, mut app, folder) = app();
        on(&mut app, true);
        let set = json!({"id": 1, "cmd": "setLock", "enabled": true, "pin": "2468"});
        assert_eq!(call(&mut app, set)["ok"], true);
        let message = image(&app, "ABCD1234", 1);
        let other = image(&app, "EFGH5678", 1);
        picture(&mut app, message);
        picture(&mut app, other);
        app.mark_private("ABCD1234", true).unwrap();
        assert_eq!(files_in(&folder), 1, "the other chat's stays");
        assert!(
            !app.notification_pictures
                .borrow()
                .by_chat
                .contains_key("ABCD1234")
        );
    }

    /// From a linked device the mark comes as an event only.
    #[test]
    fn a_private_mark_from_elsewhere_takes_it_too() {
        let (_dir, mut app, folder) = app();
        on(&mut app, true);
        let message = image(&app, "ABCD1234", 1);
        picture(&mut app, message);
        app.gate_media(&CoreEvent::PrivateChanged {
            conversation: "ABCD1234".into(),
            private: true,
        });
        assert_eq!(files_in(&folder), 0);
    }

    #[test]
    fn closing_the_notification_takes_it() {
        let (_dir, mut app, folder) = app();
        on(&mut app, true);
        let message = image(&app, "ABCD1234", 1);
        picture(&mut app, message);
        let drop = json!({"id": 3, "cmd": "dropNotificationPicture", "identity": "ABCD1234"});
        assert_eq!(call(&mut app, drop)["ok"], true);
        assert_eq!(files_in(&folder), 0);
    }

    #[test]
    fn reading_or_deleting_the_chat_or_the_message_takes_it() {
        let (_dir, mut app, folder) = app();
        on(&mut app, true);
        let message = image(&app, "ABCD1234", 1);
        for event in [
            CoreEvent::Call(json!({"event": "conversationRead", "identity": "ABCD1234"})),
            CoreEvent::Call(json!({"event": "chatDeleted", "identity": "ABCD1234"})),
        ] {
            picture(&mut app, message);
            assert_eq!(files_in(&folder), 1);
            app.gate_media(&event);
            assert_eq!(files_in(&folder), 0);
        }
        picture(&mut app, message);
        let mut deleted = app.store.message(message).unwrap().unwrap();
        deleted.kind = "deleted".into();
        app.gate_media(&CoreEvent::MessagesChanged(vec![deleted]));
        assert_eq!(files_in(&folder), 0);
    }

    #[test]
    fn a_newer_message_in_the_chat_replaces_it() {
        let (_dir, mut app, folder) = app();
        on(&mut app, true);
        let first = image(&app, "ABCD1234", 1);
        let first_path = picture(&mut app, first)["result"]["path"].clone();
        let second = image(&app, "ABCD1234", 2);
        let second_path = picture(&mut app, second)["result"]["path"].clone();
        assert_ne!(first_path, second_path);
        assert_eq!(files_in(&folder), 1);
        let text = app
            .store
            .insert_incoming("ABCD1234", 3, "text", "words", 1)
            .unwrap()
            .unwrap()
            .id;
        assert_eq!(picture(&mut app, text)["result"], json!({}));
        assert_eq!(
            files_in(&folder),
            0,
            "a text has none, and takes the last one away"
        );
    }

    #[test]
    fn neither_without_a_thumbnail_nor_for_other_files() {
        let (_dir, mut app, folder) = app();
        on(&mut app, true);
        let message = image(&app, "ABCD1234", 1);
        app.media.remove(message);
        assert_eq!(picture(&mut app, message)["result"], json!({}));
        let body = json!({"mediaType": "application/pdf", "rendering": "file",
                          "thumbnail": true, "thumbnailState": 2})
        .to_string();
        let pdf = app
            .store
            .insert_incoming("ABCD1234", 2, "file", &body, 1)
            .unwrap()
            .unwrap()
            .id;
        app.media.write(pdf, MediaPart::Thumbnail, JPEG).unwrap();
        assert_eq!(picture(&mut app, pdf)["result"], json!({}));
        assert_eq!(files_in(&folder), 0);
    }

    #[test]
    fn the_app_lock_takes_them_and_holds_new_ones_until_opened() {
        let (_dir, mut app, folder) = app();
        on(&mut app, true);
        let set = json!({"id": 1, "cmd": "setLock", "enabled": true, "pin": "2468",
                         "appLock": true});
        assert_eq!(
            call(&mut app, set)["ok"],
            true,
            "setting it is with the PIN"
        );
        let message = image(&app, "ABCD1234", 1);
        assert!(picture(&mut app, message)["result"]["path"].is_string());
        assert_eq!(call(&mut app, json!({"id": 2, "cmd": "lock"}))["ok"], true);
        assert_eq!(files_in(&folder), 0);
        assert_eq!(picture(&mut app, message)["result"], json!({}));
        let unlock = json!({"id": 3, "cmd": "unlock", "pin": "2468", "privateChats": false});
        assert_eq!(call(&mut app, unlock)["ok"], true);
        assert!(picture(&mut app, message)["result"]["path"].is_string());
    }

    /// Only private chats to hide, the notifications stay, and so do their pictures.
    #[test]
    fn a_lock_without_the_app_lock_leaves_them() {
        let (_dir, mut app, folder) = app();
        on(&mut app, true);
        let set = json!({"id": 1, "cmd": "setLock", "enabled": true, "pin": "2468"});
        assert_eq!(call(&mut app, set)["ok"], true);
        let message = image(&app, "ABCD1234", 1);
        picture(&mut app, message);
        assert_eq!(call(&mut app, json!({"id": 2, "cmd": "lock"}))["ok"], true);
        assert_eq!(files_in(&folder), 1);
    }

    #[test]
    fn deleting_all_data_takes_them() {
        let (_dir, mut app, folder) = app();
        on(&mut app, true);
        let message = image(&app, "ABCD1234", 1);
        picture(&mut app, message);
        tokio::runtime::Builder::new_current_thread()
            .enable_all()
            .build()
            .unwrap()
            .block_on(app.delete_all_data())
            .unwrap();
        assert_eq!(files_in(&folder), 0);
    }

    /// Left by a process that crashed or was killed: the next start's sweep takes ours, and only
    /// ours — not another user's, not a folder, not other files there.
    #[test]
    fn the_sweep_takes_leftovers_and_nothing_else() {
        let dir = tempfile::tempdir().unwrap();
        let folder = dir.path();
        std::fs::write(folder.join(format!("{PICTURE_PREFIX}00.jpg")), JPEG).unwrap();
        std::fs::write(folder.join("someone-elses.jpg"), JPEG).unwrap();
        std::fs::create_dir(folder.join(format!("{PICTURE_PREFIX}dir"))).unwrap();
        std::fs::write(folder.join("target"), JPEG).unwrap();
        std::os::unix::fs::symlink(
            folder.join("target"),
            folder.join(format!("{PICTURE_PREFIX}link.jpg")),
        )
        .unwrap();
        remove_all_in(folder);
        let mut left: Vec<String> = std::fs::read_dir(folder)
            .unwrap()
            .map(|entry| entry.unwrap().file_name().into_string().unwrap())
            .collect();
        left.sort();
        assert_eq!(
            left,
            [
                "someone-elses.jpg".to_owned(),
                "target".to_owned(),
                format!("{PICTURE_PREFIX}dir"),
            ],
            "the link itself goes, what it points at stays"
        );
    }

    #[test]
    fn a_png_thumbnail_keeps_its_kind() {
        assert_eq!(picture_extension(b"\x89PNG\r\n\x1a\nrest"), "png");
        assert_eq!(picture_extension(JPEG), "jpg");
    }
}
