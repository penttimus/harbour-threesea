// SPDX-License-Identifier: AGPL-3.0-only
// GStreamer first: GLib headers use `signals` as a member name, which Qt defines as a macro.
#include <gst/app/gstappsrc.h>
#include <gst/gst.h>

#include "voicetranscoder.h"

#include <QDebug>
#include <QtEndian>

#include <atomic>
#include <cstring>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

std::atomic<bool> givingUp { false };

// About 85 ms a buffer; droidaenc takes up to a second's worth (its max_input_size).
const gsize ChunkBytes = 4096 * 2;
// 15 minutes at 32 kbit/s are under 4 MB; anything this large is not ours.
const qint64 MaxM4aBytes = 32 * 1024 * 1024;
// How often the bus, the clock and the progress are looked at.
const GstClockTime PollInterval = 100 * GST_MSECOND;
// For an encoder that drops what it still holds at the end (Options::frameSamples): this many
// buffers' worth of silence behind the recording (170 ms at 1024 samples), so that the recording's
// last buffers come out while more input still follows; of them, the end waits for this many
// (an AAC encoder is two or so behind its input), or for the recording's own and a pause.
const int PadFrames = 8;
const int LagFrames = 3;
const gint64 QuietUs = 700 * 1000;

// The copy of the recording GStreamer reads: wiped when its last buffer goes.
struct Wiped
{
    guint8 *bytes;
    gsize size;
};

void wipeAndFree(gpointer data)
{
    Wiped *wiped = static_cast<Wiped *>(data);
    explicit_bzero(wiped->bytes, wiped->size);
    g_free(wiped->bytes);
    delete wiped;
}

// When the encoder last gave something out (monotonic µs). Owned by its probe, which goes with
// the pad: the worker only reads it while it still holds the pipeline.
struct Progress
{
    std::atomic<gint64> last { 0 };
    // How much it gave out, for the log when the file is not what it should be.
    std::atomic<quint64> buffers { 0 };
    std::atomic<quint64> bytes { 0 };
};

GstPadProbeReturn onEncoded(GstPad *, GstPadProbeInfo *info, gpointer data)
{
    Progress *progress = static_cast<Progress *>(data);
    progress->last.store(g_get_monotonic_time());
    if (GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_BUFFER) {
        GstBuffer *buffer = GST_PAD_PROBE_INFO_BUFFER(info);
        if (buffer) {
            progress->buffers.fetch_add(1);
            progress->bytes.fetch_add(gst_buffer_get_size(buffer));
        }
    } else if (GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_BUFFER_LIST) {
        GstBufferList *list = GST_PAD_PROBE_INFO_BUFFER_LIST(info);
        if (list) {
            progress->buffers.fetch_add(gst_buffer_list_length(list));
            progress->bytes.fetch_add(gst_buffer_list_calculate_size(list));
        }
    }
    return GST_PAD_PROBE_OK;
}

void freeProgress(gpointer data)
{
    delete static_cast<Progress *>(data);
}

// The muxer writes tags it is given into the file (an encoder's name, …): none reach it.
GstPadProbeReturn dropTags(GstPad *, GstPadProbeInfo *info, gpointer)
{
    GstEvent *event = GST_PAD_PROBE_INFO_EVENT(info);
    return event && GST_EVENT_TYPE(event) == GST_EVENT_TAG ? GST_PAD_PROBE_DROP : GST_PAD_PROBE_OK;
}

gboolean addTagDrop(GstElement *, GstPad *pad, gpointer count)
{
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, dropTags, nullptr, nullptr);
    ++*static_cast<int *>(count);
    return TRUE;
}

void emptyFile(int fd)
{
    const int ignored = ftruncate(fd, 0);
    (void)ignored;
}

