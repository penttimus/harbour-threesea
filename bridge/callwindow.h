// SPDX-License-Identifier: AGPL-3.0-only
#ifndef CALLWINDOW_H
#define CALLWINDOW_H

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

class CallManager;
class QQmlEngine;
class QQuickView;

// A call on a locked phone (Full, ADR 0041): a window of its own above the lock screen, as Jolla's
// phone app has one, with nothing in it but the call (qml/components/CallOverLock.qml). The
// compositor puts a window whose CATEGORY property is "call" above the lock screen and the
// device lock; the app's own window stays under them, and with it the chats.
//
// Up while a call rings on a locked phone and for that call once answered; gone when the call is
// over or the phone is unlocked (the app's window has the call's page then).
class CallWindow : public QObject
{
    Q_OBJECT
    // Up, or about to be: the app counts as out of sight meanwhile, whatever the window system
    // says about a window of ours being in front.
    Q_PROPERTY(bool shown READ shown NOTIFY shownChanged)
    // Who it may name, decided where the call's notification is (the app lock, private chats):
    // empty for nobody, and then no picture either.
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY faceChanged)
    Q_PROPERTY(QString picture READ picture WRITE setPicture NOTIFY faceChanged)

public:
    CallWindow(QQmlEngine *engine, CallManager *calls, QObject *parent = nullptr);
    ~CallWindow() override;

    bool shown() const { return m_shown; }
    QString name() const { return m_name; }
    void setName(const QString &name);
    QString picture() const { return m_picture; }
    void setPicture(const QString &picture);
    bool eventFilter(QObject *object, QEvent *event) override;

    // A call rings. The window asks for the one that shows it: this window if the phone is
    // locked (and then until the call is over or the phone unlocked), else the app's own.
    Q_INVOKABLE void ring();
    // A call rings and this window is not wanted (Settings → Calls): the app's own, wherever.
    Q_INVOKABLE void useAppWindow();

signals:
    void shownChanged();
    void faceChanged();
    // The call's page in the app's own window is the one to show: the phone is not locked, or
    // was unlocked with a call still there, or this window did not come up.
    void appWindowWanted();

private slots:
    void onCallState();
    void onLockMode(const QString &mode);
    void onDisplay(const QString &state);

private:
    void show();
    void hide();

    QQmlEngine *m_engine;
    CallManager *m_calls;
    QPointer<QQuickView> m_view;
    // The compositor has not shown it by then: it won't, and the notification has to do.
    QTimer m_upTimer;
    bool m_shown = false;
    // This call was shown above the lock screen: the app's window is due at the unlock, also
    // if the compositor has taken this one away since.
    bool m_overLock = false;
    QString m_name;
    QString m_picture;
};

#endif // CALLWINDOW_H
