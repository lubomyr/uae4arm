/*
 * uae4arm - video decoded by the host, shown in a window of the Amiga
 *
 * The HostPlay tool (amiga/HostPlay.s) opens a window on an RTG screen and
 * hands a buffer for its inside over through uaelib function 202. The host
 * puts each frame into that buffer, scaled to the window and in the screen's
 * own pixel format, and signals the tool, which blits it with
 * p96WritePixelArray(): the 68k only copies, and the layers clip the frame
 * where other windows lie over it.
 *
 * A thread of the host decodes a few frames ahead. Frames fall due by their
 * time stamps against emulated time, at the clock the sound keeps
 * (resampler.h). One that falls due before the tool took the last one
 * replaces it: a slow Amiga drops frames, it does not fall behind.
 *
 * The sound plays along with Paula's, as the MHI decoder's does (mhi.cpp):
 * its samples are taken at its own rate in emulated time, so picture and
 * sound keep together. When the decoder falls behind, the samples missed
 * are left out once they come, so that the sound does not lag.
 *
 * The decoding: FFmpeg's libraries on the Linux PC (HOSTVIDEO_FFMPEG), the
 * device's decoders through MediaCodec on Android (HOSTVIDEO_MEDIACODEC).
 * Pictures of the Amiga, IFF ILBM, it decodes itself on both.
 */

#include "sysconfig.h"
#include "sysdeps.h"

#include <vector>
#include <deque>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <memory>
#include <string>
#include <chrono>
#include <functional>
#include <unistd.h>

#include "options.h"
#include "memory-uae.h"
#include "newcpu.h"
#include "traps.h"
#include "filesys.h"
#include "autoconf.h"
#include "devices.h"
#include "audio.h"
#include "native2amiga_api.h"
#include "resampler.h"
#include "hostvideo.h"
#include "picasso96.h"

#ifdef HOSTVIDEO_FFMPEG
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
}
#endif
#ifdef HOSTVIDEO_MEDIACODEC
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkImageReader.h>
#include <android/native_window_jni.h>
#include <jni.h>
#include <dlfcn.h>
/* not through SDL_android.h, whose JavaVM clashes with jni.h's */
extern "C" JavaVM *SDL_ANDROID_JavaVM(void);
extern "C" void SDL_ANDROID_SetBrowserDownloadDir(const char *path);
#endif

#define HOSTVIDEO_PLAYERS 2

/* the calls of HostPlay */
#define HV_CMD_VERSION 0
#define HV_CMD_OPEN 1       /* task, signal mask, Lock of the file */
#define HV_CMD_CLOSE 2      /* handle */
#define HV_CMD_INFO 3       /* handle: width << 16 | height of the video */
#define HV_CMD_TARGET 4     /* handle, buffer, width << 16 | height, RGBFormat */
#define HV_CMD_FRAME 5      /* handle: HV_FRAME_... */
#define HV_CMD_PAUSE 6      /* handle: 1 when paused now */
#define HV_CMD_TIME 7       /* handle: the time played, in ms */
#define HV_CMD_DURATION 8   /* handle: the length of the video in ms, 0 when unknown */
#define HV_CMD_SEEK 9       /* handle, time in ms */
#define HV_CMD_DESCRIBE 10  /* handle, buffer, its size: "(width x height) (codec)" */
#define HV_CMD_OPENCOPY 11  /* task, signal mask: plays the copy made through
                               uaelib function 200 (4, 5) of a file the host
                               does not reach */

#define HV_CMD_MODE 12      /* handle, n, width << 16 | height of the Workbench:
                               the n-th size for a screen of its own, best
                               first, as width << 16 | height; 0 past the last.
                               Sizes of the device's proportions, the
                               Workbench's with HV_MODE_WB in n or when the
                               device's shape has none. With HV_MODE_MAX in
                               n the largest first, whatever the picture: the
                               same for every one */
#define HV_MODE_WB 0x80000000
#define HV_MODE_MAX 0x40000000
#define HV_CMD_FULLSCREEN 13 /* handle, 1 on a screen of its own, 0 in a window */

#define HV_CMD_OPENURL 14   /* task, signal mask, the address (Latin-1),
                               width << 16 | height: a web page, for
                               HostBrowser, the size of the window */
#define HV_CMD_POINTER 15   /* handle, 0 pressed 1 let go 2 moved 3 moved with
                               no button, x << 16 | y */
#define HV_CMD_SCROLL 16    /* handle, notches (up > 0), x << 16 | y */
#define HV_CMD_NAVIGATE 17  /* handle, 0 back 1 forward 2 reload */
#define HV_CMD_KEY 18       /* handle, a Latin-1 character or 0x100 + a raw
                               key code, Intuition's qualifiers */

#define HV_CMD_SCROLLINFO 19 /* handle, buffer for 6 longs: the scroll bars
                               up and down, then across - total, visible,
                               top - in units of up to 16 bits; 1 when they
                               changed since the last time */
#define HV_CMD_SCROLLTO 20  /* handle, 0 up and down 1 across, top in those units */
#define HV_CMD_SCROLLACROSS 21 /* handle, notches (right > 0), x << 16 | y */

#define HV_CMD_ADDRESS 22   /* handle, buffer, its size: the page's address
                               in Latin-1; 2 when it changed since the
                               last time, 1 when not */
#define HV_CMD_LOAD 23      /* handle, what was typed into the address
                               field (Latin-1): an address, or words to
                               search for */

#define HV_CMD_TOUCH 24     /* handle, 1: the left button as a finger, not a mouse */
#define HV_CMD_NATIVE 25    /* the size of RTG mode shown pixel for pixel:
                               width << 16 | height - the external
                               monitor's while the emulation is on it, else
                               the device's own */
#define HV_CMD_ZOOM 26      /* handle, per cent: the page drawn that much
                               larger, for a screen of the device's own size */
#define HV_CMD_OVERLAY 27   /* handle, 1 on / 0 off, the button held + 1 or 0:
                               the buttons back, forward and back to the
                               window, see-through over the top right of the
                               page on a screen of its own; gives their left
                               << 16 | their size, see overlay_place() */

#define HV_CMD_PACE 28      /* handle: 1 when the video did not keep up since
                               the last time - more than a tenth of its
                               frames dropped, or the emulation, the video's
                               clock, 15% behind real time - else 0 */
#define HV_CMD_SLOWER 29    /* handle, width << 16 | height of a screen of
                               its own on which the video could not keep
                               up: no larger one for videos, this session */

#define HV_CMD_CONTROLS 30  /* handle, 0 pressed 1 let go 2 moved 3 shown,
                               x << 16 | y: the bar of a video on a screen
                               of its own; gives back HV_CONTROLS_... */

#define HV_CMD_DEVICE 31    /* that of HV_CMD_NATIVE turned the way the screen
                               is held now; 0 when not known, as on the PC */

#define HV_API_VERSION 16    /* HV_CMD_DEVICE, for DTView */

/* what HV_CMD_CONTROLS gives back: what the tool does after */
#define HV_CONTROLS_NONE 0
#define HV_CONTROLS_PAUSE 1   /* pause, or play on - from the start at the end */
#define HV_CONTROLS_BACK 2    /* back to the window */
#define HV_CONTROLS_SEEKED 3  /* it went to another place: not at the end */

/* Where the buttons over the page go on a screen of w x h: three squares of
   the size *size, a fifth of it apart, a quarter of it from the top and the
   right; *left the left of the first. The tool works the same out of the
   left and the size. */
static void overlay_place(int w, int h, int *left, int *size)
{
	int s = h / 24;
	if (s < 24)
		s = 24;
	*size = s;
	*left = w - s / 4 - 3 * s - 2 * (s / 5);
}

/* what HV_CMD_OPEN gives back besides a handle */
#define HV_OPEN_BUSY 0
#define HV_OPEN_NOPATH 0xfffffffe   /* not on a folder drive */
#define HV_OPEN_CANNOT 0xffffffff   /* not a video the host plays */

/* what HV_CMD_FRAME gives back */
#define HV_FRAME_NONE 0
#define HV_FRAME_NEW 1
#define HV_FRAME_END 2

/* libraries/Picasso96.h */
#define RGBFB_R8G8B8 2
#define RGBFB_B8G8R8 3
#define RGBFB_R5G6B5PC 4
#define RGBFB_R5G5B5PC 5
#define RGBFB_A8R8G8B8 6
#define RGBFB_A8B8G8R8 7
#define RGBFB_R8G8B8A8 8
#define RGBFB_B8G8R8A8 9
#define RGBFB_R5G6B5 10
#define RGBFB_R5G5B5 11
#define RGBFB_B5G6R5PC 12
#define RGBFB_B5G5R5PC 13

/* Decoded frames waiting to fall due; more when the sound is short */
#define QUEUE_FRAMES 8
#define QUEUE_FRAMES_MAX 64

/* Decoded stereo samples waiting to be played: a power of two, so indexes
   wrap by mask. The decoder keeps half a second ready. */
#define AUDIO_FRAMES (1 << 17)

static int format_bpp(int format);

/* Black: all the formats have it as zeros. */
static void clear(uae_u8 *dst, int w, int h, int stride, int format)
{
	for (int y = 0; y < h; y++)
		memset(dst + (size_t)y * stride, 0, (size_t)w * format_bpp(format));
}

static int format_bpp(int format)
{
	switch (format) {
	case RGBFB_R5G6B5PC: case RGBFB_R5G5B5PC: case RGBFB_R5G6B5: case RGBFB_R5G5B5:
	case RGBFB_B5G6R5PC: case RGBFB_B5G5R5PC:
		return 2;
	case RGBFB_R8G8B8: case RGBFB_B8G8R8:
		return 3;
	case RGBFB_A8R8G8B8: case RGBFB_A8B8G8R8: case RGBFB_R8G8B8A8: case RGBFB_B8G8R8A8:
		return 4;
	}
	return 0;
}

/* Where the frames come from: one decoder of the host or another. */
class video_source {
public:
	virtual ~video_source() {}
	/* The size to show the video at. */
	int width, height;
	/* Its length in seconds, 0 when unknown, and what it is, for the title */
	double duration;
	char codec[32];
	/* Goes to t seconds from the start, in the background: the frames that
	   come after are of there. */
	virtual void seek(double t) = 0;
	/* Takes the latest frame due by t seconds from the start, and drops
	   those before it; false when none is new. */
	virtual bool take(double t) = 0;
	/* Puts the frame taken last into dst, at w x h in a Picasso96
	   RGBFormat, rows stride bytes apart; black before the first. */
	virtual void render(uae_u8 *dst, int w, int h, int stride, int format) = 0;
	/* All frames taken. */
	virtual bool ended() = 0;
	/* Frames dropped by take(), for the log. */
	int dropped;
	/* The rate of the sound, 0 for none. */
	int audio_rate;
	/* Takes up to n stereo samples, from the start of the video on;
	   fewer when the decoder is behind. */
	virtual int audio_read(uae_s16 (*out)[2], int n) = 0;

	/* A web page (HostBrowser) has more: */
	/* the window got w x h large inside */
	virtual void resize(int w, int h) {}
	/* the left mouse button: 0 pressed, 1 let go, 2 moved while pressed,
	   3 moved with no button */
	virtual void pointer(int action, int x, int y) {}
	/* the wheel, notches up when more than 0 */
	virtual void scroll(int notches, int x, int y) {}
	/* 0 back, 1 forward, 2 reload */
	virtual void navigate(int what) {}
	/* a key: a Latin-1 character, or 0x100 + a raw key code */
	virtual void key(int code, int qualifiers) {}
	/* the wheel across, notches right when more than 0 */
	virtual void scroll_across(int notches, int x, int y) {}
	/* the scroll bars: total, visible, top, up and down then across, as
	   propgclass takes them; true when they changed */
	virtual bool scroll_bars(uae_u32 bars[6]) { return false; }
	/* to where a scroll bar was dragged, in its units */
	virtual void scroll_to(bool across, uae_u32 top) {}
	/* the page's address, in Latin-1: as title() */
	virtual int address(char *text, size_t size) { return 0; }
	/* an address or words to search for, in Latin-1 */
	virtual void load(const char *text) {}
	/* the left button as a finger, not a mouse */
	virtual void set_touch(bool touch) {}
	/* the page drawn larger, in per cent */
	virtual void set_zoom(int percent) {}
	/* the buttons over the page: on, and the one held + 1 */
	virtual void set_overlay(bool on, int held) {}
	/* the title for the window, in Latin-1: 2 when it changed since the
	   last time, 1 when not, 0 for no title of its own */
	virtual int title(char *text, size_t size) { return 0; }
};

/* What the decoders share: a thread that decodes ahead into a queue of
   frames and a ring of sound, which the emulator's thread takes from. */
class decoding_source : public video_source {
public:
	void seek(double t);
	bool take(double t);
	bool ended();
	int audio_read(uae_s16 (*out)[2], int n);

protected:
	decoding_source() { dropped = 0; audio_rate = 0; duration = 0; codec[0] = 0; }
	~decoding_source() { delete[] audio; }
	/* Decodes a little; false at the end of the stream. */
	virtual bool decode_some() = 0;
	virtual void free_frame(void *f) = 0;
	/* Moves the reading to the key frame at or before pts and empties the
	   decoders; in the decoding thread. */
	virtual void seek_to(double pts) = 0;
	void start_thread();
	/* First thing in the destructor of a decoder, as the thread uses its
	   parts; frees the frames too. */
	void stop_thread();
	/* pts in seconds, below 0 for none */
	void queue_frame(double pts, void *f);
	size_t queued();
	/* The ring for the sound, at its rate. */
	void audio_open(int rate);
	/* Sound that starts after the picture waits, with silence; to be told
	   the time stamp of the first sound. */
	void audio_start(double pts);
	void audio_write(const uae_s16 *in, int n);

	/* the time stamp of the start of the video, below 0 until known */
	double start = -1;
	/* the frame shown, the emulator thread's own */
	void *current = NULL;

private:
	void decode_thread();
	bool want_more();
	void halt_thread();

	std::thread thread;
	std::mutex lock;
	std::condition_variable wake;
	bool stop = false;
	bool eof = false;
	bool running = false;
	struct frame { double pts; void *f; };
	std::deque<frame> queue;

	/* A seek the thread is yet to make: where to, as a time stamp and as
	   seconds from the start. Each seek starts a new generation; what the
	   thread decoded for an older one is left out. */
	double seek_pts = -1, seek_t = 0;
	std::atomic<unsigned int> generation{0};
	unsigned int thread_generation = 0;
	/* where the sound of the last seek starts in the ring: what lies
	   before it the emulator's side skips */
	std::atomic<unsigned int> audio_floor{0};

	bool audio_started = false;
	/* the time the sound in the ring starts at, and samples to leave out
	   of it yet */
	double audio_origin = 0;
	int audio_skip = 0;
	/* written by the decoder's thread, read by the emulator's */
	uae_s16 (*audio)[2] = NULL;
	std::atomic<unsigned int> audio_write_pos{0}, audio_read_pos{0};
};

void decoding_source::start_thread()
{
	running = true;
	thread = std::thread(&decoding_source::decode_thread, this);
}

void decoding_source::halt_thread()
{
	if (thread.joinable()) {
		{
			std::lock_guard<std::mutex> g(lock);
			stop = true;
		}
		wake.notify_all();
		thread.join();
	}
	stop = false;
}

void decoding_source::stop_thread()
{
	halt_thread();
	for (auto &q : queue)
		free_frame(q.f);
	queue.clear();
	if (current)
		free_frame(current);
	current = NULL;
}

void decoding_source::queue_frame(double pts, void *f)
{
	std::unique_lock<std::mutex> g(lock);
	if (thread_generation != generation) {
		free_frame(f);
		return;
	}
	/* without a time stamp, right after the one before */
	if (pts < 0)
		pts = queue.empty() ? 0 : queue.back().pts;
	if (start < 0)
		start = pts;
	queue.push_back({ pts, f });
}

/* The frame shown stays until one of the new place falls due. Finding the
   place can take a while in a large file, so the thread does it, and the
   emulation goes on meanwhile. */
void decoding_source::seek(double t)
{
	bool restart;
	{
		std::lock_guard<std::mutex> g(lock);
		seek_pts = (start >= 0 ? start : 0) + t;
		seek_t = t;
		generation++;
		for (auto &q : queue)
			free_frame(q.f);
		queue.clear();
		eof = false;
		restart = !running;
	}
	/* a thread that had come to the end of the file starts anew */
	if (restart) {
		halt_thread();
		start_thread();
	}
	wake.notify_all();
}

size_t decoding_source::queued()
{
	std::lock_guard<std::mutex> g(lock);
	return queue.size();
}

void decoding_source::audio_open(int rate)
{
	audio = new uae_s16[AUDIO_FRAMES][2];
	audio_rate = rate;
}

void decoding_source::audio_start(double pts)
{
	if (audio_started)
		return;
	audio_started = true;
	/* sound from before the start, or from before where a seek went to,
	   is left out */
	if (pts >= 0 && start >= 0) {
		int pad = (int)((pts - start - audio_origin) * audio_rate);
		if (pad > 0 && pad < AUDIO_FRAMES / 2)
			audio_write(NULL, pad);
		else if (pad < 0)
			audio_skip = -pad;
	}
}

void decoding_source::audio_write(const uae_s16 *in, int n)
{
	if (thread_generation != generation)
		return;
	if (audio_skip > 0) {
		int k = n < audio_skip ? n : audio_skip;
		audio_skip -= k;
		n -= k;
		if (in)
			in += k * 2;
	}
	unsigned int w = audio_write_pos.load(std::memory_order_relaxed);
	for (int i = 0; i < n; i++, w++) {
		audio[w & (AUDIO_FRAMES - 1)][0] = in ? in[i * 2] : 0;
		audio[w & (AUDIO_FRAMES - 1)][1] = in ? in[i * 2 + 1] : 0;
	}
	audio_write_pos.store(w, std::memory_order_release);
}

/* Whether to decode on: a few frames of the picture and half a second of
   sound ready, within what the queues hold. Called with the lock held. */
bool decoding_source::want_more()
{
	if (queue.size() >= QUEUE_FRAMES_MAX)
		return false;
	if (!audio)
		return queue.size() < QUEUE_FRAMES;
	unsigned int fill = audio_write_pos.load(std::memory_order_relaxed) -
		audio_read_pos.load(std::memory_order_acquire);
	if (fill > AUDIO_FRAMES - 16384)
		return false;
	return queue.size() < QUEUE_FRAMES || fill < (unsigned int)audio_rate / 2;
}

