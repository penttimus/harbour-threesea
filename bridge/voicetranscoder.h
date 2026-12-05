// SPDX-License-Identifier: AGPL-3.0-only
#ifndef VOICETRANSCODER_H
#define VOICETRANSCODER_H

#include <QByteArray>
#include <QObject>
#include <QRunnable>
#include <QString>
#include <QStringList>
#include <QVariantMap>

// Voice messages as AAC in MP4 where Qt's recorder offers no AAC but the phone's GStreamer has
// gst-droid's `droidaenc` (the Android codec), like Threema Android sends them and Threema iOS
// shows them (ADR 0038). Full flavour only: it needs the system's GStreamer.
//
// The recording stays the in-memory PCM of the MP3 fallback (VoiceRecorder): 16-bit mono at
// 48 kHz. At sending it goes through appsrc → droidaenc (AAC-LC, 32 kbit/s) → aacparse → mp4mux →
// fdsink into a memfd, so the plain recording never reaches the flash. mp4mux writes a normal
// MP4 (moov at the end, not fragmented), which needs a sink it can seek in: the memfd is one. Our
// own copies are wiped (the PCM handed to GStreamer, the memfd, the bytes read from it);
// GStreamer's and the Android codec's internal buffers are freed but not cleared.
//
// Whatever goes wrong (no encoder, an error, a codec that stalls, the app ending), the message
// goes out as MP3 instead (ADR 0039): it is never lost to this step. A codec that hangs is left
// to a thread of its own to be torn down, as stopping it might block too.
class VoiceTranscoder
{
public:
    struct Options
    {
        // What turns the raw audio into what mp4mux takes, in gst-launch syntax. The encoder
        // is named `enc`: its output is what counts as progress.
        QString encoder;
        // The element factories it needs, all of them.
        QStringList elements;
        // For the log.
        QString label;
        // No encoded output for this long: the codec is taken to hang.
        int stallMs = 10000;
        // The longest it may take: this, and half the recording's length.
        int extraMs = 30000;
        // An encoder that throws away what it has not yet given out when its input ends (Android's
        // MediaCodecSource behind droidaenc does: made for recorders, which stop). With the
        // samples it takes for one buffer of output set here, some silence is added behind the
        // recording and the end is only announced once the recording itself has come out. 0: the
        // end follows the audio at once, as for any encoder that finishes what it was given.
        int frameSamples = 0;
    };

    static const int SampleRate = 48000;

    // gst-droid's encoder at Threema Android's bitrate.
    static Options droid();
    // All of the options' elements exist. Doesn't prove the codec works.
    static bool available(const Options &options);
    // 16-bit little-endian mono PCM at SampleRate → an MP4 file in memory; empty on failure,
    // with `failure` saying why (fixed texts and GStreamer's own, nothing of the content).
    // `produced`: how much the encoder gave out (counts), whatever came of it.
    static QByteArray toM4a(const QByteArray &pcm, const Options &options, QString *failure,
                            QString *produced = nullptr);
    // The top-level boxes' names and sizes, for the log: nothing of the content.
    static QString layout(const QByteArray &data);
    // Cheap sanity check of what is about to be sent: the top-level boxes fill the data exactly,
    // the first is `ftyp`, and there is a `moov` and a non-empty `mdat`.
    static bool isM4a(const QByteArray &data);
    // The process ends: what runs gives up at once (and goes as MP3), and nothing new starts.
    static void giveUp();
};

// Prepares a recorded voice message for sending on a worker thread (QThreadPool), like
// FilePreparer: the request goes out as AAC if the encoding works, else unchanged, as the PCM
// for the core to make MP3 of (`encode: "mp3"`).
class VoiceEncoder : public QObject, public QRunnable
{
    Q_OBJECT
public:
    VoiceEncoder(QByteArray pcm, const QVariantMap &request,
                 const VoiceTranscoder::Options &options = VoiceTranscoder::droid());
    ~VoiceEncoder() override;
    void run() override;

signals:
    // As FilePreparer's: `data` is the M4A or the PCM, never empty for a non-empty recording.
    void prepared(const QVariantMap &request, const QByteArray &data, const QByteArray &thumbnail,
                  const QString &error);

private:
    QByteArray m_pcm;
    QVariantMap m_request;
    VoiceTranscoder::Options m_options;
};

#endif
