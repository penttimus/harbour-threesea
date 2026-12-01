// SPDX-License-Identifier: AGPL-3.0-only
#ifndef HEADSETVOLUME_H
#define HEADSETVOLUME_H

#include <QtGlobal>

// When a call on a Bluetooth headset's hands-free route gets its volume raised from zero (the one
// exception to "zero is zero", ADR 0034's update of 2026-11-29; issue 26). Only the decision, no
// bus and no clock of its own, so that it can be tested: CallVolume feeds it and does what it says.
//
// The route's step is one nobody sets on purpose, and it is reported by the system at a moment
// of its own: before the route's news or after it, at once or seconds later (the first version
// waited three seconds for it and missed it on a phone). So nothing here goes by time since the
// arrival. While the call is on the route, a step of zero is raised, until one of these:
//  - the user pressed a volume key in this call: from then on the step is their word;
//  - it has been raised in this call. A zero reported right after a raise is the system's answer
//    for the route it has only now switched to, not the user's: that is raised again, a few
//    times at most.
class HeadsetVolume
{
public:
    // A zero this soon after a raise is still the system's, not the user's.
    static const qint64 SettleMs = 5000;
    static const int Tries = 3;

    // The step a call is raised to from zero: two fifths of the way up, at least the first step,
    // not above the step from which the system warns on a headset (0: no such step).
    static uint audibleStep(uint stepCount, uint safeStep)
    {
        if (stepCount < 2) {
            return 0;
        }
        uint step = qMax(1u, (stepCount - 1) * 2 / 5);
        if (safeStep > 0 && step > safeStep) {
            step = safeStep;
        }
        return step;
    }

    // The call's sound is on the hands-free route, or no longer.
    void route(bool handsFree) { m_onRoute = handsFree; }
    bool onRoute() const { return m_onRoute; }
    // A volume key during the call.
    void userKey() { m_touched = true; }
    // The call is over: the next one starts anew.
    void callEnded() { *this = HeadsetVolume(); }

    // The step as it is known now (a report of the system's, or the arrival on the route), at
    // `nowMs` of any steady clock. The step to set, or -1 to leave it.
    int decide(uint stepCount, uint step, uint safeStep, qint64 nowMs)
    {
        if (!m_onRoute || m_touched || stepCount < 2 || step != 0) {
            return -1;
        }
        if (m_tries > 0 && (m_tries >= Tries || nowMs - m_raisedAt > SettleMs)) {
            return -1;
        }
        ++m_tries;
        m_raisedAt = nowMs;
        return static_cast<int>(audibleStep(stepCount, safeStep));
    }

private:
    bool m_onRoute = false;
    bool m_touched = false;
    int m_tries = 0;
    qint64 m_raisedAt = 0;
};

#endif // HEADSETVOLUME_H
