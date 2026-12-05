// SPDX-License-Identifier: AGPL-3.0-only
// What the loudspeaker button says has to be what the audio policy did: a wrong "on" takes the
// ear guard away with the sound still at the ear. And only the user moves a call.
// Exit 0: passed.
#include "callroute.h"
#include "headsetvolume.h"
#include "systemkeys.h"

#include <QCoreApplication>
#include <cstdio>

namespace {

int failures = 0;

void check(bool ok, const char *what)
{
    if (!ok) {
        std::printf("FAILED: %s\n", what);
        ++failures;
    }
}

// ohm's route plugin: an output that is now the active one.
const uint ActiveOutput = (1u << 0) | (1u << 27);

// The manager as the phone's would answer, by hand.
class Route : public CallRoute
{
public:
    QList<bool> sent;
    QList<bool> headset;
    int failed = 0;
    // How often the sound came to the hands-free route, and whether it is there now.
    int handsFree = 0;
    bool onHandsFree = false;
    Route()
    {
        connect(this, &CallRoute::failed, [this]() { ++failed; });
        connect(this, &CallRoute::handsFree, [this](bool on) {
            onHandsFree = on;
            if (on) {
                ++handsFree;
            }
        });
    }
    using CallRoute::answeredRoute;
    using CallRoute::answeredSend;
    using CallRoute::confirmTimedOut;
    using CallRoute::onRouteChanged;

