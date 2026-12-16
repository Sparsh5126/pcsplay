// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "replaybuffer.h"

#include <chiaki/time.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDebug>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
}

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace {

constexpr int64_t kSegmentTargetUs = 10 * 1000 * 1000;       // start a new segment at the first keyframe after 10 s
constexpr int64_t kKeyframeWantedAfterUs = 10 * 1000 * 1000; // ask the console for a keyframe if none for 10 s
constexpr int64_t kKeyframeRequestGapUs = 5 * 1000 * 1000;   // don't ask more often than every 5 s
constexpr size_t kMaxQueueBytes = 256u * 1024u * 1024u;      // drop data rather than eat RAM if the disk can't keep up
constexpr size_t kRecordHeaderSize = 1 + 1 + 8 + 4;

int64_t nowUs() { return static_cast<int64_t>(chiaki_time_now_monotonic_us()); }

// Iterate Annex-B NAL units: calls fn(nal_ptr, nal_size) for each unit (without start code).
template<typename Fn>
void forEachNal(const uint8_t *buf, size_t size, Fn fn)
{
	size_t i = 0;
	auto findStart = [&](size_t from, size_t *sc_len) -> size_t {
		for (size_t j = from; j + 3 <= size; j++) {
			if (buf[j] == 0 && buf[j + 1] == 0) {
				if (buf[j + 2] == 1) { *sc_len = 3; return j; }
				if (j + 4 <= size && buf[j + 2] == 0 && buf[j + 3] == 1) { *sc_len = 4; return j; }
			}
		}
		*sc_len = 0;
		return size;
	};
	size_t sc = 0;
	i = findStart(0, &sc);
	while (i < size) {
		const size_t nal_begin = i + sc;
		size_t next_sc = 0;
		const size_t next = findStart(nal_begin, &next_sc);
		if (next > nal_begin)
			fn(buf + nal_begin, next - nal_begin);
		i = next;
		sc = next_sc;
	}
}

} // namespace

ReplayBuffer::Segment::~Segment()
{
	if (!path.isEmpty())
		QFile::remove(path);
}

ReplayBuffer::ReplayBuffer(const QString &cache_dir_, int window_seconds_, ChiakiCodec codec_,
		int fallback_width_, int fallback_height_, int fps_, QObject *parent)
	: QObject(parent),
	cache_dir(cache_dir_),
	window_seconds(window_seconds_),
	codec(codec_),
	fallback_width(fallback_width_),
	fallback_height(fallback_height_),
	fps(fps_ > 0 ? fps_ : 60),
	frame_duration_us(1000000 / (fps_ > 0 ? fps_ : 60))
{
	QDir().mkpath(cache_dir);
	// Remove stale segments from a previous crash.
	QDir dir(cache_dir);
	for (const QString &f : dir.entryList({QStringLiteral("replay-seg-*.bin")}, QDir::Files))
		dir.remove(f);
	writer = std::thread([this]() { writerLoop(); });
}

ReplayBuffer::~ReplayBuffer()
{
	{
		std::lock_guard<std::mutex> lock(queue_mutex);
		stopping = true;
	}
	queue_cv.notify_all();
	if (writer.joinable())
		writer.join();
	if (save_thread.joinable())
		save_thread.join();
	std::lock_guard<std::mutex> lock(segment_mutex);
	if (current_file) {
		fclose(current_file);
		current_file = nullptr;
	}
	segments.clear();
}

void ReplayBuffer::setAudioFormat(unsigned int channels, unsigned int rate)
{
	if (channels)
		audio_channels = channels;
	if (rate)
		audio_rate = rate;
}

bool ReplayBuffer::isKeyframe(const uint8_t *buf, size_t size, QByteArray *params) const
{
	const bool hevc = codec != CHIAKI_CODEC_H264;
	bool key = false;
	static const char start_code[4] = {0, 0, 0, 1};
	forEachNal(buf, size, [&](const uint8_t *nal, size_t len) {
		if (!len)
			return;
		int type;
		bool is_param;
		if (hevc) {
			type = (nal[0] >> 1) & 0x3f;
			if (type >= 16 && type <= 21) // BLA/IDR/CRA: random access points
				key = true;
			is_param = type >= 32 && type <= 34; // VPS/SPS/PPS
		} else {
			type = nal[0] & 0x1f;
			if (type == 5) // IDR slice
				key = true;
			is_param = type == 7 || type == 8; // SPS/PPS
		}
		if (is_param && params) {
			params->append(start_code, 4);
			params->append(reinterpret_cast<const char *>(nal), static_cast<qsizetype>(len));
		}
	});
	return key;
}

