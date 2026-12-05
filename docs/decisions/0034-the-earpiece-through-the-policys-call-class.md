# 0034 — The earpiece through the audio policy's call class

## Context
Calls and voice messages at the ear came from the loudspeaker on a phone (issues 8 and 10). Our
streams carry PulseAudio's role `phone`, and the loudspeaker button used the route manager's
`speaker` feature (ADR 0012). Neither opens the earpiece:

- No rule of the policy's stream classification (`xpolicy.conf`) looks at the role.
- The route rule (policy-settings-common, `audio_route_rules.pl`) reads "do not route to earpiece
  unless there is a call or the route is preferred": the earpiece is valid only while a resource
  set of the class `call` has audio playback, or while it is the preferred device.
- The `speaker` feature is only allowed during a phone call (the modem's), for App Support's
  class `aliencall`, or for an emergency call or the radio (`policy.dres`).

An ordinary app can have the class: ohm's resource plugin would check the credential `Cellular`
for it, but is built without the credentials library and accepts. Sailjail's Audio permission
(part of Microphone) covers the resource manager and the route manager. Jolla's own call manager
asks for the same set (`voicecall`, `audiocallpolicyproxy.cpp`), and the client tool describes the
class as "for native or 3rd party telephony".

Tried on a phone on 2026-11-10 (a test build, and `resourceqt5-client` before it): with the class
held the route became `earpiece`, the sink's port `output-earpiece`, the microphone's port stayed
the built-in one (the policy calls the input `voicecallrecord` meanwhile), a voice message and a
call were heard at the ear and the other side heard us. In the emulator a process that is killed
loses the class and the route goes back.

## Decision
While a call or a voice message at the ear runs, the app holds a resource set of the class `call`
with audio playback (our process's streams) and recording: `bridge/callclass.h`, through
`libresourceqt5`. Full only, like everything that uses it.

- **Calls** hold it from the moment they leave "incoming" to their end.
- **Voice at the ear** holds it while the earpiece's pipeline exists, and starts playing only
  once the route has left the loudspeaker. If it doesn't within 1.5 s (no earpiece, the class
  refused or taken by a phone call), the message goes on through the loudspeaker's player as
  before, not at call volume beside the ear.
- **The loudspeaker button** (`bridge/callroute.h`) makes the loudspeaker the route manager's
  preferred device (`Prefer("speaker", output, 1)`) and takes that back for the earpiece. In the
  policy this is what the `speaker` feature does too (`set_preferred_audio_entry`), without the
  feature's gate. The button shows while the sound is on the earpiece or on the loudspeaker by
  our doing, and is lit only once the route itself says so. Only the button moves a call: a
  camera coming on no longer does (user decision 2026-11-10: no automatism).
- The streams keep the role `phone`: that is what was tested.

New dependency: `libresourceqt5` (LGPL, Jolla's client library of the resource policy, installed
on every device; linked dynamically, Full only).

Not chosen:
- `Prefer("earpiece")` for the earpiece itself. It needs no library, but a preference stays after
  the process has gone; another Sailfish client (piirit) took it out for that. The class goes
  with the process.
- Setting the sink's port over PulseAudio (what Yottagram does): the policy doesn't know and
  sets its own port again at its next decision; sink names differ per device.
- Leaving the class for the loudspeaker instead of a preference: crash-safe, but the call would
  stop being one for the system (music could start over it) and its streams would change group
  and volume in the middle.

## Consequences
- While the class is held the system takes it for a call: other apps' music pauses, also for a
  voice message at the ear, and doesn't start again by itself afterwards.
- The policy puts the audio card into its call profile without a call on the modem. Fine on the
  phone it was tried on; another device's audio HAL may differ (device checklist).
- The loudspeaker preference would outlive a crash during a call on the loudspeaker: every sound
  stays on the loudspeaker, also with a headset, until the next phone call. It is taken back at
  the call's end, when the app closes, and at the next start after a crash (a mark in the
  settings, `CallRoute::recover`; Full starts with the session).
- A headset connected while the loudspeaker is preferred doesn't get the sound until the button
  is turned off.
