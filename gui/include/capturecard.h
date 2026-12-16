// pcsplay: capture card viewer.
// Reads a DirectShow capture device (HDMI capture card, webcam, ...) with libavdevice,
// shows the video in a Qt Quick item and passes its audio straight to the speakers.
// The console is played directly on its own controller; nothing is sent back.
#pragma once

#include <QObject>
#include <QImage>
#include <QMutex>
#include <QQuickItem>
#include <QPointer>
#include <QVariantList>

#include <atomic>
#include <thread>

class CaptureCard : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList videoDevices READ videoDevices NOTIFY devicesChanged)
    Q_PROPERTY(QVariantList audioDevices READ audioDevices NOTIFY devicesChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(int fps READ fps NOTIFY statsChanged)
    Q_PROPERTY(QString format READ format NOTIFY statsChanged)
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)

public:
    explicit CaptureCard(QObject *parent = nullptr);
    ~CaptureCard() override;

    QVariantList videoDevices() const { return video_devices; }
    QVariantList audioDevices() const { return audio_devices; }
    bool running() const { return is_running; }
    QString status() const { return status_text; }
    QString error() const { return error_text; }
    int fps() const { return fps_value; }
    QString format() const { return format_text; }
    int volume() const { return volume_pct.load(); }
    void setVolume(int v);

    // device: DirectShow device name (from videoDevices[i].name); audio may be empty.
    // mode: "auto" or "WIDTHxHEIGHT@FPS", e.g. "1920x1080@60".
    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void start(const QString &video, const QString &audio, const QString &mode);
    Q_INVOKABLE void stop();

    // Latest converted frame (RGBA). serial changes when a new frame is available.
    QImage latestFrame(quint64 *serial);

signals:
    void devicesChanged();
    void runningChanged();
    void statusChanged();
    void statsChanged();
    void volumeChanged();
    void frameReady();

private:
    void run(QString video, QString audio, QString mode);
    void setStatus(const QString &status, const QString &error = QString());
    static int interruptCb(void *opaque);

    QVariantList video_devices;
    QVariantList audio_devices;
    bool is_running = false;
    QString status_text;
    QString error_text;
    int fps_value = 0;
    QString format_text;
    std::atomic<int> volume_pct { 100 };

    std::thread worker;
    std::atomic<bool> stop_requested { false };

    QMutex frame_mutex;
    QImage frame;
    quint64 frame_serial = 0;
};

// QML: CaptureVideo { source: Chiaki.capture; anchors.fill: parent }
class CaptureVideoItem : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(CaptureCard *source READ source WRITE setSource NOTIFY sourceChanged)

public:
    explicit CaptureVideoItem(QQuickItem *parent = nullptr);
    CaptureCard *source() const { return capture; }
    void setSource(CaptureCard *source);

signals:
    void sourceChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;

private:
    QPointer<CaptureCard> capture;
    QMetaObject::Connection frame_conn;
    quint64 shown_serial = 0;
    QSize frame_size;
};
