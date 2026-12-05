// SPDX-License-Identifier: AGPL-3.0-only
#ifndef CALLROUTE_H
#define CALLROUTE_H

#include <QObject>
#include <QString>
#include <QTimer>

// Earpiece or loudspeaker during a call (`callRoute`). The call is on the earpiece because the
// app holds the audio policy's call class (CallClass, ADR 0034); the loudspeaker is the route
// manager's preferred device for as long as the button is lit, which is what the system's own
// loudspeaker button comes to in the policy. (Its `speaker` feature is only offered during a
// phone call.) A connected headset is routed by the policy itself: no button then. Only talks
// to the bus during a call, so never in Lite.
//
// A Bluetooth headset is the exception: the policy leaves our call on its music profile (A2DP),
// where a call's sound doesn't go, and takes the hands-free profile only for a call the
// telephony knows of. So a call that finds the sound on A2DP makes the hands-free route the
// preferred device for as long as it lasts (ADR 0034's update of 2026-11-18).
//
// A preference outlives the process: it is taken back when the call ends, when the app closes,
// and by `recover` at the next start after a crash.
//
// `speaker` says what the manager confirmed, not what was asked for: the button, and whether a
// call at the ear goes dark, depend on it.
class CallRoute : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool speaker READ speaker WRITE setSpeaker NOTIFY changed)
    Q_PROPERTY(bool earpiece READ earpiece NOTIFY changed)
public:
    explicit CallRoute(QObject *parent = nullptr);
    ~CallRoute() override;

    bool available() const { return m_available; }
    bool speaker() const { return m_speaker; }
    // The call's sound is on the earpiece: the phone can be at the ear. Not with a headset, wired
    // or Bluetooth, and not before the manager has said where the sound is (issue 49: the call
    // page went black and deaf to touch under a hand over the sensor, with the call in a headset).
    bool earpiece() const { return m_earpiece; }
    void setSpeaker(bool on);
    // A call runs or not. Where its sound goes is the user's choice alone: a camera coming on
    // doesn't move it (user decision 2026-11-10; it did until then, as on Android).
    void setCall(bool running);
    // At the start: takes back a preference that a crash during a call left behind.
    void recover();

signals:
    void changed();
    // What the user asked for didn't happen: the sound stays where it was.
    void failed();
    // A running call's sound has come to a Bluetooth headset's hands-free route, at its start or
    // from somewhere else (true), or has left it, also with the call's end (false). CallVolume: a
    // volume of zero there is nobody's choice.
    void handsFree(bool on);

protected:
    // The bus, apart from the logic.
    virtual void busListen(bool on);
    virtual void busQuery();
    virtual void busSend(bool on);
    virtual void busSendHeadset(bool on);

    void answeredRoute(const QString &device);
    void answeredSend(bool ok, bool on);
    void confirmTimedOut();

protected slots:
    void onRouteChanged(const QString &device, uint type);

private:
    void request(bool on);
    void settle();
    void giveUp();
    void show();
    void followHeadset();
    void routed(const QString &device);

    bool m_running = false;
    bool m_available = false;
    bool m_speaker = false;
    bool m_earpiece = false;
    // We made the loudspeaker the preferred device, so it is ours to take back.
    bool m_ours = false;
    // A request waits for the manager to confirm it.
    bool m_pending = false;
    bool m_wanted = false;
    // We made the Bluetooth hands-free route the preferred device: ours to take back.
    bool m_headset = false;
    // Asked for while the sound was on A2DP; not again until it has been somewhere else.
    bool m_headsetAsked = false;
    QString m_output;
    QTimer m_confirm;
};

#endif // CALLROUTE_H