- The volume keys change the media volume, and our playback follows it (user decision
  2026-11-10: one volume, the media's). The system does neither by itself: it ties the keys to
  a call's volume only while the policy's own call state is active, which the modem or App
  Support set; during ours they changed the ringtone's volume (to the system no media plays),
  and our streams (group `call`, 100 %) don't follow the media volume. So while the class is
  held, `bridge/callvolume.h`
  - asks the policy for the volume keys while the app is in front (the `ScaleButton` resource,
    as a camera or a player does), which hands the presses to our window, and moves the media
    volume's step over PulseAudio's `MainVolume2` interface (the system's volume bar uses it;
    its socket is in the folder the Audio permission shows); on a headset not above the step
    the system warns at;
  - turns the step, whoever moved it, into a gain element in our playback pipelines: the top
    step as the sound comes, the first 24 dB below it, zero silent. Not the stream's own volume:
    PulseAudio stores that under the role the system's phone calls share.

  Zero is respected (user decision 2026-11-10; first built with a quiet minimum for calls): the
  app doesn't decide that something is to be heard. A notice in the middle of the screen says
  "Turn the volume up to hear the call" (or "the message"), as WhatsApp does, when a call or a
  message at the ear runs at zero, and again when the phone comes away from the ear.
  A call starts at the media volume's level, and the keys leave the media volume changed after
  it. No volume bar shows. Behind another app the keys stay the system's.
- Lite is untouched: no calls, no voice at the ear, no library.

## Update 2026-11-15: one stream rule per process, and never with headphones (issue 22)

With Bluetooth headphones a voice message played on the loudspeaker, its stream (role `x-maemo`,
Qt's audio output) in the policy's group `call` on the phone's own sink, after the phone had once
been at the ear. The cause is in PulseAudio's policy module, pulseaudio-policy-enforcement up to
14.2.51 (Jolla fixed it in 14.2.52, 2026-11-02, JB#65526; read in its `classify.c`): it keeps
**one** stream rule per process (`app_id`, the process's start time). Qt's media player registers
one of its own on Sailfish (QtMultimedia's `resourcepolicy` plugin: class `player`, `media.name`
`*`, once, never again), and ours, the same match, only changed that rule's group to `call`, for
good. Removing a rule removes the process's rule, whatever it was: deleting our set (the first try,
ad18fd3) or a different tag (`media.role` `phone`, the second, bc009ed: our rule took the place or
was dropped, and went with the process's rule) left every later stream without one, in the corked
`othermedia`, silent. A tester showed both on a Jolla Phone 2026 (SFOS 5.2).

Now:
- the set lives as long as the process and keeps `media.name` `*`; letting go releases it and
  sends its rule again with the group `player` (`setAudioGroup`: ohm removes the old rule and adds
  the new one, so PulseAudio has the player's rule back and moves streams from `othermedia` into
  it), holding sends it with `call` before asking. With 14.2.52, where Qt's and our identical
  rules are one counted entry, the group is the last one sent: the same result;
- leaving the ear lets go at once (`letGoNow`), before the loudspeaker's stream starts;
- with headphones, a headset or Bluetooth as the route manager's output (`bridge/mediaroute.h`)
  the proximity sensor stays off: the message stays in them, as on Android. An output name we
  don't know counts as headphones.

A stream gets its group when it starts and keeps it (only streams in `othermedia` are moved when a
rule comes): one that starts in the moment between asking and the rule's arrival stays where it
was. Confirmed on the phone (7cccef0, pulseaudio-policy-enforcement 14.2.50, 2026-11-15): at the
ear the `phone` stream in `call`, on the loudspeaker and in Bluetooth headphones `x-maemo` in
`player`, also after the ear and after a call.

## Update 2026-11-18: calls in a Bluetooth headset (issue 22's follow-up)

With Bluetooth headphones connected a call was heard from the phone, also in 0.3.1: the card
stayed on A2DP. In the policy (policy-settings-common, `audio_route.pl`, `hwconfig.pl`) the first
valid device of a fixed list wins, `bta2dp` stands before `bthfpforcall`, and A2DP only becomes
invalid for a call the telephony knows of: ohm's telephony plugin reads that from Telepathy's
call channels, not from the class `call`. (The line PulseAudio logs at the call's start, `can't
set profiles/ports to source voicecall`, is the input the policy picks for the class and does no
harm: it goes on with the output.)

Not chosen: the class `aliencall`, which has Bluetooth routes of its own, since it is App
Support's (user decision); becoming a Telepathy connection manager, which would put our calls
into Jolla's phone app and the system's call history (a non-goal); switching the card's profile
ourselves in PulseAudio, against the policy.

Chosen: the route manager's preference, as for the loudspeaker. "If any device is preferred don't
route to other devices" (`audio_route_rules.pl`), and the hands-free routes go by the name
`bluetoothsco`: with it preferred, `bthfpforcall` is the one valid output while the class `call`
is ours, and the policy switches the card. `CallRoute` asks for it when a call finds the output on
`bluetootha2dp` (at its start, or a headset connected during it), once per time the route gets
there, not while the loudspeaker is the user's choice, and takes it back with the call, at the
end of the process and after a crash, like the loudspeaker's. A headset without the hands-free
profile stays on A2DP: the policy prefers nothing it cannot choose. `Prefer` clears every other
preference, also when taking one back (`policy.dres`, `prefer_request`).

Tried by hand on a phone before it was built (Jolla Phone 2026, 0.3.1, `dbus-send … Prefer
string:bluetoothsco uint32:1 uint32:1` during a call): the call moved from the phone into the
headphones, the other side heard the headset's microphone, and after taking it back the routes
were `bluetootha2dp` and `microphone` again.

## Update 2026-11-29: confirmed on a second phone, and a volume of zero there (issue 26)
On a second Jolla Phone 2026 (Sailfish OS 5.2, a Sennheiser Momentum 4) the built-in version
does what the try by hand did: card on the hands-free profile, route `bluetoothsco`, the droid
card on `voicecall` with the port `output-bluetooth_sco`. The first calls there were silent all
the same. The reporter found why: the `phone` role's volume stood at 0 %, and the volume keys on
the call's page brought it to 100 % and the sound with it.

The media volume has a step per route, and `CallVolume` follows the step of the route the call
is on. The hands-free route's step is one nobody sets on purpose: music goes over the headset's
other profile, so the step is whatever was left there. On the first phone it was not zero, which
is all that made that phone work.

"Zero is zero" (user decision 2026-11-10) is there so that nothing comes out of the phone
louder than its owner set it. On this route it kept a call silent that nobody had turned down,
and the page that says "Turn the volume up to hear the call" is in a pocket while the headset is
on. So one exception (user decision 2026-11-29): when a call's sound comes to the hands-free
route, at the call's start or from somewhere else, and the step is zero, `CallVolume` sets it
to a low, clearly audible one: two fifths of the way up, at least the first step, not above
the step from which the system warns on a headset. Turned down to zero by the user after that,
it stays there. The earpiece, the loudspeaker, a wired headset and a voice message at the ear
keep zero as zero.

`CallRoute::handsFree` says when the sound is on the route and when it has left. The rule
itself is `HeadsetVolume` (`bridge/headsetvolume.h`), apart from the bus so that it is tested
(`tests/callroute`): while the call is on the route a step of zero is raised, until the user
has pressed a volume key in that call, or it has been raised. A zero reported within five
seconds of a raise is taken for the system's answer for the route it has only now switched to,
and raised again, three times at most.

The first version (63d68d4) went by time: a zero counted as the route's own only within three
seconds of the arrival. On the reporter's phone it never raised and logged nothing; the page
did say "Turn the volume up to hear the call", so the zero was reported, at a moment the three
seconds didn't cover. When the system reports a route's step is not ours to know, so nothing
goes by the time since the arrival any more, and the log says what was reported and when the
call came to the route.

Left as it is: with the app behind another one the keys are the system's, so a volume turned
to zero there before any raise is raised once like the route's leftover.

Not known: why the first of the reporter's calls was heard from the phone itself with the route
on `bluetoothsco`; why the headset's card was once left on the profile `off` after a call (the
next call went to the earpiece until the headset was switched off and on); and where the
warning `Failed to get sink information` at the start of every call comes from (not our text).
And the level: two fifths is a guess until someone has heard it.

## Update 2026-12-01: the second version works, and why the first did not
Confirmed on the reporter's phone (1a61e44, the same Momentum 4): a call that comes to the
headset with the volume at zero is heard, "low but clearly", and turned down to zero with the
keys in that call it stays silent with the page's hint. The level, step 6 of 15, stays.

The log shows what the first version tripped over, and it was not the three seconds. When the
call comes to the route the system reports steps of three scales one after the other:

    the call is on the headset's hands-free route, volume step 10 of 19
    the system reports for the headset, volume step 0 of 15      (0.76 s later)
    raised to step 6 of 15

and in another call "1 of 11", then "10 of 19", then "1 of 15" before the route's own. The first
version ended its wait at the first report that was not zero, taking it for the route's step; it
was the step of the route before, on that route's scale. `HeadsetVolume` ends its wait only on a
key or a raise, so a report of another scale changes nothing.

Still not known: the warning `Failed to get sink information`, and the very loud ringtone in the
headset. The headset's card was not left on `off` this time. New: one call the reporter hung up
normally ended as failed with the engine's code `media`, a pipeline error whose own line
(`call pipeline error: … from …`) names the element; that line is asked for.

## Update 2026-12-05: the volume keys are left to the system (issue 49)

"No volume bar shows" above was a consequence of taking the keys, and so was the screenshot
shortcut doing nothing during a call (issue 49). The premise behind taking them was half wrong:
the system changes the ringtone's volume with the keys only while PulseAudio's `MainVolume2`
says the media state is `inactive`. During our calls it is not: the call class is a resource
set with granted audio playback, which the policy counts as media playing (seen on a phone on
2026-12-04: with the app behind the home screen the bar said "Volume" during a call).

So the app no longer asks for the keys while the system says it moves the media volume with
them (`bridge/systemkeys.h`, the decision alone, tested in `tests/callroute`; `CallVolume`
listens to `MediaStateChanged` and `CallStateChanged`). The system's bar shows, its warning
above the safe step is its own, and its screenshot shortcut is not in our way. Our playback
follows the step as before, whoever moved it, and zero stays silent with the page's notice.
Only while the system says `inactive`, or says nothing (a policy without a media state, the
moment before the first report), the app takes the keys with the call in front as before: the
keys must do something.

Confirmed on a phone on 2026-12-05 (Sailfish OS 5.2, a call on the earpiece, the app in front):
the system's bar shows and the call follows. Not confirmed: the screenshot shortcut (it did
nothing on that phone outside the app either), headsets, a voice message at the ear.

Rejected: a volume bar of our own that looks like the system's (built first; user 2026-12-04:
the original, or none).