// What the sink wrote (if `keep`), out of the memfd, which is wiped and emptied.
QByteArray drain(int fd, bool keep)
{
    QByteArray out;
    struct stat info;
    if (fstat(fd, &info) != 0 || info.st_size <= 0) {
        return out;
    }
    const size_t size = static_cast<size_t>(info.st_size);
    void *map = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        emptyFile(fd);
        return out;
    }
    if (keep && info.st_size <= MaxM4aBytes) {
        out = QByteArray(static_cast<const char *>(map), static_cast<int>(size));
    }
    explicit_bzero(map, size);
    munmap(map, size);
    emptyFile(fd);
    return out;
}

// Stopping a pipeline whose codec hangs may hang as well (droidaenc waits for the codec's end of
// stream without a limit): that happens on a thread of its own, which the process may leave
// behind. The memfd is closed only once nothing can write to it, so its number can't be reused
// under a sink still running.
struct Leftover
{
    GstElement *pipeline;
    int fd;
};

gpointer tearDown(gpointer data)
{
    Leftover *leftover = static_cast<Leftover *>(data);
    gst_element_set_state(leftover->pipeline, GST_STATE_NULL);
    gst_object_unref(leftover->pipeline);
    if (leftover->fd >= 0) {
        emptyFile(leftover->fd);
        close(leftover->fd);
    }
    delete leftover;
    return nullptr;
}

void tearDownAside(GstElement *pipeline, int fd)
{
    if (fd >= 0) {
        // What a stalled sink wrote goes now, whenever the rest does.
        drain(fd, false);
    }
    Leftover *leftover = new Leftover { pipeline, fd };
    GThread *thread = g_thread_try_new("voice-teardown", &tearDown, leftover, nullptr);
    if (thread) {
        g_thread_unref(thread);
    } else {
        // Left as it is: never closed under a sink that may still write.
        delete leftover;
    }
}

GstElement *byName(GstElement *pipeline, const char *name)
{
    return gst_bin_get_by_name(GST_BIN(pipeline), name);
}

} // namespace

VoiceTranscoder::Options VoiceTranscoder::droid()
{
    Options options;
    // Threema Android's MediaRecorder: AAC (LC: droidmedia asks the codec for it) at 32 kbit/s.
    // droidaenc's target-bitrate is the Android codec's "bitrate", in bit/s.
    options.encoder = QStringLiteral("droidaenc name=enc target-bitrate=32000 ! aacparse");
    options.elements = QStringList { QStringLiteral("appsrc"), QStringLiteral("droidaenc"), QStringLiteral("aacparse"),
                                     QStringLiteral("mp4mux"), QStringLiteral("fdsink") };
    options.label = QStringLiteral("AAC through GStreamer (droidaenc)");
    // One AAC frame a buffer (gst-droid's own assumption, gstdroidaenc.c).
    options.frameSamples = 1024;
    return options;
}

bool VoiceTranscoder::available(const Options &options)
{
    if (!gst_is_initialized()) {
        gst_init(nullptr, nullptr);
    }
    for (const QString &name : options.elements) {
        GstElementFactory *factory = gst_element_factory_find(name.toUtf8().constData());
        if (!factory) {
            return false;
        }
        gst_object_unref(factory);
    }
    return !options.elements.isEmpty();
}

void VoiceTranscoder::giveUp()
{
    givingUp.store(true);
}

bool VoiceTranscoder::isM4a(const QByteArray &data)
{
    const uchar *bytes = reinterpret_cast<const uchar *>(data.constData());
    const quint64 size = static_cast<quint64>(data.size());
    quint64 at = 0;
    bool first = true;
    bool moov = false;
    bool mdat = false;
    while (at < size) {
        if (size - at < 8) {
            return false;
        }
        quint64 length = qFromBigEndian<quint32>(bytes + at);
        const QByteArray kind = data.mid(static_cast<int>(at + 4), 4);
        quint64 header = 8;
        if (length == 1) {
            if (size - at < 16) {
                return false;
            }
            length = qFromBigEndian<quint64>(bytes + at + 8);
            header = 16;
        } else if (length == 0) {
            // To the end of the file: what an unfinished mdat says.
            length = size - at;
        }
        if (length < header || length > size - at) {
            return false;
        }
        if (first && kind != "ftyp") {
            return false;
        }
        first = false;
        moov |= kind == "moov";
        mdat |= kind == "mdat" && length > header;
        at += length;
    }
    return moov && mdat;
}