void decoding_source::decode_thread()
{
	for (;;) {
		double pts = -1, t = 0;
		{
			std::unique_lock<std::mutex> g(lock);
			/* the sound is used up without a word to here, so look again
			   now and then */
			wake.wait_for(g, std::chrono::milliseconds(10), [this] { return stop || seek_pts >= 0 || want_more(); });
			if (stop) {
				running = false;
				return;
			}
			if (seek_pts >= 0) {
				pts = seek_pts;
				t = seek_t;
				seek_pts = -1;
			} else if (!want_more()) {
				continue;
			}
			thread_generation = generation;
		}
		if (pts >= 0) {
			auto began = std::chrono::steady_clock::now();
			seek_to(pts);
			audio_started = false;
			audio_origin = t;
			audio_skip = 0;
			audio_floor.store(audio_write_pos.load(std::memory_order_relaxed), std::memory_order_release);
			write_log(_T("HostPlay: seek to %.1f s found in %d ms\n"), t,
				(int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count());
			continue;
		}
		if (!decode_some()) {
			std::lock_guard<std::mutex> g(lock);
			/* the end, unless a seek came meanwhile */
			if (seek_pts >= 0)
				continue;
			eof = true;
			running = false;
			return;
		}
	}
}

bool decoding_source::take(double t)
{
	void *latest = NULL;
	{
		std::lock_guard<std::mutex> g(lock);
		if (queue.empty())
			return false;
		while (!queue.empty() && queue.front().pts - start <= t) {
			if (latest) {
				free_frame(latest);
				dropped++;
			}
			latest = queue.front().f;
			queue.pop_front();
		}
	}
	if (!latest)
		return false;
	wake.notify_all();
	if (current)
		free_frame(current);
	current = latest;
	return true;
}

bool decoding_source::ended()
{
	std::lock_guard<std::mutex> g(lock);
	if (!eof || !queue.empty())
		return false;
	return !audio || audio_write_pos.load(std::memory_order_acquire) ==
		audio_read_pos.load(std::memory_order_relaxed);
}

int decoding_source::audio_read(uae_s16 (*out)[2], int n)
{
	if (!audio)
		return 0;
	unsigned int r = audio_read_pos.load(std::memory_order_relaxed);
	/* the sound from before the last seek goes */
	unsigned int floor = audio_floor.load(std::memory_order_acquire);
	if ((int)(floor - r) > 0)
		r = floor;
	unsigned int fill = audio_write_pos.load(std::memory_order_acquire) - r;
	if ((unsigned int)n > fill)
		n = fill;
	for (int i = 0; i < n; i++, r++) {
		out[i][0] = audio[r & (AUDIO_FRAMES - 1)][0];
		out[i][1] = audio[r & (AUDIO_FRAMES - 1)][1];
	}
	audio_read_pos.store(r, std::memory_order_release);
	return n;
}

#ifdef HOSTVIDEO_FFMPEG

static enum AVPixelFormat ffmpeg_format(int format)
{
	switch (format) {
	case RGBFB_R8G8B8: return AV_PIX_FMT_RGB24;
	case RGBFB_B8G8R8: return AV_PIX_FMT_BGR24;
	case RGBFB_R5G6B5PC: return AV_PIX_FMT_RGB565LE;
	case RGBFB_R5G5B5PC: return AV_PIX_FMT_RGB555LE;
	case RGBFB_A8R8G8B8: return AV_PIX_FMT_ARGB;
	case RGBFB_A8B8G8R8: return AV_PIX_FMT_ABGR;
	case RGBFB_R8G8B8A8: return AV_PIX_FMT_RGBA;
	case RGBFB_B8G8R8A8: return AV_PIX_FMT_BGRA;
	case RGBFB_R5G6B5: return AV_PIX_FMT_RGB565BE;
	case RGBFB_R5G5B5: return AV_PIX_FMT_RGB555BE;
	case RGBFB_B5G6R5PC: return AV_PIX_FMT_BGR565LE;
	case RGBFB_B5G5R5PC: return AV_PIX_FMT_BGR555LE;
	}
	return AV_PIX_FMT_NONE;
}

/* FFmpeg's libraries, on the Linux PC */
class ffmpeg_source : public decoding_source {
public:
	~ffmpeg_source();
	bool open(const char *path);
	void render(uae_u8 *dst, int w, int h, int stride, int format);

protected:
	bool decode_some();
	void free_frame(void *f) { AVFrame *a = (AVFrame *)f; av_frame_free(&a); }
	void seek_to(double pts);

private:
	bool open_audio();
	void queue_audio(AVFrame *f);

	AVFormatContext *fmt = NULL;
	AVCodecContext *dec = NULL;
	int stream = -1;
	double time_base = 0;
	SwsContext *sws = NULL;

	int audio_stream = -1;
	AVCodecContext *adec = NULL;
	double audio_time_base = 0;
	SwrContext *swr = NULL;
};

bool ffmpeg_source::open(const char *path)
{
	if (avformat_open_input(&fmt, path, NULL, NULL) < 0)
		return false;
	if (avformat_find_stream_info(fmt, NULL) < 0)
		return false;
	const AVCodec *codec = NULL;
	stream = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
	if (stream < 0 || !codec)
		return false;
	AVStream *st = fmt->streams[stream];
	dec = avcodec_alloc_context3(codec);
	if (!dec || avcodec_parameters_to_context(dec, st->codecpar) < 0)
		return false;
	dec->thread_count = 0;
	if (avcodec_open2(dec, codec, NULL) < 0)
		return false;
	time_base = av_q2d(st->time_base);
	if (st->start_time != AV_NOPTS_VALUE)
		start = st->start_time * time_base;
	if (!open_audio())
		write_log(_T("HostPlay: %s plays without sound\n"), path);
	width = dec->width;
	height = dec->height;
	/* pixels that are not square: wider or narrower to show */
	AVRational sar = av_guess_sample_aspect_ratio(fmt, st, NULL);
	if (sar.num > 0 && sar.den > 0 && sar.num != sar.den)
		width = (int)((double)width * sar.num / sar.den + 0.5);
	if (width <= 0 || height <= 0 || width > 0xffff || height > 0xffff)
		return false;
	if (fmt->duration != AV_NOPTS_VALUE && fmt->duration > 0)
		duration = (double)fmt->duration / AV_TIME_BASE;
	snprintf(this->codec, sizeof this->codec, "%s", codec->name);
	write_log(_T("HostPlay: %s, %s %dx%d, %.1f s\n"), path, codec->name, width, height, duration);
	start_thread();
	return true;
}

void ffmpeg_source::seek_to(double pts)
{
	av_seek_frame(fmt, -1, (int64_t)(pts * AV_TIME_BASE), AVSEEK_FLAG_BACKWARD);
	avcodec_flush_buffers(dec);
	if (adec)
		avcodec_flush_buffers(adec);
}

/* The sound that goes with the picture, as 16-bit stereo at its own rate */
bool ffmpeg_source::open_audio()
{
	const AVCodec *codec = NULL;
	audio_stream = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, stream, &codec, 0);
	if (audio_stream < 0 || !codec)
		return false;
	AVStream *st = fmt->streams[audio_stream];
	adec = avcodec_alloc_context3(codec);
	if (!adec || avcodec_parameters_to_context(adec, st->codecpar) < 0 || avcodec_open2(adec, codec, NULL) < 0) {
		audio_stream = -1;
		return false;
	}
	AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
	if (swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_S16, adec->sample_rate,
			&adec->ch_layout, adec->sample_fmt, adec->sample_rate, 0, NULL) < 0 || swr_init(swr) < 0) {
		audio_stream = -1;
		return false;
	}
	audio_time_base = av_q2d(st->time_base);
	/* the earlier of the two starts is the start of the video */
	if (st->start_time != AV_NOPTS_VALUE) {
		double t = st->start_time * audio_time_base;
		if (start < 0 || t < start)
			start = t;
	}
	audio_open(adec->sample_rate);
	write_log(_T("HostPlay: sound %s, %d Hz\n"), codec->name, audio_rate);
	return true;
}

ffmpeg_source::~ffmpeg_source()
{
	stop_thread();
	swr_free(&swr);
	avcodec_free_context(&adec);
	sws_freeContext(sws);
	avcodec_free_context(&dec);
	avformat_close_input(&fmt);
}

void ffmpeg_source::queue_audio(AVFrame *f)
{
	int64_t ts = f->best_effort_timestamp;
	audio_start(ts == AV_NOPTS_VALUE ? -1 : ts * audio_time_base);
	/* the same rate in and out: as many samples, and a few it held back */
	int room = f->nb_samples + 64;
	std::vector<uae_s16> buf((size_t)room * 2);
	uint8_t *out = (uint8_t *)buf.data();
	int got = swr_convert(swr, &out, room, (const uint8_t **)f->extended_data, f->nb_samples);
	if (got > 0)
		audio_write(buf.data(), got);
}

/* Reads and decodes until a frame or two came out, or the end. False at the
   end of the stream. */
bool ffmpeg_source::decode_some()
{
	AVPacket *pkt = av_packet_alloc();
	AVFrame *f = av_frame_alloc();
	bool more = true;
	bool got = false;
	while (!got && more) {
		int ret = av_read_frame(fmt, pkt);
		if (ret < 0) {
			/* the end: what the decoders still hold */
			avcodec_send_packet(dec, NULL);
			if (adec)
				avcodec_send_packet(adec, NULL);
			more = false;
		} else if (pkt->stream_index == stream) {
			avcodec_send_packet(dec, pkt);
		} else if (pkt->stream_index == audio_stream) {
			avcodec_send_packet(adec, pkt);
		}
		av_packet_unref(pkt);
		while (avcodec_receive_frame(dec, f) == 0) {
			int64_t ts = f->best_effort_timestamp;
			queue_frame(ts == AV_NOPTS_VALUE ? -1 : ts * time_base, av_frame_clone(f));
			av_frame_unref(f);
			got = true;
		}
		while (adec && avcodec_receive_frame(adec, f) == 0) {
			queue_audio(f);
			av_frame_unref(f);
			got = true;
		}
	}
	av_frame_free(&f);
	av_packet_free(&pkt);
	return more;
}

void ffmpeg_source::render(uae_u8 *dst, int w, int h, int stride, int format)
{
	AVFrame *cur = (AVFrame *)current;
	if (!cur) {
		clear(dst, w, h, stride, format);
		return;
	}
	enum AVPixelFormat out = ffmpeg_format(format);
	sws = sws_getCachedContext(sws, cur->width, cur->height, (enum AVPixelFormat)cur->format,
		w, h, out, SWS_BILINEAR, NULL, NULL, NULL);
	if (!sws)
		return;
	uint8_t *planes[4] = { dst, NULL, NULL, NULL };
	int strides[4] = { stride, 0, 0, 0 };
	sws_scale(sws, cur->data, cur->linesize, 0, cur->height, planes, strides);
}

#endif /* HOSTVIDEO_FFMPEG */

static inline void put_pixel(uae_u8 *p, int format, int r, int g, int b)
{
	uae_u16 w;
	switch (format) {
	case RGBFB_R5G6B5PC:
		w = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
		p[0] = w; p[1] = w >> 8;
		break;
	case RGBFB_R5G5B5PC:
		w = ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3);
		p[0] = w; p[1] = w >> 8;
		break;
	case RGBFB_B5G6R5PC:
		w = ((b >> 3) << 11) | ((g >> 2) << 5) | (r >> 3);
		p[0] = w; p[1] = w >> 8;
		break;
	case RGBFB_B5G5R5PC:
		w = ((b >> 3) << 10) | ((g >> 3) << 5) | (r >> 3);
		p[0] = w; p[1] = w >> 8;
		break;
	case RGBFB_R5G6B5:
		w = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
		p[0] = w >> 8; p[1] = w;
		break;
	case RGBFB_R5G5B5:
		w = ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3);
		p[0] = w >> 8; p[1] = w;
		break;
	case RGBFB_R8G8B8:
		p[0] = r; p[1] = g; p[2] = b;
		break;
	case RGBFB_B8G8R8:
		p[0] = b; p[1] = g; p[2] = r;
		break;
	case RGBFB_A8R8G8B8:
		p[0] = 0xff; p[1] = r; p[2] = g; p[3] = b;
		break;
	case RGBFB_A8B8G8R8:
		p[0] = 0xff; p[1] = b; p[2] = g; p[3] = r;
		break;
	case RGBFB_R8G8B8A8:
		p[0] = r; p[1] = g; p[2] = b; p[3] = 0xff;
		break;
	case RGBFB_B8G8R8A8:
		p[0] = b; p[1] = g; p[2] = r; p[3] = 0xff;
		break;
	}
}

/* One picture, in memory: it falls due at once, and stays. */
class picture_source : public video_source {
public:
	picture_source() { dropped = 0; audio_rate = 0; duration = 0; codec[0] = 0; }
	bool take(double t) { if (taken) return false; taken = true; return true; }
	void render(uae_u8 *dst, int w, int h, int stride, int format);
	bool ended() { return false; }
	void seek(double t) { taken = false; }
	int audio_read(uae_s16 (*out)[2], int n) { return 0; }

protected:
	bool taken = false;
	int pw = 0, ph = 0;
	std::vector<uae_u8> rgba;
};

/* The picture scaled to w x h, bilinear, in a Picasso96 RGBFormat; what
   is see-through lies on black. */
void picture_source::render(uae_u8 *dst, int w, int h, int stride, int format)
{
	if (rgba.empty()) {
		clear(dst, w, h, stride, format);
		return;
	}
	int bpp = format_bpp(format);
	std::vector<int> xs(w), xf(w);
	for (int x = 0; x < w; x++) {
		int sx = (int)(((2 * x + 1) * (int64_t)pw * 128) / w) - 128;
		if (sx < 0)
			sx = 0;
		xs[x] = sx >> 8;
		xf[x] = sx & 255;
		if (xs[x] >= pw - 1) {
			xs[x] = pw - 1;
			xf[x] = 0;
		}
	}
	for (int y = 0; y < h; y++) {
		int sy = (int)(((2 * y + 1) * (int64_t)ph * 128) / h) - 128;
		if (sy < 0)
			sy = 0;
		int ys = sy >> 8, yf = sy & 255;
		if (ys >= ph - 1) {
			ys = ph - 1;
			yf = 0;
		}
		const uae_u8 *l0 = &rgba[(size_t)ys * pw * 4];
		const uae_u8 *l1 = yf ? l0 + (size_t)pw * 4 : l0;
		uae_u8 *p = dst + (size_t)y * stride;
		for (int x = 0; x < w; x++, p += bpp) {
			const uae_u8 *a = l0 + xs[x] * 4, *b = l1 + xs[x] * 4;
			int xw = xf[x], o = xw ? 4 : 0;
			int c[3];
			for (int k = 0; k < 3; k++) {
				int top = a[k] * (256 - xw) + a[k + o] * xw;
				int bot = b[k] * (256 - xw) + b[k + o] * xw;
				c[k] = (top * (256 - yf) + bot * yf) >> 16;
			}
			put_pixel(p, format, c[0], c[1], c[2]);
		}
	}
}

/* Pictures of the Amiga, which no decoder of the device knows: IFF ILBM with
   up to 8 planes, EHB, HAM6, HAM8, 24 and 32 planes, and the chunky PBM of
   Deluxe Paint. */

#define ILBM_MAX_FILE (64 * 1024 * 1024)
#define ILBM_MAX_PIXELS (64 * 1024 * 1024)
#define ILBM_CAMG_EHB 0x80
#define ILBM_CAMG_HAM 0x800

