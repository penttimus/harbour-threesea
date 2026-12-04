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
  has no feedback (the ring is ngfd's, ADR 0012). The banner, the only place with Answer and Decline on a lock screen, stays 5 seconds. After
  that the lock screen has the app's icon and nothing to answer with, for a call that rings a
  minute.
- A button on a device-locked phone asks for the code first and runs the action after it; on a
  phone without a code it runs at once and lipstick leaves the lock screen
  (`NotificationPreview.qml`, `_triggerAction`).
- Jolla's phone app and alarm get a window above the lock screen and the device lock through the
  window's `CATEGORY` property, `call` or `alarm` (`compositor.qml`, `AlarmLayer.qml`;
  `Sailfish.Lipstick`'s `SystemDialogWindow` sets it). Neither lipstick nor the home screen ask
  who the client is: a probe window from an unprivileged process came up over the emulator's
  lock screen and took taps.

## Decision
1. The category loses `x-nemo-user-removable=false`. The user can now swipe the call's
   notification away in the events view; the call goes on ringing and the notification is back
   with the next banner (3).
2. While a call rings `CallManager` holds the display on with MCE's own notification state
   (`com.nokia.mce.request.notification_begin_req`, a name of ours, 30 s, renewed every 20 s;
   `notification_end_req` when the ringing ends), whatever lipstick does with the banner. MCE
   allows it to any client (`mce.conf`, default policy; Sailjail's Base permission lets every
   app talk to MCE), wakes a blanked display unless the proximity sensor is covered or the lid
   is closed, restores the display's state at the end and drops the hold when our connection
   goes. Full only.
3. While it rings with the app out of sight the notification is published again every 6.5 s,
   which is what makes lipstick show the banner again: Answer and Decline stay within reach for
   the whole ring. The same token as long as it rings.

Not chosen, the maintainer's to decide: the call page above the lock screen through the `call`
category. It works for a third-party app, but
- answering would no longer need the device's code, where lipstick's rule for an app's
  notification buttons is the code first. Jolla's phone app and Threema for Android answer on a
  locked phone; it is still a change in what the device lock keeps closed for us;
- the caller's name would show whatever that setting of the device lock says;
- it must be a window of its own with nothing but the call (name or "Incoming call" by the
  existing rule, accept, decline, the running call's controls), since the app's one window over
  the lock would open the chats; and the category is nowhere documented for apps.

Not chosen: `req_call_state_change` (MCE's call state for call UIs outside ofono; it also
blanks by proximity during the call, which the call page does itself, and other parts of the
system listen to it); `req_display_state_on` alone (one wake-up, no hold).

## Consequences
- A locked phone lights up and shows who calls for as long as it rings; in a pocket it stays
  dark (proximity).
- With a device code, Answer still asks for the code. That is lipstick's rule and stays until
  the question above is decided.
- The banner slides out and in again every few seconds while it rings. It is lipstick's banner;
  a lasting one exists only for windows of the kind not chosen.
- Verified in the 5.1 emulator with a made-up ringing call (`scripts/emulator-demo.sh call`);
  the phone, 5.2 and a device lock are on the checklist.
