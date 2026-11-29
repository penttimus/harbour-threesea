// SPDX-License-Identifier: AGPL-3.0-only
// The voice messages' AAC step (bridge/voicetranscoder.cpp) without the phone's encoder, which the
// SDK doesn't have (droidaenc needs the Android codecs): the sanity check of what is sent, an
// encoder that is missing, fails, stalls or is given up on ends in the Opus fallback, quickly
// and with the recording as it was; and, where the SDK has an encoder mp4mux takes (opusenc), the
// same pipeline makes a complete MP4 without tags. Exit 0: passed.
#include "voicetranscoder.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QtEndian>
#include <QtMath>
#include <cstdio>

namespace {

int failures = 0;

void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) {
        ++failures;
    }
}

QByteArray box(const char *kind, const QByteArray &body)
{
    QByteArray out(4, '\0');
    qToBigEndian<quint32>(static_cast<quint32>(8 + body.size()), reinterpret_cast<uchar *>(out.data()));
    return out + QByteArray(kind, 4) + body;
}

// Two seconds of a tone, as the recorder keeps it: 16-bit little-endian mono at 48 kHz.
QByteArray tone()
{
    const int samples = 2 * VoiceTranscoder::SampleRate;
    QByteArray pcm(samples * 2, '\0');
    for (int i = 0; i < samples; ++i) {
        const qint16 value = static_cast<qint16>(8000 * qSin(2 * M_PI * 440 * i / VoiceTranscoder::SampleRate));
        qToLittleEndian<qint16>(value, reinterpret_cast<uchar *>(pcm.data()) + 2 * i);
    }
    return pcm;
}

VoiceTranscoder::Options missing()
{
    VoiceTranscoder::Options options;
    options.encoder = QStringLiteral("threesea-no-such-encoder name=enc");
    options.elements = QStringList { QStringLiteral("appsrc"), QStringLiteral("threesea-no-such-encoder") };
    options.label = QStringLiteral("test");
    return options;
}

VoiceTranscoder::Options opus()
{
    VoiceTranscoder::Options options;
    options.encoder = QStringLiteral("opusenc name=enc bitrate=32000");
    options.elements = QStringList { QStringLiteral("appsrc"), QStringLiteral("opusenc"), QStringLiteral("mp4mux"),
                                     QStringLiteral("fdsink") };
    options.label = QStringLiteral("test");
    return options;
}

QVariantMap voiceRequest()
{
    return QVariantMap { { QStringLiteral("id"), 7.0 },
                         { QStringLiteral("cmd"), QStringLiteral("sendFile") },
                         { QStringLiteral("rendering"), QStringLiteral("media") },
                         { QStringLiteral("mediaType"), QStringLiteral("audio/aac") },
                         { QStringLiteral("name"), QStringLiteral("voice-20260101-120000.aac") },
                         { QStringLiteral("duration"), 2.0 },
                         { QStringLiteral("encode"), QStringLiteral("opus") } };
}

struct Prepared
{
    int count = 0;
    QVariantMap request;
    QByteArray data;
    QString error;
};

Prepared runEncoder(const QByteArray &pcm, const VoiceTranscoder::Options &options)
{
    Prepared result;
    VoiceEncoder encoder(QByteArray(pcm), voiceRequest(), options);
    QObject::connect(&encoder, &VoiceEncoder::prepared, [&result](const QVariantMap &request, const QByteArray &data,
                                                                  const QByteArray &, const QString &error) {
        ++result.count;
        result.request = request;
        result.data = data;
        result.error = error;
    });
    encoder.run();
    return result;
}