void ReplayBuffer::pushVideo(const uint8_t *buf, size_t size, int32_t frames_lost)
{
	Q_UNUSED(frames_lost);
	if (!buf || !size)
		return;
	Record r;
	r.type = 0;
	QByteArray params;
	r.key = isKeyframe(buf, size, &params);
	// Snap arrival time to the frame grid so playback is smooth, while staying monotonic.
	const int64_t now = nowUs();
	int64_t pts = (now / frame_duration_us) * frame_duration_us;
	if (last_video_pts_us >= 0 && pts <= last_video_pts_us)
		pts = last_video_pts_us + frame_duration_us;
	last_video_pts_us = pts;
	r.ts_us = pts;
	r.data = QByteArray(reinterpret_cast<const char *>(buf), static_cast<qsizetype>(size));
	if (r.key)
		last_keyframe_us = now;

	std::lock_guard<std::mutex> lock(queue_mutex);
	if (!params.isEmpty()) {
		std::lock_guard<std::mutex> seg_lock(segment_mutex);
		param_sets = params;
	}
	if (queue_bytes + size > kMaxQueueBytes) {
		qWarning() << "ReplayBuffer: disk too slow, dropping video data";
		return;
	}
	queue_bytes += size;
	queue.push_back(std::move(r));
	queue_cv.notify_one();
}

void ReplayBuffer::pushAudio(const int16_t *buf, size_t samples_per_channel)
{
	if (!buf || !samples_per_channel)
		return;
	const size_t bytes = samples_per_channel * audio_channels.load() * sizeof(int16_t);
	Record r;
	r.type = 1;
	r.key = false;
	r.ts_us = nowUs();
	r.data = QByteArray(reinterpret_cast<const char *>(buf), static_cast<qsizetype>(bytes));
	std::lock_guard<std::mutex> lock(queue_mutex);
	if (queue_bytes + bytes > kMaxQueueBytes)
		return;
	queue_bytes += bytes;
	queue.push_back(std::move(r));
	queue_cv.notify_one();
}

bool ReplayBuffer::wantsKeyframe()
{
	const int64_t now = nowUs();
	if (now - last_keyframe_us.load() < kKeyframeWantedAfterUs)
		return false;
	if (now - last_keyframe_request_us.load() < kKeyframeRequestGapUs)
		return false;
	last_keyframe_request_us = now;
	return true;
}

int ReplayBuffer::bufferedSeconds() const
{
	std::lock_guard<std::mutex> lock(segment_mutex);
	if (segments.empty())
		return 0;
	const int64_t span = segments.back()->end_us - segments.front()->start_us;
	return static_cast<int>(std::min<int64_t>(span / 1000000, window_seconds));
}

void ReplayBuffer::writerLoop()
{
	for (;;) {
		Record r;
		{
			std::unique_lock<std::mutex> lock(queue_mutex);
			queue_cv.wait(lock, [this]() { return stopping || !queue.empty(); });
			if (stopping && queue.empty())
				return;
			r = std::move(queue.front());
			queue.pop_front();
			queue_bytes -= static_cast<size_t>(r.data.size());
		}
		writeRecord(r);
	}
}

void ReplayBuffer::writeRecord(const Record &r)
{
	std::lock_guard<std::mutex> lock(segment_mutex);
	const bool need_new = r.type == 0 && r.key &&
		(segments.empty() || !current_file || r.ts_us - segments.back()->start_us >= kSegmentTargetUs);
	if (need_new) {
		if (current_file) {
			fclose(current_file);
			current_file = nullptr;
		}
		auto seg = std::make_shared<Segment>();
		seg->path = QDir(cache_dir).filePath(QStringLiteral("replay-seg-%1.bin").arg(segment_counter++));
		seg->start_us = r.ts_us;
		seg->end_us = r.ts_us;
#ifdef _WIN32
		current_file = _wfopen(reinterpret_cast<const wchar_t *>(seg->path.utf16()), L"wb");
#else
		current_file = fopen(QFile::encodeName(seg->path).constData(), "wb");
#endif
		if (!current_file) {
			qWarning() << "ReplayBuffer: cannot create" << seg->path;
			seg->path.clear();
			return;
		}
		segments.push_back(seg);
		trimSegments(r.ts_us);
	}
	if (!current_file || segments.empty())
		return; // nothing before the first keyframe is usable

	uint8_t header[kRecordHeaderSize];
	header[0] = r.type;
	header[1] = r.key ? 1 : 0;
	std::memcpy(header + 2, &r.ts_us, 8);
	const uint32_t size = static_cast<uint32_t>(r.data.size());
	std::memcpy(header + 10, &size, 4);
	if (fwrite(header, 1, sizeof(header), current_file) != sizeof(header) ||
		fwrite(r.data.constData(), 1, size, current_file) != size) {
		qWarning() << "ReplayBuffer: write failed (disk full?)";
		return;
	}
	auto &seg = segments.back();
	seg->bytes += static_cast<qint64>(sizeof(header) + size);
	if (r.ts_us > seg->end_us)
		seg->end_us = r.ts_us;
}

