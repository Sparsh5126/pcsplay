// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_NETWORKTOOLS_H
#define CHIAKI_NETWORKTOOLS_H

#include <QObject>
#include <QElapsedTimer>
#include <QList>
#include <QPointer>
#include <QString>
#include <QTimer>

class QNetworkAccessManager;
class QNetworkReply;
class QTcpSocket;

/**
 * Connection diagnostics shown in Settings > Network & Replay.
 *
 *  - Internet speed test (latency, jitter, download, upload) against Cloudflare's
 *    public speed-test endpoints (speed.cloudflare.com). Nothing about the user is
 *    sent; it's plain HTTP downloads/uploads of throwaway bytes.
 *  - Console round-trip time: times TCP handshakes to the console's Remote Play
 *    port (9295). A refused connection still answers, so this works even when the
 *    console isn't accepting a session.
 *  - Local link info (Wi-Fi signal / link rate / band) from `netsh` on Windows.
 *
 * Note: an internet speed test only matters for Remote Play *outside* your home.
 * For home streaming, the Wi-Fi/Ethernet link and console RTT are what count.
 */
class NetworkTools : public QObject
{
	Q_OBJECT
	Q_PROPERTY(bool running READ running NOTIFY changed)
	Q_PROPERTY(QString phase READ phase NOTIFY changed)
	Q_PROPERTY(double progress READ progress NOTIFY changed)
	Q_PROPERTY(bool hasResult READ hasResult NOTIFY changed)
	Q_PROPERTY(double latencyMs READ latencyMs NOTIFY changed)
	Q_PROPERTY(double jitterMs READ jitterMs NOTIFY changed)
	Q_PROPERTY(double downloadMbps READ downloadMbps NOTIFY changed)
	Q_PROPERTY(double uploadMbps READ uploadMbps NOTIFY changed)
	Q_PROPERTY(QString error READ error NOTIFY changed)

	Q_PROPERTY(QString linkType READ linkType NOTIFY linkChanged)
	Q_PROPERTY(int wifiSignal READ wifiSignal NOTIFY linkChanged)
	Q_PROPERTY(double wifiLinkMbps READ wifiLinkMbps NOTIFY linkChanged)
	Q_PROPERTY(QString wifiDetails READ wifiDetails NOTIFY linkChanged)

	Q_PROPERTY(bool consolePinging READ consolePinging NOTIFY consoleChanged)
	Q_PROPERTY(double consoleLatencyMs READ consoleLatencyMs NOTIFY consoleChanged)
	Q_PROPERTY(double consoleJitterMs READ consoleJitterMs NOTIFY consoleChanged)
	Q_PROPERTY(QString consoleStatus READ consoleStatus NOTIFY consoleChanged)

public:
	explicit NetworkTools(QObject *parent = nullptr);
	~NetworkTools() override;

	bool running() const { return phase_ == QLatin1String("latency") || phase_ == QLatin1String("download") || phase_ == QLatin1String("upload"); }
	QString phase() const { return phase_; }
	double progress() const { return progress_; }
	bool hasResult() const { return has_result; }
	double latencyMs() const { return latency_ms; }
	double jitterMs() const { return jitter_ms; }
	double downloadMbps() const { return download_mbps; }
	double uploadMbps() const { return upload_mbps; }
	QString error() const { return error_; }

	QString linkType() const { return link_type; }
	int wifiSignal() const { return wifi_signal; }
	double wifiLinkMbps() const { return wifi_link_mbps; }
	QString wifiDetails() const { return wifi_details; }

	bool consolePinging() const { return console_socket != nullptr; }
	double consoleLatencyMs() const { return console_latency_ms; }
	double consoleJitterMs() const { return console_jitter_ms; }
	QString consoleStatus() const { return console_status; }

	Q_INVOKABLE void runSpeedTest();
	Q_INVOKABLE void cancel();
	Q_INVOKABLE void refreshLinkInfo();
	Q_INVOKABLE void pingConsole(const QString &host);

signals:
	void changed();
	void linkChanged();
	void consoleChanged();

private:
	void setPhase(const QString &p);
	void nextLatencyProbe();
	void startDownload();
	void startUpload();
	void finishThroughput(bool upload);
	void fail(const QString &message);
	void abortReplies();
	void nextConsoleProbe();

	QNetworkAccessManager *nam;
	QString phase_ = QStringLiteral("idle");
	double progress_ = 0;
	bool has_result = false;
	double latency_ms = 0, jitter_ms = 0, download_mbps = 0, upload_mbps = 0;
	QString error_;

	QList<double> latency_samples;
	QList<QPointer<QNetworkReply>> replies;
	QElapsedTimer phase_timer;
	QElapsedTimer probe_timer;
	qint64 transfer_bytes = 0;
	qint64 transfer_start_ms = -1;
	QList<qint64> per_reply_bytes;
	QTimer phase_deadline;
	QTimer progress_ticker;

	QString link_type = QStringLiteral("Unknown");
	int wifi_signal = -1;
	double wifi_link_mbps = 0;
	QString wifi_details;

	QString console_host;
	QTcpSocket *console_socket = nullptr;
	QElapsedTimer console_timer;
	QList<double> console_samples;
	int console_attempts = 0;
	double console_latency_ms = -1, console_jitter_ms = 0;
	QString console_status;
};

#endif // CHIAKI_NETWORKTOOLS_H
