// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_REPLAYBUFFER_H
#define CHIAKI_REPLAYBUFFER_H

#include <chiaki/session.h>

#include <QObject>
#include <QString>
#include <QByteArray>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

/**
 * Instant replay ("capture the last N minutes").
 *
 * The console already sends us compressed H.264/HEVC access units, so instead of
 * re-encoding we keep the *encoded* stream (plus decoded PCM audio) in a rolling,
 * disk-backed buffer and remux it into an .mkv file on demand. This costs almost
 * no CPU/GPU, but disk usage is roughly bitrate * window length
 * (e.g. 15 Mbps * 15 min ~= 1.7 GB), which is why the cache lives on disk, not RAM.
 *
 * A clip must begin on a keyframe. The buffer is split into segments that each
 * start at a keyframe; if the console has not sent one for a while, wantsKeyframe()
 * tells the session to ask for one.
 *
 * Threading: pushVideo()/pushAudio() are called from chiaki's receive/decoder
 * threads and only enqueue; a single writer thread does all file I/O so a slow disk
 * never stalls the stream. save() runs on its own thread and emits saved().
 */
class ReplayBuffer : public QObject
{
	Q_OBJECT

public:
	ReplayBuffer(const QString &cache_dir, int window_seconds, ChiakiCodec codec,
			int fallback_width, int fallback_height, int fps, QObject *parent = nullptr);
	~ReplayBuffer() override;

	void pushVideo(const uint8_t *buf, size_t size, int32_t frames_lost);
	void pushAudio(const int16_t *buf, size_t samples_per_channel);
	void setAudioFormat(unsigned int channels, unsigned int rate);

	/** True when no keyframe arrived for a while and the stream should be asked for one. */
	bool wantsKeyframe();

	/** Seconds of footage currently buffered (from the oldest usable keyframe). */
	int bufferedSeconds() const;

	/** Start writing the last `seconds` of footage to `out_path` in the background. */
	bool save(int seconds, const QString &out_path);
	bool isSaving() const { return saving.load(); }

signals:
	void saved(bool ok, const QString &path, const QString &error);

private:
	struct Record
	{
		uint8_t type; // 0 = video, 1 = audio
		bool key;
		int64_t ts_us;
		QByteArray data;
	};

	struct Segment
	{
		QString path;
		int64_t start_us = 0;
		int64_t end_us = 0;
		qint64 bytes = 0;
		~Segment();
	};
	using SegmentPtr = std::shared_ptr<Segment>;

	void writerLoop();
	void writeRecord(const Record &r);
	void trimSegments(int64_t now_us);
	bool doSave(std::vector<SegmentPtr> segs, std::vector<qint64> sizes, QByteArray params,
			int64_t cutoff_us, const QString &out_path, QString *error);
	bool isKeyframe(const uint8_t *buf, size_t size, QByteArray *param_sets) const;

	const QString cache_dir;
	const int window_seconds;
	const ChiakiCodec codec;
	const int fallback_width;
	const int fallback_height;
	const int fps;
	const int64_t frame_duration_us;

	std::atomic<unsigned int> audio_channels{2};
	std::atomic<unsigned int> audio_rate{48000};

	// queue (producer threads -> writer thread)
	std::mutex queue_mutex;
	std::condition_variable queue_cv;
	std::deque<Record> queue;
	size_t queue_bytes = 0;
	bool stopping = false;
	std::thread writer;

	// writer-owned state, protected by segment_mutex when read from save()/status
	mutable std::mutex segment_mutex;
	std::deque<SegmentPtr> segments;
	FILE *current_file = nullptr;
	QByteArray param_sets;      // latest SPS/PPS(/VPS) seen, Annex-B
	int segment_counter = 0;

	std::atomic<int64_t> last_keyframe_us{0};
	std::atomic<int64_t> last_keyframe_request_us{0};
	int64_t last_video_pts_us = -1;

	std::atomic<bool> saving{false};
	std::thread save_thread;
};

#endif // CHIAKI_REPLAYBUFFER_H