static inline uae_u32 ilbm_be32(const uae_u8 *p)
{
	return ((uae_u32)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

/* Unpacks BODY into rows of rowbytes each; what is missing stays 0. */
static void ilbm_body(const uae_u8 *in, size_t inlen, bool packed, uae_u8 *out, size_t outlen)
{
	if (!packed) {
		memcpy(out, in, inlen < outlen ? inlen : outlen);
		return;
	}
	size_t i = 0, o = 0;
	while (i < inlen && o < outlen) {
		int n = (signed char)in[i++];
		if (n >= 0) {
			size_t c = (size_t)n + 1;
			if (c > inlen - i)
				c = inlen - i;
			if (c > outlen - o)
				c = outlen - o;
			memcpy(out + o, in + i, c);
			i += (size_t)n + 1;
			o += c;
		} else if (n != -128) {
			if (i >= inlen)
				break;
			size_t c = (size_t)(1 - n);
			if (c > outlen - o)
				c = outlen - o;
			memset(out + o, in[i++], c);
			o += c;
		}
	}
}

/* Decodes the file data[0..len) into w x h RGBA. The picture's shape, from
   the aspect of its pixels, goes to shown_w x shown_h. */
static bool ilbm_decode(const uae_u8 *data, size_t len, std::vector<uae_u8> &rgba,
	int *pw, int *ph, int *shown_w, int *shown_h, char *kind, size_t kindsize, int depth = 0)
{
	if (len < 12 || memcmp(data, "FORM", 4))
		return false;
	bool pbm = !memcmp(data + 8, "PBM ", 4);
	if (!pbm && memcmp(data + 8, "ILBM", 4))
		return false;

	const uae_u8 *bmhd = NULL, *cmap = NULL, *body = NULL;
	size_t ncolors = 0, bodylen = 0;
	uae_u32 camg = 0;
	bool have_camg = false;
	size_t at = 12;
	while (at + 8 <= len) {
		const uae_u8 *id = data + at;
		size_t size = ilbm_be32(id + 4);
		const uae_u8 *chunk = id + 8;
		size_t left = len - at - 8;
		if (size > left)
			size = left;		/* cut short: as much as there is */
		if (!memcmp(id, "BMHD", 4) && size >= 20)
			bmhd = chunk;
		else if (!memcmp(id, "CMAP", 4)) {
			cmap = chunk;
			ncolors = size / 3;
		} else if (!memcmp(id, "CAMG", 4) && size >= 4) {
			camg = ilbm_be32(chunk);
			have_camg = true;
		} else if (!memcmp(id, "BODY", 4)) {
			body = chunk;
			bodylen = size;
		} else if (!memcmp(id, "FORM", 4) && !bmhd && size >= 12 && depth < 2) {
			/* a picture wrapped in another, as MUI's patterns are */
			return ilbm_decode(id, size + 8, rgba, pw, ph, shown_w, shown_h, kind, kindsize, depth + 1);
		}
		at += 8 + size + (size & 1);
	}
	if (!bmhd || !body)
		return false;

	int w = (bmhd[0] << 8) | bmhd[1], h = (bmhd[2] << 8) | bmhd[3];
	int planes = bmhd[8], masking = bmhd[9], compression = bmhd[10];
	int xaspect = bmhd[14], yaspect = bmhd[15];
	if (w <= 0 || h <= 0 || (int64_t)w * h > ILBM_MAX_PIXELS || compression > 1)
		return false;
	if (pbm ? planes != 8 && planes != 24 : !((planes >= 1 && planes <= 8) || planes == 24 || planes == 32))
		return false;

	/* the mask, an extra plane, is there only to be passed over */
	size_t planerow = (size_t)((w + 15) >> 4) * 2;
	size_t rowbytes = pbm ? (size_t)(((int64_t)w * planes / 8 + 1) & ~1)
		: planerow * (planes + (masking == 1 ? 1 : 0));
	std::vector<uae_u8> rows;
	rows.resize(rowbytes * h);
	ilbm_body(body, bodylen, compression == 1, rows.data(), rows.size());

	/* the colours; files from before colours had 8 bits hold 4 in the top */
	uae_u8 pal[256][3];
	memset(pal, 0, sizeof pal);
	int count = ncolors > 256 ? 256 : (int)ncolors;
	bool fours = count > 0;
	for (int i = 0; i < count * 3; i++)
		fours = fours && !(cmap[i] & 0x0f);
	for (int i = 0; i < count; i++) {
		for (int k = 0; k < 3; k++) {
			int v = cmap[i * 3 + k];
			pal[i][k] = fours ? v | (v >> 4) : v;
		}
	}
	if (!count && planes <= 8) {
		for (int i = 0; i < (1 << planes); i++)
			pal[i][0] = pal[i][1] = pal[i][2] = i * 255 / ((1 << planes) - 1);
	}

	bool ham = false, ehb = false;
	if (!pbm && planes <= 8) {
		/* a value with a monitor's number above the low 16 bits is an RTG
		   ModeID, whose bits mean nothing of HAM */
		if (have_camg && (camg >> 24) == 0) {
			ham = (camg & ILBM_CAMG_HAM) && (planes == 6 || planes == 8 || planes == 5 || planes == 7);
			ehb = (camg & ILBM_CAMG_EHB) && planes == 6;
		} else if (have_camg) {
		} else if (planes == 6) {
			/* an old file with no CAMG: the palette tells */
			ham = count == 16;
			ehb = count == 32;
		} else if (planes == 8) {
			ham = count == 64;
		}
	}
	if (ehb) {
		for (int i = 0; i < 32; i++) {
			for (int k = 0; k < 3; k++)
				pal[32 + i][k] = pal[i][k] >> 1;
		}
	}

	rgba.resize((size_t)w * h * 4);
	int hambits = planes > 6 ? 6 : 4;	/* the bits of a modified colour */
	for (int y = 0; y < h; y++) {
		const uae_u8 *row = rows.data() + rowbytes * y;
		uae_u8 *out = rgba.data() + (size_t)w * y * 4;
		int r = pal[0][0], g = pal[0][1], b = pal[0][2];
		for (int x = 0; x < w; x++, out += 4) {
			uae_u32 v = 0;
			if (pbm) {
				if (planes == 8) {
					v = row[x];
				} else {
					const uae_u8 *c = row + x * 3;
					v = c[0] | (c[1] << 8) | (c[2] << 16);
				}
			} else {
				int byte = x >> 3, bit = 7 - (x & 7);
				for (int p = 0; p < planes; p++)
					v |= (uae_u32)((row[planerow * p + byte] >> bit) & 1) << p;
			}
			if (planes > 8) {
				r = v & 255;
				g = (v >> 8) & 255;
				b = (v >> 16) & 255;
			} else if (ham) {
				int low = v & ((1 << hambits) - 1), mode = v >> hambits;
				int full = hambits == 4 ? low * 17 : (low << 2) | (low >> 4);
				switch (mode) {
				case 1: b = full; break;
				case 2: r = full; break;
				case 3: g = full; break;
				default:
					r = pal[low][0];
					g = pal[low][1];
					b = pal[low][2];
					break;
				}
			} else {
				r = pal[v][0];
				g = pal[v][1];
				b = pal[v][2];
			}
			out[0] = r;
			out[1] = g;
			out[2] = b;
			out[3] = 255;
		}
	}

	*pw = *shown_w = w;
	*ph = *shown_h = h;
	/* pixels that are not square come out taller or wider, never smaller;
	   an aspect of nonsense is left alone */
	if (xaspect && yaspect && xaspect * 4 >= yaspect && yaspect * 4 >= xaspect) {
		if (yaspect > xaspect)
			*shown_h = (int)((int64_t)h * yaspect / xaspect);
		else if (xaspect > yaspect)
			*shown_w = (int)((int64_t)w * xaspect / yaspect);
		if (*shown_w > 0xffff || *shown_h > 0xffff) {
			*shown_w = w;
			*shown_h = h;
		}
	}
	snprintf(kind, kindsize, "%s", pbm ? "PBM" : ham ? (planes > 6 ? "HAM8" : "HAM6")
		: ehb ? "EHB" : "ILBM");
	return true;
}

class ilbm_source : public picture_source {
public:
	bool open(const char *path);
};

bool ilbm_source::open(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return false;
	uae_u8 head[12];
	bool ok = fread(head, 1, 12, f) == 12 && !memcmp(head, "FORM", 4) &&
		(!memcmp(head + 8, "ILBM", 4) || !memcmp(head + 8, "PBM ", 4));
	std::vector<uae_u8> file;
	if (ok) {
		fseek(f, 0, SEEK_END);
		long size = ftell(f);
		ok = size >= 12 && size <= ILBM_MAX_FILE;
		if (ok) {
			file.resize(size);
			fseek(f, 0, SEEK_SET);
			ok = fread(file.data(), 1, file.size(), f) == file.size();
		}
	}
	fclose(f);
	if (ok)
		ok = ilbm_decode(file.data(), file.size(), rgba, &pw, &ph, &width, &height, codec, sizeof codec);
	if (ok)
		write_log(_T("HostPlay: %s, %s %dx%d, shown at %dx%d\n"), path, codec, pw, ph, width, height);
	return ok;
}

#ifdef HOSTVIDEO_MEDIACODEC

/* One pixel in the screen's format, as it lies in the Amiga's memory: the
   PC formats are little endian words. */
static inline int clamp255(int v)
{
	return v < 0 ? 0 : (v > 255 ? 255 : v);
}

/* A decoded picture, 4:2:0: the luma plane, and the chroma in planes of
   their own or interleaved, as the decoder gave them. */
struct yuv_frame {
	int w, h;
	std::vector<uae_u8> y;
	std::vector<uae_u8> c;
	int u_off, v_off, c_stride, c_step;
};

/* Scales a picture to w x h in a Picasso96 RGBFormat: luma bilinear,
   chroma from the nearest sample. */
/* Threads that share out the rows of a frame to scale: a frame of a screen
   of the device's own size is millions of pixels, more than one core turns
   from YUV into RGB in a frame's time - and the emulation waits for it. Made
   on the first frame, one fewer than the cores, at most six; the emulation's
   thread does a part too. They wait for the next frame, never to end, so
   they are detached. */
class row_pool {
public:
	/* work(from, to) for the rows from..to-1 of rows, in parts at once */
	void run(int rows, const std::function<void(int, int)> &work)
	{
		if (!made) {
			made = true;
			int n = (int)std::thread::hardware_concurrency() - 1;
			if (n > 6)
				n = 6;
			for (int i = 0; i < n; i++)
				std::thread(&row_pool::loop, this).detach();
			workers = n > 0 ? n : 0;
		}
		int parts = workers + 1;
		if (parts == 1 || rows < 64) {
			work(0, rows);
			return;
		}
		{
			std::lock_guard<std::mutex> g(lock);
			job = &work;
			total = rows;
			count = parts;
			next = 1;
			left = parts - 1;
			generation++;
		}
		go.notify_all();
		work(0, rows / parts);
		std::unique_lock<std::mutex> g(lock);
		finished.wait(g, [this] { return left == 0; });
		job = NULL;
	}

private:
	void loop()
	{
		unsigned seen = 0;
		std::unique_lock<std::mutex> g(lock);
		for (;;) {
			go.wait(g, [&] { return generation != seen && job && next < count; });
			int k = next++;
			if (next >= count)
				seen = generation;
			const std::function<void(int, int)> *w = job;
			int rows = total, parts = count;
			g.unlock();
			(*w)((int)((int64_t)rows * k / parts), (int)((int64_t)rows * (k + 1) / parts));
			g.lock();
			if (--left == 0)
				finished.notify_one();
		}
	}

	bool made = false;
	int workers = 0;
	std::mutex lock;
	std::condition_variable go, finished;
	const std::function<void(int, int)> *job = NULL;
	int total = 0, count = 0, next = 0, left = 0;
	unsigned generation = 0;
};
static row_pool frame_rows;

static void yuv_render(const yuv_frame *f, uae_u8 *dst, int w, int h, int stride, int format, bool bt709, bool full_range)
{
	/* the colour matrix, in 1/1024 */
	int ky, kvr, kug, kvg, kub;
	if (bt709) {
		ky = full_range ? 1024 : 1192; kvr = 1836; kug = 218; kvg = 546; kub = 2163;
	} else {
		ky = full_range ? 1024 : 1192; kvr = 1634; kug = 401; kvg = 832; kub = 2066;
	}
	if (full_range) {
		/* the same matrix, without the scaling of the chroma */
		kvr = kvr * 1024 / 1170; kug = kug * 1024 / 1170;
		kvg = kvg * 1024 / 1170; kub = kub * 1024 / 1170;
	}
	int y0 = full_range ? 0 : 16;
	int bpp = format_bpp(format);
	std::vector<int> xs(w), xf(w);
	for (int x = 0; x < w; x++) {
		/* the sample under the middle of the pixel, in 1/256 */
		int sx = (int)(((2 * x + 1) * (int64_t)f->w * 128) / w) - 128;
		if (sx < 0)
			sx = 0;
		xs[x] = sx >> 8;
		xf[x] = sx & 255;
		if (xs[x] >= f->w - 1) {
			xs[x] = f->w - 1;
			xf[x] = 0;
		}
	}
	/* the rows, shared out among the threads */
	frame_rows.run(h, [&](int from, int to) {
	for (int y = from; y < to; y++) {
		int sy = (int)(((2 * y + 1) * (int64_t)f->h * 128) / h) - 128;
		if (sy < 0)
			sy = 0;
		int ys = sy >> 8, yf = sy & 255;
		if (ys >= f->h - 1) {
			ys = f->h - 1;
			yf = 0;
		}
		const uae_u8 *l0 = &f->y[(size_t)ys * f->w];
		const uae_u8 *l1 = yf ? l0 + f->w : l0;
		const uae_u8 *cl = &f->c[(size_t)(ys / 2) * f->c_stride];
		uae_u8 *p = dst + (size_t)y * stride;
		for (int x = 0; x < w; x++, p += bpp) {
			int xi = xs[x], xw = xf[x];
			int xi1 = xw ? xi + 1 : xi;
			int top = l0[xi] * (256 - xw) + l0[xi1] * xw;
			int bot = l1[xi] * (256 - xw) + l1[xi1] * xw;
			int lum = ((top * (256 - yf) + bot * yf) >> 16) - y0;
			const uae_u8 *c = cl + (xi / 2) * f->c_step;
			int u = c[f->u_off] - 128, v = c[f->v_off] - 128;
			int yy = lum * ky;
			put_pixel(p, format,
				clamp255((yy + kvr * v) >> 10),
				clamp255((yy - kug * u - kvg * v) >> 10),
				clamp255((yy + kub * u) >> 10));
		}
	}
	});
}

/* A second reader of the file, which goes through it to the end in the
   background. Android's reader of a fragmented MP4 - what downloaders
   often save - finds a place by going through the fragments up to it, the
   first time: seconds for a long video. Once this one went through them
   all, it takes over at the next seek, and seeks are quick from then on.
   Shared with its thread, which outlives a player that closes meanwhile. */
struct scout_reader {
	std::mutex lock;
	bool ready = false, abandoned = false;
	int fd = -1;
	AMediaExtractor *ex = NULL;
};

static void scout_run(std::shared_ptr<scout_reader> sc, std::string path, int vtrack, int atrack, int64_t end_us)
{
	auto began = std::chrono::steady_clock::now();
	int fd = ::open(path.c_str(), O_RDONLY);
	struct stat st;
	AMediaExtractor *ex = NULL;
	if (fd >= 0 && fstat(fd, &st) == 0) {
		ex = AMediaExtractor_new();
		if (ex && AMediaExtractor_setDataSourceFd(ex, fd, 0, st.st_size) == AMEDIA_OK) {
			AMediaExtractor_selectTrack(ex, vtrack);
			if (atrack >= 0)
				AMediaExtractor_selectTrack(ex, atrack);
			AMediaExtractor_seekTo(ex, end_us, AMEDIAEXTRACTOR_SEEK_PREVIOUS_SYNC);
		} else if (ex) {
			AMediaExtractor_delete(ex);
			ex = NULL;
		}
	}
	std::lock_guard<std::mutex> g(sc->lock);
	if (ex && !sc->abandoned) {
		sc->ex = ex;
		sc->fd = fd;
		sc->ready = true;
		write_log(_T("HostPlay: went through the file in %d ms\n"),
			(int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count());
		return;
	}
	if (ex)
		AMediaExtractor_delete(ex);
	if (fd >= 0)
		close(fd);
}

/* MediaCodec's colour formats */
#define COLOR_YUV420_PLANAR 19
#define COLOR_YUV420_SEMIPLANAR 21
#define COLOR_YUV420_FLEXIBLE 0x7f420888
#define COLOR_QCOM_SEMIPLANAR_32M 0x7fa30c04

/* The device's decoders through MediaCodec, on Android: in hardware where
   the device has them. */
class mediacodec_source : public decoding_source {
public:
	~mediacodec_source();
	bool open(const char *path);
	void render(uae_u8 *dst, int w, int h, int stride, int format);

protected:
	bool decode_some();
	void free_frame(void *f) { delete (yuv_frame *)f; }
	void seek_to(double pts);

private:
	bool feed();
	bool drain_video();
	bool drain_audio();
	void video_format();

	int fd = -1;
	AMediaExtractor *ex = NULL;
	std::shared_ptr<scout_reader> scout;
	AMediaCodec *vcodec = NULL, *acodec = NULL;
	int vtrack = -1, atrack = -1;
	bool input_done = false, veos_sent = false, aeos_sent = false;
	bool video_done = false, audio_done = false;

	/* the decoder's pictures; with the flexible colour format, whether they
	   are planar, as from Google's software decoders, or NV12 */
	int pic_w = 0, pic_h = 0, stride = 0, slice_height = 0, color = 0;
	bool flexible_planar = false;
	int crop_left = 0, crop_top = 0, crop_right = -1, crop_bottom = -1;
	bool bt709 = false, full_range = false;

	int achannels = 2;
	bool afloat = false;
	std::vector<uae_s16> abuf;
};

bool mediacodec_source::open(const char *path)
{
	fd = ::open(path, O_RDONLY);
	if (fd < 0)
		return false;
	struct stat st;
	if (fstat(fd, &st) < 0)
		return false;
	ex = AMediaExtractor_new();
	if (!ex || AMediaExtractor_setDataSourceFd(ex, fd, 0, st.st_size) != AMEDIA_OK)
		return false;
	AMediaFormat *vfmt = NULL, *afmt = NULL;
	const char *vmime = NULL, *amime = NULL;
	size_t tracks = AMediaExtractor_getTrackCount(ex);
	for (size_t i = 0; i < tracks; i++) {
		AMediaFormat *f = AMediaExtractor_getTrackFormat(ex, i);
		const char *mime = NULL;
		if (f && AMediaFormat_getString(f, AMEDIAFORMAT_KEY_MIME, &mime)) {
			if (vtrack < 0 && !strncmp(mime, "video/", 6)) {
				vtrack = (int)i;
				vfmt = f;
				vmime = mime;
				continue;
			}
			if (atrack < 0 && !strncmp(mime, "audio/", 6)) {
				atrack = (int)i;
				afmt = f;
				amime = mime;
				continue;
			}
		}
		if (f)
			AMediaFormat_delete(f);
	}
	bool ok = false;
	if (vtrack >= 0) {
		int32_t w = 0, h = 0, sw = 0, sh = 0;
		AMediaFormat_getInt32(vfmt, AMEDIAFORMAT_KEY_WIDTH, &w);
		AMediaFormat_getInt32(vfmt, AMEDIAFORMAT_KEY_HEIGHT, &h);
		width = w;
		height = h;
		/* pixels that are not square: wider or narrower to show */
		if (AMediaFormat_getInt32(vfmt, "sar-width", &sw) && AMediaFormat_getInt32(vfmt, "sar-height", &sh) &&
				sw > 0 && sh > 0 && sw != sh)
			width = (int)((double)w * sw / sh + 0.5);
		int64_t us = 0;
		if (AMediaFormat_getInt64(vfmt, AMEDIAFORMAT_KEY_DURATION, &us) && us > 0)
			duration = us / 1000000.0;
		snprintf(codec, sizeof codec, "%s", vmime + 6);
		vcodec = AMediaCodec_createDecoderByType(vmime);
		/* pictures in memory, in one of the YUV 4:2:0 layouts */
		AMediaFormat_setInt32(vfmt, AMEDIAFORMAT_KEY_COLOR_FORMAT, COLOR_YUV420_FLEXIBLE);
		if (vcodec && AMediaCodec_configure(vcodec, vfmt, NULL, NULL, 0) == AMEDIA_OK &&
				AMediaCodec_start(vcodec) == AMEDIA_OK) {
			AMediaExtractor_selectTrack(ex, vtrack);
			/* The decoder's name, from Android 9 on: the hardware ones put the
			   flexible format out as NV12, Google's software ones planar. */
			typedef media_status_t (*getname_t)(AMediaCodec *, char **);
			typedef void (*releasename_t)(AMediaCodec *, char *);
			getname_t getname = (getname_t)dlsym(RTLD_DEFAULT, "AMediaCodec_getName");
			releasename_t releasename = (releasename_t)dlsym(RTLD_DEFAULT, "AMediaCodec_releaseName");
			char *name = NULL;
			if (getname && getname(vcodec, &name) == AMEDIA_OK && name) {
				flexible_planar = !strncmp(name, "c2.android.", 11) || !strncmp(name, "OMX.google.", 11);
				write_log(_T("HostPlay: %s, %s %dx%d, decoder %s\n"), path, vmime, width, height, name);
				if (releasename)
					releasename(vcodec, name);
			} else {
				write_log(_T("HostPlay: %s, %s %dx%d\n"), path, vmime, width, height);
			}
			ok = true;
		} else {
			write_log(_T("HostPlay: no decoder for %s\n"), vmime);
		}
	}
	if (ok && atrack >= 0) {
		acodec = AMediaCodec_createDecoderByType(amime);
		if (acodec && AMediaCodec_configure(acodec, afmt, NULL, NULL, 0) == AMEDIA_OK &&
				AMediaCodec_start(acodec) == AMEDIA_OK) {
			AMediaExtractor_selectTrack(ex, atrack);
		} else {
			write_log(_T("HostPlay: no decoder for %s, plays without sound\n"), amime);
			if (acodec)
				AMediaCodec_delete(acodec);
			acodec = NULL;
		}
	}
	if (vfmt)
		AMediaFormat_delete(vfmt);
	if (afmt)
		AMediaFormat_delete(afmt);
	if (!ok || width <= 0 || height <= 0 || width > 16384 || height > 16384)
		return false;
	/* The rate of the sound comes with the decoder's first output, which can
	   differ from the file's: decoded up to there before the player starts
	   its clock. */
	for (int i = 0; i < 500 && acodec && !audio_rate && !audio_done && queued() < QUEUE_FRAMES_MAX; i++) {
		if (!decode_some())
			break;
	}
	/* A decoder that takes the track does not always decode it - Android's
	   for MPEG-2 takes an MPEG-1 one and puts out nothing: no picture in two
	   seconds, and the file does not play */
	auto began = std::chrono::steady_clock::now();
	while (!queued() && !video_done && std::chrono::steady_clock::now() - began < std::chrono::seconds(2)) {
		if (!decode_some())
			break;
	}
	if (!queued()) {
		write_log(_T("HostPlay: %s: no picture came out of the decoder\n"), path);
		return false;
	}
	if (acodec && !audio_rate)
		write_log(_T("HostPlay: no sound came out\n"));
	start_thread();
	if (duration > 0) {
		scout = std::make_shared<scout_reader>();
		std::thread(scout_run, scout, std::string(path), vtrack, acodec ? atrack : -1, (int64_t)(duration * 1000000)).detach();
	}
	return true;
}

mediacodec_source::~mediacodec_source()
{
	stop_thread();
	if (scout) {
		std::lock_guard<std::mutex> g(scout->lock);
		scout->abandoned = true;
		if (scout->ex)
			AMediaExtractor_delete(scout->ex);
		if (scout->fd >= 0)
			close(scout->fd);
		scout->ex = NULL;
		scout->fd = -1;
	}
	if (vcodec) {
		AMediaCodec_stop(vcodec);
		AMediaCodec_delete(vcodec);
	}
	if (acodec) {
		AMediaCodec_stop(acodec);
		AMediaCodec_delete(acodec);
	}
	if (ex)
		AMediaExtractor_delete(ex);
	if (fd >= 0)
		close(fd);
}

/* Gives a decoder the next piece of the file; false when it has no room. */
bool mediacodec_source::feed()
{
	if (input_done) {
		/* the end of the stream, for each decoder once */
		if (!veos_sent) {
			ssize_t i = AMediaCodec_dequeueInputBuffer(vcodec, 2000);
			if (i >= 0) {
				AMediaCodec_queueInputBuffer(vcodec, i, 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
				veos_sent = true;
			}
		}
		if (acodec && !aeos_sent) {
			ssize_t i = AMediaCodec_dequeueInputBuffer(acodec, 2000);
			if (i >= 0) {
				AMediaCodec_queueInputBuffer(acodec, i, 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
				aeos_sent = true;
			}
		}
		return false;
	}
	int track = AMediaExtractor_getSampleTrackIndex(ex);
	if (track < 0) {
		input_done = true;
		return true;
	}
	AMediaCodec *codec = track == vtrack ? vcodec : (track == atrack ? acodec : NULL);
	if (!codec) {
		AMediaExtractor_advance(ex);
		return true;
	}
	ssize_t i = AMediaCodec_dequeueInputBuffer(codec, 2000);
	if (i < 0)
		return false;
	size_t size;
	uint8_t *buf = AMediaCodec_getInputBuffer(codec, i, &size);
	ssize_t n = AMediaExtractor_readSampleData(ex, buf, size);
	int64_t pts = AMediaExtractor_getSampleTime(ex);
	AMediaCodec_queueInputBuffer(codec, i, 0, n < 0 ? 0 : n, pts < 0 ? 0 : pts, 0);
	AMediaExtractor_advance(ex);
	return true;
}

void mediacodec_source::seek_to(double pts)
{
	if (scout) {
		std::lock_guard<std::mutex> g(scout->lock);
		if (scout->ready) {
			/* the reader that went through the file takes over */
			AMediaExtractor_delete(ex);
			close(fd);
			ex = scout->ex;
			fd = scout->fd;
			scout->ex = NULL;
			scout->fd = -1;
			scout->ready = false;
		}
	}
	AMediaExtractor_seekTo(ex, (int64_t)(pts * 1000000), AMEDIAEXTRACTOR_SEEK_PREVIOUS_SYNC);
	AMediaCodec_flush(vcodec);
	if (acodec)
		AMediaCodec_flush(acodec);
	input_done = veos_sent = aeos_sent = false;
	video_done = audio_done = false;
}

void mediacodec_source::video_format()
{
	AMediaFormat *f = AMediaCodec_getOutputFormat(vcodec);
	if (!f)
		return;
	AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_WIDTH, &pic_w);
	AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_HEIGHT, &pic_h);
	stride = pic_w;
	slice_height = pic_h;
	AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_STRIDE, &stride);
	AMediaFormat_getInt32(f, "slice-height", &slice_height);
	AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_COLOR_FORMAT, &color);
	crop_left = crop_top = 0;
	crop_right = pic_w - 1;
	crop_bottom = pic_h - 1;
	AMediaFormat_getInt32(f, "crop-left", &crop_left);
	AMediaFormat_getInt32(f, "crop-top", &crop_top);
	AMediaFormat_getInt32(f, "crop-right", &crop_right);
	AMediaFormat_getInt32(f, "crop-bottom", &crop_bottom);
	int32_t standard = 0, range = 0;
	/* without word of it, HD is BT.709 and the rest BT.601 */
	bt709 = pic_h >= 720;
	if (AMediaFormat_getInt32(f, "color-standard", &standard))
		bt709 = standard == 1;
	full_range = AMediaFormat_getInt32(f, "color-range", &range) && range == 1;
	if (stride < pic_w)
		stride = pic_w;
	if (slice_height < pic_h)
		slice_height = pic_h;
	write_log(_T("HostPlay: pictures %dx%d, colour format %x, stride %d, slice height %d, crop %d,%d-%d,%d\n"),
		pic_w, pic_h, color, stride, slice_height, crop_left, crop_top, crop_right, crop_bottom);
	AMediaFormat_delete(f);
}

/* Takes a picture out of the video decoder, if one is there. */
bool mediacodec_source::drain_video()
{
	AMediaCodecBufferInfo info;
	ssize_t i = AMediaCodec_dequeueOutputBuffer(vcodec, &info, 0);
	if (i == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
		video_format();
		return true;
	}
	if (i < 0)
		return false;
	if (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM)
		video_done = true;
	size_t size;
	uint8_t *buf = AMediaCodec_getOutputBuffer(vcodec, i, &size);
	if (!pic_w)
		video_format();
	int w = crop_right - crop_left + 1, h = crop_bottom - crop_top + 1;
	if (buf && info.size > 0 && w > 1 && h > 1) {
		buf += info.offset;
		/* where the chroma lies */
		int rows = slice_height;
		if (color == COLOR_QCOM_SEMIPLANAR_32M)
			rows = (rows + 31) & ~31;
		bool planar = color == COLOR_YUV420_PLANAR || (color == COLOR_YUV420_FLEXIBLE && flexible_planar);
		size_t c_base = (size_t)stride * rows;
		int c_stride = planar ? stride / 2 : stride;
		size_t c_size = (size_t)c_stride * ((rows + 1) / 2);
		size_t need = c_base + (planar ? 2 * c_size : c_size);
		if (need <= (size_t)info.size) {
			yuv_frame *fr = new yuv_frame;
			fr->w = w & ~1;
			fr->h = h & ~1;
			fr->y.resize((size_t)fr->w * fr->h);
			for (int y = 0; y < fr->h; y++)
				memcpy(&fr->y[(size_t)y * fr->w], buf + (size_t)(crop_top + y) * stride + crop_left, fr->w);
			int cw = fr->w / 2, ch = fr->h / 2;
			if (planar) {
				/* U and V planes of their own: both go side by side */
				fr->c_stride = cw * 2;
				fr->c_step = 1;
				fr->u_off = 0;
				fr->v_off = cw;
				fr->c.resize((size_t)fr->c_stride * ch);
				for (int y = 0; y < ch; y++) {
					size_t row = (size_t)(crop_top / 2 + y) * c_stride + crop_left / 2;
					memcpy(&fr->c[(size_t)y * fr->c_stride], buf + c_base + row, cw);
					memcpy(&fr->c[(size_t)y * fr->c_stride + cw], buf + c_base + c_size + row, cw);
				}
			} else {
				/* U and V interleaved, NV12 */
				fr->c_stride = cw * 2;
				fr->c_step = 2;
				fr->u_off = 0;
				fr->v_off = 1;
				fr->c.resize((size_t)fr->c_stride * ch);
				for (int y = 0; y < ch; y++)
					memcpy(&fr->c[(size_t)y * fr->c_stride],
						buf + c_base + (size_t)(crop_top / 2 + y) * c_stride + (crop_left & ~1), cw * 2);
			}
			queue_frame(info.presentationTimeUs / 1000000.0, fr);
		}
	}
	AMediaCodec_releaseOutputBuffer(vcodec, i, false);
	return true;
}

/* Takes sound out of the audio decoder, if some is there. */
bool mediacodec_source::drain_audio()
{
	AMediaCodecBufferInfo info;
	ssize_t i = AMediaCodec_dequeueOutputBuffer(acodec, &info, 0);
	if (i == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
		AMediaFormat *f = AMediaCodec_getOutputFormat(acodec);
		if (f) {
			int32_t rate = 0, channels = 0, encoding = 2;
			AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_SAMPLE_RATE, &rate);
			AMediaFormat_getInt32(f, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &channels);
			AMediaFormat_getInt32(f, "pcm-encoding", &encoding);
			AMediaFormat_delete(f);
			if (channels > 0)
				achannels = channels;
			afloat = encoding == 4;
			if (!audio_rate && rate > 0) {
				audio_open(rate);
				write_log(_T("HostPlay: sound %d Hz, %d channels\n"), rate, achannels);
			}
		}
		return true;
	}
	if (i < 0)
		return false;
	if (info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM)
		audio_done = true;
	size_t size;
	uint8_t *buf = AMediaCodec_getOutputBuffer(acodec, i, &size);
	int bytes = afloat ? 4 : 2;
	int n = info.size / (bytes * achannels);
	if (buf && n > 0 && audio_rate) {
		buf += info.offset;
		audio_start(info.presentationTimeUs / 1000000.0);
		abuf.resize((size_t)n * 2);
		/* the first two channels, or the one twice */
		int right = achannels > 1 ? 1 : 0;
		for (int s = 0; s < n; s++) {
			if (afloat) {
				const float *in = (const float *)buf + (size_t)s * achannels;
				abuf[s * 2] = (uae_s16)clamp16((int)(in[0] * 32767.0f));
				abuf[s * 2 + 1] = (uae_s16)clamp16((int)(in[right] * 32767.0f));
			} else {
				const uae_s16 *in = (const uae_s16 *)buf + (size_t)s * achannels;
				abuf[s * 2] = in[0];
				abuf[s * 2 + 1] = in[right];
			}
		}
		audio_write(abuf.data(), n);
	}
	AMediaCodec_releaseOutputBuffer(acodec, i, false);
	return true;
}