void ReplayBuffer::trimSegments(int64_t now_us)
{
	// Keep the newest segment that starts at/before the window start, drop anything older.
	const int64_t cutoff = now_us - static_cast<int64_t>(window_seconds) * 1000000;
	while (segments.size() > 1 && segments[1]->start_us <= cutoff)
		segments.pop_front();
}

bool ReplayBuffer::save(int seconds, const QString &out_path)
{
	bool expected = false;
	if (!saving.compare_exchange_strong(expected, true))
		return false;
	if (save_thread.joinable())
		save_thread.join();

	std::vector<SegmentPtr> segs;
	std::vector<qint64> sizes;
	QByteArray params;
	{
		std::lock_guard<std::mutex> lock(segment_mutex);
		if (current_file)
			fflush(current_file);
		for (const auto &s : segments) {
			segs.push_back(s);
			sizes.push_back(s->bytes);
		}
		params = param_sets;
	}
	if (segs.empty()) {
		saving = false;
		emit saved(false, out_path, tr("Nothing buffered yet. Wait a few seconds after the stream starts."));
		return false;
	}
	const int64_t cutoff = nowUs() - static_cast<int64_t>(std::max(1, std::min(seconds, window_seconds))) * 1000000;
	save_thread = std::thread([this, segs = std::move(segs), sizes = std::move(sizes), params, cutoff, out_path]() mutable {
		QString error;
		const bool ok = doSave(std::move(segs), std::move(sizes), params, cutoff, out_path, &error);
		saving = false;
		emit saved(ok, out_path, error);
	});
	return true;
}

