// SPDX-License-Identifier: AGPL-3.0-only
// GStreamer first: GLib headers use `signals` as a member name, which Qt defines as a macro.
#include <gst/gst.h>

#include "callvolume.h"

#include "callclass.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingReply>
#include <QDBusReply>
#include <QDBusVariant>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QStandardPaths>

#include <policy/resource-set.h>

#include <cmath>

namespace {

// PulseAudio's own bus (no daemon: a socket in its runtime folder, which Sailjail's Audio
// permission shows us), as the system's volume bar talks to it.
const char *const Connection = "threesea-pulse";
const char *const CorePath = "/org/pulseaudio/core1";
const char *const CoreInterface = "org.PulseAudio.Core1";
const char *const VolumePath = "/com/meego/mainvolume2";
const char *const VolumeInterface = "com.Meego.MainVolume2";
const char *const Properties = "org.freedesktop.DBus.Properties";
// From the top step down to the lowest.
const double RangeDb = 24.0;

QString busAddress()
{
    const QByteArray given = qgetenv("PULSE_DBUS_SERVER");
    if (!given.isEmpty()) {
        return QString::fromLocal8Bit(given);
    }
    return QStringLiteral("unix:path=%1/pulse/dbus-socket")
        .arg(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation));
}

} // namespace

CallVolume *CallVolume::instance()
{
    // Never deleted, like CallClass: pipelines register from their own threads.
    static CallVolume *self = new CallVolume;
    return self;
}

CallVolume::CallVolume(QObject *parent)
    : QObject(parent)
{
    m_clock.start();
    connect(CallClass::instance(), &CallClass::held, this, &CallVolume::onHeld);
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, &CallVolume::updateKeys);
    qGuiApp->installEventFilter(this);
}

double CallVolume::gainFor(uint stepCount, uint currentStep)
{
    if (stepCount < 2) {
        return 1.0;
    }
    if (currentStep == 0) {
        return 0.0;
    }
    if (stepCount == 2) {
        return 1.0;
    }
    const double position = (qMin(currentStep, stepCount - 1) - 1) / double(stepCount - 2);
    return std::pow(10.0, -RangeDb * (1.0 - position) / 20.0);
}

void CallVolume::onHeadset(bool on)
{
    m_headset.route(on);
    if (on) {
        sayStep("the call is on the headset's hands-free route");
        raiseFromZero();
    }
}

// For the log: what the system says the volume is (counts, nothing else).
void CallVolume::sayStep(const char *when)
{
    qInfo("threesea: %s, volume step %u of %u%s", when, m_step, m_stepCount > 0 ? m_stepCount - 1 : 0,
          m_listening ? "" : " (not known: no connection to the system's volume)");
}

// The step as it is now, on the headset's route: at zero it goes up, unless it is the user's.
void CallVolume::raiseFromZero()
{
    if (!m_listening || !m_held) {
        return;
    }
    const int wanted = m_headset.decide(m_stepCount, m_step, m_safeStep, m_clock.elapsed());
    if (wanted < 0) {
        return;
    }
    qInfo("threesea: the call's volume on the headset was at zero, raised to step %d of %u", wanted,
          m_stepCount - 1);
    setStep(static_cast<uint>(wanted));
}

void CallVolume::follow(GstElement *volume)
{
    if (!volume) {
        return;
    }
    std::lock_guard<std::mutex> guard(m_lock);
    // Those of pipelines that are gone (they have no parent any more).
    for (int i = m_elements.size() - 1; i >= 0; --i) {
        if (!GST_OBJECT_PARENT(m_elements.at(i))) {
            gst_object_unref(m_elements.at(i));
            m_elements.remove(i);
        }
    }
    g_object_set(volume, "volume", m_gain, nullptr);
    m_elements.append(GST_ELEMENT(gst_object_ref(volume)));
}

void CallVolume::apply()
{
    {
        std::lock_guard<std::mutex> guard(m_lock);
        m_gain = gainFor(m_stepCount, m_step);
        for (GstElement *element : m_elements) {
            g_object_set(element, "volume", m_gain, nullptr);
        }
    }
    const bool silent = m_held && m_stepCount >= 2 && m_step == 0;
    if (silent != m_silent) {
        m_silent = silent;
        emit silentChanged();
    }
}

void CallVolume::onHeld(bool held)
{
    m_held = held;
    listen(held);
    updateKeys();
    if (!held) {
        m_headset.callEnded();
        {
            std::lock_guard<std::mutex> guard(m_lock);
            for (GstElement *element : m_elements) {
                gst_object_unref(element);
            }
            m_elements.clear();
        }
        if (m_silent) {
            m_silent = false;
            emit silentChanged();
        }
    }
}