/* Feeds and drains the decoders until something came out, or the end.
   False at the end of the stream. */
bool mediacodec_source::decode_some()
{
	for (int tries = 0; tries < 50; tries++) {
		bool fed = feed();
		bool got = false;
		while (!video_done && drain_video())
			got = true;
		while (acodec && !audio_done && drain_audio())
			got = true;
		if (video_done && (!acodec || audio_done))
			return false;
		if (got)
			return true;
		/* nowhere to put the next piece: the decoders are busy */
		if (!fed)
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	return true;
}

void mediacodec_source::render(uae_u8 *dst, int w, int h, int stride, int format)
{
	yuv_frame *f = (yuv_frame *)current;
	if (!f || f->w < 2 || f->h < 2) {
		clear(dst, w, h, stride, format);
		return;
	}
	yuv_render(f, dst, w, h, stride, format, bt709, full_range);
}

/* A still picture, for HostView: Android's own image decoder (AImageDecoder,
   Android 11 on) - JPEG, PNG, WebP, GIF, BMP, and HEIF and AVIF through
   the device's video decoders. Looked up at run time, as the app starts on
   older Androids too. */
struct AImageDecoder;
struct AImageDecoderHeaderInfo;
#define ANDROID_BITMAP_FORMAT_RGBA_8888 1
#define ANDROID_IMAGE_DECODER_SUCCESS 0

static struct {
	bool tried, found;
	int (*createFromFd)(int, AImageDecoder **);
	void (*del)(AImageDecoder *);
	const AImageDecoderHeaderInfo *(*getHeaderInfo)(const AImageDecoder *);
	int32_t (*getWidth)(const AImageDecoderHeaderInfo *);
	int32_t (*getHeight)(const AImageDecoderHeaderInfo *);
	const char *(*getMimeType)(const AImageDecoderHeaderInfo *);
	int (*setFormat)(AImageDecoder *, int32_t);
	int (*setTargetSize)(AImageDecoder *, int32_t, int32_t);
	size_t (*getMinimumStride)(AImageDecoder *);
	int (*decodeImage)(AImageDecoder *, void *, size_t, size_t);
} imagedecoder;

static bool find_imagedecoder(void)
{
	if (imagedecoder.tried)
		return imagedecoder.found;
	imagedecoder.tried = true;
	void *lib = dlopen("libjnigraphics.so", RTLD_NOW);
	if (!lib)
		return false;
#define FIND(f, name) *(void **)&imagedecoder.f = dlsym(lib, name)
	FIND(createFromFd, "AImageDecoder_createFromFd");
	FIND(del, "AImageDecoder_delete");
	FIND(getHeaderInfo, "AImageDecoder_getHeaderInfo");
	FIND(getWidth, "AImageDecoderHeaderInfo_getWidth");
	FIND(getHeight, "AImageDecoderHeaderInfo_getHeight");
	FIND(getMimeType, "AImageDecoderHeaderInfo_getMimeType");
	FIND(setFormat, "AImageDecoder_setAndroidBitmapFormat");
	FIND(setTargetSize, "AImageDecoder_setTargetSize");
	FIND(getMinimumStride, "AImageDecoder_getMinimumStride");
	FIND(decodeImage, "AImageDecoder_decodeImage");
#undef FIND
	imagedecoder.found = imagedecoder.createFromFd && imagedecoder.del && imagedecoder.getHeaderInfo &&
		imagedecoder.getWidth && imagedecoder.getHeight && imagedecoder.getMimeType &&
		imagedecoder.setFormat && imagedecoder.setTargetSize && imagedecoder.getMinimumStride &&
		imagedecoder.decodeImage;
	if (!imagedecoder.found)
		write_log(_T("HostPlay: no AImageDecoder, which Android 11 brought\n"));
	return imagedecoder.found;
}

/* Pictures larger than this, on their longer side, are decoded smaller:
   still more than a screen, without hundreds of MB for a photo. */
#define IMAGE_MAX_SIDE 2560

class image_source : public picture_source {
public:
	bool open(const char *path);
};

bool image_source::open(const char *path)
{
	if (!find_imagedecoder())
		return false;
	int fd = ::open(path, O_RDONLY);
	if (fd < 0)
		return false;
	AImageDecoder *dec = NULL;
	bool ok = imagedecoder.createFromFd(fd, &dec) == ANDROID_IMAGE_DECODER_SUCCESS && dec;
	if (ok) {
		const AImageDecoderHeaderInfo *info = imagedecoder.getHeaderInfo(dec);
		width = imagedecoder.getWidth(info);
		height = imagedecoder.getHeight(info);
		const char *mime = imagedecoder.getMimeType(info);
		snprintf(codec, sizeof codec, "%s", mime && !strncmp(mime, "image/", 6) ? mime + 6 : (mime ? mime : "?"));
		/* WBMP has no mark of its own: any file that begins with two zero
		   bytes passes for one - an MPEG one did, 1x7457 */
		if (mime && !strcmp(mime, "image/vnd.wap.wbmp"))
			ok = false;
		pw = width;
		ph = height;
		if (pw > IMAGE_MAX_SIDE || ph > IMAGE_MAX_SIDE) {
			if (pw >= ph) {
				ph = (int)((int64_t)ph * IMAGE_MAX_SIDE / pw);
				pw = IMAGE_MAX_SIDE;
			} else {
				pw = (int)((int64_t)pw * IMAGE_MAX_SIDE / ph);
				ph = IMAGE_MAX_SIDE;
			}
			if (pw < 1)
				pw = 1;
			if (ph < 1)
				ph = 1;
		}
		ok = ok && width > 0 && height > 0 && width <= 0xffff && height <= 0xffff &&
			imagedecoder.setFormat(dec, ANDROID_BITMAP_FORMAT_RGBA_8888) == ANDROID_IMAGE_DECODER_SUCCESS &&
			((pw == width && ph == height) || imagedecoder.setTargetSize(dec, pw, ph) == ANDROID_IMAGE_DECODER_SUCCESS);
	}
	if (ok) {
		size_t stride = imagedecoder.getMinimumStride(dec);
		std::vector<uae_u8> buf(stride * ph);
		ok = imagedecoder.decodeImage(dec, buf.data(), stride, buf.size()) == ANDROID_IMAGE_DECODER_SUCCESS;
		if (ok) {
			rgba.resize((size_t)pw * ph * 4);
			for (int y = 0; y < ph; y++)
				memcpy(&rgba[(size_t)y * pw * 4], &buf[(size_t)y * stride], (size_t)pw * 4);
			write_log(_T("HostPlay: %s, %s %dx%d, decoded at %dx%d\n"), path, codec, width, height, pw, ph);
		}
	}
	if (dec)
		imagedecoder.del(dec);
	close(fd);
	return ok;
}

/* A web page, for HostBrowser: a WebView of the wrapper (HostBrowser.java)
   lies on a display of its own that nobody sees, whose pictures come here
   through an AImageReader. The reader is Android 7's, its Surface for Java
   Android 8's: looked up at run time. */
static struct {
	bool tried, found;
	media_status_t (*make)(int32_t, int32_t, int32_t, int32_t, AImageReader **);
	void (*del)(AImageReader *);
	media_status_t (*getWindow)(AImageReader *, ANativeWindow **);
	media_status_t (*setListener)(AImageReader *, AImageReader_ImageListener *);
	media_status_t (*acquireLatest)(AImageReader *, AImage **);
	void (*imageDelete)(AImage *);
	media_status_t (*planeData)(const AImage *, int, uint8_t **, int *);
	media_status_t (*rowStride)(const AImage *, int, int32_t *);
	media_status_t (*imageWidth)(const AImage *, int32_t *);
	media_status_t (*imageHeight)(const AImage *, int32_t *);
	jobject (*toSurface)(JNIEnv *, ANativeWindow *);
} imagereader;

static bool find_imagereader(void)
{
	if (imagereader.tried)
		return imagereader.found;
	imagereader.tried = true;
	void *media = dlopen("libmediandk.so", RTLD_NOW);
	void *android = dlopen("libandroid.so", RTLD_NOW);
	if (!media || !android)
		return false;
#define FIND(lib, f, name) *(void **)&imagereader.f = dlsym(lib, name)
	FIND(media, make, "AImageReader_new");
	FIND(media, del, "AImageReader_delete");
	FIND(media, getWindow, "AImageReader_getWindow");
	FIND(media, setListener, "AImageReader_setImageListener");
	FIND(media, acquireLatest, "AImageReader_acquireLatestImage");
	FIND(media, imageDelete, "AImage_delete");
	FIND(media, planeData, "AImage_getPlaneData");
	FIND(media, rowStride, "AImage_getPlaneRowStride");
	FIND(media, imageWidth, "AImage_getWidth");
	FIND(media, imageHeight, "AImage_getHeight");
	FIND(android, toSurface, "ANativeWindow_toSurface");
#undef FIND
	imagereader.found = imagereader.make && imagereader.del && imagereader.getWindow &&
		imagereader.setListener && imagereader.acquireLatest && imagereader.imageDelete &&
		imagereader.planeData && imagereader.rowStride && imagereader.imageWidth &&
		imagereader.imageHeight && imagereader.toSurface;
	if (!imagereader.found)
		write_log(_T("HostBrowser: no AImageReader or ANativeWindow_toSurface, which Android 8 has\n"));
	return imagereader.found;
}

/* The Java side: the class HostBrowser of the app's package, and its
   methods */
static struct {
	bool tried;
	jclass cls;
	jmethodID open, resize, pointer, scroll, scrollAcross, scrollNumbers, scrollTo, navigate, key, title, address, load, setTouch, setZoom, close;
	jfieldID titleVersion, scrollVersion;
} hb;

/* The emulator's thread is Java's own; should it not be, it is attached
   for the call. */
class jni_env {
public:
	JNIEnv *env = NULL;
	jni_env()
	{
		vm = SDL_ANDROID_JavaVM();
		if (!vm)
			return;
		if (vm->GetEnv((void **)&env, JNI_VERSION_1_4) == JNI_EDETACHED) {
			if (vm->AttachCurrentThread(&env, NULL) != 0)
				env = NULL;
			else
				attached = true;
		}
	}
	~jni_env()
	{
		if (env && env->ExceptionCheck()) {
			env->ExceptionDescribe();
			env->ExceptionClear();
		}
		if (attached)
			vm->DetachCurrentThread();
	}
	/* a pending exception, now cleared */
	bool failed()
	{
		if (!env->ExceptionCheck())
			return false;
		env->ExceptionDescribe();
		env->ExceptionClear();
		return true;
	}
private:
	JavaVM *vm = NULL;
	bool attached = false;
};

/* The class through the app's class loader: FindClass on a thread Java did
   not start sees only Android's own. */
static bool find_hostbrowser(JNIEnv *env)
{
	if (hb.tried)
		return hb.cls != NULL;
	hb.tried = true;
	jclass at = env->FindClass("android/app/ActivityThread");
	jmethodID current = at ? env->GetStaticMethodID(at, "currentApplication", "()Landroid/app/Application;") : NULL;
	jobject app = current ? env->CallStaticObjectMethod(at, current) : NULL;
	if (env->ExceptionCheck() || !app) {
		env->ExceptionClear();
		return false;
	}
	jclass ctxcls = env->FindClass("android/content/Context");
	jmethodID getpkg = env->GetMethodID(ctxcls, "getPackageName", "()Ljava/lang/String;");
	jmethodID getloader = env->GetMethodID(ctxcls, "getClassLoader", "()Ljava/lang/ClassLoader;");
	jstring pkg = (jstring)env->CallObjectMethod(app, getpkg);
	jobject loader = env->CallObjectMethod(app, getloader);
	if (env->ExceptionCheck() || !pkg || !loader) {
		env->ExceptionClear();
		return false;
	}
	const char *p = env->GetStringUTFChars(pkg, NULL);
	std::string name = std::string(p) + ".HostBrowser";
	env->ReleaseStringUTFChars(pkg, p);
	jclass loadercls = env->FindClass("java/lang/ClassLoader");
	jmethodID loadclass = env->GetMethodID(loadercls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
	jstring jname = env->NewStringUTF(name.c_str());
	jclass cls = (jclass)env->CallObjectMethod(loader, loadclass, jname);
	if (env->ExceptionCheck() || !cls) {
		env->ExceptionClear();
		write_log(_T("HostBrowser: no class %s\n"), name.c_str());
		return false;
	}
	hb.open = env->GetStaticMethodID(cls, "open", "(Landroid/view/Surface;IIIILjava/lang/String;)Ljava/lang/Object;");
	hb.resize = env->GetMethodID(cls, "resize", "(II)V");
	hb.pointer = env->GetMethodID(cls, "pointer", "(III)V");
	hb.scroll = env->GetMethodID(cls, "scroll", "(III)V");
	hb.navigate = env->GetMethodID(cls, "navigate", "(I)V");
	hb.key = env->GetMethodID(cls, "key", "(II)V");
	hb.scrollAcross = env->GetMethodID(cls, "scrollAcross", "(III)V");
	hb.scrollNumbers = env->GetMethodID(cls, "scrollNumbers", "()[I");
	hb.scrollTo = env->GetMethodID(cls, "scrollTo", "(ZI)V");
	hb.titleVersion = env->GetFieldID(cls, "titleVersion", "I");
	hb.scrollVersion = env->GetFieldID(cls, "scrollVersion", "I");
	hb.title = env->GetMethodID(cls, "title", "()[B");
	hb.address = env->GetMethodID(cls, "address", "()[B");
	hb.load = env->GetMethodID(cls, "load", "(Ljava/lang/String;)V");
	hb.setTouch = env->GetMethodID(cls, "setTouch", "(Z)V");
	hb.setZoom = env->GetMethodID(cls, "setZoom", "(I)V");
	hb.close = env->GetMethodID(cls, "close", "()V");
	if (env->ExceptionCheck() || !hb.open || !hb.resize || !hb.pointer || !hb.scroll ||
		!hb.navigate || !hb.key || !hb.titleVersion || !hb.title || !hb.close ||
		!hb.scrollAcross || !hb.scrollNumbers || !hb.scrollTo || !hb.scrollVersion ||
		!hb.address || !hb.load || !hb.setTouch || !hb.setZoom) {
		env->ExceptionClear();
		write_log(_T("HostBrowser: %s lacks a method\n"), name.c_str());
		return false;
	}
	hb.cls = (jclass)env->NewGlobalRef(cls);
	return true;
}

/* Latin-1 into UTF-8, for Java */
static std::string latin1_utf8(const char *in)
{
	std::string u;
	for (const unsigned char *p = (const unsigned char *)in; *p; p++) {
		if (*p < 0x80) {
			u += (char)*p;
		} else {
			u += (char)(0xc0 | (*p >> 6));
			u += (char)(0x80 | (*p & 0x3f));
		}
	}
	return u;
}

/* What a method of the browser that gives bytes gives, with no control
   characters in it */
static std::string browser_bytes(jobject browser, jmethodID m)
{
	std::string t;
	jni_env j;
	if (j.env) {
		jbyteArray a = (jbyteArray)j.env->CallObjectMethod(browser, m);
		if (!j.failed() && a) {
			jsize n = j.env->GetArrayLength(a);
			t.resize(n);
			if (n)
				j.env->GetByteArrayRegion(a, 0, n, (jbyte *)&t[0]);
			j.env->DeleteLocalRef(a);
		}
	}
	for (char &c : t) {
		if ((unsigned char)c < 32)
			c = ' ';
	}
	return t;
}

class browser_source : public video_source {
public:
	browser_source() { dropped = 0; audio_rate = 0; duration = 0; snprintf(codec, sizeof codec, "web"); }
	~browser_source();
	bool open(const char *url, int w, int h);
	void seek(double t) {}
	bool take(double t);
	void render(uae_u8 *dst, int w, int h, int stride, int format);
	bool ended() { return false; }
	int audio_read(uae_s16 (*out)[2], int n) { return 0; }
	void resize(int w, int h);
	void pointer(int action, int x, int y);
	void scroll(int notches, int x, int y);
	void navigate(int what);
	void key(int code, int qualifiers);
	void scroll_across(int notches, int x, int y);
	bool scroll_bars(uae_u32 bars[6]);
	void scroll_to(bool across, uae_u32 top);
	int title(char *text, size_t size);
	int address(char *text, size_t size);
	void load(const char *text);
	void set_touch(bool touch);
	void set_zoom(int percent);
	void set_overlay(bool on, int held);

private:
	std::atomic<bool> overlay_on{false};
	std::atomic<int> overlay_held{0};
	void draw_overlay(uae_u8 *dst, int w, int h, int stride, int format);
	std::string last_address;
	bool address_told = false;
	/* the scroll bars told last, and the pixels of their units */
	uae_u32 bars_told[6] = { 0 };
	bool bars_were_told = false;
	int bar_scale[2] = { 1, 1 };
	int seen_scroll = 0;
	/* the title and the address are looked at now and then, for they can
	   change without a new picture */
	int polls = 0;
	int seen_version = 0;
	jobject browser = NULL;
	/* where the pictures come: the display, as large as the screen; the
	   page is in its top left corner, crop_w x crop_h */
	AImageReader *reader = NULL;
	std::atomic<int> crop_w{0}, crop_h{0};
	/* the latest picture, RGBA, taken from the reader on its own thread */
	std::mutex lock;
	std::vector<uae_u8> frame;
	int fw = 0, fh = 0;
	std::atomic<bool> fresh{false};
	/* going: the reader's callbacks leave its images alone; those under
	   way, which do not yet */
	std::atomic<bool> closing{false};
	std::atomic<int> callbacks{0};
	std::string last_title;
	bool title_told = false;

	AImageReader *make_reader(int w, int h);
	jobject surface_of(JNIEnv *env, AImageReader *r);
	static void image_came(void *context, AImageReader *r);
};

AImageReader *browser_source::make_reader(int w, int h)
{
	AImageReader *r = NULL;
	/* a few, so that the display does not wait on us */
	if (imagereader.make(w, h, AIMAGE_FORMAT_RGBA_8888, 3, &r) != AMEDIA_OK || !r) {
		write_log(_T("HostBrowser: no AImageReader of %dx%d\n"), w, h);
		return NULL;
	}
	AImageReader_ImageListener l = { this, image_came };
	imagereader.setListener(r, &l);
	return r;
}

jobject browser_source::surface_of(JNIEnv *env, AImageReader *r)
{
	ANativeWindow *win = NULL;
	if (imagereader.getWindow(r, &win) != AMEDIA_OK || !win)
		return NULL;
	return imagereader.toSurface(env, win);
}

/* On the reader's thread: the newest picture into frame */
void browser_source::image_came(void *context, AImageReader *r)
{
	browser_source *b = (browser_source *)context;
	/* AImageReader_delete() waits for its callbacks with its lock held,
	   which acquiring an image and deleting it take too */
	struct under_way {
		std::atomic<int> &n;
		under_way(std::atomic<int> &c) : n(c) { n++; }
		~under_way() { n--; }
	} counted(b->callbacks);
	if (b->closing)
		return;
	AImage *img = NULL;
	if (imagereader.acquireLatest(r, &img) != AMEDIA_OK || !img)
		return;
	{
		int32_t iw = 0, ih = 0, stride = 0;
		uint8_t *data = NULL;
		int len = 0;
		imagereader.imageWidth(img, &iw);
		imagereader.imageHeight(img, &ih);
		/* the page's part */
		int w = b->crop_w.load(), h = b->crop_h.load();
		if (w > iw)
			w = iw;
		if (h > ih)
			h = ih;
		if (imagereader.planeData(img, 0, &data, &len) == AMEDIA_OK && data &&
			imagereader.rowStride(img, 0, &stride) == AMEDIA_OK && w > 0 && h > 0 &&
			stride >= w * 4 && (int64_t)stride * (h - 1) + w * 4 <= len) {
			std::lock_guard<std::mutex> g(b->lock);
			b->frame.resize((size_t)w * h * 4);
			for (int y = 0; y < h; y++)
				memcpy(&b->frame[(size_t)y * w * 4], data + (size_t)y * stride, (size_t)w * 4);
			b->fw = w;
			b->fh = h;
			b->fresh = true;
		}
	}
	imagereader.imageDelete(img);
}

bool browser_source::open(const char *url, int w, int h)
{
	if (!find_imagereader())
		return false;
	jni_env j;
	if (!j.env || !find_hostbrowser(j.env))
		return false;
	width = w;
	height = h;
	crop_w = w;
	crop_h = h;
	/* the display as large as the RTG screen, which the window cannot
	   outgrow, or as a screen of the device's or the monitor's own size,
	   for the page on a screen of its own: the display keeps its size for
	   life */
	int dw = picasso96_state.Width > w ? picasso96_state.Width : w;
	int dh = picasso96_state.Height > h ? picasso96_state.Height : h;
	int nw, nh;
	rtg_native_size_max(&nw, &nh);
	if (nw > dw)
		dw = nw;
	if (nh > dh)
		dh = nh;
	AImageReader *r = make_reader(dw, dh);
	if (!r)
		return false;
	reader = r;
	jobject surface = surface_of(j.env, r);
	jstring jurl = j.env->NewStringUTF(latin1_utf8(url).c_str());
	jobject b = surface ? j.env->CallStaticObjectMethod(hb.cls, hb.open, surface, w, h, dw, dh, jurl) : NULL;
	if (j.failed() || !b) {
		write_log(_T("HostBrowser: the page does not open\n"));
		reader = NULL;
		imagereader.del(r);
		return false;
	}
	browser = j.env->NewGlobalRef(b);
	write_log(_T("HostBrowser: %s at %dx%d on a display of %dx%d\n"), url, w, h, dw, dh);
	return true;
}

browser_source::~browser_source()
{
	/* First the pictures stop: AImageReader_delete() holds the reader's
	   lock while it waits for the thread of its callbacks to end, and a
	   callback that acquires an image then waits for that lock - for ever,
	   and the emulation with it. The display goes on drawing into the
	   reader till Java gets to close it, so a callback comes nearly
	   always while a video plays. */
	closing = true;
	if (reader)
		imagereader.setListener(reader, NULL);
	/* one that began before, copying a picture, a moment at most */
	for (int i = 0; callbacks > 0 && i < 2000; i++)
		usleep(1000);
	if (browser) {
		jni_env j;
		if (j.env) {
			j.env->CallVoidMethod(browser, hb.close);
			j.failed();
			j.env->DeleteGlobalRef(browser);
		}
	}
	if (reader)
		imagereader.del(reader);
}

void browser_source::resize(int w, int h)
{
	if (w == width && h == height)
		return;
	width = w;
	height = h;
	crop_w = w;
	crop_h = h;
	jni_env j;
	if (j.env) {
		j.env->CallVoidMethod(browser, hb.resize, w, h);
		j.failed();
	}
}

/* The picture scaled to w x h, in a Picasso96 RGBFormat; the same size but
   for a moment after the window changed */
void browser_source::render(uae_u8 *dst, int w, int h, int stride, int format)
{
	std::lock_guard<std::mutex> g(lock);
	if (frame.empty()) {
		/* white, as a page starts */
		for (int y = 0; y < h; y++) {
			uae_u8 *d = dst + (size_t)y * stride;
			for (int x = 0; x < w; x++, d += format_bpp(format))
				put_pixel(d, format, 255, 255, 255);
		}
		return;
	}
	int bpp = format_bpp(format);
	for (int y = 0; y < h; y++) {
		const uae_u8 *row = &frame[(size_t)((int64_t)y * fh / h) * fw * 4];
		uae_u8 *d = dst + (size_t)y * stride;
		if (fw == w && format == RGBFB_R8G8B8A8) {
			memcpy(d, row, (size_t)w * 4);
			continue;
		}
		for (int x = 0; x < w; x++, d += bpp) {
			const uae_u8 *s = fw == w ? row + x * 4 : row + (size_t)((int64_t)x * fw / w) * 4;
			put_pixel(d, format, s[0], s[1], s[2]);
		}
	}
	if (overlay_on)
		draw_overlay(dst, w, h, stride, format);
}

void browser_source::pointer(int action, int x, int y)
{
	jni_env j;
	if (j.env) {
		j.env->CallVoidMethod(browser, hb.pointer, action, x, y);
		j.failed();
	}
}

void browser_source::scroll(int notches, int x, int y)
{
	jni_env j;
	if (j.env) {
		j.env->CallVoidMethod(browser, hb.scroll, notches, x, y);
		j.failed();
	}
}

/* A new picture; or the title changed, which a picture brings the tool
   to look at */
bool browser_source::take(double t)
{
	bool f = fresh.exchange(false);
	/* a few times a second, on the hsyncs */
	if (++polls >= 4096) {
		polls = 0;
		jni_env j;
		if (j.env) {
			int v = j.env->GetIntField(browser, hb.titleVersion);
			if (v != seen_version) {
				seen_version = v;
				f = true;
			}
			/* the scroll bars come with a picture too, but should the
			   numbers come after it */
			v = j.env->GetIntField(browser, hb.scrollVersion);
			if (v != seen_scroll) {
				seen_scroll = v;
				f = true;
			}
		}
	}
	return f;
}

void browser_source::scroll_across(int notches, int x, int y)
{
	jni_env j;
	if (j.env) {
		j.env->CallVoidMethod(browser, hb.scrollAcross, notches, x, y);
		j.failed();
	}
}

/* The page's pixels as propgclass takes them: its numbers are 16 bits in
   OS 3, so a long page counts in steps of a few pixels */
bool browser_source::scroll_bars(uae_u32 bars[6])
{
	int n[6] = { 0 };
	jni_env j;
	if (j.env) {
		jintArray a = (jintArray)j.env->CallObjectMethod(browser, hb.scrollNumbers);
		if (!j.failed() && a) {
			if (j.env->GetArrayLength(a) >= 6)
				j.env->GetIntArrayRegion(a, 0, 6, n);
			j.env->DeleteLocalRef(a);
		}
	}
	for (int axis = 0; axis < 2; axis++) {
		int range = n[axis * 3], extent = n[axis * 3 + 1], offset = n[axis * 3 + 2];
		if (extent < 1)
			extent = 1;
		if (range < extent)
			range = extent;
		if (offset < 0)
			offset = 0;
		if (offset > range - extent)
			offset = range - extent;
		int scale = range / 0xffff + 1;
		bar_scale[axis] = scale;
		bars[axis * 3] = range / scale;
		bars[axis * 3 + 1] = (extent + scale - 1) / scale;
		bars[axis * 3 + 2] = offset / scale;
	}
	bool changed = !bars_were_told || memcmp(bars, bars_told, sizeof bars_told);
	memcpy(bars_told, bars, sizeof bars_told);
	bars_were_told = true;
	return changed;
}

void browser_source::scroll_to(bool across, uae_u32 top)
{
	int pos = (int)top * bar_scale[across ? 1 : 0];
	/* what it is told back does not move the bar being dragged */
	bars_told[across ? 5 : 2] = top;
	jni_env j;
	if (j.env) {
		j.env->CallVoidMethod(browser, hb.scrollTo, (jboolean)across, pos);
		j.failed();
	}
}

void browser_source::key(int code, int qualifiers)
{
	jni_env j;
	if (j.env) {
		j.env->CallVoidMethod(browser, hb.key, code, qualifiers);
		j.failed();
	}
}

void browser_source::navigate(int what)
{
	jni_env j;
	if (j.env) {
		j.env->CallVoidMethod(browser, hb.navigate, what);
		j.failed();
	}
}

int browser_source::address(char *text, size_t size)
{
	std::string t = browser_bytes(browser, hb.address);
	snprintf(text, size, "%s", t.c_str());
	bool changed = !address_told || t != last_address;
	last_address = t;
	address_told = true;
	return changed ? 2 : 1;
}

/* The scroll bar of an axis (0 up and down, 1 across) over the page, with
   the numbers of HV_CMD_SCROLLINFO: false when the page fits. Its track
   from *t0 along *len pixels, across from *c0 to *c1, the knob from *k0
   along *klen. A quarter of the buttons' size wide, as far from the edge;
   up and down below the buttons, across short of the other bar. The tool
   works out the same. */
static bool overlay_bar(int w, int h, int size, const uae_u32 bars[6], int axis,
	int *t0, int *len, int *c0, int *c1, int *k0, int *klen)
{
	int m = size / 4, bw = size / 4;
	bool v = bars[0] > bars[1], hz = bars[3] > bars[4];
	if (!(axis ? hz : v))
		return false;
	if (axis == 0) {
		*t0 = size + 2 * m;
		*len = h - m - *t0 - (hz ? bw + m : 0);
		*c0 = w - m - bw;
	} else {
		*t0 = m;
		*len = w - m - *t0 - (v ? bw + m : 0);
		*c0 = h - m - bw;
	}
	*c1 = *c0 + bw - 1;
	if (*len < bw)
		return false;
	uae_u32 total = bars[axis * 3], visible = bars[axis * 3 + 1], top = bars[axis * 3 + 2];
	*klen = (int)((int64_t)*len * visible / total);
	if (*klen < bw)
		*klen = bw;
	if (*klen > *len)
		*klen = *len;
	uae_u32 room = total - visible;
	if (top > room)
		top = room;
	*k0 = *t0 + (int)((int64_t)(*len - *klen) * top / room);
	return true;
}

/* A see-through rectangle over the page, colour c of strength a */
static void overlay_rect(uae_u8 *dst, int w, int h, int stride, int format,
	const std::vector<uae_u8> &frame, int fw, int fh, int x0, int y0, int x1, int y1, int c, int a)
{
	int bpp = format_bpp(format);
	for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < h; y++) {
		const uae_u8 *row = &frame[(size_t)((int64_t)y * fh / h) * fw * 4];
		for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < w; x++) {
			const uae_u8 *p = row + (size_t)((int64_t)x * fw / w) * 4;
			put_pixel(dst + (size_t)y * stride + (size_t)x * bpp, format,
				(p[0] * (255 - a) + c * a) / 255, (p[1] * (255 - a) + c * a) / 255,
				(p[2] * (255 - a) + c * a) / 255);
		}
	}
}

