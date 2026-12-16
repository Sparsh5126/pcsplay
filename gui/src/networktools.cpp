// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "networktools.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <memory>

namespace {

const QString kSpeedHost = QStringLiteral("https://speed.cloudflare.com");
constexpr int kLatencyProbes = 9;           // first one warms up TLS and is discarded
constexpr int kParallelStreams = 4;         // parallel transfers so one TCP stream doesn't cap the result
constexpr int kTransferPhaseMs = 8000;      // each throughput phase runs at most this long
constexpr qint64 kDownloadChunk = 50ll * 1000 * 1000;
constexpr qint64 kUploadChunk = 15ll * 1000 * 1000;
constexpr quint16 kRemotePlayPort = 9295;
constexpr int kConsoleProbes = 6;
constexpr int kConsoleProbeTimeoutMs = 1500;

QNetworkRequest makeRequest(const QString &path)
{
	QNetworkRequest req(QUrl(kSpeedHost + path));
	// Generic client name only; no user or device details.
	req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("pcsplay-speedtest"));
	req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
	req.setTransferTimeout(15000);
	return req;
}

double median(QList<double> v)
{
	if (v.isEmpty())
		return 0;
	std::sort(v.begin(), v.end());
	const int n = v.size();
	return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0;
}

double meanAbsDiff(const QList<double> &v)
{
	if (v.size() < 2)
		return 0;
	double sum = 0;
	for (int i = 1; i < v.size(); i++)
		sum += std::abs(v[i] - v[i - 1]);
	return sum / (v.size() - 1);
}

} // namespace

NetworkTools::NetworkTools(QObject *parent)
	: QObject(parent), nam(new QNetworkAccessManager(this))
{
	phase_deadline.setSingleShot(true);
	connect(&phase_deadline, &QTimer::timeout, this, [this]() {
		if (phase_ == QLatin1String("download"))
			finishThroughput(false);
		else if (phase_ == QLatin1String("upload"))
			finishThroughput(true);
	});
	progress_ticker.setInterval(200);
	connect(&progress_ticker, &QTimer::timeout, this, [this]() {
		if (phase_ != QLatin1String("download") && phase_ != QLatin1String("upload"))
			return;
		const double base = phase_ == QLatin1String("download") ? 0.25 : 0.625;
		progress_ = base + 0.375 * std::min(1.0, phase_timer.elapsed() / double(kTransferPhaseMs));
		// Live estimate while transferring
		if (transfer_start_ms >= 0) {
			const qint64 ms = phase_timer.elapsed() - transfer_start_ms;
			if (ms > 300) {
				const double mbps = transfer_bytes * 8.0 / (ms / 1000.0) / 1e6;
				if (phase_ == QLatin1String("download"))
					download_mbps = mbps;
				else
					upload_mbps = mbps;
			}
		}
		emit changed();
	});
	refreshLinkInfo();
}

NetworkTools::~NetworkTools()
{
	abortReplies();
}

void NetworkTools::setPhase(const QString &p)
{
	phase_ = p;
	emit changed();
}

void NetworkTools::abortReplies()
{
	const auto list = replies;
	replies.clear();
	for (const auto &r : list) {
		if (r) {
			r->disconnect(this);
			r->abort();
			r->deleteLater();
		}
	}
}

void NetworkTools::fail(const QString &message)
{
	abortReplies();
	phase_deadline.stop();
	progress_ticker.stop();
	error_ = message;
	setPhase(QStringLiteral("error"));
}

void NetworkTools::cancel()
{
	if (!running())
		return;
	abortReplies();
	phase_deadline.stop();
	progress_ticker.stop();
	error_ = tr("Cancelled");
	setPhase(QStringLiteral("idle"));
}

void NetworkTools::runSpeedTest()
{
	if (running())
		return;
	abortReplies();
	error_.clear();
	has_result = false;
	latency_ms = jitter_ms = download_mbps = upload_mbps = 0;
	latency_samples.clear();
	progress_ = 0;
	setPhase(QStringLiteral("latency"));
	nextLatencyProbe();
}

