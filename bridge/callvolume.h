// SPDX-License-Identifier: AGPL-3.0-only
#ifndef CALLVOLUME_H
#define CALLVOLUME_H

#include <QElapsedTimer>
#include <QObject>
#include <QVector>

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
//  - with the app in front, it asks the policy for the volume keys, as a camera or a player
//    does, and moves the media volume's step itself (PulseAudio's MainVolume2 interface, the one
//    the system's volume bar uses);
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
// the volume up". When a call's sound comes to that route and the step is zero, it is set once
// to a low, clearly audible one (`audibleStep`). Once a call: turned down to zero after that, it
// stays there. Full only.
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
    // The step a call on a headset is raised to from zero: two fifths of the way up, at least the
    // first step, and not above the step from which the system warns (0: no such step).
    static uint audibleStep(uint stepCount, uint safeStep);

public slots:
    // A call's sound has come to a Bluetooth headset's hands-free route (CallRoute::handsFree).
    void audibleOnHeadset();

signals:
    void silentChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onHeld(bool held);
    void updateKeys();
    void onSteps(uint stepCount, uint currentStep);

private:
    explicit CallVolume(QObject *parent = nullptr);
    void listen(bool on);
    void step(int by);
    void setStep(uint wanted);
    void raiseFromZero();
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
    // A call has come to the hands-free route: the step the system reports for it is waited for
    // (it may come before or after the route's news), for as long as `m_arrival` runs.
    bool m_raisePending = false;
    // Raised once in this call: not again.
    bool m_raised = false;
    QElapsedTimer m_arrival;
    ResourcePolicy::ResourceSet *m_keys = nullptr;
};

#endif // CALLVOLUME_H