QString VoiceTranscoder::layout(const QByteArray &data)
{
    // Sizes and the boxes' four-letter names (letters and digits only): nothing of the content.
    QString text = QStringLiteral("%1 bytes:").arg(data.size());
    const uchar *bytes = reinterpret_cast<const uchar *>(data.constData());
    const quint64 size = static_cast<quint64>(data.size());
    quint64 at = 0;
    for (int boxes = 0; at < size; ++boxes) {
        if (boxes == 12 || size - at < 8) {
            text += QStringLiteral(" …");
            break;
        }
        quint64 length = qFromBigEndian<quint32>(bytes + at);
        QString kind;
        for (int i = 4; i < 8; ++i) {
            const char c = data.at(static_cast<int>(at) + i);
            kind += (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ? QChar::fromLatin1(c)
                                                                                             : QLatin1Char('?');
        }
        if (length == 1 && size - at >= 16) {
            length = qFromBigEndian<quint64>(bytes + at + 8);
        }
        text += QStringLiteral(" %1 %2").arg(kind).arg(length);
        if (length < 8 || length > size - at) {
            break;
        }
        at += length;
    }
    return text;
}

QByteArray VoiceTranscoder::toM4a(const QByteArray &pcm, const Options &options, QString *failure, QString *produced)
{
    auto fail = [failure](const QString &why) {
        if (failure) {
            *failure = why;
        }
        return QByteArray();
    };
    const gsize size = static_cast<gsize>(pcm.size()) & ~static_cast<gsize>(1);
    if (size == 0) {
        return fail(QStringLiteral("no audio"));
    }
    if (givingUp.load()) {
        return fail(QStringLiteral("the app ends"));
    }
    if (!gst_is_initialized()) {
        gst_init(nullptr, nullptr);
    }

    // mp4mux's defaults: a normal MP4 (no fragments), the moov written at the end, after it has
    // gone back to fill in the mdat's size. Not faststart: that writes a temporary file.
    const QString description = QStringLiteral("appsrc name=src ! %1 ! mp4mux name=mux ! fdsink name=sink")
                                    .arg(options.encoder);
    GError *error = nullptr;
    GstElement *pipeline =
        gst_parse_launch_full(description.toUtf8().constData(), nullptr, GST_PARSE_FLAG_FATAL_ERRORS, &error);
    if (error) {
        const QString text = QString::fromUtf8(error->message);
        g_error_free(error);
        if (pipeline) {
            gst_object_unref(pipeline);
        }
        return fail(text);
    }
    if (!pipeline) {
        return fail(QStringLiteral("no pipeline"));
    }
    gst_object_ref_sink(pipeline);
    GstElement *src = GST_IS_PIPELINE(pipeline) ? byName(pipeline, "src") : nullptr;
    GstElement *enc = GST_IS_PIPELINE(pipeline) ? byName(pipeline, "enc") : nullptr;
    GstElement *mux = GST_IS_PIPELINE(pipeline) ? byName(pipeline, "mux") : nullptr;
    GstElement *sink = GST_IS_PIPELINE(pipeline) ? byName(pipeline, "sink") : nullptr;
    GstPad *encoded = enc ? gst_element_get_static_pad(enc, "src") : nullptr;
    auto unrefAll = [&]() {
        for (GstElement *element : { src, enc, mux, sink }) {
            if (element) {
                gst_object_unref(element);
            }
        }
        if (encoded) {
            gst_object_unref(encoded);
        }
    };
    if (!src || !GST_IS_APP_SRC(src) || !enc || !mux || !sink || !encoded) {
        unrefAll();
        gst_object_unref(pipeline);
        return fail(QStringLiteral("unexpected pipeline"));
    }

    const int fd = memfd_create("threesea-voice", MFD_CLOEXEC);
    if (fd < 0) {
        unrefAll();
        gst_object_unref(pipeline);
        return fail(QStringLiteral("no memory file"));
    }
    // A memfd is a regular file: fdsink finds it seekable, and mp4mux can go back.
    g_object_set(sink, "fd", fd, "sync", FALSE, nullptr);
    GstCaps *caps = gst_caps_new_simple("audio/x-raw", "format", G_TYPE_STRING, "S16LE", "rate", G_TYPE_INT, SampleRate,
                                        "channels", G_TYPE_INT, 1, "layout", G_TYPE_STRING, "interleaved", nullptr);
    gst_app_src_set_caps(GST_APP_SRC(src), caps);
    gst_caps_unref(caps);
    // The whole recording is queued at once (one copy of it; 0: no limit).
    g_object_set(src, "format", GST_FORMAT_TIME, "max-bytes", G_GUINT64_CONSTANT(0), nullptr);
    int tagDrops = 0;
    gst_element_foreach_sink_pad(mux, &addTagDrop, &tagDrops);
    if (tagDrops == 0) {
        qWarning() << "voice transcoding: the muxer has no input yet, its tags are not held back";
    }
    Progress *progress = new Progress;
    progress->last.store(g_get_monotonic_time());
    gst_pad_add_probe(encoded, static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_BUFFER_LIST),
                      &onEncoded, progress, &freeProgress);

    QString why;
    // The end of the audio has been announced to the pipeline.
    bool ended = false;
    if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        why = QStringLiteral("the pipeline does not start");
    } else {
        // Our copy, wiped when GStreamer lets go of its last part (which it reads, never writes),
        // with the silence behind it for an encoder that needs it.
        const gsize padded = size + static_cast<gsize>(PadFrames) * static_cast<gsize>(options.frameSamples) * 2;
        guint8 *copy = static_cast<guint8 *>(g_malloc0(padded));
        std::memcpy(copy, pcm.constData(), size);
        GstBuffer *whole = gst_buffer_new_wrapped_full(GST_MEMORY_FLAG_READONLY, copy, padded, 0, padded,
                                                       new Wiped { copy, padded }, &wipeAndFree);
        GstFlowReturn flow = GST_FLOW_OK;
        for (gsize offset = 0; offset < padded && flow == GST_FLOW_OK; offset += ChunkBytes) {
            const gsize length = qMin(ChunkBytes, padded - offset);
            GstBuffer *chunk = gst_buffer_copy_region(whole, GST_BUFFER_COPY_MEMORY, offset, length);
            const guint64 first = offset / 2;
            const guint64 end = (offset + length) / 2;
            GST_BUFFER_PTS(chunk) = gst_util_uint64_scale(first, GST_SECOND, SampleRate);
            GST_BUFFER_DURATION(chunk) = gst_util_uint64_scale(end, GST_SECOND, SampleRate) - GST_BUFFER_PTS(chunk);
            GST_BUFFER_OFFSET(chunk) = first;
            GST_BUFFER_OFFSET_END(chunk) = end;
            flow = gst_app_src_push_buffer(GST_APP_SRC(src), chunk); // takes the chunk
        }
        gst_buffer_unref(whole);
        if (flow != GST_FLOW_OK) {
            why = QStringLiteral("the pipeline took no audio");
        } else if (options.frameSamples <= 0) {
            gst_app_src_end_of_stream(GST_APP_SRC(src));
            ended = true;
        }
    }

    bool finished = false;
    if (why.isEmpty()) {
        const gint64 start = g_get_monotonic_time();
        const gint64 audioMs = static_cast<gint64>(size / 2) * 1000 / SampleRate;
        const gint64 deadline = start + (options.extraMs + audioMs / 2) * 1000;
        GstBus *bus = gst_element_get_bus(pipeline);
        while (!finished && why.isEmpty()) {
            GstMessage *message = gst_bus_timed_pop_filtered(
                bus, PollInterval, static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
            if (message) {
                if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_EOS) {
                    finished = true;
                } else {
                    GError *busError = nullptr;
                    gst_message_parse_error(message, &busError, nullptr);
                    why = busError ? QString::fromUtf8(busError->message) : QStringLiteral("error");
                    if (busError) {
                        g_error_free(busError);
                    }
                }
                gst_message_unref(message);
                continue;
            }
            const gint64 now = g_get_monotonic_time();
            if (!ended) {
                // The recording's own buffers and the encoder's lag are out, or the recording's
                // are and nothing more comes: what is still inside is silence, and may go.
                const quint64 frame = static_cast<quint64>(options.frameSamples);
                const quint64 own = (static_cast<quint64>(size / 2) + frame - 1) / frame;
                const quint64 out = progress->buffers.load();
                if (out >= own + LagFrames || (out >= own && now - progress->last.load() > QuietUs)) {
                    gst_app_src_end_of_stream(GST_APP_SRC(src));
                    ended = true;
                }
            }
            if (givingUp.load()) {
                why = QStringLiteral("the app ends");
            } else if (now - progress->last.load() > static_cast<gint64>(options.stallMs) * 1000) {
                why = QStringLiteral("the encoder stalled");
            } else if (now > deadline) {
                why = QStringLiteral("timed out");
            }
        }
        gst_object_unref(bus);
    }
    if (produced) {
        *produced = QStringLiteral("%1 buffers, %2 bytes").arg(progress->buffers.load()).arg(progress->bytes.load());
    }
    // The progress belongs to the pipeline from here on.
    progress = nullptr;
    unrefAll();
    // At the end of the stream the sink has written everything; it writes nothing more.
    QByteArray m4a = finished ? drain(fd, true) : QByteArray();
    tearDownAside(pipeline, fd);
    if (!finished) {
        return fail(why);
    }
    if (m4a.isEmpty()) {
        return fail(QStringLiteral("nothing came out"));
    }
    return m4a;
}

