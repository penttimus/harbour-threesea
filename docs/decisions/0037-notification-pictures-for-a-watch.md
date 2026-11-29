# 0037: A notification's picture for a watch stays in memory

## Context

Issue #39 (jmpx448): Amazfish, the Sailfish companion app for smartwatches, takes a
notification's picture from the standard hint `image-path`, a local file it reads by its path, and
sends it to the watch when the notification is opened there (about 15 kB in 15–20 s; the watch
shows at most about 320×320). Our chat notification of an image message carries only text.
Lipstick doesn't draw `image-path`, so the phone would look the same with it.

The picture would be a decrypted copy of something in the encrypted store, readable by another
app: an exception to CLAUDE.md §7.1. The reporter proposed four limits, and the user decided on
2026-11-29 that it is built exactly with them:

- only the thumbnail, which we already have;
- the file in memory only, gone at reboot, removed when the notification closes;
- only when the notification previews are on, and never for private chats;
- behind its own setting, off by default.

The reporter suggested `$XDG_RUNTIME_DIR`. Sailjail runs us under Firejail, whose `Base`
permission whitelists single entries of the runtime directory (the D-Bus and audio sockets and
the like); a whitelist there gives the sandbox a runtime directory of its own on a fresh tmpfs,
so a file we put there would most likely not be where Amazfish, outside the sandbox, looks. That
could not be checked here (no device, no SDK on this machine). The folder Share writes to was
chosen because the system's share dialog, outside the sandbox, reads from it (ADR 0031): the
system's temporary folder or `/dev/shm`, both tmpfs, and not private to the app. So that is
where these go too.

Amended 2026-11-29, after the first try with a watch (issue #39): the reporter measured, on a
Jolla Phone 2026 with Sailfish OS 5.2, that the sandbox has a `/tmp` and a runtime directory of
its own, and that `/dev/shm` is the system's. The picture was written to `/tmp` and Amazfish
found nothing at its path. `/dev/shm` comes first now, for these and for Share (ADR 0031).

`setHintValue` isn't available to QML (ADR 0033), so the hint is set through the bridge, as the
priority is.

## Decision

- Settings → Notifications → "Pictures for a watch", off by default, a device-local setting in
  the bridge's QSettings. It counts only with the notifications and "Show message content" on:
  the bridge tells the core the three together (`setNotificationPictures`) at the start and on
  every change; off, the core removes every picture.
- The core decides and writes. As the UI publishes a chat's notification it asks for the
  message's picture (`notificationPicture`); the core answers a path only for a received image or
  GIF whose thumbnail is on the device, in a chat that isn't private (whether the private chats
  are shown or not; a hidden one's message is `locked`, like every command), while the app lock is
  open, and with the setting on. It writes the thumbnail as it is (JPEG or PNG) into the memory-
  backed folder Share uses, checked against `/proc/self/mountinfo` to be tmpfs; without one, no
  picture, never the flash. Owner only (0600), created new (never over a file or a link already
  there), named `threesea-picture-<random>.jpg|png`: the name says nothing of the chat or the
  sender, and nothing about it is logged but fixed texts and error kinds.
- One per chat: the chat's previous picture goes whenever its notification shows another message,
  with or without a picture of its own.
- It goes:
  - when the notification is closed, by the user or by us (`dropNotificationPicture`);
  - when the chat is read (here, on a linked device, in Threema Web or from the notification), is
    deleted, or its picture's message is deleted;
  - at once when the chat is marked private, here or on a linked device (the core does it, not
    only the UI);
  - at the lock, when the app lock is on: the notifications show no chat then, and none is written
    until the app is opened again. Without the app lock the lock only hides the private chats,
    which never had one, and the notifications stay, with their pictures;
  - when the setting, the previews or the notifications go off;
  - at "Delete ID and data", at the end of the process, and when the app starts again, before the
    store is opened (what a crash or kill left).
- No deadline, unlike Share: the limit is the notification's life.

## Consequences

- An exception to CLAUDE.md §7.1, stated there: while a notification has its picture, every app of
  the same user can read it (and list the folder): `/dev/shm` is everyone's. That is the
  point for Amazfish, and the user's choice. A private chat's never gets one.
- Only our process removes pictures. After a crash or kill they stay until the app is started
  again or the device restarts.
- What Amazfish and the watch do with the picture is out of our hands.
- Notifications still shown from before a restart are taken over without a picture (the start
  removed the files).
- A thumbnail that arrives after the message updates the notification quietly, with the picture;
  whether Amazfish sends that update to the watch again was not seen.
- Not verified: that Amazfish, outside the sandbox, can read the folder (it is the one the share
  dialog reads, ADR 0031, also not run on a device), that it takes a plain path rather than a
  `file://` URL, how it treats an empty `image-path` after the picture was taken away, and the
  whole on a watch. The bridge's C++ was not compiled outside the SDK.