void browser_source::set_overlay(bool on, int held)
{
	overlay_on = on;
	overlay_held = held;
	/* drawn with the next picture: there is one now */
	fresh = true;
}

/* The buttons, see-through, over the page just drawn: back, forward and the
   window, white signs on dark squares with round corners */
void browser_source::draw_overlay(uae_u8 *dst, int w, int h, int stride, int format)
{
	int left, s;
	overlay_place(w, h, &left, &s);
	int gap = s / 5, top = s / 4, held = overlay_held, bpp = format_bpp(format);
	int r = s / 6;				/* the corners' radius */
	int t = s / 16 > 2 ? s / 16 : 2;	/* the lines of the window's sign */
	for (int b = 0; b < 3; b++) {
		int bx = left + b * (s + gap);
		for (int v = 0; v < s; v++) {
			int y = top + v;
			if (y < 0 || y >= h)
				continue;
			const uae_u8 *row = &frame[(size_t)((int64_t)y * fh / h) * fw * 4];
			for (int u = 0; u < s; u++) {
				int x = bx + u;
				if (x < 0 || x >= w)
					continue;
				/* outside the round corners */
				int cu = u < r ? r - u : u >= s - r ? u - (s - r - 1) : 0;
				int cv = v < r ? r - v : v >= s - r ? v - (s - r - 1) : 0;
				if (cu * cu + cv * cv > r * r)
					continue;
				bool sign;
				if (b < 2) {
					/* a triangle, pointing left for back, right for on */
					int a = b == 0 ? u : s - 1 - u;
					int tip = s * 3 / 10, end = s * 13 / 20, half = s / 4;
					int dv = v - s / 2;
					if (dv < 0)
						dv = -dv;
					sign = a >= tip && a <= end && dv * (end - tip) <= (a - tip) * half;
				} else {
					/* a window: a frame with a thick bar on top */
					int lo = s / 4, hi = s - 1 - s / 4;
					bool in = u >= lo && u <= hi && v >= lo && v <= hi;
					sign = in && (u < lo + t || u > hi - t || v < lo + 3 * t || v > hi - t);
				}
				const uae_u8 *p = row + (size_t)((int64_t)x * fw / w) * 4;
				int cr, a;
				if (sign) {
					cr = 255;
					a = 230;
				} else {
					cr = b + 1 == held ? 110 : 0;
					a = b + 1 == held ? 200 : 120;
				}
				int pr = (p[0] * (255 - a) + cr * a) / 255;
				int pg = (p[1] * (255 - a) + cr * a) / 255;
				int pb = (p[2] * (255 - a) + cr * a) / 255;
				put_pixel(dst + (size_t)y * stride + (size_t)x * bpp, format, pr, pg, pb);
			}
		}
	}
	/* the scroll bars: a dark track, a light knob */
	for (int axis = 0; axis < 2; axis++) {
		int t0, len, c0, c1, k0, klen;
		if (!overlay_bar(w, h, s, bars_told, axis, &t0, &len, &c0, &c1, &k0, &klen))
			continue;
		if (axis == 0) {
			overlay_rect(dst, w, h, stride, format, frame, fw, fh, c0, t0, c1, k0 - 1, 0, 110);
			overlay_rect(dst, w, h, stride, format, frame, fw, fh, c0, k0, c1, k0 + klen - 1, 255, 170);
			overlay_rect(dst, w, h, stride, format, frame, fw, fh, c0, k0 + klen, c1, t0 + len - 1, 0, 110);
		} else {
			overlay_rect(dst, w, h, stride, format, frame, fw, fh, t0, c0, k0 - 1, c1, 0, 110);
			overlay_rect(dst, w, h, stride, format, frame, fw, fh, k0, c0, k0 + klen - 1, c1, 255, 170);
			overlay_rect(dst, w, h, stride, format, frame, fw, fh, k0 + klen, c0, t0 + len - 1, c1, 0, 110);
		}
	}
}

