// SPDX-License-Identifier: AGPL-3.0-only
#include "callwindow.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QEvent>
#include <QGuiApplication>
#include <QQmlEngine>
#include <QQuickView>
#include <qpa/qplatformnativeinterface.h>
#include <sailfishapp.h>

#include "callmanager.h"

namespace {

const int UP_WITHIN_MS = 2000;

bool ringing(const QString &state)
{
    return state == QLatin1String("incoming");
}

bool over(const QString &state)
{
    return state == QLatin1String("idle") || state == QLatin1String("ended");
}

} // namespace

CallWindow::CallWindow(QQmlEngine *engine, CallManager *calls, QObject *parent)
    : QObject(parent)
    , m_engine(engine)
    , m_calls(calls)
{
    connect(calls, &CallManager::incoming, this, &CallWindow::onIncoming);
    connect(calls, &CallManager::stateChanged, this, &CallWindow::onCallState);
    // MCE says when the lock screen goes (Sailjail's Base permission lets its signals through).
    QDBusConnection::systemBus().connect(QStringLiteral("com.nokia.mce"), QStringLiteral("/com/nokia/mce/signal"),
                                         QStringLiteral("com.nokia.mce.signal"), QStringLiteral("tklock_mode_ind"),
                                         this, SLOT(onLockMode(QString)));
    QDBusConnection::systemBus().connect(QStringLiteral("com.nokia.mce"), QStringLiteral("/com/nokia/mce/signal"),
                                         QStringLiteral("com.nokia.mce.signal"), QStringLiteral("display_status_ind"),
                                         this, SLOT(onDisplay(QString)));
    m_upTimer.setSingleShot(true);
    m_upTimer.setInterval(UP_WITHIN_MS);
    connect(&m_upTimer, &QTimer::timeout, this, [this] {
        if (m_view && !m_view->isExposed()) {
            qWarning("threesea: the call's window did not come up over the lock screen");
            hide();
            if (!over(m_calls->state())) {
                emit appWindowWanted();
            }
        }
    });
}

CallWindow::~CallWindow()
{
    delete m_view.data();
}

void CallWindow::setName(const QString &name)
{
    if (name != m_name) {
        m_name = name;
        emit faceChanged();
    }
}

void CallWindow::setPicture(const QString &picture)
{
    if (picture != m_picture) {
        m_picture = picture;
        emit faceChanged();
    }
}

// Only on a locked phone: anywhere else the app's own window comes up with the call's page.
// Until MCE has said which it is the window counts as on its way, so that the notification
// doesn't come first and go again.
void CallWindow::onIncoming()
{
    if (!m_shown) {
        m_shown = true;
        emit shownChanged();
    }
    QDBusMessage ask = QDBusMessage::createMethodCall(
        QStringLiteral("com.nokia.mce"), QStringLiteral("/com/nokia/mce/request"),
        QStringLiteral("com.nokia.mce.request"), QStringLiteral("get_tklock_mode"));
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(ask), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *call) {
        QDBusPendingReply<QString> reply = *call;
        call->deleteLater();
        if (reply.isValid() && reply.value() == QLatin1String("locked") && ringing(m_calls->state())) {
            show();
        } else if (!m_view) {
            hide();
            if (!over(m_calls->state())) {
                emit appWindowWanted();
            }
        }
    });
}

void CallWindow::onCallState()
{
    if (over(m_calls->state())) {
        m_overLock = false;
        hide();
    }
}

// The window can be swiped aside like any other, and then nothing on the lock screen leads back
// to the call: it is in front again whenever the display comes on, for as long as the phone is
// locked and the call there.
void CallWindow::onDisplay(const QString &state)
{
    if (!m_overLock || state != QLatin1String("on") || over(m_calls->state())) {
        return;
    }
    if (m_view) {
        m_view->showFullScreen();
        m_view->raise();
    } else {
        show();
    }
}

void CallWindow::onLockMode(const QString &mode)
{
    if (m_overLock && mode == QLatin1String("unlocked")) {
        m_overLock = false;
        hide();
        if (!over(m_calls->state())) {
            emit appWindowWanted();
        }
    }
}

// The compositor closes the window (not: hides it, which it does whenever the display goes off).
bool CallWindow::eventFilter(QObject *object, QEvent *event)
{
    if (event->type() == QEvent::Close && object == m_view.data()) {
        QTimer::singleShot(0, this, [this] { hide(); });
    }
    return QObject::eventFilter(object, event);
}

void CallWindow::show()
{
    if (m_view) {
        return;
    }
    auto *view = new QQuickView(m_engine, nullptr);
    view->setTitle(QStringLiteral("Threesea"));
    view->setColor(Qt::black);
    view->setResizeMode(QQuickView::SizeRootObjectToView);
    view->setSource(SailfishApp::pathTo(QStringLiteral("qml/components/CallOverLock.qml")));
    if (view->status() != QQuickView::Ready) {
        qWarning("threesea: the call's window could not be loaded");
        delete view;
        hide();
        emit appWindowWanted();
        return;
    }
    // The compositor reads the category when the window is first shown.
    view->create();
    QGuiApplication::platformNativeInterface()->setWindowProperty(view->handle(), QStringLiteral("CATEGORY"),
                                                                  QStringLiteral("call"));
    // Taken away by the compositor: the call goes on, in the app's window once unlocked.
    view->installEventFilter(this);
    m_view = view;
    m_overLock = true;
    if (!m_shown) {
        m_shown = true;
        emit shownChanged();
    }
    qInfo("threesea: call rings on a locked phone, its window is shown");
    view->showFullScreen();
    m_upTimer.start();
}

void CallWindow::hide()
{
    m_upTimer.stop();
    if (QQuickView *view = m_view.data()) {
        m_view.clear();
        view->removeEventFilter(this);
        // The surface goes now, whatever becomes of the object: the compositor is back at the
        // lock screen.
        view->destroy();
        view->deleteLater();
    }
    if (m_shown) {
        m_shown = false;
        emit shownChanged();
    }
}
