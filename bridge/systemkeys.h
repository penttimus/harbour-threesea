// SPDX-License-Identifier: AGPL-3.0-only
#ifndef SYSTEMKEYS_H
#define SYSTEMKEYS_H

#include <QString>

// Whose the volume keys are during a call or a voice message at the ear
// (docs/research/system-call-integration.md). Only the decision, no bus, so that it is tested.
//
// The system's volume bar (lipstick's VolumeControl.qml) changes the media volume, and shows
// itself, while PulseAudio's MainVolume2 says the media state is anything but "inactive", or a
// call is active; else the keys change the ringtone's volume. The policy sets the media state
// from the resource sets (policy-settings-common, context.pl, media_playing_state): "active"
// while the app in front holds granted audio playback, "background" while another one does,
// "foreground" while the app in front has only registered for it. Our call class is such a
// set, so the system should handle the keys by itself during our calls: its bar, its warning at
// high volume, its screenshot shortcut. CallVolume follows the step, whoever moved it.
//
// So the keys are asked of the policy only as long as the system says it would change the
// ringtone with them: a phone whose policy has no media state, or the moment before it arrives.
class SystemKeys
{
public:
    // What MainVolume2 reports (MediaState, MediaStateChanged; CallStateChanged).
    void mediaState(const QString &state) { m_media = state; }
    void callState(const QString &state) { m_call = state; }
    // Nothing is known any more (the connection is gone, the call is over).
    void forget()
    {
        m_media.clear();
        m_call.clear();
    }

    // The system's keys move a volume our sound follows.
    bool systemHandles() const
    {
        if (m_call == QLatin1String("active")) {
            return true;
        }
        return m_media == QLatin1String("active") || m_media == QLatin1String("background")
            || m_media == QLatin1String("foreground");
    }

    // Take the keys ourselves: only with the call in front, and only when the system would not
    // do it. A state we have not heard of, or do not know the word for, counts as "would not":
    // the keys must do something.
    bool takeKeys(bool held, bool inFront) const { return held && inFront && !systemHandles(); }

    QString media() const { return m_media; }

private:
    QString m_media;
    QString m_call;
};

#endif // SYSTEMKEYS_H