void CallVolume::listen(bool on)
{
    if (on == m_listening) {
        return;
    }
    if (!on) {
        QDBusConnection::disconnectFromPeer(QLatin1String(Connection));
        m_listening = false;
        m_system.forget();
        return;
    }
    QDBusConnection bus = QDBusConnection::connectToPeer(busAddress(), QLatin1String(Connection));
    if (!bus.isConnected()) {
        qWarning("threesea: no connection to the system's volume, the call plays as it comes");
        QDBusConnection::disconnectFromPeer(QLatin1String(Connection));
        m_stepCount = 0;
        apply();
        return;
    }
    m_listening = true;
    // PulseAudio sends a signal only to those who asked for it.
    QDBusMessage ask = QDBusMessage::createMethodCall(QString(), QLatin1String(CorePath),
                                                      QLatin1String(CoreInterface),
                                                      QStringLiteral("ListenForSignal"));
    for (const char *name : {"StepsUpdated", "MediaStateChanged", "CallStateChanged"}) {
        QDBusMessage one = ask;
        one << (QString::fromLatin1(VolumeInterface) + QLatin1Char('.') + QLatin1String(name))
            << QVariant::fromValue(QList<QDBusObjectPath>());
        bus.asyncCall(one);
    }
    bus.connect(QString(), QLatin1String(VolumePath), QLatin1String(VolumeInterface),
                QStringLiteral("StepsUpdated"), this, SLOT(onSteps(uint,uint)));
    bus.connect(QString(), QLatin1String(VolumePath), QLatin1String(VolumeInterface),
                QStringLiteral("MediaStateChanged"), this, SLOT(onMediaState(QString)));
    bus.connect(QString(), QLatin1String(VolumePath), QLatin1String(VolumeInterface),
                QStringLiteral("CallStateChanged"), this, SLOT(onCallState(QString)));

    QDBusMessage all = QDBusMessage::createMethodCall(QString(), QLatin1String(VolumePath),
                                                      QLatin1String(Properties), QStringLiteral("GetAll"));
    all << QLatin1String(VolumeInterface);
    // Waited for (a local socket): the first sound must come at the volume that is set. Playing
    // at once and correcting on the answer let a message begin at full level with the media
    // volume at zero.
    const QDBusReply<QVariantMap> reply = bus.call(all, QDBus::Block, 500);
    if (!reply.isValid()) {
        // What was last heard of stays.
        qWarning("threesea: the system's volume gave no answer");
        apply();
        return;
    }
    const QVariantMap values = reply.value();
    m_safeStep = values.value(QStringLiteral("HighVolumeStep")).toUInt();
    // Not the call state from here: module-meego-mainvolume's GetAll answers it with the media
    // state's value (its mainvolume_get_all); the signal has the right one.
    onMediaState(values.value(QStringLiteral("MediaState")).toString());
    onSteps(values.value(QStringLiteral("StepCount")).toUInt(), values.value(QStringLiteral("CurrentStep")).toUInt());
}

void CallVolume::onSteps(uint stepCount, uint currentStep)
{
    if (m_listening) {
        m_stepCount = stepCount;
        m_step = currentStep;
        apply();
        // On a headset's hands-free route a zero is the route's leftover, until the user has
        // had a hand in it (HeadsetVolume).
        if (m_headset.onRoute()) {
            sayStep("the system reports for the headset");
            raiseFromZero();
        }
    }
}

// What the system would do with the keys has changed: they are ours only while it would change
// the ringtone's volume with them.
void CallVolume::onMediaState(const QString &state)
{
    if (!m_listening || state == m_system.media()) {
        return;
    }
    m_system.mediaState(state);
    // The state is one of the policy's four words; said as a flag, not as text from outside.
    qInfo("threesea: the system's volume keys %s (media state %s)",
          m_system.systemHandles() ? "change the volume the call follows: left to the system"
                                   : "would change the ringtone: taken while the call is in front",
          state == QLatin1String("active") ? "active"
          : state == QLatin1String("background") ? "background"
          : state == QLatin1String("foreground") ? "foreground"
          : state == QLatin1String("inactive") ? "inactive" : "unknown");
    updateKeys();
}

void CallVolume::onCallState(const QString &state)
{
    if (!m_listening) {
        return;
    }
    m_system.callState(state);
    updateKeys();
}

// One step of the media volume, heard at once; the system's signal confirms it.
void CallVolume::step(int by)
{
    if (!m_listening || m_stepCount < 2) {
        return;
    }
    uint top = m_stepCount - 1;
    if (m_safeStep > 0 && m_safeStep < top) {
        top = m_safeStep;
    }
    const uint wanted = by > 0 ? qMin(m_step + 1, qMax(top, m_step)) : (m_step > 0 ? m_step - 1 : 0);
    // The keys are the user's word: what the step is from here on is not ours to change.
    m_headset.userKey();
    if (wanted == m_step) {
        return;
    }
    setStep(wanted);
}

void CallVolume::setStep(uint wanted)
{
    m_step = wanted;
    apply();
    QDBusMessage set = QDBusMessage::createMethodCall(QString(), QLatin1String(VolumePath),
                                                      QLatin1String(Properties), QStringLiteral("Set"));
    set << QLatin1String(VolumeInterface) << QStringLiteral("CurrentStep")
        << QVariant::fromValue(QDBusVariant(QVariant::fromValue(wanted)));
    QDBusConnection(QLatin1String(Connection)).asyncCall(set);
}

// The keys are ours only while the call or the message is in front (behind another app they
// stay the system's), and only while the system would not move the media volume with them
// (SystemKeys): left to it, its volume bar shows and its screenshot shortcut works.
void CallVolume::updateKeys()
{
    const bool want = m_system.takeKeys(m_held, QGuiApplication::applicationState() == Qt::ApplicationActive);
    if (want == m_keysAsked) {
        return;
    }
    m_keysAsked = want;
    if (!m_keys) {
        m_keys = new ResourcePolicy::ResourceSet(QStringLiteral("call"), this, false, false);
        m_keys->addResource(ResourcePolicy::ScaleButtonType);
        connect(m_keys, &ResourcePolicy::ResourceSet::resourcesDenied, this, []() {
            qWarning("threesea: the volume keys are not ours, the call keeps its volume");
        });
    }
    if (want) {
        m_keys->acquire();
    } else {
        m_keys->release();
    }
}

bool CallVolume::eventFilter(QObject *, QEvent *event)
{
    if (!m_keysAsked || (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease)) {
        return false;
    }
    const int key = static_cast<QKeyEvent *>(event)->key();
    if (key != Qt::Key_VolumeUp && key != Qt::Key_VolumeDown) {
        return false;
    }
    if (event->type() == QEvent::KeyPress) {
        step(key == Qt::Key_VolumeUp ? 1 : -1);
    }
    return true;
}
