// pcsplay: capture card viewer (see capturecard.h)
#include "capturecard.h"

#include <QLoggingCategory>
#include <QQuickWindow>
#include <QSGSimpleTextureNode>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QThread>

#include <SDL.h>

extern "C" {
#include <libavdevice/avdevice.h>
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/channel_layout.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
}

Q_LOGGING_CATEGORY(pcsCapture, "pcsplay.capture")

static QString averr(int err)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(err, buf, sizeof(buf));
    return QString::fromUtf8(buf);
}

CaptureCard::CaptureCard(QObject *parent)
    : QObject(parent)
{
    static bool registered = false;
    if (!registered) {
        avdevice_register_all();
        registered = true;
    }
}

CaptureCard::~CaptureCard()
{
    stop_requested = true;
    if (worker.joinable())
        worker.join();
}

void CaptureCard::setVolume(int v)
{
    v = qBound(0, v, 100);
    if (v == volume_pct.load())
        return;
    volume_pct = v;
    emit volumeChanged();
}

void CaptureCard::setStatus(const QString &status, const QString &error)
{
    QMetaObject::invokeMethod(this, [this, status, error]() {
        status_text = status;
        error_text = error;
        emit statusChanged();
    }, Qt::QueuedConnection);
}

void CaptureCard::refreshDevices()
{
    QVariantList video, audio;
    const AVInputFormat *ifmt = av_find_input_format("dshow");
    AVDeviceInfoList *list = nullptr;
    if (ifmt && avdevice_list_input_sources(ifmt, nullptr, nullptr, &list) >= 0 && list) {
        for (int i = 0; i < list->nb_devices; i++) {
            const AVDeviceInfo *d = list->devices[i];
            QVariantMap m;
            m["name"] = QString::fromUtf8(d->device_name);
            m["label"] = QString::fromUtf8(d->device_description ? d->device_description : d->device_name);
            bool is_video = false, is_audio = false;
            for (int t = 0; t < d->nb_media_types; t++) {
                is_video |= d->media_types[t] == AVMEDIA_TYPE_VIDEO;
                is_audio |= d->media_types[t] == AVMEDIA_TYPE_AUDIO;
            }
            if (is_video)
                video.append(m);
            if (is_audio)
                audio.append(m);
        }
    } else {
        qCWarning(pcsCapture) << "Could not list DirectShow devices";
    }
    avdevice_free_list_devices(&list);
    video_devices = video;
    audio_devices = audio;
    emit devicesChanged();
}

void CaptureCard::start(const QString &video, const QString &audio, const QString &mode)
{
    stop();
    if (video.isEmpty()) {
        setStatus(tr("Pick a capture device"), tr("No video device selected"));
        return;
    }
    stop_requested = false;
    is_running = true;
    emit runningChanged();
    worker = std::thread(&CaptureCard::run, this, video, audio, mode);
}

void CaptureCard::stop()
{
    stop_requested = true;
    if (worker.joinable())
        worker.join();
    if (is_running) {
        is_running = false;
        emit runningChanged();
    }
    fps_value = 0;
    emit statsChanged();
}

int CaptureCard::interruptCb(void *opaque)
{
    return static_cast<CaptureCard *>(opaque)->stop_requested.load() ? 1 : 0;
}

QImage CaptureCard::latestFrame(quint64 *serial)
{
    QMutexLocker locker(&frame_mutex);
    if (serial)
        *serial = frame_serial;
    return frame;
}