void NetworkTools::nextLatencyProbe()
{
	if (latency_samples.size() >= kLatencyProbes) {
		QList<double> samples = latency_samples.mid(1); // drop the warm-up probe
		latency_ms = median(samples);
		jitter_ms = meanAbsDiff(samples);
		startDownload();
		return;
	}
	probe_timer.start();
	QNetworkReply *reply = nam->get(makeRequest(QStringLiteral("/__down?bytes=0")));
	replies.append(reply);
	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		replies.removeAll(reply);
		reply->deleteLater();
		if (phase_ != QLatin1String("latency"))
			return;
		if (reply->error() != QNetworkReply::NoError) {
			fail(tr("Couldn't reach the speed test server: %1").arg(reply->errorString()));
			return;
		}
		latency_samples.append(probe_timer.nsecsElapsed() / 1e6);
		progress_ = 0.25 * latency_samples.size() / kLatencyProbes;
		emit changed();
		nextLatencyProbe();
	});
}

void NetworkTools::startDownload()
{
	setPhase(QStringLiteral("download"));
	transfer_bytes = 0;
	transfer_start_ms = -1;
	per_reply_bytes = QList<qint64>(kParallelStreams, 0);
	phase_timer.start();
	for (int i = 0; i < kParallelStreams; i++) {
		QNetworkReply *reply = nam->get(makeRequest(QStringLiteral("/__down?bytes=%1").arg(kDownloadChunk)));
		replies.append(reply);
		connect(reply, &QNetworkReply::downloadProgress, this, [this, i](qint64 received, qint64) {
			if (transfer_start_ms < 0)
				transfer_start_ms = phase_timer.elapsed();
			transfer_bytes += received - per_reply_bytes[i];
			per_reply_bytes[i] = received;
		});
		connect(reply, &QNetworkReply::readyRead, reply, [reply]() { reply->readAll(); }); // discard payload
		connect(reply, &QNetworkReply::finished, this, [this, reply]() {
			replies.removeAll(reply);
			reply->deleteLater();
			if (phase_ != QLatin1String("download"))
				return;
			if (reply->error() != QNetworkReply::NoError && reply->error() != QNetworkReply::OperationCanceledError) {
				fail(tr("Download test failed: %1").arg(reply->errorString()));
				return;
			}
			if (replies.isEmpty())
				finishThroughput(false);
		});
	}
	phase_deadline.start(kTransferPhaseMs);
	progress_ticker.start();
}

void NetworkTools::startUpload()
{
	setPhase(QStringLiteral("upload"));
	transfer_bytes = 0;
	transfer_start_ms = -1;
	per_reply_bytes = QList<qint64>(kParallelStreams, 0);
	phase_timer.start();
	const QByteArray payload(static_cast<qsizetype>(kUploadChunk), '0');
	for (int i = 0; i < kParallelStreams; i++) {
		QNetworkRequest req = makeRequest(QStringLiteral("/__up"));
		req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/octet-stream"));
		QNetworkReply *reply = nam->post(req, payload);
		replies.append(reply);
		connect(reply, &QNetworkReply::uploadProgress, this, [this, i](qint64 sent, qint64) {
			if (transfer_start_ms < 0 && sent > 0)
				transfer_start_ms = phase_timer.elapsed();
			transfer_bytes += sent - per_reply_bytes[i];
			per_reply_bytes[i] = sent;
		});
		connect(reply, &QNetworkReply::finished, this, [this, reply]() {
			replies.removeAll(reply);
			reply->deleteLater();
			if (phase_ != QLatin1String("upload"))
				return;
			if (reply->error() != QNetworkReply::NoError && reply->error() != QNetworkReply::OperationCanceledError) {
				fail(tr("Upload test failed: %1").arg(reply->errorString()));
				return;
			}
			if (replies.isEmpty())
				finishThroughput(true);
		});
	}
	phase_deadline.start(kTransferPhaseMs);
	progress_ticker.start();
}

void NetworkTools::finishThroughput(bool upload)
{
	phase_deadline.stop();
	progress_ticker.stop();
	const qint64 ms = transfer_start_ms >= 0 ? phase_timer.elapsed() - transfer_start_ms : 0;
	const double mbps = ms > 0 ? transfer_bytes * 8.0 / (ms / 1000.0) / 1e6 : 0;
	abortReplies();
	if (!upload) {
		download_mbps = mbps;
		startUpload();
	} else {
		upload_mbps = mbps;
		progress_ = 1.0;
		has_result = true;
		setPhase(QStringLiteral("done"));
	}
}