void sanityCheck()
{
    const QByteArray ftyp = box("ftyp", QByteArray("M4A \0\0\0\0isomM4A ", 16));
    const QByteArray mdat = box("mdat", QByteArray(100, '\x21'));
    const QByteArray moov = box("moov", box("mvhd", QByteArray(100, '\0')));
    check(VoiceTranscoder::isM4a(ftyp + mdat + moov), "m4a: ftyp, mdat, moov");
    check(VoiceTranscoder::isM4a(ftyp + moov + mdat + box("free", QByteArray())), "m4a: moov first, free at the end");
    check(!VoiceTranscoder::isM4a(QByteArray()), "m4a: nothing");
    check(!VoiceTranscoder::isM4a(ftyp + mdat), "m4a: no moov");
    check(!VoiceTranscoder::isM4a(ftyp + box("mdat", QByteArray()) + moov), "m4a: empty mdat");
    check(!VoiceTranscoder::isM4a(mdat + ftyp + moov), "m4a: ftyp not first");
    check(!VoiceTranscoder::isM4a((ftyp + mdat + moov).left(ftyp.size() + mdat.size() + moov.size() - 1)),
          "m4a: cut short");
    check(!VoiceTranscoder::isM4a(ftyp + mdat + moov + QByteArray(3, '\0')), "m4a: bytes after the last box");
    // An mdat whose size was never filled in (0: to the end) swallows the moov after it.
    QByteArray unfinished = box("mdat", QByteArray(100, '\x21'));
    qToBigEndian<quint32>(0, reinterpret_cast<uchar *>(unfinished.data()));
    check(!VoiceTranscoder::isM4a(ftyp + unfinished + moov), "m4a: mdat never finished");
    // 64-bit sizes are read as such.
    QByteArray large = QByteArray::fromHex("00000001") + "mdat" + QByteArray::fromHex("0000000000000018")
        + QByteArray(8, '\x21');
    check(VoiceTranscoder::isM4a(ftyp + large + moov), "m4a: 64-bit mdat size");
    QByteArray wrongLarge = large;
    wrongLarge[15] = '\x40';
    check(!VoiceTranscoder::isM4a(ftyp + wrongLarge + moov), "m4a: 64-bit size past the end");
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QByteArray pcm = tone();

    sanityCheck();

    check(VoiceTranscoder::droid().encoder.contains(QLatin1String("target-bitrate=32000")),
          "droid: Android's 32 kbit/s, as droidaenc names it");
    check(!VoiceTranscoder::available(missing()), "missing encoder: not available");
    {
        QElapsedTimer timer;
        timer.start();
        QString why;
        const QByteArray out = VoiceTranscoder::toM4a(pcm, missing(), &why);
        check(out.isEmpty() && !why.isEmpty() && timer.elapsed() < 3000, "missing encoder: fails at once, says why");
    }
    {
        QString why;
        check(VoiceTranscoder::toM4a(QByteArray(), opus(), &why).isEmpty() && !why.isEmpty(), "no audio: fails");
    }
    {
        const Prepared prepared = runEncoder(pcm, missing());
        check(prepared.count == 1 && prepared.error.isEmpty(), "fallback: prepared once, no error");
        check(prepared.data == pcm, "fallback: the recording as it was");
        check(prepared.request.value(QStringLiteral("encode")).toString() == QLatin1String("opus")
                  && prepared.request.value(QStringLiteral("name")).toString().endsWith(QLatin1String(".aac")),
              "fallback: for the core's Opus, the request unchanged");
    }

    if (!VoiceTranscoder::available(opus())) {
        std::printf("skip the encoding cases: no opusenc, mp4mux or fdsink in this system\n");
    } else {
        {
            QString why;
            const QByteArray m4a = VoiceTranscoder::toM4a(pcm, opus(), &why);
            if (m4a.isEmpty()) {
                std::printf("encoding failed: %s\n", why.toUtf8().constData());
            }
            check(VoiceTranscoder::isM4a(m4a), "encoding: a complete MP4");
            check(m4a.contains("Opus"), "encoding: the encoder's track");
            // mp4mux always writes its tag list's box; nothing may be in it (an empty box is 8 bytes).
            bool noTags = !m4a.contains("\xa9too");
            for (int at = m4a.indexOf("ilst"); at >= 0; at = m4a.indexOf("ilst", at + 4)) {
                noTags = noTags && at >= 4 && m4a.mid(at - 4, 4) == QByteArray("\0\0\0\x08", 4);
            }
            check(noTags, "encoding: no tags (encoder, title, …)");
            check(m4a.size() < pcm.size() / 4, "encoding: compressed");
        }
        {
            // As for droidaenc: the end is held back until the recording has come out (opusenc
            // makes a buffer of 960 samples).
            VoiceTranscoder::Options held = opus();
            held.frameSamples = 960;
            QString why;
            QString produced;
            const QByteArray m4a = VoiceTranscoder::toM4a(pcm, held, &why, &produced);
            if (m4a.isEmpty()) {
                std::printf("held end failed: %s\n", why.toUtf8().constData());
            }
            check(VoiceTranscoder::isM4a(m4a), "held end: a complete MP4");
            const int buffers = produced.section(QLatin1Char(' '), 0, 0).toInt();
            check(buffers >= (pcm.size() / 2 + 959) / 960, "held end: all of the recording came out");
        }
        {
            const Prepared prepared = runEncoder(pcm, opus());
            check(prepared.count == 1 && VoiceTranscoder::isM4a(prepared.data), "encoder: hands on the MP4");
            check(!prepared.request.contains(QStringLiteral("encode"))
                      && prepared.request.value(QStringLiteral("mediaType")).toString() == QLatin1String("audio/aac"),
                  "encoder: a ready file, sent as audio/aac");
            check(qAbs(prepared.request.value(QStringLiteral("duration")).toDouble() - 2.0) < 0.001,
                  "encoder: the duration from what was recorded");
        }
        {
            // A codec that gives nothing out for longer than allowed: given up on at once, not
            // when stopping it would be done.
            VoiceTranscoder::Options slow = opus();
            slow.encoder = QStringLiteral("identity sleep-time=2000000 ! ") + slow.encoder;
            slow.elements << QStringLiteral("identity");
            slow.stallMs = 400;
            QElapsedTimer timer;
            timer.start();
            QString why;
            const QByteArray out = VoiceTranscoder::toM4a(pcm, slow, &why);
            check(out.isEmpty() && why.contains(QLatin1String("stalled")), "stall: given up");
            check(timer.elapsed() < 1800, "stall: without waiting for the pipeline to stop");
            const Prepared prepared = runEncoder(pcm, slow);
            check(prepared.count == 1 && prepared.data == pcm
                      && prepared.request.value(QStringLiteral("encode")).toString() == QLatin1String("opus"),
                  "stall: goes as Opus");
        }
        {
            VoiceTranscoder::giveUp();
            QElapsedTimer timer;
            timer.start();
            const Prepared prepared = runEncoder(pcm, opus());
            check(prepared.count == 1 && prepared.data == pcm && timer.elapsed() < 1000,
                  "the app ends: Opus at once");
        }
        // The stalled pipelines are torn down on their own threads: done before the process goes.
        QThread::sleep(3);
    }

    if (failures) {
        std::printf("voice transcoder: %d failed\n", failures);
        return 1;
    }
    std::printf("voice transcoder: all passed\n");
    return 0;
}