void CaptureCard::run(QString video, QString audio, QString mode)
{
    setStatus(tr("Opening %1 …").arg(video.left(60)));

    const AVInputFormat *ifmt = av_find_input_format("dshow");
    AVFormatContext *fmt = nullptr;
    AVCodecContext *vdec = nullptr, *adec = nullptr;
    SwsContext *sws = nullptr;
    SwrContext *swr = nullptr;
    AVPacket *pkt = av_packet_alloc();
    AVFrame *frm = av_frame_alloc();
    SDL_AudioDeviceID audio_dev = 0;
    int vstream = -1, astream = -1;
    int frames_this_second = 0;
    QElapsedTimer fps_timer;

    auto open = [&](bool use_mode) -> int {
        AVDictionary *opts = nullptr;
        av_dict_set(&opts, "rtbufsize", "256M", 0);
        av_dict_set(&opts, "audio_buffer_size", "40", 0);   // ms; DirectShow defaults to 500 ms
        const QRegularExpressionMatch m = QRegularExpression(QStringLiteral("^(\\d+)x(\\d+)@(\\d+)$")).match(mode);
        if (use_mode && m.hasMatch()) {
            av_dict_set(&opts, "video_size", qPrintable(m.captured(1) + "x" + m.captured(2)), 0);
            av_dict_set(&opts, "framerate", qPrintable(m.captured(3)), 0);
        }
        QString url = QStringLiteral("video=") + video;
        if (!audio.isEmpty())
            url += QStringLiteral(":audio=") + audio;
        fmt = avformat_alloc_context();
        fmt->interrupt_callback.callback = &CaptureCard::interruptCb;
        fmt->interrupt_callback.opaque = this;
        fmt->flags |= AVFMT_FLAG_NOBUFFER;
        const int r = avformat_open_input(&fmt, url.toUtf8().constData(), ifmt, &opts);
        av_dict_free(&opts);
        return r;
    };

    int ret = open(true);
    if (ret < 0 && mode != QStringLiteral("auto")) {
        qCWarning(pcsCapture) << "Opening with" << mode << "failed:" << averr(ret) << "- retrying with the device default";
        ret = open(false);
    }
    if (ret < 0) {
        setStatus(tr("Could not open the capture device"), averr(ret));
        goto done;
    }

    for (unsigned i = 0; i < fmt->nb_streams; i++) {
        const AVCodecParameters *par = fmt->streams[i]->codecpar;
        if (par->codec_type == AVMEDIA_TYPE_VIDEO && vstream < 0)
            vstream = int(i);
        else if (par->codec_type == AVMEDIA_TYPE_AUDIO && astream < 0)
            astream = int(i);
    }
    if (vstream < 0) {
        setStatus(tr("The device has no video stream"), tr("No video stream"));
        goto done;
    }

    {
        const AVCodecParameters *par = fmt->streams[vstream]->codecpar;
        const AVCodec *codec = avcodec_find_decoder(par->codec_id);
        vdec = codec ? avcodec_alloc_context3(codec) : nullptr;
        if (!vdec || avcodec_parameters_to_context(vdec, par) < 0) {
            setStatus(tr("Unsupported video format"), QString::fromUtf8(avcodec_get_name(par->codec_id)));
            goto done;
        }
        vdec->flags |= AV_CODEC_FLAG_LOW_DELAY;
        vdec->thread_count = 2;
        vdec->thread_type = FF_THREAD_SLICE;
        if ((ret = avcodec_open2(vdec, codec, nullptr)) < 0) {
            setStatus(tr("Could not start the video decoder"), averr(ret));
            goto done;
        }
    }

    if (astream >= 0) {
        const AVCodecParameters *par = fmt->streams[astream]->codecpar;
        const AVCodec *codec = avcodec_find_decoder(par->codec_id);
        adec = codec ? avcodec_alloc_context3(codec) : nullptr;
        if (adec && avcodec_parameters_to_context(adec, par) >= 0 && avcodec_open2(adec, codec, nullptr) >= 0) {
            SDL_AudioSpec want = {}, have = {};
            want.freq = adec->sample_rate;
            want.format = AUDIO_S16SYS;
            want.channels = 2;
            want.samples = 512;
            audio_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
            if (audio_dev) {
                AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
                swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_S16, adec->sample_rate,
                                    &adec->ch_layout, adec->sample_fmt, adec->sample_rate, 0, nullptr);
                if (!swr || swr_init(swr) < 0) {
                    swr_free(&swr);
                    SDL_CloseAudioDevice(audio_dev);
                    audio_dev = 0;
                } else {
                    SDL_PauseAudioDevice(audio_dev, 0);
                }
            }
            if (!audio_dev)
                qCWarning(pcsCapture) << "No audio output for capture:" << SDL_GetError();
        } else {
            avcodec_free_context(&adec);
        }
    }

    {
        const AVCodecParameters *par = fmt->streams[vstream]->codecpar;
        const AVRational fr = fmt->streams[vstream]->avg_frame_rate.num ? fmt->streams[vstream]->avg_frame_rate : fmt->streams[vstream]->r_frame_rate;
        const QString fmt_text = QStringLiteral("%1x%2 · %3 · %4 fps")
            .arg(par->width).arg(par->height)
            .arg(QString::fromUtf8(par->codec_id == AV_CODEC_ID_RAWVIDEO
                 ? av_get_pix_fmt_name(AVPixelFormat(par->format)) : avcodec_get_name(par->codec_id)))
            .arg(fr.den ? QString::number(av_q2d(fr), 'f', 0) : QStringLiteral("?"));
        qCInfo(pcsCapture) << "Capture started:" << video << fmt_text << (audio_dev ? "with audio" : "no audio");
        QMetaObject::invokeMethod(this, [this, fmt_text]() { format_text = fmt_text; emit statsChanged(); }, Qt::QueuedConnection);
        setStatus(tr("Live"));
    }

    fps_timer.start();
    while (!stop_requested) {
        ret = av_read_frame(fmt, pkt);
        if (ret == AVERROR(EAGAIN)) {
            QThread::msleep(1);
            continue;
        }
        if (ret < 0) {
            if (!stop_requested)
                setStatus(tr("The capture device stopped sending video"), averr(ret));
            break;
        }
        if (pkt->stream_index == vstream && avcodec_send_packet(vdec, pkt) >= 0) {
            while (avcodec_receive_frame(vdec, frm) >= 0) {
                sws = sws_getCachedContext(sws, frm->width, frm->height, AVPixelFormat(frm->format),
                                           frm->width, frm->height, AV_PIX_FMT_RGBA, SWS_POINT, nullptr, nullptr, nullptr);
                if (sws) {
                    QImage img(frm->width, frm->height, QImage::Format_RGBA8888);
                    uint8_t *dst[4] = { img.bits(), nullptr, nullptr, nullptr };
                    int dst_stride[4] = { int(img.bytesPerLine()), 0, 0, 0 };
                    sws_scale(sws, frm->data, frm->linesize, 0, frm->height, dst, dst_stride);
                    {
                        QMutexLocker locker(&frame_mutex);
                        frame = std::move(img);
                        frame_serial++;
                    }
                    emit frameReady();
                    frames_this_second++;
                }
                av_frame_unref(frm);
            }
        } else if (pkt->stream_index == astream && adec && audio_dev && avcodec_send_packet(adec, pkt) >= 0) {
            while (avcodec_receive_frame(adec, frm) >= 0) {
                const int out_samples = swr_get_out_samples(swr, frm->nb_samples);
                QByteArray buf(out_samples * 4, Qt::Uninitialized);
                uint8_t *out[1] = { reinterpret_cast<uint8_t *>(buf.data()) };
                const int got = swr_convert(swr, out, out_samples, const_cast<const uint8_t **>(frm->extended_data), frm->nb_samples);
                if (got > 0) {
                    const int vol = volume_pct.load();
                    if (vol < 100) {
                        int16_t *s = reinterpret_cast<int16_t *>(buf.data());
                        for (int i = 0; i < got * 2; i++)
                            s[i] = int16_t(s[i] * vol / 100);
                    }
                    // Keep the audio queue short so sound stays in sync with the picture.
                    if (SDL_GetQueuedAudioSize(audio_dev) > Uint32(adec->sample_rate * 4 / 10))
                        SDL_ClearQueuedAudio(audio_dev);
                    SDL_QueueAudio(audio_dev, buf.constData(), Uint32(got * 4));
                }
                av_frame_unref(frm);
            }
        }
        av_packet_unref(pkt);

        if (fps_timer.elapsed() >= 1000) {
            const int f = frames_this_second;
            frames_this_second = 0;
            fps_timer.restart();
            QMetaObject::invokeMethod(this, [this, f]() { fps_value = f; emit statsChanged(); }, Qt::QueuedConnection);
        }
    }
    if (stop_requested)
        setStatus(tr("Stopped"));