void browser_source::set_zoom(int percent)
{
	jni_env j;
	if (j.env && browser) {
		j.env->CallVoidMethod(browser, hb.setZoom, (jint)percent);
		j.failed();
	}
}

void browser_source::set_touch(bool touch)
{
	jni_env j;
	if (j.env) {
		j.env->CallVoidMethod(browser, hb.setTouch, (jboolean)touch);
		j.failed();
	}
}

void browser_source::load(const char *text)
{
	jni_env j;
	if (j.env) {
		jstring s = j.env->NewStringUTF(latin1_utf8(text).c_str());
		j.env->CallVoidMethod(browser, hb.load, s);
		j.failed();
		j.env->DeleteLocalRef(s);
	}
}

int browser_source::title(char *text, size_t size)
{
	std::string t = browser_bytes(browser, hb.title);
	snprintf(text, size, "%s", t.c_str());
	bool changed = !title_told || t != last_title;
	last_title = t;
	title_told = true;
	return changed ? 2 : 1;
}

#endif /* HOSTVIDEO_MEDIACODEC */

/* A source for the file, or NULL. */
static video_source *open_source(const char *path)
{
	ilbm_source *pic = new ilbm_source();
	if (pic->open(path))
		return pic;
	delete pic;
#if defined(HOSTVIDEO_FFMPEG)
	ffmpeg_source *s = new ffmpeg_source();
#elif defined(HOSTVIDEO_MEDIACODEC)
	mediacodec_source *s = new mediacodec_source();
#endif
#if defined(HOSTVIDEO_FFMPEG) || defined(HOSTVIDEO_MEDIACODEC)
	if (s->open(path))
		return s;
	delete s;
#endif
#if defined(HOSTVIDEO_MEDIACODEC)
	/* FFmpeg takes pictures as videos of a frame; MediaCodec does not */
	image_source *i = new image_source();
	if (i->open(path))
		return i;
	delete i;
#endif
	write_log(_T("HostPlay: %s does not play\n"), path);
	return NULL;
}

/* The bar over a video on a screen of its own, drawn by the host into the
   frame: a button that pauses and plays on, the time, a slider for where
   the video is, and a button back to the window. The mouse shows it, for
   CTL_SHOW_MS after it last moved. */
#define CTL_SHOW_MS 2000

enum { CTL_NONE, CTL_OUTSIDE, CTL_PLAY, CTL_TRACK, CTL_BACK, CTL_BAR };

/* What the bar shows: a new frame is drawn when that changes */
struct ctl_look {
	bool on = false;
	bool paused = false;
	int press = CTL_NONE;
	int ms = 0;        /* where the video is, or the knob is dragged to */
	int duration = 0;  /* ms */
	bool operator!=(const ctl_look &o) const {
		/* the time by the second, the knob dragged to the pixel */
		return on != o.on || (on && (paused != o.paused || press != o.press ||
			duration != o.duration ||
			(press == CTL_TRACK ? ms != o.ms : ms / 1000 != o.ms / 1000)));
	}
};

/* Where the parts of the bar lie on a screen of w x h */
struct ctl_place {
	int top;            /* of the bar, to the bottom of the screen */
	int b, by;          /* the buttons' size and top */
	int play, back;     /* their left */
	int k, text;        /* the size of the font's dots, the left of the time */
	int t0, t1;         /* the slider's track, left to right */
};

/* "m:ss", or "h:mm:ss" when the video is an hour or longer */
static int ctl_time(char *out, int ms, bool hours)
{
	int s = ms / 1000;
	if (hours)
		return sprintf(out, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
	return sprintf(out, "%d:%02d", s / 60, s % 60);
}

static void ctl_text(char *out, int ms, int duration)
{
	bool hours = duration >= 3600000;
	int n = ctl_time(out, ms, hours);
	if (duration > 0) {
		strcpy(out + n, " / ");
		ctl_time(out + n + 3, duration, hours);
	}
}

static void ctl_layout(int w, int h, int duration, ctl_place *p)
{
	int bar = h / 14;
	if (bar < 28)
		bar = 28;
	int m = bar / 6;
	p->top = h - bar;
	p->b = bar - 2 * m;
	p->by = p->top + m;
	p->play = m;
	p->back = w - m - p->b;
	p->k = p->b / 9 > 1 ? p->b / 9 : 1;
	p->text = p->play + p->b + 2 * m;
	/* room for the longest time of this video, so the track stays put */
	char widest[32];
	ctl_text(widest, duration, duration);
	int len = (int)strlen(widest);
	p->t0 = p->text + len * 4 * p->k + 3 * m;
	p->t1 = p->back - 3 * m;
	if (p->t1 < p->t0)
		p->t1 = p->t0;
}

/* The part of the bar at x, y: CTL_OUTSIDE above it */
static int ctl_hit(const ctl_place &p, int x, int y)
{
	if (y < p.top)
		return CTL_OUTSIDE;
	if (x >= p.play && x < p.play + p.b)
		return CTL_PLAY;
	if (x >= p.back && x < p.back + p.b)
		return CTL_BACK;
	int grip = p.b / 2;
	if (x >= p.t0 - grip && x <= p.t1 + grip)
		return CTL_TRACK;
	return CTL_BAR;
}

/* The time at x along the track */
static int ctl_track_ms(const ctl_place &p, int x, int duration)
{
	if (x <= p.t0 || p.t1 <= p.t0)
		return 0;
	if (x >= p.t1)
		return duration;
	return (int)((int64_t)duration * (x - p.t0) / (p.t1 - p.t0));
}

static inline void get_pixel(const uae_u8 *p, int format, int *r, int *g, int *b)
{
	uae_u16 w;
	switch (format) {
	case RGBFB_R5G6B5PC: case RGBFB_B5G6R5PC: case RGBFB_R5G6B5:
		w = format == RGBFB_R5G6B5 ? (p[0] << 8) | p[1] : p[0] | (p[1] << 8);
		*r = (w >> 11) << 3; *g = ((w >> 5) & 63) << 2; *b = (w & 31) << 3;
		if (format == RGBFB_B5G6R5PC) { int t = *r; *r = *b; *b = t; }
		break;
	case RGBFB_R5G5B5PC: case RGBFB_B5G5R5PC: case RGBFB_R5G5B5:
		w = format == RGBFB_R5G5B5 ? (p[0] << 8) | p[1] : p[0] | (p[1] << 8);
		*r = ((w >> 10) & 31) << 3; *g = ((w >> 5) & 31) << 3; *b = (w & 31) << 3;
		if (format == RGBFB_B5G5R5PC) { int t = *r; *r = *b; *b = t; }
		break;
	case RGBFB_R8G8B8: *r = p[0]; *g = p[1]; *b = p[2]; break;
	case RGBFB_B8G8R8: *b = p[0]; *g = p[1]; *r = p[2]; break;
	case RGBFB_A8R8G8B8: *r = p[1]; *g = p[2]; *b = p[3]; break;
	case RGBFB_A8B8G8R8: *b = p[1]; *g = p[2]; *r = p[3]; break;
	case RGBFB_R8G8B8A8: *r = p[0]; *g = p[1]; *b = p[2]; break;
	case RGBFB_B8G8R8A8: *b = p[0]; *g = p[1]; *r = p[2]; break;
	default: *r = *g = *b = 0; break;
	}
}

/* Grey c of strength a (0..255) over the pixels of a rectangle */
static void ctl_fill(uae_u8 *dst, int w, int h, int stride, int format,
	int x0, int y0, int x1, int y1, int c, int a)
{
	int bpp = format_bpp(format);
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > w) x1 = w;
	if (y1 > h) y1 = h;
	for (int y = y0; y < y1; y++) {
		uae_u8 *p = dst + (size_t)y * stride + (size_t)x0 * bpp;
		for (int x = x0; x < x1; x++, p += bpp) {
			int r, g, b;
			get_pixel(p, format, &r, &g, &b);
			put_pixel(p, format, (r * (255 - a) + c * a) / 255,
				(g * (255 - a) + c * a) / 255, (b * (255 - a) + c * a) / 255);
		}
	}
}

/* Digits, ':' and '/' of 3 x 5 dots, a row in each 3 bits */
static const uae_u8 ctl_font[12][5] = {
	{ 7, 5, 5, 5, 7 }, { 2, 6, 2, 2, 7 }, { 7, 1, 7, 4, 7 }, { 7, 1, 7, 1, 7 },
	{ 5, 5, 7, 1, 1 }, { 7, 4, 7, 1, 7 }, { 7, 4, 7, 5, 7 }, { 7, 1, 2, 2, 2 },
	{ 7, 5, 7, 5, 7 }, { 7, 5, 7, 1, 7 }, { 0, 2, 0, 2, 0 }, { 1, 1, 2, 4, 4 },
};

static void ctl_print(uae_u8 *dst, int w, int h, int stride, int format,
	int x, int y, int k, const char *s)
{
	for (; *s; s++, x += 4 * k) {
		int g = *s >= '0' && *s <= '9' ? *s - '0' : *s == ':' ? 10 : *s == '/' ? 11 : -1;
		if (g < 0)
			continue;
		for (int row = 0; row < 5; row++)
			for (int col = 0; col < 3; col++)
				if (ctl_font[g][row] & (4 >> col))
					ctl_fill(dst, w, h, stride, format, x + col * k, y + row * k,
						x + (col + 1) * k, y + (row + 1) * k, 255, 255);
	}
}