bool ReplayBuffer::doSave(std::vector<SegmentPtr> segs, std::vector<qint64> sizes, QByteArray params,
		int64_t cutoff_us, const QString &out_path, QString *error)
{
	size_t first = 0;
	for (size_t i = 0; i < segs.size(); i++)
		if (segs[i]->start_us <= cutoff_us)
			first = i;

	QDir().mkpath(QFileInfo(out_path).absolutePath());

	const AVCodecID codec_id = codec == CHIAKI_CODEC_H264 ? AV_CODEC_ID_H264 : AV_CODEC_ID_HEVC;
	AVFormatContext *oc = nullptr;
	const QByteArray out_utf8 = out_path.toUtf8();
	if (avformat_alloc_output_context2(&oc, nullptr, "matroska", out_utf8.constData()) < 0 || !oc) {
		*error = tr("Could not create the output file.");
		return false;
	}
	AVStream *vs = nullptr;
	AVStream *as = nullptr;
	AVPacket *pkt = av_packet_alloc();
	bool header_written = false;
	bool ok = false;
	int64_t t0 = -1;
	int64_t audio_next_pts = -1; // in samples
	int64_t last_vpts = -1;
	const int channels = static_cast<int>(audio_channels.load());
	const int rate = static_cast<int>(audio_rate.load());

	auto setupStreams = [&](const QByteArray &first_key_au) -> bool {
		int width = fallback_width, height = fallback_height;
		// Read the real dimensions from the SPS (the console may have downgraded the resolution).
		if (AVCodecParserContext *parser = av_parser_init(codec_id)) {
			const AVCodec *dec = avcodec_find_decoder(codec_id);
			AVCodecContext *ctx = avcodec_alloc_context3(dec);
			if (ctx) {
				parser->flags |= PARSER_FLAG_COMPLETE_FRAMES;
				QByteArray data = params + first_key_au;
				uint8_t *out_buf = nullptr;
				int out_size = 0;
				av_parser_parse2(parser, ctx, &out_buf, &out_size,
						reinterpret_cast<const uint8_t *>(data.constData()), static_cast<int>(data.size()),
						AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
				if (parser->width > 0 && parser->height > 0) {
					width = parser->width;
					height = parser->height;
				}
				avcodec_free_context(&ctx);
			}
			av_parser_close(parser);
		}

		vs = avformat_new_stream(oc, nullptr);
		if (!vs)
			return false;
		vs->time_base = AVRational{1, 1000000};
		vs->codecpar->codec_type = AVMEDIA_TYPE_VIDEO;
		vs->codecpar->codec_id = codec_id;
		vs->codecpar->width = width;
		vs->codecpar->height = height;
		vs->avg_frame_rate = AVRational{fps, 1};
		if (!params.isEmpty()) {
			vs->codecpar->extradata = static_cast<uint8_t *>(av_mallocz(params.size() + AV_INPUT_BUFFER_PADDING_SIZE));
			std::memcpy(vs->codecpar->extradata, params.constData(), params.size());
			vs->codecpar->extradata_size = static_cast<int>(params.size());
		}

		as = avformat_new_stream(oc, nullptr);
		if (!as)
			return false;
		as->time_base = AVRational{1, rate};
		as->codecpar->codec_type = AVMEDIA_TYPE_AUDIO;
		as->codecpar->codec_id = AV_CODEC_ID_PCM_S16LE;
		as->codecpar->sample_rate = rate;
		av_channel_layout_default(&as->codecpar->ch_layout, channels);
		as->codecpar->bits_per_coded_sample = 16;
		as->codecpar->block_align = channels * 2;
		as->codecpar->format = AV_SAMPLE_FMT_S16;

		av_dict_set(&oc->metadata, "title", "pcsplay instant replay", 0);
		if (!(oc->oformat->flags & AVFMT_NOFILE) && avio_open(&oc->pb, out_utf8.constData(), AVIO_FLAG_WRITE) < 0) {
			*error = tr("Could not open %1 for writing.").arg(out_path);
			return false;
		}
		if (avformat_write_header(oc, nullptr) < 0) {
			*error = tr("Could not write the video header.");
			return false;
		}
		header_written = true;
		return true;
	};

	bool failed = false;
	for (size_t i = first; i < segs.size() && !failed; i++) {
		QFile f(segs[i]->path);
		if (!f.open(QIODevice::ReadOnly))
			continue;
		const qint64 limit = sizes[i];
		qint64 pos = 0;
		while (pos + static_cast<qint64>(kRecordHeaderSize) <= limit) {
			uint8_t header[kRecordHeaderSize];
			if (f.read(reinterpret_cast<char *>(header), sizeof(header)) != static_cast<qint64>(sizeof(header)))
				break;
			int64_t ts;
			uint32_t size;
			std::memcpy(&ts, header + 2, 8);
			std::memcpy(&size, header + 10, 4);
			pos += sizeof(header);
			if (pos + size > limit)
				break;
			QByteArray data = f.read(size);
			pos += size;
			if (data.size() != static_cast<qsizetype>(size))
				break;
			const bool is_video = header[0] == 0;
			const bool key = header[1] != 0;

			if (t0 < 0) {
				// The clip must start on a video keyframe; segments always begin with one.
				if (!is_video || !key)
					continue;
				t0 = ts;
				if (!setupStreams(data)) {
					failed = true;
					break;
				}
			}
			if (ts < t0 && !is_video)
				continue;

			av_packet_unref(pkt);
			if (av_new_packet(pkt, static_cast<int>(data.size())) < 0) {
				failed = true;
				break;
			}
			std::memcpy(pkt->data, data.constData(), data.size());
			if (is_video) {
				int64_t pts = ts - t0;
				if (pts <= last_vpts)
					pts = last_vpts + frame_duration_us;
				last_vpts = pts;
				pkt->stream_index = vs->index;
				pkt->pts = pkt->dts = av_rescale_q(pts, AVRational{1, 1000000}, vs->time_base);
				pkt->duration = av_rescale_q(frame_duration_us, AVRational{1, 1000000}, vs->time_base);
				if (key)
					pkt->flags |= AV_PKT_FLAG_KEY;
			} else {
				const int64_t samples = data.size() / (channels * 2);
				const int64_t wall_pts = (ts - t0) * rate / 1000000;
				// Keep audio contiguous; only resync after a real gap (> 200 ms) such as a stream hiccup.
				if (audio_next_pts < 0 || std::llabs(wall_pts - audio_next_pts) > rate / 5)
					audio_next_pts = std::max<int64_t>(0, wall_pts);
				pkt->stream_index = as->index;
				pkt->pts = pkt->dts = av_rescale_q(audio_next_pts, AVRational{1, rate}, as->time_base);
				pkt->duration = av_rescale_q(samples, AVRational{1, rate}, as->time_base);
				audio_next_pts += samples;
			}
			if (av_interleaved_write_frame(oc, pkt) < 0) {
				*error = tr("Failed while writing the clip.");
				failed = true;
				break;
			}
		}
	}

	if (!failed && header_written) {
		ok = av_write_trailer(oc) == 0;
		if (!ok)
			*error = tr("Could not finalize the clip.");
	} else if (!failed && !header_written) {
		*error = tr("No keyframe found in the buffer yet.");
	}

	av_packet_free(&pkt);
	if (oc) {
		if (oc->pb && !(oc->oformat->flags & AVFMT_NOFILE))
			avio_closep(&oc->pb);
		avformat_free_context(oc);
	}
	if (!ok)
		QFile::remove(out_path);
	return ok;
}
