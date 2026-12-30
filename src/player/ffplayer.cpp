// FFmpeg로 방송을 받아 Speaker로 소리를 내고, 때가 된 그림을 화면에 넘긴다.
//
// 연결마다 Session이 하나 있고 스레드 셋(받기, 소리 풀기, 그림 풀기)을 쓴다. 채널을 바꾸면 새 Session으로 바로
// 갈아 끼우고, 이전 것은 abort를 보고 혼자 끝난다. 이름 풀이처럼 중간에 끊을 수 없는 일에 걸려 있어도 새 방송과
// 화면은 기다리지 않는다. 소리는 current만 내므로 이전 방송은 갈아 끼우는 순간 조용해진다.
#include "player.h"
#include "net.h"
#include "core/stream.h"
#include "core/text.h"
#include "core/priority.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <list>
#include <mutex>
#include <thread>
#include <unistd.h>
extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/opt.h>
#include <libavutil/time.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace ba
{
	namespace
	{
		constexpr int Rate = Speaker::Rate, DeviceSamples = Speaker::DeviceSamples;
		constexpr double RingSeconds = 1.5;			// 풀어 둔 소리
		const size_t SoftBytes = getenv("LOT_RADIO_BUFFER_KB") ? (size_t)atoi(getenv("LOT_RADIO_BUFFER_KB")) << 10 : 12 << 20;	// about a minute of video; smaller for tests
		constexpr size_t HardBytes = 48 << 20;
		constexpr int MaxFrames = 6;

		int64_t nowMs() { return av_gettime_relative() / 1000; }

		struct Session
		{
			uint64_t req = 0;
			std::string url;
			bool live = true;
			double startAt = 0;				// where to begin in a recording
			double origin = 0, duration = 0;	// recording: timestamp of its start, length
			bool paused = false;
			bool soundOnly = false;			// opened without the video
			std::atomic<bool> videoOff{false};	// the video was given up while playing
			bool quiet = false;				// takes over from another connection: the app is not told about a start
			double dropUntil = NAN;			// sound older than the first picture is skipped
			std::string caFile;
			int maxHeight = 720;
			std::shared_ptr<Speaker> speaker;
			bool canSound = false;
			std::atomic<bool> abort{false}, ioAbort{false}, done{false};
			std::thread thread;

			// 받는 스레드만 쓴다
			bool tlsBad = false, blocked = false;
			int refused = 0;
			Err fatal = Err::None;
			int (*defaultOpen)(AVFormatContext*, AVIOContext**, const char*, int, AVDictionary**) = nullptr;

			std::mutex m;
			std::condition_variable cv;
			std::deque<AVPacket*> aq, vq;
			size_t bytes = 0;
			bool haveA = false, haveV = false, demuxEnd = false, aEnd = false, vEnd = false;
			std::deque<PlayerEvent> events;

			// 소리: 원형 버퍼. ringEnd는 마지막 표본의 방송 시각
			std::vector<int16_t> ring;
			size_t head = 0, count = 0;		// 스테레오 표본 단위
			size_t back = 0;				// samples before head that are still there, for cut
			double ringEnd = 0;
			bool running = false, sounded = false;
			double cbPts = 0;
			int64_t cbAt = 0;
			// Blocks given to an AirPlay speaker, which plays them seconds later. The first is the last one heard, or the first to come
			struct Block { int64_t at; double pts; int n; };
			std::deque<Block> sent;
			bool remote = false;			// the last block went there

			struct Frame { AVFrame* f; double pts; };
			std::deque<Frame> frames;
			bool shown = false;
			double basePts = 0;				// 소리가 없는 방송의 시계
			int64_t baseAt = 0, lastShown = 0;

			~Session()
			{
				for (auto* p : aq) av_packet_free(&p);
				for (auto* p : vq) av_packet_free(&p);
				for (auto& f : frames) av_frame_free(&f.f);
			}

			size_t cap() const { return ring.size() / 2; }

			// These two: hold m
			double ringStart() const { return ringEnd - (double)count / Rate; }
			void trimTo(double t)			// skips sound that is older, or goes back to it
			{
				double skip = (t - ringStart()) * Rate;
				if (skip <= -0.5 && back)
				{
					size_t k = std::min(back, (size_t)std::lround(-skip));
					head = (head + cap() - k) % cap();
					count += k;
					back -= k;
					return;
				}
				if (!(skip >= 0.5 && skip < 30.0 * Rate) || !count) return;
				size_t k = std::min(count, (size_t)std::lround(skip));
				consume(k);
				cv.notify_all();
			}

			// m을 잡고 부른다
			void emit(PlayerEvent::Type t, Err e = Err::None)
			{
				if (!abort) events.push_back({t, req, e});
			}
			void consume(size_t k)
			{
				head = (head + k) % cap();
				count -= k;
				back = std::min(back + k, cap() - count);
			}
			const Block* heard(int64_t now) const
			{
				const Block* r = nullptr;
				for (auto& b : sent) if (b.at + speaker->late() <= now) r = &b; else break;
				return r;
			}
			double run(int64_t now) const { return running ? std::min(0.1, (now - cbAt) / 1000.0) : 0; }

			// Samples that were taken but not heard go back into the ring, and the clock stands until the next ones are heard
			void cut(int64_t now)
			{
				if (!sounded) return;
				double at = clock(now), rest = 0;
				if (remote) rest = sent.empty() ? 0 : (sent.back().pts + (double)sent.back().n / Rate - at) * Rate;
				else if (running) rest = DeviceSamples + (speaker->lag() - run(now)) * Rate;
				size_t k = std::min(back, (size_t)std::max(0.0, rest));
				head = (head + cap() - k) % cap();
				count += k;
				back -= k;
				basePts = at;
				running = sounded = false;
				sent.clear();
			}
			double clock(int64_t now) const
			{
				if (haveA && canSound)
				{
					if (!sounded) return basePts;
					if (remote)
					{
						const Block* b = heard(now);
						return b ? b->pts + std::min((double)b->n / Rate, (now - b->at - speaker->late()) / 1000.0) : basePts;
					}
					return cbPts + run(now) - (double)DeviceSamples / Rate - speaker->lag();
				}
				return basePts + (now - baseAt) / 1000.0;
			}
		};
		typedef std::shared_ptr<Session> SessionPtr;

		int interrupted(void* p)
		{
			Session* s = (Session*)p;
			return s->abort || s->ioAbort;
		}

		Err classify(int e, const Session& s)
		{
			if (s.fatal != Err::None) return s.fatal;
			if (s.blocked) return Err::BadAddress;
			if (s.tlsBad) return Err::Tls;
			return netError(e);
		}

		// HLS의 하위 재생목록, 조각, 키를 여는 곳. 첫 연결과 같은 제한과 인증서 검증을 건다
		int openNested(AVFormatContext* c, AVIOContext** pb, const char* url, int flags, AVDictionary** opts)
		{
			Session* s = (Session*)c->opaque;
			if (!allowedUrl(url)) { s->fatal = Err::BadAddress; s->ioAbort = true; return AVERROR(EPERM); }
			s->tlsBad = false;
			AVDictionary* o = nullptr;
			if (opts) av_dict_copy(&o, *opts, 0);
			netOptions(s->caFile, &o);
			int r = s->defaultOpen(c, pb, url, flags, &o);
			if (opts) { av_dict_free(opts); *opts = o; }
			else av_dict_free(&o);
			if (r < 0 && s->tlsBad) { s->fatal = Err::Tls; s->ioAbort = true; }
			// 목록은 열리는데 조각이 계속 거부되면 기다려도 나아지지 않는다
			bool refused = r == AVERROR_HTTP_FORBIDDEN || r == AVERROR_HTTP_UNAUTHORIZED || r == AVERROR_HTTP_NOT_FOUND;
			s->refused = refused ? s->refused + 1 : r >= 0 ? 0 : s->refused;
			// FFmpeg would skip pieces of a recording it cannot fetch. Stop instead, so the app can go on from the same place
			if (r < 0 && !s->live && !s->abort) { s->fatal = classify(r, *s); s->ioAbort = true; }
			if (s->refused >= 4) { s->fatal = classify(r, *s); s->ioAbort = true; }
			return r;
		}

		std::string option(void* obj, const char* name)
		{
			uint8_t* v = nullptr;
			std::string s;
			if (av_opt_get(obj, name, AV_OPT_SEARCH_CHILDREN, &v) >= 0 && v) s = (const char*)v;
			av_free(v);
			return s;
		}

		// 주소를 열어 재생목록이면 따라가고, 방송이면 연결을 그대로 쓴다
		int openInput(Session& s, AVFormatContext** out, AVIOContext** ownPb)
		{
			std::string url = plainScheme(s.url);
			for (int hop = 0; hop < 4; hop++)
			{
				if (!allowedUrl(url.c_str())) { s.blocked = true; return AVERROR(EPERM); }
				AVDictionary* o = nullptr;
				netOptions(s.caFile, &o);
				av_dict_set(&o, "protocol_whitelist", Protocols, 0);
				AVIOInterruptCB cb{interrupted, &s};
				AVIOContext* pb = nullptr;
				int r = avio_open2(&pb, url.c_str(), AVIO_FLAG_READ, &cb, &o);
				av_dict_free(&o);
				if (r < 0) return r;
				std::string final = option(pb, "location");
				if (!final.empty()) url = final;

				unsigned char head[16];
				int n = avio_read(pb, head, sizeof head);
				if (n <= 0) { r = n < 0 ? n : AVERROR_EOF; avio_closep(&pb); return r; }
				std::string text((char*)head, n);
				bool list = looksLikePlaylist(text);
				std::string small;
				if (list)
				{
					char buf[4096];
					while (text.size() < (2 << 20) && (n = avio_read(pb, (unsigned char*)buf, sizeof buf)) > 0)
						text.append(buf, n);
					avio_closep(&pb);
					if (s.abort) return AVERROR_EXIT;
					SubPlaylist p = readSubPlaylist(text, url, s.maxHeight);
					if (p.type == SubPlaylist::Goto) { url = p.url; continue; }
					if (p.type == SubPlaylist::Empty || p.type == SubPlaylist::Locked) return AVERROR_INVALIDDATA;
					if (p.type == SubPlaylist::Blocked) return AVERROR(EPERM);
					// The sound is a separate stream, so FFmpeg needs the quality list. Left alone it would open every quality
					// and play 1080p: hand it a list with only the one picked
					if (p.type == SubPlaylist::HlsKeep && s.soundOnly)
					{
						std::string sound = soundOnlyUrl(text, url);
						if (!sound.empty()) { url = sound; continue; }
					}
					if (p.type == SubPlaylist::HlsKeep) small = onlyVariant(text, s.maxHeight);
				}

				AVFormatContext* c = avformat_alloc_context();
				if (!c) { avio_closep(&pb); return AVERROR(ENOMEM); }
				c->interrupt_callback = cb;
				c->opaque = &s;
				s.defaultOpen = c->io_open;
				c->io_open = openNested;
				c->probesize = 2 << 20;
				c->max_analyze_duration = 3 * AV_TIME_BASE;
				o = nullptr;
				av_dict_set(&o, "protocol_whitelist", Protocols, 0);
				if (list)
				{
					// 확장자가 특이한 조각도 받는다. 여는 곳은 위의 openNested가 http, https로 막고 있다
					av_dict_set(&o, "allowed_extensions", "ALL", 0);
					av_dict_set(&o, "extension_picky", "0", 0);
					// Taking over: a piece earlier than usual, so that it is not ahead of what is heard
					if (s.live && s.quiet) av_dict_set(&o, "live_start_index", "-4", 0);
				}
				if (!small.empty())
				{
					uint8_t* mem = (uint8_t*)av_malloc(small.size() + AV_INPUT_BUFFER_PADDING_SIZE);
					if (!mem) { avformat_free_context(c); av_dict_free(&o); return AVERROR(ENOMEM); }
					memcpy(mem, small.data(), small.size());
					memset(mem + small.size(), 0, AV_INPUT_BUFFER_PADDING_SIZE);
					pb = avio_alloc_context(mem, (int)small.size(), 0, nullptr, nullptr, nullptr, nullptr);
					pb->buf_end = pb->buffer + small.size();
					c->pb = pb;
					*ownPb = pb;
				}
				else if (!list)
				{
					avio_seek(pb, 0, SEEK_SET);	// 읽은 16바이트는 아직 버퍼에 있다
					c->pb = pb;
					*ownPb = pb;
				}
				r = avformat_open_input(&c, url.c_str(), nullptr, &o);
				av_dict_free(&o);
				if (r < 0) return r;
				*out = c;
				return avformat_find_stream_info(c, nullptr);
			}
			return AVERROR_INVALIDDATA;
		}

		AVCodecContext* openDecoder(AVFormatContext* c, int stream, const AVCodec* dec)
		{
			AVCodecContext* a = avcodec_alloc_context3(dec);
			if (!a) return nullptr;
			avcodec_parameters_to_context(a, c->streams[stream]->codecpar);
			a->pkt_timebase = c->streams[stream]->time_base;
			if (dec->type == AVMEDIA_TYPE_VIDEO) a->thread_count = std::max(1, std::min(4, (int)std::thread::hardware_concurrency()));
			if (avcodec_open2(a, dec, nullptr) < 0) avcodec_free_context(&a);
			return a;
		}

		AVPacket* nextPacket(Session& s, std::deque<AVPacket*>& q, bool video = false)
		{
			std::unique_lock<std::mutex> l(s.m);
			s.cv.wait(l, [&] { return s.abort || (video && s.videoOff) || !q.empty() || s.demuxEnd; });
			if (s.abort || q.empty()) return nullptr;
			AVPacket* p = q.front();
			q.pop_front();
			s.bytes -= p->size;
			s.cv.notify_all();
			return p;
		}

		void decodeAudio(SessionPtr sp, AVCodecContext* dec, AVRational tb)
		{
			Session& s = *sp;
			rank(Rank::Stream);
			SwrContext* swr = nullptr;
			AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO, inLayout = {};
			int inRate = 0, inFmt = -1;
			AVFrame* f = av_frame_alloc();
			std::vector<int16_t> out;
			for (bool flushing = false; !s.abort;)
			{
				AVPacket* p = flushing ? nullptr : nextPacket(s, s.aq);
				if (!p) flushing = true;
				int r = avcodec_send_packet(dec, p);
				av_packet_free(&p);
				if (r < 0 && r != AVERROR(EAGAIN) && r != AVERROR_EOF) continue;	// 깨진 조각 하나는 건너뛴다
				while (!s.abort && (r = avcodec_receive_frame(dec, f)) >= 0)
				{
					if (!swr || f->sample_rate != inRate || f->format != inFmt || av_channel_layout_compare(&inLayout, &f->ch_layout))
					{
						swr_free(&swr);
						if (swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_S16, Rate, &f->ch_layout, (AVSampleFormat)f->format, f->sample_rate, 0, nullptr) < 0 || swr_init(swr) < 0)
						{
							swr_free(&swr);
							av_frame_unref(f);
							continue;
						}
						inRate = f->sample_rate;
						inFmt = f->format;
						av_channel_layout_uninit(&inLayout);
						av_channel_layout_copy(&inLayout, &f->ch_layout);
					}
					int max = swr_get_out_samples(swr, f->nb_samples);
					out.resize(std::max(0, max) * 2);
					uint8_t* dst = (uint8_t*)out.data();
					int n = swr_convert(swr, &dst, max, (const uint8_t**)f->extended_data, f->nb_samples);
					double pts = f->best_effort_timestamp == AV_NOPTS_VALUE ? NAN : f->best_effort_timestamp * av_q2d(tb);
					av_frame_unref(f);
					if (n <= 0) continue;
					std::unique_lock<std::mutex> l(s.m);
					s.cv.wait(l, [&] { return s.abort || s.count < RingSeconds * Rate; });
					if (s.abort) break;
					if (s.ring.empty()) s.ring.resize(Rate * 2 * 8);		// also holds what an AirPlay speaker has yet to play
					n = std::min(n, (int)(s.cap() - s.count));
					for (int i = 0; i < n; i++)
					{
						size_t at = (s.head + s.count + i) % s.cap();
						s.ring[at * 2] = out[i * 2];
						s.ring[at * 2 + 1] = out[i * 2 + 1];
					}
					s.count += n;
					s.back = std::min(s.back, s.cap() - s.count);
					s.ringEnd = (std::isnan(pts) ? s.ringEnd : pts) + (double)n / Rate;
				}
				if (flushing) break;
			}
			av_frame_free(&f);
			swr_free(&swr);
			av_channel_layout_uninit(&inLayout);
			avcodec_free_context(&dec);
			std::lock_guard<std::mutex> l(s.m);
			s.aEnd = true;
			s.cv.notify_all();
		}

		void decodeVideo(SessionPtr sp, AVCodecContext* dec, AVRational tb)
		{
			Session& s = *sp;
			SwsContext* sws = nullptr;
			AVFrame* f = av_frame_alloc();
			double lastPts = 0;
			for (bool flushing = false; !s.abort && !s.videoOff;)
			{
				AVPacket* p = flushing ? nullptr : nextPacket(s, s.vq, true);
				if (!p) flushing = true;
				int r = avcodec_send_packet(dec, p);
				av_packet_free(&p);
				if (r < 0 && r != AVERROR(EAGAIN) && r != AVERROR_EOF) continue;
				while (!s.abort && !s.videoOff && avcodec_receive_frame(dec, f) >= 0)
				{
					double pts = f->best_effort_timestamp == AV_NOPTS_VALUE ? lastPts + 0.033 : f->best_effort_timestamp * av_q2d(tb);
					lastPts = pts;
					AVFrame* o = av_frame_alloc();
					if (f->format == AV_PIX_FMT_YUV420P || f->format == AV_PIX_FMT_YUVJ420P)
					{
						if (f->format == AV_PIX_FMT_YUVJ420P) f->color_range = AVCOL_RANGE_JPEG;
						av_frame_move_ref(o, f);
					}
					else
					{
						sws = sws_getCachedContext(sws, f->width, f->height, (AVPixelFormat)f->format, f->width, f->height, AV_PIX_FMT_YUV420P, SWS_BILINEAR, nullptr, nullptr, nullptr);
						o->width = f->width; o->height = f->height; o->format = AV_PIX_FMT_YUV420P;
						if (!sws || av_frame_get_buffer(o, 0) < 0) { av_frame_free(&o); av_frame_unref(f); continue; }
						av_frame_copy_props(o, f);
						sws_scale(sws, f->data, f->linesize, 0, f->height, o->data, o->linesize);
						av_frame_unref(f);
					}
					std::unique_lock<std::mutex> l(s.m);
					s.cv.wait(l, [&] { return s.abort || s.videoOff || s.frames.size() < MaxFrames; });
					if (s.abort || s.videoOff) { av_frame_free(&o); break; }
					// 소리보다 뒤처지면 참조되지 않는 그림을 건너뛰어 따라잡는다
					double lag = s.shown ? s.clock(nowMs()) - pts : 0;
					if (lag > 0.25 && lag < 10) dec->skip_frame = AVDISCARD_NONREF;
					else if (lag < 0.05) dec->skip_frame = AVDISCARD_DEFAULT;
					s.frames.push_back({o, pts});
				}
				if (flushing) break;
			}
			av_frame_free(&f);
			sws_freeContext(sws);
			avcodec_free_context(&dec);
			std::lock_guard<std::mutex> l(s.m);
			s.vEnd = true;
			s.cv.notify_all();
		}

		// After a seek: reads up to the first full picture and keeps what was read. False when it is past the place, or there is none
		bool firstPicture(Session& s, AVFormatContext* c, int vi, double place, std::deque<AVPacket*>& read)
		{
			while (!s.abort)
			{
				AVPacket* p = av_packet_alloc();
				int r = av_read_frame(c, p);
				if (r < 0)
				{
					av_packet_free(&p);
					if (r != AVERROR(EAGAIN)) return false;
					av_usleep(5000);
					continue;
				}
				read.push_back(p);
				int64_t t = p->pts != AV_NOPTS_VALUE ? p->pts : p->dts;
				if (p->stream_index == vi && (p->flags & AV_PKT_FLAG_KEY) && t != AV_NOPTS_VALUE) return t * av_q2d(c->streams[vi]->time_base) <= place + 0.05;
			}
			return true;
		}

		void runSession(SessionPtr sp)
		{
			Session& s = *sp;
			tlsTrouble = &s.tlsBad;
			AVFormatContext* c = nullptr;
			AVIOContext* ownPb = nullptr;
			std::thread ta, tv;
			int r = openInput(s, &c, &ownPb);
			int vi = -1, ai = -1;
			AVCodecContext *vd = nullptr, *ad = nullptr;
			std::deque<AVPacket*> early;		// read by firstPicture
			if (r >= 0)
			{
				s.canSound = s.speaker->ready();
				if (s.soundOnly && !s.canSound)		// nothing would be left to play, and no clock
				{
					avformat_close_input(&c);
					if (ownPb) avio_closep(&ownPb);
					s.soundOnly = false;
					r = openInput(s, &c, &ownPb);
				}
			}
			if (r >= 0)
			{
				const AVCodec *vc = nullptr, *ac = nullptr;
				vi = av_find_best_stream(c, AVMEDIA_TYPE_VIDEO, -1, -1, &vc, 0);
				if (vi >= 0) vd = openDecoder(c, vi, vc);
				ai = av_find_best_stream(c, AVMEDIA_TYPE_AUDIO, -1, vi, &ac, 0);
				if (ai >= 0) ad = openDecoder(c, ai, ac);
				if (!vd && !(s.soundOnly && ad)) r = AVERROR_DECODER_NOT_FOUND;
			}
			if (r >= 0 && !s.live)
			{
				std::unique_lock<std::mutex> l(s.m);
				s.origin = c->start_time == AV_NOPTS_VALUE ? 0 : c->start_time / (double)AV_TIME_BASE;
				s.duration = c->duration > 0 ? c->duration / (double)AV_TIME_BASE : 0;
				if (s.duration > 0) s.startAt = std::min(s.startAt, std::max(0.0, s.duration - 2));
				double at = s.startAt;
				l.unlock();
				// First to the next full picture from half a second early: in newer recordings, with one every second, that is
				// close enough and leaves nothing to throw away
				int by = vd ? vi : ai;
				auto seek = [&](double back, int flags)
				{
					double to = std::max(0.0, at - 0.5 - back);
					return av_seek_frame(c, by, llrint((to + s.origin) / av_q2d(c->streams[by]->time_base)), flags);
				};
				// Near the start it just plays from there: FFmpeg cannot go back to the very first picture
				bool far = at > (vd ? 10 : 0.5);
				if (far) r = seek(0, s.quiet ? AVSEEK_FLAG_BACKWARD : 0);
				// Many recordings have a full picture only every 6 to 10 seconds. When the next one is past the place, go back to the
				// one before it, which may be a piece or two earlier. What is too early is left out later
				if (far && vd)
					for (double back = 0; r >= 0 && back <= 12 && !s.abort && !firstPicture(s, c, vi, s.origin + at, early); back += 6)
					{
						for (auto* p : early) av_packet_free(&p);
						early.clear();
						r = seek(back, AVSEEK_FLAG_BACKWARD);
					}
			}
			if (r >= 0)
			{
				for (unsigned i = 0; i < c->nb_streams; i++)
					c->streams[i]->discard = ((int)i == vi && vd) || ((int)i == ai && ad) ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
				{
					std::lock_guard<std::mutex> l(s.m);
					s.haveV = vd;
					s.haveA = ad && s.canSound;
				}
				if (vd) tv = std::thread(decodeVideo, sp, vd, c->streams[vi]->time_base);
				if (ad && s.canSound) ta = std::thread(decodeAudio, sp, ad, c->streams[ai]->time_base);
				else avcodec_free_context(&ad);

				rank(Rank::Stream);			// only now, so that the threads that decode the video stay where they are
				Timeline line;
				AVPacket* p = av_packet_alloc();
				while (!s.abort)
				{
					if (vd && s.videoOff) c->streams[vi]->discard = AVDISCARD_ALL;		// FFmpeg then stops fetching it
					if (early.empty()) r = av_read_frame(c, p);
					else
					{
						r = 0;
						av_packet_move_ref(p, early.front());
						av_packet_free(&early.front());
						early.pop_front();
					}
					if (r == AVERROR(EAGAIN)) { av_usleep(5000); continue; }
					if (r < 0) break;
					bool isA = p->stream_index == ai && s.haveA, isV = p->stream_index == vi && vd && !s.videoOff;
					if (!isA && !isV) { av_packet_unref(p); continue; }
					AVRational tb = c->streams[p->stream_index]->time_base;
					int64_t t = p->dts != AV_NOPTS_VALUE ? p->dts : p->pts;
					if (s.live && t != AV_NOPTS_VALUE)
					{
						double sec = t * av_q2d(tb);
						int64_t shift = llrint((line.fix(sec) - sec) / av_q2d(tb));
						if (p->pts != AV_NOPTS_VALUE) p->pts += shift;
						if (p->dts != AV_NOPTS_VALUE) p->dts += shift;
					}
					AVPacket* own = av_packet_alloc();
					av_packet_move_ref(own, p);
					std::unique_lock<std::mutex> l(s.m);
					if (isV && s.videoOff) { l.unlock(); av_packet_free(&own); continue; }
					(isA ? s.aq : s.vq).push_back(own);
					s.bytes += own->size;
					s.cv.notify_all();
					// 한쪽이 비어 있는데 멈추면 서로 기다리게 되므로 그때는 더 받는다
					s.cv.wait(l, [&] {
						bool starving = (s.haveA && s.aq.empty()) || (s.haveV && s.vq.empty());
						size_t many = s.haveV ? 100000 : 3000;	// the sound alone: about a minute, as with video
						return s.abort || (s.bytes < SoftBytes && s.aq.size() < many) || (starving && s.bytes < HardBytes);
					});
				}
				av_packet_free(&p);
				{
					std::lock_guard<std::mutex> l(s.m);
					s.demuxEnd = true;
					s.cv.notify_all();
				}
				if (ta.joinable()) ta.join();
				if (tv.joinable()) tv.join();
				// 받아 둔 만큼은 끝까지 내보낸 뒤에 알린다
				std::unique_lock<std::mutex> l(s.m);
				for (int64_t until = nowMs() + 4000; !s.abort && nowMs() < until && ((s.haveA && s.count) || !s.frames.empty() || (s.remote && !s.sent.empty() && s.heard(nowMs()) != &s.sent.back()));)
				{
					if (s.paused) until = nowMs() + 4000;
					s.cv.wait_for(l, std::chrono::milliseconds(50));
				}
			}
			else
			{
				avcodec_free_context(&vd);
				avcodec_free_context(&ad);
			}
			if (!s.abort)
			{
				std::lock_guard<std::mutex> l(s.m);
				s.emit(PlayerEvent::Error, classify(r, s));
			}
			for (auto* p : early) av_packet_free(&p);
			avformat_close_input(&c);
			if (ownPb) avio_closep(&ownPb);
			tlsTrouble = nullptr;
			s.done = true;
		}

		class FfPlayer : public Player, private Speaker::Source
		{
		public:
			FfPlayer(std::string ca, int maxH, std::shared_ptr<Speaker> sp) : caFile(std::move(ca)), maxHeight(maxH), speaker(std::move(sp))
			{
				speaker->setSource(this);
				av_log_set_callback(netLog);
				avformat_network_init();
			}

			~FfPlayer() override
			{
				close();
				speaker->setSource(nullptr);
				// 끊을 수 없는 일에 걸린 연결은 기다리지 않는다. 이어서 프로세스가 끝난다
				for (int64_t until = nowMs() + 1500; !old.empty() && nowMs() < until; av_usleep(5000)) reap();
				for (auto& s : old) s->thread.detach();
				av_frame_free(&shownFrame);
			}

			void open(uint64_t req, const std::string& url, bool live, double startAt, bool keepPicture) override
			{
				drop(keepPicture);
				speaker->hold(true);
				SessionPtr s = make(req, url, live, startAt, !wantVideo);
				std::lock_guard<std::mutex> l(currentLock);
				current = s;
			}

			void close() override
			{
				drop(false);
				speaker->hold(false);
			}

			void pause(bool on) override
			{
				if (!current) return;
				{
					std::lock_guard<std::mutex> l(current->m);
					current->paused = on;
					if (!on) current->baseAt = 0;
				}
				if (!on) return;
				dropNext();					// it was opened for a place a little further on: the next pump opens it for this one
				speaker->flush();
			}

			void setVideo(bool on) override
			{
				if (on != wantVideo) nextAt = 0;
				wantVideo = on;				// carried out in pump
			}

			bool soundOnly() const override
			{
				if (!current) return false;
				std::lock_guard<std::mutex> l(current->m);
				return current->shown && !current->haveV;
			}

			double position() const override
			{
				if (!current) return 0;
				Session& s = *current;
				std::lock_guard<std::mutex> l(s.m);
				if (!s.shown) return s.startAt;
				double t = std::max(0.0, s.clock(nowMs()) - s.origin);
				return s.duration > 0 ? std::min(t, s.duration) : t;
			}

			double duration() const override
			{
				if (!current) return 0;
				std::lock_guard<std::mutex> l(current->m);
				return current->duration;
			}

			int64_t lastOutput() const override
			{
				if (!current) return 0;
				std::lock_guard<std::mutex> l(current->m);
				return current->lastShown;
			}
			int64_t clockMs() const override { return nowMs(); }

			bool waiting() const override
			{
				if (!current || !speaker->casting()) return false;
				std::lock_guard<std::mutex> l(current->m);
				return current->haveA && current->shown && !current->paused && !current->heard(nowMs());
			}

			bool poll(PlayerEvent& e) override
			{
				reap();
				if (!current) return false;
				std::lock_guard<std::mutex> l(current->m);
				if (current->events.empty()) return false;
				e = current->events.front();
				current->events.pop_front();
				return true;
			}

			int gaps() const override { return gapCount; }
			std::string soundReport() override
			{
				char t[120];
				snprintf(t, sizeof t, "%d gaps, longest wait for a block %d ms, least in reserve %d ms", (int)gapCount, slowest.exchange(0), least.exchange(9999));
				return t;
			}

			const Picture* picture() const override { return shownFrame ? &pic : nullptr; }

			bool pump(int64_t, int& waitMs) override
			{
				waitMs = 100;
				if (!current) return false;
				int64_t now = nowMs();
				switchVideo(now);
				Session& s = *current;
				AVFrame* take = nullptr;
				{
					std::lock_guard<std::mutex> l(s.m);
					if (!s.haveV && s.haveA && !s.shown) startSound(s, now);
					if (!s.haveV || (s.paused && s.shown)) return false;
					waitMs = 5;
					if (s.frames.empty())
					{
						// 소리 없는 방송이 끊겼다가 이어지면 시계를 새로 맞춘다
						if (!s.haveA && s.shown && now - s.lastShown > 500) s.baseAt = 0;
						return false;
					}
					if (!s.shown && !s.live && !s.quiet && s.startAt > 0.5)
					{
						// A full picture may be seconds before the place that was asked for
						bool left = false;
						while (!s.frames.empty() && s.frames.front().pts < s.origin + s.startAt - 0.02 && !(s.vEnd && s.frames.size() == 1))
						{
							av_frame_free(&s.frames.front().f);
							s.frames.pop_front();
							left = true;
						}
						if (left) s.cv.notify_all();
						if (s.frames.empty()) return false;
					}
					if (!s.shown || (!s.haveA && !s.baseAt))
					{
						if (!s.shown && !s.quiet) s.emit(PlayerEvent::Started);
						if (!s.shown) s.dropUntil = s.frames.front().pts;
						s.shown = true;
						s.basePts = s.frames.front().pts;
						s.baseAt = now;
						take = s.frames.front().f;
						s.frames.pop_front();
					}
					else
					{
						double clock = s.clock(now);
						while (!s.frames.empty())
						{
							double ahead = s.frames.front().pts - clock;
							// 소리와 그림의 시각이 크게 어긋난 방송은 그림을 제 속도로만 넘긴다
							bool due = ahead > 3 ? !take && now - s.lastShown >= 33 : ahead <= 0.004;
							if (!due) { waitMs = ahead > 3 ? 10 : std::max(1, std::min(20, (int)(ahead * 1000))); break; }
							av_frame_free(&take);
							take = s.frames.front().f;
							s.frames.pop_front();
						}
					}
					if (!take) return false;
					s.lastShown = now;
					s.cv.notify_all();
				}
				av_frame_free(&shownFrame);
				shownFrame = take;
				for (int i = 0; i < 3; i++) { pic.plane[i] = take->data[i]; pic.pitch[i] = take->linesize[i]; }
				pic.w = take->width;
				pic.h = take->height;
				double sar = take->sample_aspect_ratio.num > 0 && take->sample_aspect_ratio.den > 0 ? av_q2d(take->sample_aspect_ratio) : 1;
				pic.aspect = pic.w * sar / std::max(1, pic.h);
				if (!(pic.aspect > 0.2 && pic.aspect < 5)) pic.aspect = (double)pic.w / std::max(1, pic.h);
				pic.fullRange = take->color_range == AVCOL_RANGE_JPEG;
				return true;
			}

		private:
			SessionPtr make(uint64_t req, const std::string& url, bool live, double startAt, bool soundOnly, bool quiet = false)
			{
				SessionPtr s = std::make_shared<Session>();
				s->req = req;
				s->url = url;
				s->live = live;
				s->startAt = std::max(0.0, startAt);
				s->soundOnly = soundOnly;
				s->quiet = quiet;
				s->caFile = caFile;
				s->maxHeight = maxHeight;
				s->speaker = speaker;
				s->thread = std::thread(runSession, s);
				return s;
			}

			void retire(const SessionPtr& s)
			{
				s->abort = true;
				{ std::lock_guard<std::mutex> l(s->m); s->cv.notify_all(); }
				old.push_back(s);
			}

			void dropNext()
			{
				if (next) retire(next);
				next.reset();
			}

			// The first sound of a connection without video, as the first picture is otherwise. Holds s.m
			void startSound(Session& s, int64_t now)
			{
				double from = s.live ? s.ringStart() : s.origin + s.startAt;
				s.trimTo(from);
				if (s.count < 0.3 * Rate && !(s.aEnd && s.count)) return;
				s.shown = true;
				s.basePts = s.ringStart();
				s.lastShown = now;
				s.emit(PlayerEvent::Started);
			}

			// Video off: the connection goes on with the sound alone. Video on: a second connection is opened next to the one that is
			// heard, a little further on, and takes over when its first picture is due. The sound changes over between two samples
			void switchVideo(int64_t now)
			{
				Session& s = *current;
				bool started, video, sound;
				{
					std::lock_guard<std::mutex> l(s.m);
					started = s.shown; video = s.haveV; sound = s.haveA;
				}
				if (!started) return;
				if (!wantVideo)
				{
					dropNext();
					if (video && sound)
					{
						std::lock_guard<std::mutex> l(s.m);
						s.haveV = false;
						s.videoOff = true;
						for (auto* p : s.vq) { s.bytes -= p->size; av_packet_free(&p); }
						s.vq.clear();
						for (auto& f : s.frames) av_frame_free(&f.f);
						s.frames.clear();
						s.lastShown = now;
						s.cv.notify_all();
						video = false;
					}
				}
				if (video) return;
				av_frame_free(&shownFrame);
				if (!wantVideo) return;
				if (next) { takeOver(now); return; }
				if (now < nextAt) return;
				double at, end;
				{
					std::lock_guard<std::mutex> l(s.m);
					at = s.clock(now) - s.origin;
					end = s.duration;
					if (!s.live && !s.paused) at += Lead;
				}
				if (end > 0 && at > end - 5) return;		// not worth it any more
				next = make(s.req, s.url, s.live, s.live ? 0 : at, false, true);
				nextAt = now;
				nextSeen = 0;
			}

			void takeOver(int64_t now)
			{
				bool failed = false, swap = false;
				{
					std::lock_guard<std::mutex> c(currentLock);
					Session &o = *current, &n = *next;
					std::lock_guard<std::mutex> lo(o.m);
					std::lock_guard<std::mutex> ln(n.m);
					if (!n.events.empty() || (!nextSeen && now - nextAt > 20000)) failed = true;
					else if (!n.frames.empty())
					{
						if (!nextSeen) nextSeen = now;
						double heard = o.clock(now), due = o.ringStart();		// due: the next sample the speaker gets
						// Another count of time (a restarted server), a connection that has run dry, or places that do not meet: just change over
						bool jump = std::fabs(n.frames.front().pts - heard) > 25 || (o.sounded && !o.running && !o.paused && !o.count) || now - nextSeen > 12000;
						if (!jump)
						{
							while (!n.frames.empty() && n.frames.front().pts < heard - 0.02) { av_frame_free(&n.frames.front().f); n.frames.pop_front(); }
							n.cv.notify_all();
							n.trimTo(due);
							bool sound = n.count >= 0.3 * Rate && n.ringStart() < due + 0.02;
							swap = sound && !n.frames.empty() && (o.paused || n.frames.front().pts <= heard + 0.01);
							if (swap)
							{
								n.sounded = o.sounded;
								n.running = o.running;
								n.basePts = heard;
								n.remote = o.remote;		// an AirPlay speaker still has to play these
								n.sent = o.sent;
								n.cbPts = o.cbPts;
								n.cbAt = o.cbAt;
							}
						}
						swap |= jump;
						if (swap)
						{
							n.paused = o.paused;
							o.abort = true;
							current.swap(next);		// next is the old one now
						}
					}
				}
				if (failed || swap) dropNext();
				if (failed) nextAt = now + 4000;		// the sound goes on; try again
			}

			void drop(bool keepPicture)
			{
				dropNext();
				nextAt = 0;
				SessionPtr s;
				{
					std::lock_guard<std::mutex> l(currentLock);
					s.swap(current);
				}
				if (!keepPicture) av_frame_free(&shownFrame);
				if (s) retire(s);
			}

			void reap()
			{
				for (auto it = old.begin(); it != old.end();)
					if ((*it)->done) { (*it)->thread.join(); it = old.erase(it); }
					else ++it;
			}

			void cut() override
			{
				std::lock_guard<std::mutex> c(currentLock);		// see fill
				if (!current) return;
				std::lock_guard<std::mutex> l(current->m);
				current->cut(nowMs());
			}

			// SDL의 소리 스레드
			void fill(int16_t* out, int n) override
			{
				std::lock_guard<std::mutex> c(currentLock);		// held to the end, so that takeOver finds a whole number of blocks played
				if (!current) return;
				Session& s = *current;
				std::lock_guard<std::mutex> l(s.m);
				if (s.abort || !s.haveA) return;
				int64_t now = nowMs();
				if (s.paused) { s.running = false; return; }
				if (s.running)
				{
					if (int(now - s.cbAt) > slowest) slowest = int(now - s.cbAt);
					if (int(s.count * 1000 / Rate) < least) least = int(s.count * 1000 / Rate);
				}
				if (s.shown && !std::isnan(s.dropUntil))
				{
					double skip = (s.dropUntil - (s.ringEnd - (double)s.count / Rate)) * Rate;
					size_t k = skip > 0 && skip < 15.0 * Rate ? std::min(s.count, (size_t)skip) : 0;
					bool all = k == s.count && skip > (double)k;
					if (k) { s.consume(k); s.cv.notify_all(); }
					if (k && all) return;		// more of it is still being decoded
					if (s.count) s.dropUntil = NAN;
				}
				if (!s.running)
				{
					if (!s.shown) return;	// 첫 그림과 함께 시작한다
					double need = s.sounded ? 1.0 : 0.3;
					if (s.count < need * Rate && !s.aEnd) return;
					if (!s.count) return;
					s.running = true;
				}
				int k = std::min<size_t>(n, s.count);
				s.cbPts = s.ringEnd - (double)s.count / Rate;
				s.cbAt = now;
				s.remote = speaker->heardAt();
				if (s.remote)
				{
					while (s.sent.size() > 1 && s.sent[1].at + speaker->late() <= now) s.sent.pop_front();
					s.sent.push_back({speaker->heardAt(), s.cbPts, k});
				}
				for (int i = 0; i < k * 2; i++)
				{
					int16_t v = s.ring[(s.head * 2 + i) % s.ring.size()];
					out[i] = v;
				}
				s.consume(k);
				if (k < n && !s.aEnd) gapCount++;
				if (k < n) s.running = false;	// 모자라면 1초를 모은 뒤 잇는다
				if (k) s.sounded = true;
				if (k && !s.haveV) s.lastShown = now;
				s.cv.notify_all();
			}

			std::atomic<int> gapCount{0}, slowest{0}, least{9999};
			std::string caFile;
			int maxHeight;
			mutable std::mutex currentLock;
			SessionPtr current;			// 바꾸는 것은 주 스레드뿐이다
			SessionPtr next;			// brings the video back, see switchVideo. Only the main thread uses these
			bool wantVideo = true;
			int64_t nextAt = 0, nextSeen = 0;	// when it was opened, or may be; when its first picture was there
			static constexpr double Lead = 2.5;	// about what it takes to open one
			std::list<SessionPtr> old;
			std::shared_ptr<Speaker> speaker;
			AVFrame* shownFrame = nullptr;
			Picture pic;
		};
	}

	std::unique_ptr<Player> makePlayer(const std::string& ca, int maxHeight, std::shared_ptr<Speaker> speaker)
	{
		return std::unique_ptr<Player>(new FfPlayer(ca, maxHeight, std::move(speaker)));
	}

	std::string findCaFile()
	{
		if (const char* e = getenv("LOT_RADIO_CA")) return e;
		for (const char* p : {"/etc/ssl/certs/ca-certificates.crt", "/etc/ssl/cert.pem", "/etc/pki/tls/certs/ca-bundle.crt"})
			if (access(p, R_OK) == 0) return p;
		return "";
	}
}