/* The bar over the frame just drawn */
static void ctl_draw_bar(uae_u8 *dst, int w, int h, int stride, int format, const ctl_look &l)
{
	ctl_place p;
	ctl_layout(w, h, l.duration, &p);
	int b = p.b;
	/* dark under all of it */
	ctl_fill(dst, w, h, stride, format, 0, p.top, w, h, 0, 150);
	/* the buttons: a lighter square when pressed */
	for (int i = 0; i < 2; i++) {
		int bx = i ? p.back : p.play;
		if (l.press == (i ? CTL_BACK : CTL_PLAY))
			ctl_fill(dst, w, h, stride, format, bx, p.by, bx + b, p.by + b, 255, 70);
	}
	/* paused: a triangle to play on; playing: two bars to pause */
	int lo = b / 4, hi = b - b / 4;
	if (l.paused) {
		int half = (hi - lo) / 2;
		for (int u = lo; u < hi; u++) {
			int reach = (int)((int64_t)half * (hi - u) / (hi - lo));
			ctl_fill(dst, w, h, stride, format, p.play + u, p.by + b / 2 - reach,
				p.play + u + 1, p.by + b / 2 + reach + 1, 255, 230);
		}
	} else {
		int bw = (hi - lo) / 3;
		ctl_fill(dst, w, h, stride, format, p.play + lo, p.by + lo, p.play + lo + bw, p.by + hi, 255, 230);
		ctl_fill(dst, w, h, stride, format, p.play + hi - bw, p.by + lo, p.play + hi, p.by + hi, 255, 230);
	}
	/* back to the window: a frame with a thick bar on top */
	int t = b / 16 > 2 ? b / 16 : 2;
	ctl_fill(dst, w, h, stride, format, p.back + lo, p.by + lo, p.back + hi, p.by + lo + 3 * t, 255, 230);
	ctl_fill(dst, w, h, stride, format, p.back + lo, p.by + hi - t, p.back + hi, p.by + hi, 255, 230);
	ctl_fill(dst, w, h, stride, format, p.back + lo, p.by + lo, p.back + lo + t, p.by + hi, 255, 230);
	ctl_fill(dst, w, h, stride, format, p.back + hi - t, p.by + lo, p.back + hi, p.by + hi, 255, 230);
	/* the time */
	char text[32];
	ctl_text(text, l.ms, l.duration);
	ctl_print(dst, w, h, stride, format, p.text, p.by + (b - 5 * p.k) / 2, p.k, text);
	/* the track, light up to where the video is, and the knob */
	if (l.duration <= 0)
		return;
	int mid = p.by + b / 2, th = b / 10 > 2 ? b / 10 : 2;
	int kx = p.t0 + (int)((int64_t)(p.t1 - p.t0) * (l.ms < l.duration ? l.ms : l.duration) / l.duration);
	ctl_fill(dst, w, h, stride, format, p.t0, mid - th / 2, kx, mid - th / 2 + th, 255, 200);
	ctl_fill(dst, w, h, stride, format, kx, mid - th / 2, p.t1, mid - th / 2 + th, 255, 80);
	int r = b / 4;
	for (int dy = -r; dy <= r; dy++) {
		int dx = 0;
		while ((dx + 1) * (dx + 1) + dy * dy <= r * r)
			dx++;
		ctl_fill(dst, w, h, stride, format, kx - dx, mid + dy, kx + dx + 1, mid + dy + 1, 255,
			l.press == CTL_TRACK ? 255 : 230);
	}
}

struct hostvideo {
	bool used;
	uaecptr task;
	uae_u32 sigmask;
	video_source *source;

	/* the tool's buffer: the inside of its window */
	uaecptr buffer;
	int target_w, target_h;
	int format, bpp;

	bool paused;
	/* the video's clock: emulated time played */
	uae_u32 last_cycles;
	uae_s64 played;
	/* a new frame or the end the tool has not seen yet, and it was told;
	   the end once told is not told again */
	bool ready, ended, signalled, end_told;
	/* a seek waits for its first frame: the clock stands until then */
	bool seeking;
	bool fullscreen; /* on a screen of its own */
	/* the bar over the video there: shown until ctl_until; the part
	   pressed (CTL_...), and the place the knob is dragged to */
	std::chrono::steady_clock::time_point ctl_until;
	int ctl_press;
	bool ctl_hidden_press;
	int ctl_drag_ms;
	/* how the bar looks in the frame being drawn, and in the last one */
	struct ctl_look ctl_draw, ctl_drawn;
	std::chrono::steady_clock::time_point seek_began;

	int stat_shown;
	int stat_time;
	/* for HV_CMD_PACE: frames shown and dropped since it last asked; and in
	   the window, since its size was set */
	int pace_shown, pace_dropped;
	int win_shown, win_dropped;
	std::chrono::steady_clock::time_point pace_since;
	uae_s64 pace_played;
	/* the frame taken is scaled into pixels on a thread of its own, while
	   the Amiga still draws the one before: RENDER_BUSY till it is done,
	   RENDER_DONE then, and the next hsync makes it ready */
	std::atomic<int> rstate;

	std::vector<uae_u8> pixels;

	/* a copy of the file, deleted with the player */
	char copy[MAX_DPATH];

	/* the sound: its clock, samples read ahead, and those that were not
	   there when due, to be left out */
	struct resampler rs;
	uae_s16 abuf[512][2];
	int apos, alen;
	int missed;
	/* samples of silence in a row, up to RS_HIST: past that the mixing is
	   left out */
	int quiet;
};

static struct hostvideo players[HOSTVIDEO_PLAYERS];

bool hostvideo_playing;

static bool sounding(struct hostvideo *v)
{
	return v->used && v->source->audio_rate > 0 && !v->ended;
}

static void update_playing(void)
{
	bool playing = false;
	for (int i = 0; i < HOSTVIDEO_PLAYERS; i++) {
		if (sounding(&players[i]))
			playing = true;
	}
	if (playing && !hostvideo_playing)
		audio_activate();
	hostvideo_playing = playing;
}

static void audio_fill(struct hostvideo *v)
{
	v->apos = v->alen = 0;
	while (v->missed > 0) {
		int n = v->source->audio_read(v->abuf, v->missed < 512 ? v->missed : 512);
		if (!n)
			return;
		v->missed -= n;
	}
	v->alen = v->source->audio_read(v->abuf, 512);
}

/* One sample of the sound's clock; silence while paused. */
static void audio_tick(struct hostvideo *v)
{
	float l = 0, r = 0;
	if (!v->paused && !v->seeking) {
		if (v->apos == v->alen)
			audio_fill(v);
		if (v->apos < v->alen) {
			l = v->abuf[v->apos][0];
			r = v->abuf[v->apos][1];
			v->apos++;
		} else if (v->missed < v->source->audio_rate * 10) {
			v->missed++;
		}
	}
	if (l == 0 && r == 0) {
		if (v->quiet < RS_HIST)
			v->quiet++;
	} else {
		v->quiet = 0;
	}
	resampler_put(&v->rs, l, r);
}

/* Runs the sound up to the current emulated time. */
static void audio_catchup(struct hostvideo *v)
{
	int n = resampler_catchup(&v->rs, true);
	while (n-- > 0)
		audio_tick(v);
}

static void mix(int *l, int *r)
{
	*l = *r = 0;
	for (int i = 0; i < HOSTVIDEO_PLAYERS; i++) {
		struct hostvideo *v = &players[i];
		if (!sounding(v))
			continue;
		audio_catchup(v);
		if (v->quiet >= RS_HIST)
			continue;
		int vl, vr;
		resampler_output(&v->rs, &vl, &vr);
		*l += vl;
		*r += vr;
	}
}

void hostvideo_mix_stereo(uae_u32 *left, uae_u32 *right)
{
	int l, r;
	mix(&l, &r);
	*left = (uae_u16)clamp16((uae_s16)*left + l);
	*right = (uae_u16)clamp16((uae_s16)*right + r);
}

void hostvideo_mix_mono(uae_u32 *mono)
{
	int l, r;
	mix(&l, &r);
	*mono = (uae_u16)clamp16((uae_s16)*mono + (l + r) / 2);
}

static void copy_to_amiga(uaecptr dst, const uae_u8 *src, uae_u32 size)
{
	if (valid_address(dst, size)) {
		memcpy(get_real_address(dst), src, size);
	} else {
		for (uae_u32 i = 0; i < size; i++)
			put_byte(dst + i, src[i]);
	}
}

enum { RENDER_IDLE, RENDER_BUSY, RENDER_DONE };

/* The frame in the shape of the video, in the middle of the window, with
   black bars where the window's shape differs, into pixels; the tool's
   buffer gets it from copy_frame() */
static void render_frame(struct hostvideo *v)
{
	if (!v->buffer || !v->bpp)
		return;
	int w = v->target_w, h = v->target_h;
	int vw = v->source->width, vh = v->source->height;
	int fw = w, fh = (int)((int64_t)w * vh / vw);
	if (fh > h) {
		fh = h;
		fw = (int)((int64_t)h * vw / vh);
	}
	if (v->fullscreen) {
		/* a screen of its own may be shown wider or narrower than its
		   pixels say: the shape has to come out right where it is seen */
		int sw, sh;
		rtg_shown_shape(w, h, &sw, &sh);
		double scale = (double)sw / vw;
		if ((double)sh / vh < scale)
			scale = (double)sh / vh;
		fw = (int)(vw * scale * w / sw + 0.5);
		fh = (int)(vh * scale * h / sh + 0.5);
		if (fw > w)
			fw = w;
		if (fh > h)
			fh = h;
	}
	if (fw < 1)
		fw = 1;
	if (fh < 1)
		fh = 1;
	int stride = w * v->bpp;
	if (fw != w || fh != h)
		clear(v->pixels.data(), w, h, stride, v->format);
	uae_u8 *at = v->pixels.data() + (size_t)((h - fh) / 2) * stride + (size_t)((w - fw) / 2) * v->bpp;
	v->source->render(at, fw, fh, stride, v->format);
	if (v->ctl_draw.on)
		ctl_draw_bar(v->pixels.data(), w, h, stride, v->format, v->ctl_draw);
}

/* How the bar looks now: shown on a screen of its own, for a video with a
   length, a while after the mouse moved, and while the knob is dragged */
static ctl_look ctl_snapshot(struct hostvideo *v)
{
	ctl_look l;
	int duration = (int)(v->source->duration * 1000);
	if (!v->fullscreen || duration <= 0 || !v->buffer)
		return l;
	if (v->ctl_press != CTL_TRACK && std::chrono::steady_clock::now() >= v->ctl_until)
		return l;
	l.on = true;
	l.paused = v->paused || v->ended;
	l.press = v->ctl_press;
	l.duration = duration;
	if (v->ctl_press == CTL_TRACK) {
		l.ms = v->ctl_drag_ms;
	} else {
		double t = v->played / (resampler_clock() * CYCLE_UNIT) * 1000;
		l.ms = t > duration ? duration : (int)t;
	}
	return l;
}

static void copy_frame(struct hostvideo *v)
{
	copy_to_amiga(v->buffer, v->pixels.data(), (uae_u32)v->pixels.size());
}

static void render(struct hostvideo *v)
{
	render_frame(v);
	copy_frame(v);
}

/* The thread that scales the frames taken - one for all players: it scales
   the frame of each that waits, then waits itself */
static std::mutex render_lock;
static std::condition_variable render_wake, render_idle;
static bool render_thread_made;
static void render_loop(void);

static void render_start(struct hostvideo *v)
{
	std::lock_guard<std::mutex> g(render_lock);
	if (!render_thread_made) {
		render_thread_made = true;
		std::thread(render_loop).detach();
	}
	v->rstate = RENDER_BUSY;
	render_wake.notify_one();
}

/* Waits till the frame being scaled for v is done, before what it reads
   changes: the window's size, a seek, the end */
static void render_wait(struct hostvideo *v)
{
	std::unique_lock<std::mutex> g(render_lock);
	render_idle.wait(g, [v] { return v->rstate != RENDER_BUSY; });
}

/* Runs the video's clock up to the current emulated time and takes the
   frame due by then. */
static void catchup(struct hostvideo *v)
{
	uae_u32 now = get_cycles();
	uae_u32 delta = now - v->last_cycles;
	v->last_cycles = now;
	if (v->ended)
		return;
	double second = resampler_clock() * CYCLE_UNIT;
	/* after a pause of the emulator, not a run of frames at once */
	if (delta > second / 4)
		delta = (uae_u32)(second / 4);
	/* paused, the clock stands, but a seek still shows its frame */
	if (!v->paused && !v->seeking)
		v->played += delta;
	double t = v->played / second;
	/* the next frame once the one before was scaled and the tool took it:
	   the decoder frees the frame before as it takes the next */
	if (v->rstate != RENDER_IDLE || v->ready)
		return;
	int dropped = v->source->dropped;
	bool came = v->source->take(t);
	/* frames the decoder passed over, the tool too slow for them */
	int lost = v->source->dropped - dropped;
	v->pace_dropped += lost;
	if (!v->fullscreen)
		v->win_dropped += lost;
	if (came) {
		if (v->buffer && v->bpp) {
			v->ctl_draw = v->ctl_drawn = ctl_snapshot(v);
			render_start(v);
		}
		else
			v->ready = true;
		if (v->seeking) {
			v->seeking = false;
			write_log(_T("HostPlay: seek to %.1f s played in %d ms\n"), t,
				(int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - v->seek_began).count());
		}
	} else if (v->source->ended()) {
		v->ended = true;
		v->seeking = false;
	}
	if ((int)t >= v->stat_time + 10) {
		write_log(_T("HostPlay: %d frames shown, %d dropped by the host\n"), v->stat_shown, v->source->dropped);
		v->stat_time = (int)t;
		v->stat_shown = 0;
		v->source->dropped = 0;
	}
}

static void render_loop(void)
{
	std::unique_lock<std::mutex> g(render_lock);
	for (;;) {
		struct hostvideo *v = NULL;
		render_wake.wait(g, [&v] {
			for (int i = 0; i < HOSTVIDEO_PLAYERS; i++)
				if (players[i].used && players[i].rstate == RENDER_BUSY) {
					v = &players[i];
					return true;
				}
			return false;
		});
		g.unlock();
		render_frame(v);
		g.lock();
		v->rstate = RENDER_DONE;
		render_idle.notify_all();
	}
}

static void hostvideo_hsync(void)
{
	bool loud = false;
	for (int i = 0; i < HOSTVIDEO_PLAYERS; i++) {
		struct hostvideo *v = &players[i];
		if (!v->used)
			continue;
		catchup(v);
		/* a frame scaled: the tool's to take */
		if (v->rstate == RENDER_DONE) {
			v->rstate = RENDER_IDLE;
			v->ready = true;
		}
		/* the bar changed with no frame coming - paused, at the end, or
		   between frames: the frame of now again, with the bar as it is */
		if (v->fullscreen && v->buffer && v->bpp && v->rstate == RENDER_IDLE && !v->ready) {
			ctl_look l = ctl_snapshot(v);
			if (l != v->ctl_drawn) {
				v->ctl_draw = v->ctl_drawn = l;
				render_start(v);
			}
		}
		if (sounding(v)) {
			/* also without sound output, so that the sound is used up */
			audio_catchup(v);
			if (v->quiet < RS_HIST)
				loud = true;
		}
		/* once, until the tool takes the frame */
		if ((v->ready || (v->ended && !v->end_told)) && !v->signalled && v->buffer) {
			v->signalled = true;
			uae_Signal(v->task, v->sigmask);
		}
	}
	update_playing();
	/* keeps Paula's output running, which the sound rides on */
	if (loud)
		audio_activate();
}

static void player_close(struct hostvideo *v)
{
	render_wait(v);
	v->rstate = RENDER_IDLE;
	delete v->source;
	v->source = NULL;
	if (v->copy[0]) {
		unlink(v->copy);
		v->copy[0] = 0;
	}
	v->used = false;
	v->task = 0;
	v->buffer = 0;
	std::vector<uae_u8>().swap(v->pixels);
}

static struct hostvideo *get_player(uae_u32 handle)
{
	if (handle < 1 || handle > HOSTVIDEO_PLAYERS || !players[handle - 1].used)
		return NULL;
	return &players[handle - 1];
}

static uae_u32 player_start(int i, uaecptr task, uae_u32 sigmask, video_source *source, const char *copy);

static int free_player(void)
{
	for (int i = 0; i < HOSTVIDEO_PLAYERS; i++) {
		if (!players[i].used)
			return i;
	}
	return -1;
}

/* A web page at the address, to show at w x h */
static uae_u32 page_open(uaecptr task, uae_u32 sigmask, uaecptr url, int w, int h)
{
	int i = free_player();
	if (i < 0)
		return HV_OPEN_BUSY;
	char address[2048];
	size_t n = 0;
	while (n < sizeof address - 1) {
		uae_u8 c = get_byte(url + n);
		if (!c)
			break;
		address[n++] = c;
	}
	address[n] = 0;
	if (!n || w <= 0 || h <= 0)
		return HV_OPEN_CANNOT;
#ifdef HOSTVIDEO_MEDIACODEC
	/* files of the page go where AndroidBrowser saves them, as the menu
	   has it now (Paths -> Browser downloads) */
	char dir[MAX_DPATH];
	fetch_downloadpath(dir, sizeof dir);
	SDL_ANDROID_SetBrowserDownloadDir(dir);
	browser_source *b = new browser_source();
	if (b->open(address, w, h))
		return player_start(i, task, sigmask, b, NULL);
	delete b;
#endif
	write_log(_T("HostBrowser: %s does not open\n"), address);
	return HV_OPEN_CANNOT;
}

/* A file of a folder drive by its Lock, or with no Lock the copy uaelib
   made of one the host does not reach */
static uae_u32 player_open(TrapContext *ctx, uaecptr task, uae_u32 sigmask, uae_u32 lock)
{
	int i;
	for (i = 0; i < HOSTVIDEO_PLAYERS; i++) {
		if (!players[i].used)
			break;
	}
	if (i == HOSTVIDEO_PLAYERS) {
		if (!lock) {
			char copy[MAX_DPATH];
			if (emulib_take_copy(copy, sizeof copy))
				unlink(copy);
		}
		return HV_OPEN_BUSY;
	}
	TCHAR path[MAX_DPATH];
	bool copy = !lock;
	if (copy) {
		if (!emulib_take_copy(path, sizeof path))
			return HV_OPEN_CANNOT;
	} else if (get_native_path(ctx, lock, path)) {
		return HV_OPEN_NOPATH;
	}
	video_source *source = open_source(path);
	if (!source) {
		if (copy)
			unlink(path);
		return HV_OPEN_CANNOT;
	}
	return player_start(i, task, sigmask, source, copy ? path : NULL);
}