done:
    if (audio_dev)
        SDL_CloseAudioDevice(audio_dev);
    swr_free(&swr);
    sws_freeContext(sws);
    avcodec_free_context(&vdec);
    avcodec_free_context(&adec);
    avformat_close_input(&fmt);
    av_packet_free(&pkt);
    av_frame_free(&frm);
    QMetaObject::invokeMethod(this, [this]() {
        if (is_running) {
            is_running = false;
            emit runningChanged();
        }
        fps_value = 0;
        emit statsChanged();
    }, Qt::QueuedConnection);
}

// ------------------------------------------------------------------ CaptureVideoItem

CaptureVideoItem::CaptureVideoItem(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
}

void CaptureVideoItem::setSource(CaptureCard *source)
{
    if (capture == source)
        return;
    disconnect(frame_conn);
    capture = source;
    if (capture)
        frame_conn = connect(capture, &CaptureCard::frameReady, this, &QQuickItem::update, Qt::QueuedConnection);
    emit sourceChanged();
    update();
}

QSGNode *CaptureVideoItem::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGSimpleTextureNode *>(old);
    quint64 serial = 0;
    const QImage img = capture ? capture->latestFrame(&serial) : QImage();
    if (img.isNull() || !window()) {
        delete node;
        return nullptr;
    }
    if (!node) {
        node = new QSGSimpleTextureNode;
        node->setFiltering(QSGTexture::Linear);
        shown_serial = 0;
    }
    if (serial != shown_serial || !node->texture()) {
        QSGTexture *tex = window()->createTextureFromImage(img);
        QSGTexture *prev = node->texture();
        node->setOwnsTexture(false);
        node->setTexture(tex);
        node->setOwnsTexture(true);
        delete prev;
        shown_serial = serial;
        frame_size = img.size();
    }
    // Fit, keeping the aspect ratio (letterbox).
    const QSizeF box = size();
    QSizeF s = QSizeF(frame_size).scaled(box, Qt::KeepAspectRatio);
    node->setRect(QRectF((box.width() - s.width()) / 2, (box.height() - s.height()) / 2, s.width(), s.height()));
    return node;
}
