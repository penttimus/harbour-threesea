# The system's volume keys, bar and call handling during our calls

Research of 2026-12-04. Question (maintainer): can we *not* take the volume keys during a call
and use the system's own volume handling, with its bar and its screenshot shortcut? Widened the
same day: what would Jolla's native call path (Telepathy, voicecall-manager) give us instead of
the present design (ADR 0034)?

Marks: **[source]** read in source, **[emulator]** observed in the Sailfish OS 5.1.0.11
emulator, **[inferred]** concluded, not seen. Nothing here was run on a phone.

## 1. Answer

1. **The system should already handle the keys during our calls, if we don't take them.** Its
   volume bar changes the media volume whenever PulseAudio reports a media state other than
   `inactive`, and the policy sets that state to `active` while the app in front holds a granted
   audio playback resource *of any class*, our `call` class included. Everything in that chain
   is read in source, and its policy half is seen in the emulator. `CallVolume` already follows
   the media volume's step "whoever moved it", so nothing else has to change: the system's bar,
   its high-volume warning and the screenshot shortcut come back.
2. **This contradicts the phone observation of 2026-11-10** (commit 5237f6d: "the keys didn't
   move the media volume's steps … they changed the ringtone's volume"), on which the key
   handling was built. No log of that test exists, and I found no mechanism in source that
   would produce it. So it has to be looked at once on a phone (§6: two minutes, with the
   released version, before any build).
3. The prototype on this branch does not bet on either: it leaves the keys to the system while
   the system says it handles them, and takes them as today only while it says it would change
   the ringtone (`bridge/systemkeys.h`). On a phone where §1.1 holds, the system's bar shows; on
   one where it does not, nothing changes from today, and the log says which.
4. **Jolla's native call path is Telepathy**: a connection manager with an account in
   mission-control gets its calls handled by voicecall-manager, with Jolla's call UI, ringtone,
   proximity, call volume, Bluetooth and the call log, as one package (§5). It is a real
   interface, used by the cellular stack itself, but it is a project of its own, it writes every
   call to the system's unencrypted call log, and it puts Jolla's call screen in front of ours.
   There is no supported way to get only its audio half.

## 2. How the system decides what the keys do

| Step | Where | What |
|---|---|---|
| Keys reach lipstick | lipstick `src/volume/volumecontrol.cpp`, `VolumeControl::eventFilter`, `evaluateKeyState` | Lipstick is the compositor and sees every key. It consumes the volume keys only while it holds the `ScaleButton` resource (its set is in class `event`) and MCE allows key input; otherwise they pass on to the window in front. **[source]** |
| What a press changes | `/usr/share/lipstick-jolla-home-qt5/volumecontrol/VolumeControl.qml`, property `controllingMedia` (line 23) | `forceMediaVolume` (dconf `/jolla/sound/force_mediavolume`) or `mediaState` active/foreground/background or `callActive`. True: `volumeControl.volume ± 1` (MainVolume2's `CurrentStep`), bar says "Volume". False: the profile's ringtone volume ± 20, bar says "Ringtone volume". **[emulator: the installed QML]** |
| Screenshot shortcut | same file, `onVolumeKeyPressed` → `screenshotTimer` (200 ms) → `Screenshot.qml` | A second key while the first is held. It lives in the bar's own key handler, so it only works while lipstick has the keys. This is why it is dead on our call page. **[emulator: QML]** |
| `mediaState`, `callActive` | lipstick `src/volume/pulseaudiocontrol.cpp` (signals `MediaStateChanged`, `CallStateChanged`) | From PulseAudio's `com.Meego.MainVolume2`. **[source]** |
| MainVolume2's state | pulseaudio-modules-nemo `src/mainvolume/module-meego-mainvolume.c`, `update_media_state`, `media_state_cb`, `call_state_cb` | Media state = the policy's (`x-nemo.media.state`) unless a call is active (`x-nemo.voicecall.status` = `active`/`voip`), then `inactive`. **[source]** |
| Policy → PulseAudio | droid-hal-configs `sparse/etc/pulse/xpolicy.conf`, `[context-rule] variable = media_state` and `variable = call`; pulseaudio-policy-enforcement `src/context.c` (`pa_shared_data_sets`) | Copies the policy's context variables into those properties. **[source]** The emulator's `xpolicy.conf` has no `media_state` rule, so the bar cannot be tried there. **[emulator]** |
| The policy's media state | policy-settings-common `basic/policy/context.pl`, `media_playing_state/1` (unchanged since 2021, commit 28f1f59; the emulator's 0.13.0 has it) | See below. **[source]** |
| Who is in front | lipstick `src/compositor/lipstickcompositor.cpp` (signal `privateTopmostWindowPolicyApplicationIdChanged`, the process's start time in hex) → droid-hal-configs `sparse/etc/ohm/dbus_signal_conf.ini` → `policy.dres`, `policy_active_application_request`; libresource `src/resource.c`, `resource_generate_app_id` puts the same id on every resource set | **[source]** The emulator's `dbus_signal_conf.ini` still names a target that no longer exists, so there the app in front is never known. **[emulator]** |
| Keys with the screen off | mce `tklock.c` (`enable_kp = true` if `music_playback_ongoing`), `modules/audiorouting.c` (`media_state` active or background) | The same media state keeps the keys alive at the ear. **[source]** |

The rule itself:

    media_playing_state(Value) :-
        policy_active_appsupport(AppsupportId),
        policy_active_application(AppId),
        (call_state_all(any) *-> Value=inactive ;
            ((AppsupportId == AppId) -> Value=active ;
                (granted_resource(_, audio_playback) *->
                    (resource_set_app_id_granted(AppId, audio_playback) -> Value=active ; Value=background) ;
                    (resource_set_app_id_registered(AppId, audio_playback) *-> Value=foreground ; Value=inactive)))).

- `call_state_all(any)` is a call the telephony plugin knows (Telepathy) or the class
  `aliencall`. Our class `call` is neither.
- `granted_resource(_, audio_playback)`: any class. Our call's set has audio playback granted,
  so the state is `active` with our window in front and `background` behind another app.
- `foreground` needs no playing stream and no `ScaleButton`: a resource set with audio playback
  that is only *registered* by the app in front. That is how Jolla's media apps get the media
  volume while paused (QtMultimedia's resource policy plugin registers one per player). Our own
  set stays registered after the first call (ADR 0034, update of 2026-11-15), so in Threesea the
  keys should already move the media volume outside calls. **[inferred]**

**Seen in the emulator** (2026-12-04): `resourceqt5-client call AudioPlayback,AudioRecording`,
`acquire` → the policy's decision signal (`dbus-monitor --system
"type=signal,interface=com.nokia.policy"`) carries `media_state` = `background`; `release` →
`inactive`. (`background`, not `active`, because the emulator does not know the app in front.)
No other client lost a resource meanwhile: lipstick keeps `ScaleButton`.

### The contradiction

Commit c432e0f (first version) left the keys to the system and followed the media volume's
step; on the phone the call's volume did not follow the keys, and 5237f6d concluded "they
changed the ringtone's volume". Whether the ringtone bar was seen is not recorded. By the chain
above the bar should have said "Volume" and moved the step. Possible explanations, none
verified: that phone's `xpolicy.conf` or `dbus_signal_conf.ini` differs from droid-hal-configs;
the first follower missed the signal; the test was read wrongly. The phone test in §6 decides
it, and the prototype logs the state either way.

## 3. The lines of attack

| | Line | Verdict | Decisive reference |
|---|---|---|---|
| A | Make the system see media during our call, staying in `call` | **Should already be so.** No second set, no silent stream needed. | `context.pl`, `media_playing_state`: `granted_resource(_, audio_playback)` is any class **[source, emulator]** |
| B | Let the system keep the keys and follow what it changes | **The prototype.** `CallVolume` already follows `StepsUpdated`. | `VolumeControl.qml`, `controllingMedia` **[emulator QML]** |
| C | Ask the system to show its bar or change the volume for us | No. The bar has no D-Bus entry: `Desktop.showVolumeBar` is a QML signal inside lipstick (used by the top menu's silence switch) and shows the *ringtone* bar. Setting MainVolume2's step, as we do, never shows it. A lever exists but is not ours to pull: the dconf key `/jolla/sound/force_mediavolume` (Sailjail's Base permission lets an app write dconf) turns every key press into media volume, for the whole system and beyond a crash. | `main/Desktop.qml:148`, `jolla-settings/pages/sounds/SilenceSwitch.qml` **[emulator]** |
| D | Release the keys smartly | Part of the prototype: taken only while the system says `inactive`. Handing them back on the first key-down for the screenshot chord does not work: lipstick only starts its 200 ms timer on a press it handled itself. | `VolumeControl.qml`, `onVolumeKeyPressed` **[emulator QML]** |
| E | Follow the ringtone volume instead | Readable (`com.nokia.profiled`), but the bar would say "Ringtone volume", five steps, and turning a call down would silence the phone's ringer. Not sane. | `VolumeControl.qml`, `adjustRingtoneVolume` |
| F | Another class | Not needed for the keys. `aliencall` would make the policy's call state `voip`: MainVolume2 reports a call, the bar says "Volume" and moves the `voip` steps, Bluetooth has routes of its own. It is App Support's class and stays out. | `context.pl`, `call_state(voip)`; mainvolume `call_state_cb` **[source]** |
| G | Jolla's native call path | §5. | voicecall `plugins/providers/telepathy` **[source]** |

## 4. The prototype (this branch)

- `bridge/systemkeys.h`: the decision, without the bus. The system handles the keys when the
  media state is active, background or foreground, or a call is active; we take them only with
  the call held, the app in front, and the system not handling them. An unknown state counts as
  "not handling": the keys must do something.
- `bridge/callvolume.cpp`: listens to `MediaStateChanged` and `CallStateChanged` too, reads
  `MediaState` at the start (not `CallState`: mainvolume's `GetAll` answers it with the media
  state's value, a bug in `mainvolume_get_all`), asks for `ScaleButton` only on `takeKeys`, and
  logs one line per change: `the system's volume keys change the volume the call follows: left
  to the system (media state active)` or `… would change the ringtone: taken while the call is
  in front (media state inactive)`.
- `tests/callroute`: `testSystemKeys`. Run with the host's Qt 5.15 (passes); `callvolume.cpp`
  only syntax-checked against stub headers. Since then built in the SDK and run on a phone (2026-12-05,
  Sailfish OS 5.2, a call on the earpiece with the app in front): the system's bar showed, and it
  became `fix/system-volume-keys-in-calls` (ADR 0034's update of that day).

What changes for the user when the system has the keys: its bar ("Volume"), its warning above
the safe step on a headset (ours only stopped there), the screenshot shortcut, key repeat. What
is lost: we no longer know that a key was pressed. `HeadsetVolume` (issue 26) used that to tell
the user's zero from the route's leftover; without it a volume turned to zero on a Bluetooth
headset *before any raise* is raised once, which ADR 0034 already accepts for the app behind
another one. To decide if the prototype is kept.

Open in the prototype: ADR 0034 and the device checklist's wording are only adjusted in the
checklist's volume-key item; the ADR gets its update once a phone has confirmed it.

## 5. Jolla's native call path (line G)

What exists **[source]**:
- `voicecall-manager` (sailfishos/voicecall) is the call daemon behind Jolla's Phone app. Its
  package *requires* the Telepathy provider plugin and conflicts with the ofono one
  (`rpm/voicecall-qt5.spec`): on Sailfish even cellular calls arrive as Telepathy channels
  (telepathy-ring). The plugin registers as the Telepathy handler `voicecall` for every call
  channel of every account (`telepathyproviderplugin.cpp`, `CHANNEL_SPECS`).
- So the interface a VoIP service plugs into is **Telepathy**: a connection manager on the
  session bus plus an account in mission-control. Jolla ships telepathy-rakia (SIP) and
  telepathy-gabble on the same path. This is what the maintainer most likely saw; it is
  independent of App Support. No developer documentation for third parties was found.
- A call channel may keep its media to itself: `CallChannelHandler` sets up Farstream only if
  `handlerStreamingRequired()` (`callchannelhandler.cpp`), as with the modem's calls. Our
  WebRTC pipeline could stay ours.
- ohm's telephony plugin listens on the session bus for Telepathy's `NewChannels`,
  `CallStateChanged`, `Closed` from *any* sender (`ohm-plugins-misc
  plugins/telephony/ohm/telephony.c`, `bus_init`, `channels_new`) and turns them into the
  policy's call facts. That is what makes `call_state` active: the bar then moves the call
  volume (role `phone`, the role our streams carry), A2DP becomes invalid and the hands-free
  route is chosen by the policy, the `speaker` feature is allowed.
- Other voicecall plugins then act on every call: `mce` (call state to MCE: proximity blanking,
  keys with the screen off), `ngf` (ringtone, vibration), `playback-manager`, and
  `commhistory`, which **writes every call of every provider to the system's call log**
  (`plugins/commhistory/src/commhistoryplugin.cpp`, `newVoiceCall`: account, the channel's
  target id, direction, start, end), unconditionally. The provider controls only the text of
  the target id.

Ways in, and what each costs:

| Way | What it needs | Notes |
|---|---|---|
| Telepathy connection manager | A D-Bus service owning `org.freedesktop.Telepathy.ConnectionManager.<name>` and `…Connection.<name>.*`, a `.manager` file, an account created in mission-control; TelepathyQt's service classes are on every phone. | Sailjail lets an app own only its own name: the manager must be a second, unsandboxed process (the Full RPM can install one), or the RPM ships a permission file of its own. Talking to Telepathy needs the `Phone` permission. The D-Bus interface is a frozen specification; this is the robust one. Full only. **[source for the permissions; the rest inferred]** |
| voicecall provider plugin | A shared library in `/usr/lib*/voicecall/plugins` (`basicvoicecallconfigurator.cpp` loads every `lib*plugin*so`), built against `voicecall-qt5-devel`. | Runs inside voicecall-manager. The C++ interface gained pure virtuals in 2024 (`filter`, `subscriberId`): a plugin built for one release can crash the call daemon of the next. Not recommended. **[source]** |
| Only telling ohm (Telepathy-shaped signals from the app, no mission-control) | Nothing installed; a sandboxed app may emit any broadcast signal (xdg-dbus-proxy `flatpak-proxy.c`, `get_max_policy_and_matched` with no destination). | Would give call volume, bar and Bluetooth routing with our own UI and no call log. But it impersonates a connection manager to the policy daemon, MCE and voicecall know nothing of it, and **ohmd crashed (SIGSEGV) on my first, incomplete attempt in the emulator** and was restarted by systemd. Exactly the kind of hack the maintainer wants to leave. Not recommended. **[emulator]** |

What the full path would do for us, and what it would cost:

- Would come from the system: call volume keys and bar, screenshot chord, earpiece and
  loudspeaker through voicecall's audio mode, Bluetooth hands-free routing and the headset's
  answer/hang-up button, proximity blanking, ringtone and vibration, the incoming-call screen
  over the lock screen and the device lock, waiting/hold against a cellular call, the call log.
  We could delete the key handling and gain of `CallVolume`, `CallRoute`'s preferences,
  `HeadsetVolume`, our ringing and our incoming-call notification. The call class for *our*
  process's streams stays: voicecall-manager's own set covers its process, not ours.
  **[inferred from source; none of it tried]**
- Would not, or would be in the way: Jolla's call UI (closed source, not in the emulator)
  comes to the front for every call and has no video; ours has video and group calls. Whether
  a provider can keep it away is **not known**. Group calls are joined, not rung, and have no
  counterpart there.
- Privacy (CLAUDE.md §7): the call log is outside our encrypted store. With the contact's
  Threema ID as target id it would record who was called and when, also for private chats and
  behind the app lock; Jolla's call screen would show that id, or a People name if one matches.
  With one opaque target ("Threema call") it records only that a call happened, when and how
  long. Either changes §7 and is the maintainer's decision.
- Robustness: the Telepathy path is what cellular calls use, so Jolla keeps it working; the
  voicecall interfaces around it changed in 2024 (call filtering, the commhistory plugin).

A staged path, if this is wanted: (1) the keys through the media state (§4), which needs none
of this; (2) a spike on a phone: a minimal connection manager with one opaque contact and
hardware streaming, to see what Jolla's call UI does with it and whether our page can stay in
front; only then (3) a decision on the call log and on replacing `CallRoute`/`CallVolume`.

## 6. Phone tests

**A. With the released version, no build (decides §1.2).** Full flavour, a second phone
calling. SSH as `defaultuser` for the queries.

1. With Threesea in front and no call: press a volume key and note what the bar says, once
   right after starting the app and once after a call has ended. After a call "Volume" is
   expected (our set stays registered); before one it depends on whether a player of Qt's has
   registered already.
2. During a call, swipe Threesea to the background (home screen in front) and press a volume
   key. Expected: the bar says "Volume" and the call gets quieter/louder. If it says "Ringtone
   volume", §1.1 is wrong on this phone.
3. During the call, with Threesea in front:

       dbus-send --print-reply --address=unix:path=$XDG_RUNTIME_DIR/pulse/dbus-socket \
         /com/meego/mainvolume2 org.freedesktop.DBus.Properties.Get \
         string:com.Meego.MainVolume2 string:MediaState

   Expected `active`; `background` in step 2; after the call `foreground` with Threesea in
   front and `inactive` on the home screen. Also useful: `grep -n media_state -A3 /etc/pulse/xpolicy.conf` and
   `cat /etc/ohm/dbus_signal_conf.ini`.

**B. With a build of this branch.**

1. In a call on the earpiece, app in front: volume keys. Expected: the system's bar, "Volume";
   the call follows; both keys together take a screenshot.
2. The same at the ear with the screen black, on the loudspeaker, on a wired and on a Bluetooth
   headset (there: the warning above the safe step is now the system's).
3. A voice message at the ear: the same.
4. Volume to zero: silent, and the page's "Turn the volume up" notice still shows.
5. On a Bluetooth headset, a call that arrives with the route's volume at zero is still raised
   (issue 26); turned to zero by hand afterwards it stays there.
6. Log (Settings → Advanced, or the journal): `grep "system's volume keys"`. One line per
   change of the media state; `left to the system (media state active)` is the good case,
   `taken while the call is in front (media state inactive)` means the phone behaves as on
   2026-11-10 and the keys work as before, without the bar.

## 7. What was done in the emulator

Read-only, except: two short runs of `resourceqt5-client` holding the class `call` (no sound),
and one attempt to send Telepathy-shaped signals with `gdbus emit`, which **crashed ohmd at
08:17:12 emulator time**; systemd restarted it within a second. Apps that were running then may
have lost their resource sets until they register again. Nothing on the screen was touched.

## 8. Sources

- lipstick: github.com/sailfishos/lipstick, `src/volume/`, `src/compositor/`
- lipstick-jolla-home's QML: the emulator, `/usr/share/lipstick-jolla-home-qt5/volumecontrol/`
- policy: github.com/sailfishos/policy-settings-common, `basic/policy/context.pl`,
  `resource.pl`, `policy.dres`; github.com/sailfishos/ohm-plugins-misc, `plugins/telephony`,
  `plugins/resource`; github.com/mer-hybris/droid-hal-configs, `sparse/etc/pulse/xpolicy.conf`,
  `sparse/etc/ohm/dbus_signal_conf.ini`
- PulseAudio: github.com/sailfishos/pulseaudio-modules-nemo, `src/mainvolume/`;
  github.com/sailfishos/pulseaudio-policy-enforcement, `src/context.c`
- mce: github.com/sailfishos/mce, `tklock.c`, `modules/audiorouting.c`
- libresource: github.com/sailfishos/libresource, `src/resource.c`
- voicecall: github.com/sailfishos/voicecall, `plugins/providers/telepathy`,
  `plugins/commhistory`, `lib/src`, `rpm/voicecall-qt5.spec`
- Sailjail: github.com/sailfishos/sailjail-permissions, `Phone.permission`, `Base.permission`;
  github.com/flatpak/xdg-dbus-proxy, `flatpak-proxy.c`