VoiceEncoder::VoiceEncoder(QByteArray pcm, const QVariantMap &request, const VoiceTranscoder::Options &options)
    : m_pcm(std::move(pcm))
    , m_request(request)
    , m_options(options)
{
}

VoiceEncoder::~VoiceEncoder()
{
    // Shared with what `prepared` handed on, this only wipes a copy of its own (ThreeseBackend
    // wipes that one when it has given it to the core).
    m_pcm.fill('\0');
}

void VoiceEncoder::run()
{
    QVariantMap request = m_request;
    const bool can = VoiceTranscoder::available(m_options);
    static std::atomic<bool> told { false };
    if (!told.exchange(true)) {
        // log-ok: our own label for the path, no content
        qInfo() << "voice recorder:" << (can ? m_options.label : QStringLiteral("Opus fallback (no AAC encoder)"));
    }
    if (can) {
        QString why;
        QString encoded;
        QByteArray m4a = VoiceTranscoder::toM4a(m_pcm, m_options, &why, &encoded);
        if (!m4a.isEmpty() && VoiceTranscoder::isM4a(m4a)) {
            request.remove(QStringLiteral("encode"));
            request.insert(QStringLiteral("mediaType"), QStringLiteral("audio/aac"));
            // Exact, from what was recorded (the recorder's clock only nearly is).
            request.insert(QStringLiteral("duration"),
                           static_cast<double>(m_pcm.size() / 2) / VoiceTranscoder::SampleRate);
            // log-ok: counts only
            qInfo() << "voice message: AAC," << encoded << "in a file of" << m4a.size() << "bytes";
            emit prepared(request, m4a, QByteArray(), QString());
            m_pcm.fill('\0');
            m_pcm.clear();
            return;
        }
        if (!m4a.isEmpty()) {
            why = QStringLiteral("not a complete MP4 (%1)").arg(VoiceTranscoder::layout(m4a));
            m4a.fill('\0');
        }
        // log-ok: fixed texts and GStreamer's own error text (elements and codecs, no content)
        qWarning() << "voice message: AAC encoding failed, sending Opus:" << why;
        // log-ok: counts only
        qWarning() << "voice message: of" << m_pcm.size() << "bytes of audio the encoder gave" << encoded;
    }
    // As it came: the PCM, for the core's Opus.
    emit prepared(request, m_pcm, QByteArray(), QString());
    m_pcm = QByteArray();
}