/* Player i, free, for the source; the copy to delete with it, if any */
static uae_u32 player_start(int i, uaecptr task, uae_u32 sigmask, video_source *source, const char *copy)
{
	struct hostvideo *v = &players[i];
	if (copy)
		snprintf(v->copy, sizeof v->copy, "%s", copy);
	else
		v->copy[0] = 0;
	v->used = true;
	v->task = task;
	v->sigmask = sigmask;
	v->source = source;
	v->buffer = 0;
	v->bpp = 0;
	v->paused = false;
	v->last_cycles = get_cycles();
	v->played = 0;
	v->ready = v->ended = v->signalled = v->end_told = false;
	v->seeking = false;
	v->fullscreen = false;
	v->ctl_press = CTL_NONE;
	v->ctl_hidden_press = false;
	v->ctl_draw = v->ctl_drawn = ctl_look();
	v->stat_shown = v->stat_time = 0;
	v->pace_shown = v->pace_dropped = v->win_shown = v->win_dropped = 0;
	v->pace_since = std::chrono::steady_clock::now();
	v->pace_played = -1;
	v->apos = v->alen = v->missed = 0;
	v->quiet = RS_HIST;
	if (source->audio_rate > 0)
		resampler_start(&v->rs, source->audio_rate);
	update_playing();
	return i + 1;
}

/* A video on a screen of its own is drawn whole every frame, by the host
   and by the Amiga, which copies it: a large mode is more than either keeps
   up with. Its modes have no more pixels than this - the screen the device
   shows scales a smaller one up for nothing. HV_CMD_SLOWER lowers it for
   the session, below a screen the video did not keep up on. */
#define VIDEO_PIXELS (1280 * 800)
static int64_t video_cap_session = 0;

/* The pixels a video's mode may have: VIDEO_PIXELS, or less after a screen
   it did not keep up on; less too when it did not keep up even in its window
   - a tenth of its frames dropped there - by what the window had */
static int64_t video_cap(struct hostvideo *v)
{
	int64_t cap = VIDEO_PIXELS;
	if (video_cap_session > 0 && video_cap_session < cap)
		cap = video_cap_session;
	int seen = v->win_shown + v->win_dropped;
	if (seen >= 50 && v->win_dropped * 10 > seen) {
		int64_t win = (int64_t)v->target_w * v->target_h * 4 / 5;
		if (win < cap)
			cap = win;
	}
	return cap;
}

/* The n-th size of RTG mode for showing a picture of pw x ph on a screen of
   its own. Only sizes of the proportions of wbw x wbh - the Workbench's,
   which it has itself among them, or the device's (see mode_of()). First
   those that hold the whole picture, the smallest first, then the others,
   the largest first. A mode
   with more pixels than the device shows gives nothing but a shrunk screen,
   so such a size counts as holding the picture. With largest, whatever the
   picture, the largest first of those the device shows without shrinking
   them, then the larger ones, the nearest first. A cap above 0 leaves out
   larger modes, but for the smallest of all, should none be smaller. */
static uae_u32 pick_mode(int pw, int ph, int n, int wbw, int wbh, int64_t cap, bool largest = false)
{
	int sw, sh;
	if (wbw <= 0 || wbh <= 0 || !DisplayModes)
		return 0;
	rtg_shown_shape(wbw, wbh, &sw, &sh);
	/* the size of the Workbench's shape that holds the picture */
	double need = (double)pw / wbw;
	if ((double)ph / wbh > need)
		need = (double)ph / wbh;
	if (need > (double)sw / wbw && need > (double)sh / wbh)
		need = (double)sw / wbw > (double)sh / wbh ? (double)sw / wbw : (double)sh / wbh;
	int needw = (int)(wbw * need);
	struct { int w, h; } modes[MAX_PICASSO_MODES];
	int count = 0;
	for (int i = 0; DisplayModes[i].depth >= 0; i++) {
		int w = DisplayModes[i].res.width, h = DisplayModes[i].res.height;
		/* within 2 per cent; a width comes rounded to 16 */
		int64_t a = (int64_t)w * wbh, b = (int64_t)h * wbw;
		if (llabs(a - b) * 50 > b)
			continue;
		bool have = false;
		for (int j = 0; j < count; j++)
			have = have || (modes[j].w == w && modes[j].h == h);
		if (cap > 0 && (int64_t)w * h > cap)
			continue;
		if (!have) {
			modes[count].w = w;
			modes[count].h = h;
			count++;
		}
	}
	/* what the device shows whole, as it is held; its own size comes rounded
	   to 16 across, upright that is a few pixels over */
	int nw = 0, nh = 0;
	if (largest)
		rtg_device_shape(&nw, &nh);
	if (nw > 0) {
		nw += 15;
		nh += 15;
	}
	for (int i = 0; i < count; i++) {
		for (int j = i + 1; j < count; j++) {
			bool swap;
			if (largest) {
				bool ifit = nw <= 0 || (modes[i].w <= nw && modes[i].h <= nh);
				bool jfit = nw <= 0 || (modes[j].w <= nw && modes[j].h <= nh);
				swap = ifit != jfit ? jfit
					: ifit ? modes[j].w > modes[i].w : modes[j].w < modes[i].w;
			} else {
				bool ibig = modes[i].w >= needw, jbig = modes[j].w >= needw;
				swap = ibig != jbig ? jbig
					: ibig ? modes[j].w < modes[i].w : modes[j].w > modes[i].w;
			}
			if (swap) {
				int t = modes[i].w; modes[i].w = modes[j].w; modes[j].w = t;
				t = modes[i].h; modes[i].h = modes[j].h; modes[j].h = t;
			}
		}
	}
	if (count == 0 && cap > 0) {
		/* none that small: the smallest of all, alone */
		uae_u32 best = 0, m;
		for (int k = 0; n == 0 && (m = pick_mode(pw, ph, k, wbw, wbh, 0)) != 0; k++)
			if (!best || (int64_t)(m >> 16) * (m & 0xffff) < (int64_t)(best >> 16) * (best & 0xffff))
				best = m;
		return best;
	}
	if (n < 0 || n >= count)
		return 0;
	return (modes[n].w << 16) | modes[n].h;
}

/* HV_CMD_MODE: the sizes of the shape of the screen the emulation is shown
   on - a picture filling a screen of its own fills the device - or of the
   Workbench's when asked or when that shape has none, as on the PC. The
   Workbench's shape gives the screen the look of the Workbench. */
static uae_u32 mode_of(struct hostvideo *v, uae_u32 arg2, uae_u32 wb)
{
	int n = (int)(arg2 & ~(HV_MODE_WB | HV_MODE_MAX));
	bool largest = (arg2 & HV_MODE_MAX) != 0;
	int64_t cap = v->source->duration > 0 ? video_cap(v) : 0; /* a video: one with a length */
	int pw = v->source->width, ph = v->source->height;
	int refw = wb >> 16, refh = wb & 0xffff;
	if (!(arg2 & HV_MODE_WB)) {
		int dw, dh;
		rtg_device_shape(&dw, &dh);
		if (dw > 0 && dh > 0 && pick_mode(pw, ph, 0, dw, dh, cap)) {
			refw = dw;
			refh = dh;
		}
	}
	return pick_mode(pw, ph, n, refw, refh, cap, largest);
}

/* Goes to ms from the start; on a screen of its own the bar shows where */
static void player_seek(struct hostvideo *v, uae_u32 ms)
{
	double t = ms / 1000.0;
	render_wait(v);
	v->rstate = RENDER_IDLE;
	if (v->source->duration > 0 && t > v->source->duration)
		t = v->source->duration;
	v->source->seek(t);
	v->played = (uae_s64)(t * resampler_clock() * CYCLE_UNIT);
	v->ready = v->ended = v->signalled = v->end_told = false;
	v->seeking = true;
	v->pace_played = -1;
	v->seek_began = std::chrono::steady_clock::now();
	v->stat_time = (int)t;
	v->apos = v->alen = v->missed = 0;
	if (v->source->audio_rate > 0)
		resampler_clear(&v->rs);
	v->quiet = RS_HIST;
	update_playing();
	v->ctl_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(CTL_SHOW_MS);
}

uae_u32 hostvideo_call(TrapContext *ctx, uae_u32 cmd, uae_u32 arg1, uae_u32 arg2, uae_u32 arg3, uae_u32 arg4)
{
	if (cmd == HV_CMD_VERSION)
		return HV_API_VERSION;
	if (cmd == HV_CMD_OPEN)
		return arg3 ? player_open(ctx, arg1, arg2, arg3) : HV_OPEN_NOPATH;
	if (cmd == HV_CMD_OPENCOPY)
		return player_open(ctx, arg1, arg2, 0);
	if (cmd == HV_CMD_NATIVE) {
		int w, h;
		rtg_native_size(&w, &h);
		return (w << 16) | h;
	}
	if (cmd == HV_CMD_DEVICE) {
		int w, h;
		rtg_device_shape(&w, &h);
		return (w << 16) | h;
	}
	if (cmd == HV_CMD_OPENURL)
		return page_open(arg1, arg2, arg3, arg4 >> 16, arg4 & 0xffff);

	struct hostvideo *v = get_player(arg1);
	if (!v)
		return 0;
	catchup(v);
	switch (cmd) {
	case HV_CMD_CLOSE:
		player_close(v);
		update_playing();
		return 1;
	case HV_CMD_INFO:
		return (v->source->width << 16) | v->source->height;
	case HV_CMD_MODE:
		/* a video is one with a length */
		return mode_of(v, arg2, arg3);
	case HV_CMD_PACE: {
		auto now = std::chrono::steady_clock::now();
		double real = std::chrono::duration<double>(now - v->pace_since).count();
		double emu = (v->played - v->pace_played) / (resampler_clock() * CYCLE_UNIT);
		int seen = v->pace_shown + v->pace_dropped;
		uae_u32 slow = 0;
		/* a while that played, from a time it was asked before */
		if (!v->paused && !v->ended && !v->seeking && v->pace_played >= 0 && real >= 1.0) {
			if (emu < real * 0.85)
				slow = 1;
			else if (seen >= 10 && v->pace_dropped * 10 > seen)
				slow = 1;
			if (slow)
				write_log(_T("HostPlay: %.1f s played in %.1f s, %d of %d frames dropped: too slow\n"),
					emu, real, v->pace_dropped, seen);
		}
		v->pace_shown = v->pace_dropped = 0;
		v->pace_since = now;
		v->pace_played = v->played;
		return slow;
	}
	case HV_CMD_SLOWER: {
		int64_t px = (int64_t)(arg2 >> 16) * (arg2 & 0xffff) - 1;
		if (px > 0 && (video_cap_session == 0 || px < video_cap_session))
			video_cap_session = px;
		write_log(_T("HostPlay: no screen of %dx%d or larger for videos now\n"), arg2 >> 16, arg2 & 0xffff);
		return 1;
	}
	case HV_CMD_FULLSCREEN:
		v->fullscreen = arg2 != 0;
		/* the bar shown a while, to tell it is there */
		v->ctl_press = CTL_NONE;
		v->ctl_hidden_press = false;
		v->ctl_until = std::chrono::steady_clock::now() + std::chrono::milliseconds(CTL_SHOW_MS);
		v->ctl_drawn = ctl_look();
		return 1;
	case HV_CMD_CONTROLS: {
		if (!v->fullscreen || !v->buffer)
			return HV_CONTROLS_NONE;
		auto now = std::chrono::steady_clock::now();
		bool was_on = now < v->ctl_until;
		v->ctl_until = now + std::chrono::milliseconds(CTL_SHOW_MS);
		int duration = (int)(v->source->duration * 1000);
		ctl_place p;
		ctl_layout(v->target_w, v->target_h, duration, &p);
		int x = (uae_s16)(arg3 >> 16), y = (uae_s16)arg3;
		int part = ctl_hit(p, x, y);
		switch (arg2) {
		case 0: /* pressed: on the bar while it was hidden, it only shows */
			v->ctl_hidden_press = !was_on && part != CTL_OUTSIDE;
			if (v->ctl_hidden_press || (part == CTL_TRACK && duration <= 0))
				part = CTL_BAR;
			v->ctl_press = part;
			if (part == CTL_TRACK)
				v->ctl_drag_ms = ctl_track_ms(p, x, duration);
			return HV_CONTROLS_NONE;
		case 2: /* moved */
			if (v->ctl_press == CTL_TRACK)
				v->ctl_drag_ms = ctl_track_ms(p, x, duration);
			return HV_CONTROLS_NONE;
		case 1: { /* let go: where it was pressed, if it still is there */
			int pressed = v->ctl_press;
			v->ctl_press = CTL_NONE;
			if (pressed == CTL_TRACK) {
				player_seek(v, v->ctl_drag_ms);
				return HV_CONTROLS_SEEKED;
			}
			if (pressed != part)
				return HV_CONTROLS_NONE;
			if (part == CTL_OUTSIDE || part == CTL_PLAY)
				return HV_CONTROLS_PAUSE;
			if (part == CTL_BACK)
				return HV_CONTROLS_BACK;
			return HV_CONTROLS_NONE;
		}
		}
		return HV_CONTROLS_NONE;
	}
	case HV_CMD_TARGET: {
		int w = arg3 >> 16, h = arg3 & 0xffff, bpp = format_bpp(arg4);
		render_wait(v);
		v->rstate = RENDER_IDLE;
		v->buffer = 0;
		if (!arg2 || w <= 0 || h <= 0 || !bpp) {
			write_log(_T("HostPlay: no window of %dx%d in RGBFormat %d\n"), w, h, arg4);
			return 0;
		}
		v->buffer = arg2;
		v->target_w = w;
		v->target_h = h;
		v->format = arg4;
		v->bpp = bpp;
		v->pixels.resize((size_t)w * h * bpp);
		v->source->resize(w, h);
		v->win_shown = v->win_dropped = 0;
		/* the frame of now, for the window to show at once */
		v->ctl_draw = v->ctl_drawn = ctl_snapshot(v);
		render(v);
		v->ready = v->signalled = false;
		return 1;
	}
	case HV_CMD_FRAME:
		v->signalled = false;
		if (v->ready) {
			copy_frame(v);
			v->ready = false;
			v->stat_shown++;
			v->pace_shown++;
			if (!v->fullscreen)
				v->win_shown++;
			return HV_FRAME_NEW;
		}
		if (v->ended) {
			v->end_told = true;
			return HV_FRAME_END;
		}
		return HV_FRAME_NONE;
	case HV_CMD_PAUSE:
		v->paused = !v->paused;
		v->pace_played = -1;	/* HV_CMD_PACE counts anew */
		return v->paused ? 1 : 0;
	case HV_CMD_TIME: {
		double t = v->played / (resampler_clock() * CYCLE_UNIT);
		if (v->source->duration > 0 && t > v->source->duration)
			t = v->source->duration;
		return (uae_u32)(t * 1000);
	}
	case HV_CMD_DURATION:
		return (uae_u32)(v->source->duration * 1000);
	case HV_CMD_SEEK:
		player_seek(v, arg2);
		return 1;
	case HV_CMD_POINTER:
		v->source->pointer((int)arg2, (uae_s16)(arg3 >> 16), (uae_s16)arg3);
		return 1;
	case HV_CMD_SCROLL:
		v->source->scroll((uae_s32)arg2, (uae_s16)(arg3 >> 16), (uae_s16)arg3);
		return 1;
	case HV_CMD_NAVIGATE:
		v->source->navigate((int)arg2);
		return 1;
	case HV_CMD_KEY:
		v->source->key((int)arg2, (int)arg3);
		return 1;
	case HV_CMD_SCROLLACROSS:
		v->source->scroll_across((uae_s32)arg2, (uae_s16)(arg3 >> 16), (uae_s16)arg3);
		return 1;
	case HV_CMD_SCROLLTO:
		v->source->scroll_to(arg2 != 0, arg3);
		return 1;
	case HV_CMD_ADDRESS: {
		char text[1024];
		uae_u32 result = v->source->address(text, sizeof text);
		if (!result || !arg2 || !arg3)
			return 0;
		uae_u32 n = (uae_u32)strlen(text) + 1;
		if (n > arg3)
			n = arg3;
		for (uae_u32 i = 0; i < n; i++)
			put_byte(arg2 + i, i == n - 1 ? 0 : text[i]);
		return result;
	}
	case HV_CMD_TOUCH:
		v->source->set_touch(arg2 != 0);
		return 1;
	case HV_CMD_ZOOM:
		v->source->set_zoom(arg2 >= 25 && arg2 <= 800 ? (int)arg2 : 100);
		return 1;
	case HV_CMD_OVERLAY: {
		int left, size;
		v->source->set_overlay(arg2 != 0, arg3 <= 3 ? (int)arg3 : 0);
		overlay_place(v->target_w, v->target_h, &left, &size);
		return ((uae_u32)(left & 0xffff) << 16) | (uae_u32)size;
	}
	case HV_CMD_LOAD: {
		char text[1024];
		size_t n = 0;
		while (arg2 && n < sizeof text - 1) {
			uae_u8 c = get_byte(arg2 + n);
			if (!c)
				break;
			text[n++] = c;
		}
		text[n] = 0;
		if (n)
			v->source->load(text);
		return 1;
	}
	case HV_CMD_SCROLLINFO: {
		uae_u32 bars[6];
		bool changed = v->source->scroll_bars(bars);
		if (!arg2)
			return 0;
		for (int i = 0; i < 6; i++)
			put_long(arg2 + i * 4, bars[i]);
		return changed ? 1 : 0;
	}
	case HV_CMD_DESCRIBE: {
		char text[256];
		/* a page's title, or what the video is */
		uae_u32 result = v->source->title(text, sizeof text);
		if (!result) {
			snprintf(text, sizeof text, "(%dx%d) (%s)", v->source->width, v->source->height, v->source->codec);
			result = 1;
		}
		if (!arg2 || !arg3)
			return 0;
		uae_u32 n = (uae_u32)strlen(text) + 1;
		if (n > arg3)
			n = arg3;
		for (uae_u32 i = 0; i < n; i++)
			put_byte(arg2 + i, i == n - 1 ? 0 : text[i]);
		return result;
	}
	}
	return 0;
}

static void hostvideo_reset(int hardreset)
{
	/* the tools and their buffers are gone */
	for (int i = 0; i < HOSTVIDEO_PLAYERS; i++) {
		if (players[i].used)
			player_close(&players[i]);
	}
	update_playing();
}

static void hostvideo_free(void)
{
	hostvideo_reset(1);
}

void hostvideo_install(void)
{
	device_add_hsync(hostvideo_hsync);
	device_add_reset(hostvideo_reset);
	device_add_exit(hostvideo_free);
}
