# 0041 — A ringing call on a locked phone

## Context
Issue 49 (a Jolla Phone 2026, Sailfish OS 5.2, with a device lock): a call rang on the locked
phone, the display stayed off, no notification, nothing to answer with before unlocking.

Why, from lipstick's source and the 5.1 emulator:

- The call's notification never existed. Its category said `x-nemo-user-removable=false`, and
  lipstick refuses a notification the user can't remove from any process outside the group
  `privileged` (`NotificationManager::handleNotify`); a Sailjail app is not in it. The journal
  says `Persistent notification from Threesea dropped because of insufficent permissions`.
  So since calls exist, a ringing call showed nothing outside the app's own window, and that
  window comes up *under* the lock screen.
- Not the cause: the window raised for the call does not count as in view under the lock screen
  (the notification is published there); the category file is read where the spec installs it,
  for a sandboxed app as well; the app lock and ADR 0033 only decide the name and the priority.
- What lipstick does with a notification that asks for the display (`x-nemo-display-on`, or
  urgency critical): it asks MCE for the display for 6 seconds, only when its banner is shown or
  its feedback plays. The banner is not shown on a device-locked phone when the device lock's
  setting to show notifications while locked is off (`DeviceLock::showNotifications`), and ours
  has no feedback (the ring is ngfd's, ADR 0012). The banner, the only place with Answer and
  Decline on a lock screen, stays 5 seconds. After that the lock screen has the app's icon and
  nothing to answer with, for a call that rings a minute.
- A button on a device-locked phone asks for the code first and runs the action after it; on a
  phone without a code it runs at once and lipstick leaves the lock screen
  (`NotificationPreview.qml`, `_triggerAction`).
- Jolla's phone app and alarm get a window above the lock screen and the device lock through the
  window's `CATEGORY` property, `call` or `alarm` (`compositor.qml`, `AlarmLayer.qml`;
  `Sailfish.Lipstick`'s `SystemDialogWindow` sets it). Neither lipstick nor the home screen ask
  who the client is: a probe window from an unprivileged process came up over the emulator's
  lock screen and took taps.

- The first fix (the category, the display held on, the banner returning) was tried on the
  phone: the display woke and showed the code entry. That was our own doing as well: the app's
  window, raised for the call, is an application asking to be shown, and the lock screen answers
  that with its code entry (in the emulator without a code it simply unlocked).

## Decision
The maintainer's, after that try (2026-12-05): a call is answered and declined on a locked phone
without unlocking, as in Jolla's phone app and Threema for Android, and how far that goes is
the user's choice in two settings (Settings → Calls → Lock screen, this device's, in the
bridge's QSettings):

- **Answer calls on the lock screen** (`callsOverLock`). On: the window of (1). Off: no window
  above the lock; the display still comes on and it rings, the app's window is raised as
  before, which a locked phone answers with its code entry, and the notification of (6) is
  there.
- **Show who is calling** (`callerOverLock`). Off: nothing on the lock screen names the
  caller, neither the window nor the call's notification (summary, body, the banner's texts;
  it has no picture of anybody, its icon is the app's): "Incoming call" and no more, for every
  call. The maintainer's decision as well (2026-12-05: the switch governs the banner too), so
  it counts with the first switch off as with it on.

The notification is not asked whether the phone is locked: it is only published with the app
out of sight, which for a ringing call is a locked phone (anywhere else the app's window comes
up with the call's page, and the notification goes), so the switch holds for it wherever it
shows. A missed call's notification afterwards is the chat's, as before, and not governed by
this: the contact's name and "Missed call", nobody for a private chat or behind the app lock,
and on a locked phone whatever the phone's own setting for notifications there allows.

Both are **on by default. The defaults are our proposal and await the maintainer's
confirmation**: he asked for answering without unlocking and for the settings, not for what
they start as.

1. **A window of the call's own above the lock screen** (`bridge/callwindow.cpp`, Full): while a
   call rings on a locked phone (MCE's `get_tklock_mode` says `locked`), a second window with
   the `CATEGORY` `call`, set through Qt's platform interface before it is shown, with
   `qml/components/CallOverLock.qml` in it: the picture and name, "Incoming call", decline and
   answer; for the answered call the time, mute, loudspeaker and hang up.
2. **The answered call stays above the lock.** Asking for the code after Answer would leave a
   running call that can't be hung up or muted before the code is typed, with the microphone
   on. No camera and no pictures of a video call there: those are on the call's page.
3. **Nothing else is there.** The window's QML has no page stack and nothing that leads into
   the app; the app's window is not shown at all while the phone is locked (which is also what
   keeps the code entry away) and comes with the call's page once the phone is unlocked
   (MCE's `tklock_mode_ind`), or at once where the phone is not locked.
4. **Who calls** is decided where the notification's name is, by the same rule and the second
   setting: nobody behind the app lock or for a private chat, whatever the setting says, then
   "Incoming call" alone and no picture; the app lock coming on during the call takes the name
   away, and so does the setting switched off. The window system calls the app active while
   this window is in front; the app does not (`overLock`): the app lock's time away goes on,
   and a chat that was open does not count as being read.
5. The window can be swiped aside like any of the phone's (the lock screen and its code entry
   are behind it). It is in front again whenever the display comes on, while the call is there
   and the phone locked: nothing on the lock screen leads back to a call of ours.
6. The category loses `x-nemo-user-removable=false`, and the notification stays for where the
   window is not: it is not published while the window is up or on its way. If the compositor
   does not show the window within two seconds, the app's window and the notification take
   over, the notification published again every 6.5 s while it rings, which is what brings
   lipstick's banner back. Kept for that case alone: 5.2 on a phone is not the emulator's 5.1.
7. While a call rings `CallManager` holds the display on with MCE's own notification state
   (`com.nokia.mce.request.notification_begin_req`, a name of ours, 30 s, renewed every 20 s;
   `notification_end_req` when the ringing ends, with MCE's longest linger of 10 s if it was
   answered, so that the buttons don't go dark under the finger). MCE allows it to any client
   (`mce.conf`, default policy; Sailjail's Base permission lets every app talk to MCE), wakes a
   blanked display unless the proximity sensor is covered or the lid is closed, and drops the
   hold when our connection goes.

What this changes in what a lock keeps closed, with both settings on: on a locked phone,
without the code, anyone holding it can answer or decline a call, talk, mute, switch the
loudspeaker and hang up, and sees the caller's name and picture unless the app lock is on or
the chat private, whatever the device lock's setting for notifications says. Nothing else of
the app. With the first setting off none of it: the lock keeps what it kept before.

Group calls don't ring (a notification says one has started), so there is nothing to show for
them.

Not chosen: `Sailfish.Lipstick`'s `SystemDialog`, which Jolla's own apps set the category with
(not among the imports we allow ourselves, §6, and closed); the app's one window in that
category (the chats would be above the lock with it); `req_call_state_change` (MCE's call state
for call UIs outside ofono: it also blanks by proximity during the call, which the call's page
does itself, and other parts of the system listen to it).

## Consequences
- The category is nowhere documented for apps. Neither lipstick (C++) nor the home screen's QML
  ask who the client is, and Sailjail does not filter the window's properties: seen in the 5.1
  emulator with the sandboxed app and a device lock code. A later Sailfish may think otherwise;
  then (6) is what is left.
- `QT += gui-private` in the Full build, for `qpa/qplatformnativeinterface.h` (the function is
  reached through the public `QGuiApplication::platformNativeInterface()`).
- In a pocket the display stays dark (proximity); the window is there when it comes on.
- The display goes dark ten seconds after Answer, as it would without a touch; the power key
  brings the call back.
- Which window shows a ringing call is asked by the app's QML (`callWindow.ring()` or
  `useAppWindow()`), where the setting is read and the lockstate test can see it.
- Verified in the 5.1 emulator with a made-up ringing call (`scripts/emulator-demo.sh call`)
  and a device lock code (docs/emulator.md). On a phone (Sailfish OS 5.2, with its code) the
  maintainer tried it on 2026-12-05 and found it working; which of the checklist's single
  steps were tried is not recorded, so they stay there.
