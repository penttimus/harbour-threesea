// SPDX-License-Identifier: AGPL-3.0-only
#ifndef CALLVOLUME_H
#define CALLVOLUME_H

#include <QElapsedTimer>
#include <QObject>
#include <QVector>

#include "headsetvolume.h"
#include "systemkeys.h"

#include <mutex>

typedef struct _GstElement GstElement;
namespace ResourcePolicy {
class ResourceSet;
}

// The volume keys during a call and a voice message at the ear (ADR 0034): they change the media
// volume, and our playback follows it (user decision 2026-11-10: one volume, the media's).
//
// The system does neither by itself. It ties the keys to a call's volume only while its own call
// state is active, which the modem or App Support set; during ours they changed the ringtone's
// volume (to the system no media plays). And our streams, in the policy's group "call", don't
// follow the media volume. So while the call class is held:
//  - the keys are left to the system while it says it changes the media volume with them
//    (MainVolume2's media state, SystemKeys): then its own volume bar shows and its screenshot
//    shortcut works. Only while it says otherwise, and with the app in front, the app asks the
//    policy for the keys, as a camera or a player does, and moves the media volume's step
//    itself (PulseAudio's MainVolume2 interface, the one the system's volume bar uses);
//  - the step, whoever moved it, becomes a gain on our own playback pipelines. A gain element of
//    our own, not the stream's volume: that one is stored under the role the system's phone
//    calls share.
//
// Zero is zero (user decision 2026-11-10): at the media volume's lowest step a call or a message
// is silent, and `silent` has the UI say so, rather than the app deciding that something is to
// be heard: nothing is to come out of the phone louder than its owner set it.
//
// One exception (user decision 2026-11-29, issue 26): a call on a Bluetooth headset's hands-free
// route. That route has a step of its own, which nobody sets on purpose (music goes over the
// headset's other profile), and with the headset on nobody looks at the page that says "turn
// the volume up". While a call's sound is on that route and the step is zero, it is set to a
// low, clearly audible one, until the user has pressed a volume key in that call: turned down to
// zero by them, it stays there (HeadsetVolume has the rule). Full only.
class CallVolume : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool silent READ silent NOTIFY silentChanged)
public:
    // First called at the start (main.cpp), on the main thread.
    static CallVolume *instance();

    // A pipeline's `volume` element follows from now on, until the call class is let go of. From
    // any thread (the engines link their playback on a streaming thread).
    void follow(GstElement *volume);
    // A call or a voice message at the ear runs with the media volume at zero.
    bool silent() const { return m_silent; }

    // The top step plays as it comes, the first step 24 dB below it, zero is silent.
    static double gainFor(uint stepCount, uint currentStep);

public slots:
    // A call's sound has come to a Bluetooth headset's hands-free route, or left it
    // (CallRoute::handsFree).
    void onHeadset(bool on);

signals:
    void silentChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onHeld(bool held);
    void updateKeys();
    void onSteps(uint stepCount, uint currentStep);
    void onMediaState(const QString &state);
    void onCallState(const QString &state);

private:
    explicit CallVolume(QObject *parent = nullptr);
    void listen(bool on);
    void step(int by);
    void setStep(uint wanted);
    void raiseFromZero();
    void sayStep(const char *when);
    void apply();

    std::mutex m_lock;
    QVector<GstElement *> m_elements;
    double m_gain = 1.0;
    // The media volume as last heard of. Without the system's answer: the top, as the sound comes.
    uint m_stepCount = 0;
    uint m_step = 0;
    // On a headset the system warns above this step; the keys stop there. 0: no such step.
    uint m_safeStep = 0;
    bool m_held = false;
    bool m_silent = false;
    bool m_listening = false;
    bool m_keysAsked = false;
    // The call on a Bluetooth headset and its volume of zero.
    HeadsetVolume m_headset;
    // What the system does with the keys by itself.
    SystemKeys m_system;
    QElapsedTimer m_clock;
    ResourcePolicy::ResourceSet *m_keys = nullptr;
};

#endif // CALLVOLUME_H