void NetworkTools::refreshLinkInfo()
{
#ifdef Q_OS_WIN
	auto *proc = new QProcess(this);
	connect(proc, &QProcess::finished, this, [this, proc](int, QProcess::ExitStatus) {
		const QString out = QString::fromLocal8Bit(proc->readAllStandardOutput());
		proc->deleteLater();
		// Field names are English-only; on other Windows languages we just report "Unknown".
		auto field = [&out](const QString &name) -> QString {
			QRegularExpression re(QStringLiteral("^\\s*%1\\s*:\\s*(.+?)\\s*$").arg(QRegularExpression::escape(name)),
					QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
			auto m = re.match(out);
			return m.hasMatch() ? m.captured(1) : QString();
		};
		const QString state = field(QStringLiteral("State"));
		if (state.compare(QLatin1String("connected"), Qt::CaseInsensitive) == 0) {
			link_type = QStringLiteral("Wi-Fi");
			wifi_signal = field(QStringLiteral("Signal")).remove(QLatin1Char('%')).toInt();
			wifi_link_mbps = std::max(field(QStringLiteral("Receive rate (Mbps)")).toDouble(),
					field(QStringLiteral("Transmit rate (Mbps)")).toDouble());
			QStringList details;
			const QString radio = field(QStringLiteral("Radio type"));
			const QString band = field(QStringLiteral("Band"));
			if (!radio.isEmpty())
				details << radio;
			if (!band.isEmpty())
				details << band;
			wifi_details = details.join(QStringLiteral(" · "));
		} else {
			// No connected Wi-Fi interface: most likely wired (or a language we can't parse).
			link_type = out.isEmpty() || state.isEmpty() ? QStringLiteral("Ethernet / unknown") : QStringLiteral("Ethernet");
			wifi_signal = -1;
			wifi_link_mbps = 0;
			wifi_details.clear();
		}
		emit linkChanged();
	});
	proc->start(QStringLiteral("netsh"), {QStringLiteral("wlan"), QStringLiteral("show"), QStringLiteral("interfaces")});
#else
	link_type = QStringLiteral("Unknown");
	emit linkChanged();
#endif
}

void NetworkTools::pingConsole(const QString &host)
{
	if (console_socket || host.isEmpty())
		return;
	console_host = host;
	console_samples.clear();
	console_attempts = 0;
	console_latency_ms = -1;
	console_jitter_ms = 0;
	console_status = tr("Measuring…");
	nextConsoleProbe();
}

void NetworkTools::nextConsoleProbe()
{
	if (console_attempts >= kConsoleProbes) {
		if (console_socket) {
			console_socket->deleteLater();
			console_socket = nullptr;
		}
		if (console_samples.isEmpty()) {
			console_latency_ms = -1;
			console_status = tr("No answer. Is the console on and on this network?");
		} else {
			console_latency_ms = median(console_samples);
			console_jitter_ms = meanAbsDiff(console_samples);
			console_status = tr("%1 of %2 probes answered").arg(console_samples.size()).arg(kConsoleProbes);
		}
		emit consoleChanged();
		return;
	}
	console_attempts++;
	if (console_socket)
		console_socket->deleteLater();
	console_socket = new QTcpSocket(this);
	QTcpSocket *sock = console_socket;
	auto finished = std::make_shared<bool>(false);
	auto done = [this, sock, finished](bool answered) {
		if (*finished || sock != console_socket)
			return;
		*finished = true;
		if (answered)
			console_samples.append(console_timer.nsecsElapsed() / 1e6);
		sock->disconnect(this);
		sock->abort();
		emit consoleChanged();
		QTimer::singleShot(150, this, [this]() { nextConsoleProbe(); });
	};
	connect(sock, &QTcpSocket::connected, this, [done]() { done(true); });
	connect(sock, &QTcpSocket::errorOccurred, this, [done](QAbstractSocket::SocketError err) {
		// A refused connection (RST) still proves a round-trip to the console.
		done(err == QAbstractSocket::ConnectionRefusedError);
	});
	QTimer::singleShot(kConsoleProbeTimeoutMs, sock, [done]() { done(false); });
	console_timer.start();
	sock->connectToHost(console_host, kRemotePlayPort);
	emit consoleChanged();
}
