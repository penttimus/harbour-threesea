# Changelog

All notable changes. Versions follow `MAJOR.MINOR.PATCH`; each release is built from the
`release` branch and tagged `v<version>` (see [docs/release.md](docs/release.md)).

## [Unreleased]

## [0.5.0] - 2026-12-05

Calls that work with Bluetooth headsets and can be answered on a locked phone, voice messages
that Threema for iOS shows as voice messages, stickers, and pictures for a watch.

Added:

- Settings → Notifications → "Pictures for a watch": the notification of a received picture also
  carries the picture, so that a connected watch (through Amazfish) can show it. Lipstick doesn't
  draw it, so the phone looks the same. Off by default and only with "Show message content"; never
  for private chats. The picture is the message's thumbnail, kept unencrypted in the phone's memory
  only while its notification is shown, under a name that says nothing. The idea is
  [jmpx448](https://github.com/jmpx448)'s
  ([#39](https://github.com/penttimus/harbour-threesea/issues/39)), by
  [penttimus](https://github.com/penttimus).
- A close button at the top right of the picture viewer and the video player, shown with their
  other controls, by [penttimus](https://github.com/penttimus).
- "Send as sticker" for a picked PNG or WebP picture with transparent pixels: it goes out as a
  sticker, as Threema for Android sends one from the keyboard, so the other side shows it
  without a bubble. Like a photo it is made anew without what its file says about itself, but
  always as a PNG with its transparency, and its thumbnail too; a forwarded sticker stays one.
  Animated pictures aren't offered, by [penttimus](https://github.com/penttimus), suggested by
  [jmpx448](https://github.com/jmpx448) ([#38](https://github.com/penttimus/harbour-threesea/issues/38)).
- Favourite stickers, in a tab of their own in the emoji panel beside the favourite GIFs and
  kept the same way, encrypted on the phone: add a picture with a transparent background from
  the device, or long press a sticker in a chat → "Add to favourite stickers"; a tap sends it as a
  sticker, a long press removes it. Threema for Android has no such list; this is Threesea's own,
  by [penttimus](https://github.com/penttimus), suggested by
  [jmpx448](https://github.com/jmpx448) ([#38](https://github.com/penttimus/harbour-threesea/issues/38)).

Changed:

- Voice messages that can't be AAC go as MP3 instead of Opus, so that Threema for iOS shows them as
  voice messages too: always from Lite, and from Full where the phone has no Android AAC encoder
  or it fails. MP3 at 48 kbit/s mono (about 360 kB a minute), made in the app by the bundled LAME
  encoder (LGPL; MP3's patents have expired), from the recording in memory. Received and older
  Opus messages still play. Whether your own sent MP3 messages play back depends on the phone's
  player, as for AAC, by [penttimus](https://github.com/penttimus).
- Search: with two characters typed, the names of chats and contacts are searched as you type,
  and Enter searches the messages too ("Press Enter to search messages"); from three characters
  on, messages are searched as you type, as before. Two characters used to go through the whole
  history at every pause, by [penttimus](https://github.com/penttimus).
- Bundled libraries are up to date: the Rust crates within their pinned lines, among them url
  2.5.9 for the advisory RUSTSEC-2026-0592; zip 9.9.0, which checks an archive's directory more
  strictly when reading a backup; and opus-pure 0.2.5, whose 0.2.4 fixed voice messages in Opus
  that came out corrupt for very low-pitched sound (around 47 Hz), by
  [penttimus](https://github.com/penttimus).

Fixed:

- Calls: the volume keys show the system's own volume bar during a call, and the app no longer
  keeps them from the system, which also held back its screenshot shortcut. Reported by
  [jmpx448](https://github.com/jmpx448)
  ([#49](https://github.com/penttimus/harbour-threesea/issues/49)), by
  [penttimus](https://github.com/penttimus).
- A call ringing on a locked phone left the display dark and showed nothing to answer with
  (Full): the phone refused the call's notification, so there never was one. Now the display
  comes on and the call shows above the lock screen, as a phone call does: who calls, decline
  and answer, without the phone's code. The answered call stays there with mute, loudspeaker
  and hang up; the app itself opens only once the phone is unlocked. Behind the app lock and for
  a private chat it says "Incoming call" and names nobody. Two switches under Settings → Calls →
  Lock screen, both on: "Answer calls on the lock screen" (off: the phone has to be unlocked
  first, as before) and "Show who is calling" (off: neither the call above the lock screen nor
  its notification names the caller). Reported by
  [jmpx448](https://github.com/jmpx448)
  ([#49](https://github.com/penttimus/harbour-threesea/issues/49)), by
  [penttimus](https://github.com/penttimus).
- A data backup holding a chat too large to be read back was written, reported as done, and
  older backups made room for it. Such a backup is now refused ("This backup exceeds the restore
  limits. Earlier backups have been kept."), and the backup page names the chat, by
  [penttimus](https://github.com/penttimus).
- Keeping only the last backups counted every file in the folder that was named like a backup,
  so another ID's backups there, or copied ones, could be removed. Only backups this installation
  wrote into that folder are counted and removed now; all others are left alone, by
  [penttimus](https://github.com/penttimus).
- Data backups and chat exports never write over a file that is already there: what is being
  written has a random name and is the owner's alone, and what an interrupted export left is
  removed at the next start, by [penttimus](https://github.com/penttimus).
- Choosing a location to send kept asking for the position after the app had been left. It
  stops then, and the map and the places wait until the app is in front again, by
  [penttimus](https://github.com/penttimus).
- Sending a voice message showed nothing until its bubble was there, which for a long one on a
  phone could take seconds. Now "Sending voice message" with a busy indicator stands above the
  input from the tap until the bubble appears (with the count when several are on their way);
  typing and recording stay free meanwhile. A voice message whose answer came only after its
  chat had been closed no longer runs into the closed page, and its error is still shown, by
  [penttimus](https://github.com/penttimus).
- Voice messages reached iPhones as files, as Threema for iOS only shows AAC in MP4 as a voice
  message and Qt's recorder offers no AAC on Sailfish phones, so they went as Opus. The Full
  flavour now makes them AAC in MP4 like Threema for Android (mono, 32 kbit/s), through the
  phone's own Android encoder (gst-droid's `droidaenc`). Nothing is bundled for it and the
  recording stays in memory. The sent audio can end with up to 170 ms of silence, which the
  encoder needs to give out the recording's end. Where that fails or the phone has no such
  encoder, and in Lite, the message goes as MP3 (see "Changed"), by
  [penttimus](https://github.com/penttimus).
- During a call in a headset, wired or Bluetooth, the call's page no longer goes black and deaf
  to touch when something covers the sensor at the top of the phone: that is for a phone held to
  the ear, and it took the hang-up button away from a hand that held the phone. And a call the
  other side ends is no longer filed as failed when its connection goes a moment before its
  hang-up arrives. Reported by [jmpx448](https://github.com/jmpx448)
  ([#49](https://github.com/penttimus/harbour-threesea/issues/49)), by
  [penttimus](https://github.com/penttimus).
- Calls are heard in a Bluetooth headset, with its microphone (Full): they stayed on the phone
  while Bluetooth headphones were connected. The volume for calls in a headset is one of its own,
  which nobody sets on purpose; where it stood at zero the call was silent. A call in the headset
  now sets a volume of zero to a low, audible one; turned down again with the keys, it stays
  down. Everywhere else zero stays zero. Reported and tried out by
  [jmpx448](https://github.com/jmpx448)
  ([#26](https://github.com/penttimus/harbour-threesea/issues/26)), by
  [penttimus](https://github.com/penttimus).
- What is handed to other apps as a file, the copies for Share and the pictures for a watch, is
  written to `/dev/shm` instead of the temporary folder. On Sailfish OS 5.2 the app's sandbox has
  a temporary folder of its own, where nothing outside finds a file: the watch got no picture.
  `/dev/shm` is kept in memory just the same and is the same for every app. Found and measured by
  [jmpx448](https://github.com/jmpx448)
  ([#39](https://github.com/penttimus/harbour-threesea/issues/39)), by
  [penttimus](https://github.com/penttimus).
- A GIF added to the favourites from a message only showed in the emoji panel after it had been
  closed and opened again; it is there at once now, by [penttimus](https://github.com/penttimus).

Faster:

- Less work in the background: a group call that shows in an open chat is asked for once every
  ten seconds, not twice; a wake no longer goes through every file message to find downloads to
  try again; and without any network the app stops trying to connect, looks once an hour, and
  is back when the network is, by [penttimus](https://github.com/penttimus).
- Data backups and chat exports of long chats are written page by page instead of holding the
  whole chat in memory, and pictures and videos, which are compressed already, go into the
  archive as they are, by [penttimus](https://github.com/penttimus).
- A new profile or group picture is prepared beside the interface, which no longer stands still
  for it: the centre square is taken, also of a panorama, and pictures of more than 30
  megapixels are refused, by [penttimus](https://github.com/penttimus).

Known:

- The first call after a Bluetooth headset has connected was twice heard from the phone's
  earpiece although the call was sent to the headset; the next call was fine. It could not be
  brought about again in four tries, so nothing has been changed for it yet
  ([#53](https://github.com/penttimus/harbour-threesea/issues/53)).
- Hanging up once did not end the call on the other side, which went on until it was ended
  there. The cause was not found and it has not been seen since; the log now says whether a
  hang-up was asked for ([#49](https://github.com/penttimus/harbour-threesea/issues/49)).
- Voice messages as AAC and MP3 follow what Threema for iOS's source shows as a voice message;
  nobody has looked at one on an iPhone yet. MP3 (Lite, and Full without the phone's encoder)
  has not been sent from a phone yet.
- Calls: the screenshot shortcut during a call and the system's volume bar with a headset have
  not been confirmed on a phone; the bar on the earpiece has.
- `cargo audit` passes over RUSTSEC-2026-0620 in `curve25519-dalek` 4.1.3: its faulty AVX-512
  code is only built by a nightly compiler for x86_64, which no released package is. It goes
  with the libthreema that moves to the fixed version
  ([ADR 0040](docs/decisions/0040-the-curve25519-avx512-advisory-is-passed-over.md)).

## [0.4.0] - 2026-11-19

A new icon and a cover that lists who is waiting, notifications for reactions, and what Threema
for Android 6.6.0 and 6.6.1 changed around spam groups.

Added:

- A notification when someone reacts to one of your messages, as in Threema for Android 6.6.1:
  what they reacted with and to which message, in groups also who; tapping it opens the chat at
  that message. Settings → Notifications has a switch for chats and one for groups, both on. None
  for muted chats or while the app is locked; private chats only say how many, by
  [penttimus](https://github.com/penttimus).
- The cover lists the chats that wait, newest first, each with its own count, instead of one
  name. Settings → Cover → "Show messages on the cover" adds each chat's last message (off by
  default; never for private chats, and "Hide content on the cover" still leaves only the count),
  by [penttimus](https://github.com/penttimus).
- Settings → Cover, a page of its own for what the cover shows and how it looks: its waves in
  your ambience's colour or as a pale haze ("Ambient", "Static"), and whether they rise with the
  chats that wait, stay low or stay high ("Rising", "Leveled", "Always risen"). "Hide content on
  the cover" moved there from Privacy, by [penttimus](https://github.com/penttimus).

Changed:

- A new app icon: a speech bubble afloat in a green sea. The cover shows the same picture in
  your ambience's colour, and the water rises with the number of chats that wait. The idea of the
  icon on the cover is [jmpx448](https://github.com/jmpx448)'s
  ([#27](https://github.com/penttimus/harbour-threesea/pull/27)), the waves' colouring is
  [Harpoon](https://github.com/JuhaniLehtimaeki/Harpoon)'s, by
  [penttimus](https://github.com/penttimus).
- About: the license texts are in the pull-down menu, and the disclaimer is shorter. The README
  is shorter too, and recommends installing through
  [Harpoon](https://github.com/JuhaniLehtimaeki/Harpoon), which keeps Threesea up to date, by
  [penttimus](https://github.com/penttimus).
- A release's files carry the flavour after the architecture
  (`harbour-threesea-<version>-1.aarch64-full.rpm`, was `harbour-threesea-full-<version>-1.aarch64.rpm`):
  Harpoon then sees one package in two builds, asks which one you want, recognises a Threesea
  installed by hand and shows its icon, by [penttimus](https://github.com/penttimus).
- Reporting a group as spam no longer waits for Threema's server, as in Threema for Android 6.6.0:
  blocking its creator, leaving and deleting happen at once, also without a connection, and the
  report is sent in the background and tried again until it is through. A call with the creator
  and the group's call end with it, by [penttimus](https://github.com/penttimus).
- With "Block unknown senders" on, someone you don't know can no longer add you to a new group,
  as in Threema for Android 6.6.0. That is how spam groups mostly arrive, by
  [penttimus](https://github.com/penttimus).
- Bundled libraries are up to date: the Rust crates within their pinned lines (TLS certificate
  checking among them), opus-pure 0.2.3 and mapbox-gl-qml 3.2.2, and the reference for Threema
  for Android is 6.6.1, by [penttimus](https://github.com/penttimus).

Fixed:

- With the log on "Detailed" and a chat open, Threesea no longer wakes the processor 60 times a
  second while it is in the background: the check for a stalling interface now runs only while
  the app is in front, by [penttimus](https://github.com/penttimus).
- With Bluetooth headphones or a headset, voice messages play in them again: once the phone had
  been at the ear, they came from the loudspeaker until Threesea closed. Holding the phone to the
  ear changes nothing while headphones are connected, as in Threema for Android (Full), by
  [penttimus](https://github.com/penttimus), reported by
  [jmpx448](https://github.com/jmpx448) ([#22](https://github.com/penttimus/harbour-threesea/issues/22)).
- The bundled SQLite no longer has the fault of RUSTSEC-2026-0459: the store now uses SQLCipher
  4.20 on SQLite 3.54.1, through `rusqlite` 0.42. Existing data opens as before, by
  [penttimus](https://github.com/penttimus) ([#9](https://github.com/penttimus/harbour-threesea/issues/9)).

## [0.3.1] - 2026-11-11

Calls on a phone: the earpiece, the volume keys and video calls with the phone's camera, after the
first tries on one, and a few fixes around notifications.

Changed:

- Calls from a chat's pull-down menu start after a short countdown you can cancel, and they moved
  to the top of the menu, so a pull that goes wrong doesn't ring anyone, by
  [jmpx448](https://github.com/jmpx448) ([#4](https://github.com/penttimus/harbour-threesea/pull/4)).
- During a call or a voice message at the ear, the volume keys change the media volume, and what
  you hear follows it. At zero nothing is heard, and a notice says so (Full), by
  [penttimus](https://github.com/penttimus) ([#12](https://github.com/penttimus/harbour-threesea/pull/12)).

Fixed:

- Calls and voice messages at the ear come from the earpiece, also on phones without Android App
  Support, where they came from the loudspeaker. While one runs the system treats it as a call:
  music from other apps pauses. The loudspeaker button in calls shows on these phones now (Full),
  by [penttimus](https://github.com/penttimus) ([#12](https://github.com/penttimus/harbour-threesea/pull/12)).
- A voice message held to the ear no longer freezes the app when the phone's decoder hangs (the
  loudspeaker takes over), and a message that was already playing goes on at the ear where it
  was (Full), by [penttimus](https://github.com/penttimus) ([#12](https://github.com/penttimus/harbour-threesea/pull/12)).
- Turning the camera on in a call no longer freezes the app, in calls with one person and in
  group calls (Full), by [penttimus](https://github.com/penttimus) ([#13](https://github.com/penttimus/harbour-threesea/pull/13)).
- Video calls show both pictures upright, with the front and the back camera. When someone on
  Threema for Android started the call, they see your camera's picture (it stayed black). Your
  picture keeps its proportions, and the camera runs at a size the phone can handle (Full), by
  [penttimus](https://github.com/penttimus) ([#13](https://github.com/penttimus/harbour-threesea/pull/13)).
- No more empty banner with the system's information icon when a second message, an edit or a
  deletion comes while a message's banner is still showing: the banner shows the new text, by
  [penttimus](https://github.com/penttimus) ([#14](https://github.com/penttimus/harbour-threesea/pull/14)).
- A notification light goes off when the message is read: the notification that only vibrates
  stayed active until now, by [jmpx448](https://github.com/jmpx448) ([#5](https://github.com/penttimus/harbour-threesea/pull/5)).
- The chat list shows a message you sent or a draft you changed right away, not only after going
  back to it, by [penttimus](https://github.com/penttimus) ([#6](https://github.com/penttimus/harbour-threesea/pull/6)).
- While nobody looks at it, the chat list reloads at a slower pace: less work in the background
  after a login, when the servers hand out what they kept, by [penttimus](https://github.com/penttimus) ([#15](https://github.com/penttimus/harbour-threesea/pull/15)).
- A folder that another user of the device left in the temporary folder no longer counts against
  what can be shared with other apps, nor keeps the cleanup of shared copies busy, by
  [penttimus](https://github.com/penttimus) ([#15](https://github.com/penttimus/harbour-threesea/pull/15)).

Added:

- The README and the About page list the contributors, with the day of their first commit. Whoever
  is new is highlighted for that release, by [penttimus](https://github.com/penttimus).
- German, French and Finnish for the new texts, by [penttimus](https://github.com/penttimus).

Known:

- The bundled SQLite still has the fault of RUSTSEC-2026-0459 (a crafted file beside the app's own
  database, which takes write access to its private folder). The fixed SQLCipher build can be
  used once `rusqlite` 0.42 is released
  ([#9](https://github.com/penttimus/harbour-threesea/issues/9)).

## [0.3.0] - 2026-11-08

A large round of fixes after a review of the whole app, and the features from Threema for Android
that were still missing for everyday use.

Privacy, please read:

- **Pictures sent from Threema Web kept their metadata.** Before this release, JPEG, PNG and WebP
  pictures sent from Threema Web went out with their EXIF data: where and when a picture was taken,
  and with which device. They are now made anew the way the phone's own pictures are, without any
  of it. Pictures already sent can't be called back.
- **Pictures sent from the phone could carry text from their file.** A JPEG's comment or a PNG's
  text could pass through when a photo was scaled, cut or turned before sending. Nothing of the kind
  goes along now; GIFs keep only their frames and timing, and forwarded pictures are cleaned too.
- **Older logs may hold place names.** Up to this release a place name you typed in Send location
  could end up in the log. New logs don't have it. To remove old ones before you share a support
  package: Settings → Advanced → View log → Clear log.

Changed:

- Linking a phone number now needs its country code, and the dialog shows the number the code will
  go to. It used to take the country from the phone's language, which could send a linking request
  for the wrong number.
- Videos sent as media leave without their metadata (place, time, device); only what a player
  needs stays. A video that can't be cleaned is asked about: send it as a file, as it is, or don't.
- Forward secrecy follows what the other side's app says it supports, as Threema's own apps do: a
  contact who links Threema for Desktop gets one line in the chat and messages without it, and
  when they unlink it comes back. Blocked contacts get no forward secrecy session and no answers.
- Calls with contacts you haven't verified go only through Threema's relay, so your IP address
  doesn't reach them. Joining a group call with four or more others starts with the microphone off.
- While the app is locked, notifications only say that something arrived: no name, no text and no
  Reply.
- Profile pictures: the setting is now called "Show profile pictures". As on Android, pictures that
  arrive are stored and the setting decides whether they are shown; with it off, nobody is asked
  for theirs. Contacts are asked for their picture once after a restore, not each time a chat opens.
- Deleting a contact deletes the chat with them too, as on Android. Their messages in groups stay.
- Removing the ID from this device stops calls and backups, removes linked devices first when
  online, and replaces the database file and its key, so no copy of the old file can be opened.
- Uploads and downloads that fail try again by themselves, after a minute and then up to eight
  hours apart, five times. A transfer gives up when nothing has moved for 100 seconds, not after a
  fixed time, so large files on slow networks go through.
- Keep messages and Clean up go by when a message arrived, not by the sender's clock, and leave
  notes groups and hidden private chats alone. A shorter Keep messages period counts down first.
  The chat list orders chats by when their messages arrived, too.
- Scanning a code asks before it pairs a browser, links a device or adds a contact, and a contact's
  code is refused once it has expired or names another key.
- Pull-down menus have at most four items: Export chat moved to the contact and group pages, and
  sharing the profile picture is a choice on the contact's page. "Verify by QR code" stays the
  contact page's first pulley item.
- Errors are plain sentences everywhere; the app no longer shows internal English.
- With IPv6 off, every connection uses IPv4, calls included.
- Contacts are sorted by their letter whatever its accents.

Added:

- Finnish: the whole interface is translated, by [jmpx448](https://github.com/jmpx448), a
  first-time contributor ([#1](https://github.com/penttimus/harbour-threesea/pull/1)).
- Draw on a photo before sending it (pen, text, colours, undo), also on a picture you received, and
  send it back.
- Send a place: a place nearby or one found by name, from Threema's own map server, or a point
  picked on Threema's map. A received location opens on that map when you tap it. The rows say what
  goes to the server before anything does.
- A chat's polls on a page of their own, and a reminder of open polls under the chat's header.
- Profile and group pictures: cut them to a square, or take one with the camera.
- Voice messages: pause the recording, listen to it before sending, and discard it with a countdown.
- Threema's text formatting (*bold*, _italic_, ~strikethrough~) shows as formatting.
- Search the emoji panel by a word.
- The picture viewer swipes through a chat's pictures and videos, with Save and Show in chat.
- Forward and share to several chats at once, after a look at what goes, with a caption you can
  change.
- Share a message's text with other apps; copy, save or share several selected messages; select in
  the media gallery.
- Send a failed message again, and stop an upload or a download, from its bubble.
- Hold a reaction to see who reacted.
- Calls (Full): a notification with Answer and Decline for an incoming call, a loudspeaker switch,
  the screen going dark at the ear, a ringtone and vibration of their own, and a line and a
  notification when someone starts a group call.
- First start: restore the ID and the chats from a data backup.
- ID backups as a QR code to show or share, and restored by scanning it.
- Threema Safe: find a forgotten ID by its linked number or address; a warning when backups keep
  failing; a new ID is asked about Threema Safe and reminded while it has no backup of any kind.
- Threema Web: names for sessions, Remove all, a switch to turn it off, a notification while a
  browser is connected, the self-hosted servers you allowed (and taking them back), and accepting
  a self-hosted server's new certificate. The browser now follows what changes on the phone:
  contacts, groups, pictures, deleted messages, mute and unread marks.
- Chat list: Lock now, mute from a chat's menu, and the search finds chats and contacts by name.
  Contacts, the share page and the member picker can be searched too.
- The cover opens the waiting chat directly.
- Settings → Privacy: which country numbers without a country code belong to, for the address book.
- Links shared from the Browser; memory cards in the file picker and for data backups.
- Copy and share Threema IDs.
- The link in Threema's verification SMS confirms the number.
- Why Threesea is offline (what Threema's servers said) shows under the chat list's header, and as
  a notification when the window is closed.
- The licence texts and a link to the source under Settings → About.

Fixed:

- Full: Threesea starts again in the background when the home screen restarts. It used to end with
  the home screen and stay away until opened, which could happen a minute after login.
- Full: after a restart the phone asks once whether Threesea may read the key to its data. Sailfish
  OS always asks this, and nothing arrives until it is answered, so a notification now says what the
  prompt is for.
- Numbers written as `+49 (0) 171 …` keep no extra zero, when linking and in the address book.
  Hungarian national numbers lose their whole `06` prefix.
- Linking a phone number or an e-mail address that is already linked to your ID says so, rather than
  showing nothing.
- A manual address book sync (turning it on, or pulling to refresh the contacts) always tells how it
  went: new contacts, how many entries it checked, no phone numbers or addresses found, or the error.
  It takes only one-to-one matches, as Android does, and a name from the address book follows later
  changes there.
- Photos and videos of private chats no longer land in the Gallery folder, private groups and lists
  stay out of Threema Web while hidden, and the settings file no longer names your chat partners.
- A received message is stored completely before the server is told, so a full disk or a failing
  store no longer loses one; it stays on the server and comes again. Read and delivery receipts,
  and forward secrecy answers, wait until they have really gone out.
- What you type stays in the input until the message is accepted; a draft keeps its mentions and
  its quote; a refused file comes back with its caption; a swipe no longer throws away picked files
  or a recording.
- A chat stays where you are reading when messages arrive or change, reopens where you left it,
  and a tap on a quote goes to the quoted message.
- Groups: being added by someone who isn't a contact, messages written while offline, leaving
  right after writing, being removed rather than leaving, new members getting the group's name,
  picture and running call, and changes made on Threema Desktop.
- Revoked IDs: the chat says so and nothing more goes to them.
- Notifications: a reply that couldn't be sent says so and keeps its words in the chat; an edited
  or deleted message updates its notification quietly; a backlog after being offline alerts once.
- Data backups: a damaged or too large chat is left out and named instead of stopping the import;
  the result page says what didn't come along; scheduled backups no longer fill the disk or run
  hourly after a failure; a running backup can be stopped.
- Threema Safe: turning it off deletes the backup on the server; a restore keeps the key of a
  contact you verified in person, and runs the same steps afterwards as Android.
- The connection comes back when the network changes and when you return to the app, tries IPv4
  after a few seconds where IPv6 doesn't work, and stops waiting for a write after 30 seconds.
  Another device taking over the ID no longer makes Threesea log in again and again.
- Linking and removing devices say what really happened.
- A start that fails says why (storage full, damaged, from a newer version) and offers a way on;
  upgrading a large store shows a hint.
- After an update the running app notices it and ends; a notification opens the new version.
- Send location sends only a recent position, or offers the last known one with its time.
- Videos play again after their end and the slider follows; a picture turned by its EXIF data
  shows in its own proportions; a damaged picture says so.
- Pictures from linked devices, read receipts and typing reach the other devices and come from them.
- Many texts now say what a setting really does.

Faster:

- Long work no longer holds up the app: Threema Safe, linking, exports and maintenance run beside
  everything else, and large files are read, encrypted and decrypted away from it, within a
  memory budget.
- Searching a long history, the media gallery and the chat list's counts use indexes and pages.
- The emoji panel opens faster, and starting the app reads the emoji tables only when needed.

Not tested yet: the headset and Bluetooth buttons on the lock screen's media controls, which the
0.2.0 notes below say work, have not been tried on a phone. Calls, the loudspeaker switch and
everything else in `docs/voice-video-device-checklist.md` still wait for a phone too.

## [0.2.0] - 2026-11-03

Changed:

- The app now tells Threema's servers what it is when it connects, as Threema suggested: Threesea, its
  version, the language and country, the device model and the Sailfish OS version. Your linked
  devices show it as "Threesea (device model)".
- The license key is checked again once a day, not only at setup, as Threema's own apps do. If
  Threema refuses it, Threesea goes offline and asks for a valid key; your chats stay. Having no
  connection, or a server with problems, never counts against you.
- The About page and the README now say what Threema told us about third-party clients, in place of
  the general warning.
- A new app icon in Sailfish's style: a green speech bubble over three waves. The old one looked too
  much like Threema's logo.

Added:

- Voice messages and videos show on the lock screen's media controls, and headset and Bluetooth
  buttons work on them. The chat's name is hidden there under "Hide content on the cover".
- Report spam, in 1:1 chats and groups: a chat from an unknown contact offers a report to Threema
  under its header, and to block the sender and delete the chat along with it. It sends your ID and
  the sender's ID and nickname (for a group also its ID and number of members), never messages.
  The requests are checked against Threema's server, but a complete report has not been sent yet.
- French: the whole interface is translated (Paramètres → Langue of Sailfish OS decides; a
  phone set to French shows Threesea in French).
- Edit a photo before sending it: tap the picked photo above the input to cut and turn it.
- Export a chat: the chat's pull-down menu writes the messages as a text file into a ZIP in
  Downloads, with the pictures and files of the chat if you want them, and with a password if
  you give one.
- Settings → Media and storage → File size: how large a file may be to be downloaded by
  itself. Previews always come, larger files wait in the chat until you tap them.
- Voice messages: playback speed 1×, 1.5× and 2× on the bubble.
- Settings → Chats: play voice messages at the ear (on or off).
- Settings → Notifications: sound and vibration for a message arriving in the chat you are
  reading.
- Settings → Calls: group calls on or off (your linked devices learn the choice).
- Settings → Appearance: message text size, a chat background, and whether contacts' profile
  pictures are accepted.
- Settings → Media & storage: keep messages for a week up to a year (older ones and their media
  are deleted by themselves), and a video size for sending — 480 or 848 px with the sound kept
  as it is (Full flavour, where the phone has an H.264 encoder).
- Linked devices: name this phone for the other devices, and give each linked device a name of
  your own.
- Chat list: mark a chat as unread, and as read again.

Fixed:

- A vote with several choices in a single-choice poll, which only a broken client can send, is now
  ignored, and votes for choices a poll doesn't have don't count.
- When Threema's servers asked the app not to reconnect by itself (for example because another
  device took over the ID), it came back after a second if the connection had been up for more
  than a minute. It now stays away as intended.
- With many favourite GIFs the emoji panel's GIF tab, and the whole app with it, slowed down
  badly. GIFs are now read and played away from the interface, only those on screen play, and
  nothing plays while you scroll. GIFs in chats and in the viewer benefit too.
- Removing a favourite GIF keeps your place in the list.
- Videos stayed black while their sound and time ran.
- A voice message was hard to get rid of: closing the app now stops it, leaving a chat drops a
  paused one, and one left paused for 10 minutes goes by itself. It no longer starts again by itself
  when the audio comes back, or when something covers the proximity sensor after you paused it.
- Renaming a linked device said "Something went wrong: invalid request" and did nothing.
- In the chat list, an emoji of a longer message could appear a line below where it belongs,
  over the text: Qt cannot elide a text that has pictures in it. The preview is now cut to
  length before it is drawn, and it shows the message as one flowing line, as Jolla's lists do.
- Notes (a group with only yourself): what you write there now reaches your other devices, and
  its pictures stay inside the device group instead of going to the public blob server.
- Pictures and files sent from another device (Threema Desktop, the Web client) stayed as a
  placeholder on the phone: they are now fetched like received ones — the preview always, the
  file itself as "Download automatically" says. Older ones arrive on the next start, so if you
  have sent a lot from Desktop, the first start after this update is best done on Wi-Fi (or set
  Settings → Media and storage → File size first).
- The cover named the wrong person: it showed whoever wrote last, even after that chat had been
  read. It now names the newest chat that still has something unread.
- Voice messages held to the ear played scrambled silence: they now go through the same audio
  route as calls (Full flavour).
- The sound between two voice messages played one after the other was loud and sharp; it is a
  soft, quiet bell now.

Faster:

- Scrolling back through a long chat no longer stops while the next block of messages is
  loaded: the block arrives in one piece, earlier, and the day band above the messages does
  less work while you scroll. Pictures are decoded away from the interface instead of in it,
  and a GIF scrolled out of sight stops playing.
- Scrolling back no longer jumps to the newest message when a block of older ones arrives.
- A chat keeps about 250 messages around what you are reading instead of everything you have
  scrolled past: scrolling the other way loads them back, and the quick scroll to the bottom
  fetches the newest ones again.
- The chat list is built from a per-chat summary the database keeps up to date, with the rest
  read in one go instead of once per chat: about five times quicker with many chats.

## [0.1.0] - 2026-10-27

First version. **Experimental:** a research project developed with AI assistance; read
the disclaimer in the [README](README.md) before using it with your Threema ID, and keep a
backup of the ID.

Two flavours for Sailfish OS 5.1 or later (aarch64, armv7hl, i486); install one of them:

- **Full** (`harbour-threesea-full-…rpm`): connects at login in the background; 1:1 and group
  calls with audio and video.
- **Lite** (`harbour-threesea-lite-…rpm`): follows the Jolla Store's rules; stays connected once
  opened; no calls.

What it does:

- Threema Libre license check, ID creation, ID backup and Threema Safe backup/restore.
- Data backups in the format of Threema for Android: import one from Android (contacts,
  groups, lists, pictures, message history with media, polls and reactions, and the used
  nonces for replay protection) and create your own, by hand or daily/weekly, into Documents
  or Downloads. Checking a backup shows what it holds on its own screen: swipe to import or
  to cancel, follow the progress, and a results page sums up what arrived. Not yet restored
  on a real Android device.
- 1:1 chats with forward secrecy, groups, distribution lists, delivery and read receipts,
  typing indicators, mentions.
- Photos, videos, files, voice messages, GIFs, locations, polls, quotes, reactions, editing and
  deleting messages, starred messages, chat search, media gallery.
- Profile pictures, contact verification by QR code, address book matching (opt-in, hashed).
- App lock and private chats; the database is encrypted (SQLCipher).
- Notifications with quick reply; sharing from other apps; Threema links.
- Multi-device with Threema for Desktop; Threema Web.
- English and German.
- An optional check for new versions on GitHub (asked once; off unless you agree).

Not tested on phones yet: calls, video playback, camera capture and some other hardware-bound
features were tested only in the Sailfish OS emulator.

Known open points (see the [audits](docs/deep-audit-2026-10-27.md)):

- Threema Safe backups and linking a device still hold up other work in the core while they
  wait for the network.
- With very long histories (100 000 messages and more), the chat list and search get slower.