    void started()
    {
        setCall(true);
        // What it was before the call class was ours, then the policy's move.
        answeredRoute(QStringLiteral("speaker"));
        route("earpiece");
    }
    void route(const char *name) { onRouteChanged(QLatin1String(name), ActiveOutput); }

protected:
    void busListen(bool) override {}
    void busQuery() override {}
    void busSend(bool on) override { sent.append(on); }
    void busSendHeadset(bool on) override { headset.append(on); }
};

void testLightsOnlyWhenConfirmed()
{
    Route r;
    r.setCall(true);
    r.answeredRoute(QStringLiteral("speaker"));
    check(!r.available(), "no button before the sound is on the earpiece");
    r.route("earpiece");
    check(r.available(), "on the earpiece: the button is there");
    check(r.earpiece(), "on the earpiece: the phone can be at the ear");
    r.setSpeaker(true);
    check(!r.speaker(), "not lit on asking");
    check(r.earpiece(), "still on the earpiece until the route moves");
    check(r.available(), "the button stays while waiting");
    check(r.sent == QList<bool>{ true }, "asked for");
    r.answeredSend(true, true);
    check(!r.speaker(), "not lit on a reply alone");
    r.route("speaker");
    check(r.speaker(), "lit once the route moved");
    check(!r.earpiece(), "on the loudspeaker: not at the ear");
    check(r.available(), "and the button stays to go back");

    r.setSpeaker(false);
    check(r.speaker(), "stays lit until the way back is confirmed");
    r.answeredSend(true, false);
    check(r.speaker(), "also on a reply alone");
    r.route("earpiece");
    check(!r.speaker(), "off confirmed");
    check(r.sent == (QList<bool>{ true, false }), "taken back");
}

void testOtherSignalsDoNotCount()
{
    Route r;
    r.started();
    r.setSpeaker(true);
    // The microphone's route, and the earpiece being left, come over the same signal.
    r.onRouteChanged(QStringLiteral("voicecallrecord"), (1u << 1) | (1u << 27));
    check(!r.speaker(), "an input is not the sound's route");
    r.onRouteChanged(QStringLiteral("speaker"), 1u << 0);
    check(!r.speaker(), "a route that is not the active one neither");
    r.route("speaker");
    check(r.speaker(), "the active output is");
}

void testRefused()
{
    Route r;
    r.started();
    r.setSpeaker(true);
    r.answeredSend(false, true);
    check(!r.speaker(), "refused: not lit");
    check(r.failed == 1, "refused: the user hears of it");
    check(r.sent.last() == false, "refused: nothing left preferred");
    check(r.available(), "refused: still on the earpiece, the button stays");
}

void testPolicyDoesNotMoveIt()
{
    Route r;
    r.started();
    r.setSpeaker(true);
    r.answeredSend(true, true);
    r.confirmTimedOut();
    check(!r.speaker(), "still on the earpiece: not lit");
    check(r.failed == 1, "still on the earpiece: the user hears of it");
    check(r.sent == (QList<bool>{ true, false }), "still on the earpiece: the preference is taken back");
}

void testNoEarpiece()
{
    // A device without one, or the policy keeps it shut: the sound is on the loudspeaker already.
    Route r;
    r.setCall(true);
    r.answeredRoute(QStringLiteral("speaker"));
    check(!r.available(), "no earpiece: no button");
    check(!r.speaker(), "no earpiece: not lit either, it is not our doing");
    r.setSpeaker(true);
    check(r.sent.isEmpty(), "no earpiece: nothing sent");
}

// The volume of a call on a Bluetooth headset (issue 26): zero there is the route's leftover and
// goes up, until the user has had a hand in it.
void testHeadsetVolume()
{
    const uint steps = 16; // 0..15
    const int low = static_cast<int>(HeadsetVolume::audibleStep(steps, 0));
    check(low == 6, "two fifths of the way up");
    check(HeadsetVolume::audibleStep(steps, 4) == 4, "not above the step the system warns from");
    check(HeadsetVolume::audibleStep(2, 0) == 1, "at least the first step");
    check(HeadsetVolume::audibleStep(1, 0) == 0, "no steps: nothing to set");

    // The route's news first, the system's step for it only later: how late doesn't matter (the
    // first version gave up after three seconds, and a phone took longer).
    HeadsetVolume late;
    check(late.decide(steps, 0, 0, 0) == -1, "not on the route: zero stays");
    late.route(true);
    check(late.decide(steps, 9, 0, 100) == -1, "the step of the route before: nothing to do");
    check(late.decide(steps, 0, 0, 60000) == low, "zero a minute later: raised");
    check(late.decide(steps, 6, 0, 60100) == -1, "our own step coming back: fine");
    check(late.decide(steps, 0, 0, 200000) == -1, "zero long after the raise: someone's doing, it stays");

    // The step known first, then the route's news.
    HeadsetVolume early;
    early.route(true);
    check(early.decide(steps, 0, 0, 0) == low, "already zero on arrival: raised");

    // Our raise went to the route before, and the system answers with the new route's zero.
    HeadsetVolume again;
    again.route(true);
    check(again.decide(steps, 0, 0, 0) == low, "raised");
    check(again.decide(steps, 0, 0, 800) == low, "zero right after: raised again");
    check(again.decide(steps, 0, 0, 1600) == low, "and a third time");
    check(again.decide(steps, 0, 0, 2400) == -1, "then no more");

    // The user's word.
    HeadsetVolume user;
    user.route(true);
    check(user.decide(steps, 0, 0, 0) == low, "raised");
    user.userKey();
    check(user.decide(steps, 0, 0, 500) == -1, "turned down by the keys: it stays down");
    HeadsetVolume first;
    first.route(true);
    first.userKey();
    check(first.decide(steps, 0, 0, 0) == -1, "a key before anything: theirs from the start");

    // Elsewhere, and the next call.
    HeadsetVolume gone;
    gone.route(true);
    gone.route(false);
    check(gone.decide(steps, 0, 0, 0) == -1, "off the route: zero is zero");
    user.callEnded();
    user.route(true);
    check(user.decide(steps, 0, 0, 0) == low, "the next call starts anew");
}

void testHeadset()
{
    Route headset;
    headset.setCall(true);
    headset.answeredRoute(QStringLiteral("headset"));
    check(!headset.available(), "a headset has no button");
    check(!headset.earpiece(), "a headset: the phone is not at the ear");
    headset.setSpeaker(true);
    check(headset.sent.isEmpty(), "and stays as it is");
}

void testBluetoothHeadset()
{
    // The policy leaves our call on the music profile: the hands-free one is asked for, once.
    Route r;
    r.setCall(true);
    check(!r.earpiece(), "before the manager's answer: not known to be at the ear");
    r.answeredRoute(QStringLiteral("bluetootha2dp"));
    check(!r.earpiece(), "on A2DP: the phone is not at the ear");
    check(r.headset == QList<bool>{ true }, "on A2DP: the hands-free route is asked for");
    check(!r.available(), "a Bluetooth headset has no button");
    r.route("bluetootha2dp");
    check(r.headset.size() == 1, "a headset without hands-free: not asked again");
    check(r.handsFree == 0, "on A2DP: not yet on the hands-free route");
    r.route("bluetoothsco");
    check(r.headset.size() == 1 && !r.available(), "on hands-free: nothing more");
    check(!r.earpiece(), "on hands-free: the phone is not at the ear (issue 49)");
    check(r.sent.isEmpty(), "the loudspeaker was never touched");
    // What the volume waits for (issue 26): said when the call gets there, not while it stays.
    check(r.handsFree == 1, "on hands-free: said once");
    r.route("bluetoothsco");
    check(r.handsFree == 1, "still on hands-free: not said again");
    r.route("bluetootha2dp");
    check(!r.onHandsFree, "off hands-free: said too");
    r.route("bluetoothsco");
    check(r.handsFree == 2 && r.onHandsFree, "back on hands-free: said again");
    r.setCall(false);
    check(r.headset.last() == false, "taken back with the call");
    check(!r.onHandsFree, "the call's end takes it off the route");
    r.route("bluetoothsco");
    check(r.handsFree == 2, "no call: nothing said");

    // A call that starts with the sound already on the hands-free route.
    Route there;
    there.setCall(true);
    there.answeredRoute(QStringLiteral("bluetoothsco"));
    check(there.handsFree == 1, "a call that starts on hands-free: said");
    there.setCall(false);
    there.setCall(true);
    there.answeredRoute(QStringLiteral("bluetoothsco"));
    check(there.handsFree == 2, "the next call there: said again");

    // Connected during the call, gone, and back.
    Route later;
    later.started();
    check(later.headset.isEmpty(), "no headset: nothing asked");
    later.route("bluetootha2dp");
    later.route("bluetoothsco");
    later.route("earpiece");
    check(later.available(), "headset gone: the earpiece's button is back");
    later.route("bluetootha2dp");
    check(later.headset == (QList<bool>{ true, true }), "asked again when it comes back");

    // The loudspeaker is the user's choice: a headset arriving doesn't take the call away.
    Route loud;
    loud.started();
    loud.setSpeaker(true);
    loud.route("speaker");
    loud.route("bluetootha2dp");
    check(loud.headset.isEmpty(), "on the loudspeaker by choice: not asked");

    Route none;
    none.started();
    none.setCall(false);
    check(none.headset.isEmpty(), "no headset: nothing to take back");
}

void testEnd()
{
    Route r;
    r.started();
    r.setSpeaker(true);
    r.route("speaker");
    r.setCall(false);
    check(r.sent.last() == false, "taken back with the call");
    check(!r.speaker() && !r.available(), "nothing shown after it");

    Route waiting;
    waiting.started();
    waiting.setSpeaker(true);
    waiting.setCall(false);
    check(waiting.sent.last() == false, "taken back with the call also while unconfirmed");

    Route untouched;
    untouched.started();
    untouched.setCall(false);
    check(untouched.sent.isEmpty(), "nothing to take back from a call left on the earpiece");
}

// Whose the volume keys are: the system's whenever it says it moves the media volume (or a
// call's) with them, so that its bar and its screenshot shortcut work; ours only otherwise.
void testSystemKeys()
{
    SystemKeys keys;
    check(keys.takeKeys(true, true), "nothing heard of yet: the keys must do something, ours");
    check(!keys.takeKeys(false, true), "no call: never ours");
    check(!keys.takeKeys(true, false), "behind another app: never ours");
    keys.mediaState(QStringLiteral("inactive"));
    check(keys.takeKeys(true, true), "the system would change the ringtone: ours");
    keys.mediaState(QStringLiteral("active"));
    check(!keys.takeKeys(true, true), "our call counts as media in front: the system's");
    keys.mediaState(QStringLiteral("background"));
    check(!keys.takeKeys(true, true), "media behind: the system's");
    keys.mediaState(QStringLiteral("foreground"));
    check(!keys.takeKeys(true, true), "a player in front: the system's");
    keys.mediaState(QStringLiteral("something new"));
    check(keys.takeKeys(true, true), "a word we do not know: ours");
    keys.callState(QStringLiteral("active"));
    check(!keys.takeKeys(true, true), "a call the system knows: its keys, its call volume");
    keys.callState(QStringLiteral("voip"));
    check(keys.takeKeys(true, true), "the bar takes only \"active\" for a call");
    keys.mediaState(QStringLiteral("active"));
    keys.forget();
    check(keys.takeKeys(true, true), "the connection gone: ours again");
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    testLightsOnlyWhenConfirmed();
    testRefused();
    testPolicyDoesNotMoveIt();
    testOtherSignalsDoNotCount();
    testNoEarpiece();
    testHeadset();
    testBluetoothHeadset();
    testHeadsetVolume();
    testSystemKeys();
    testEnd();
    if (failures == 0) {
        std::printf("passed\n");
    }
    return failures == 0 ? 0 : 1;
}
