#include "platform_android.h"

#include "xrt/clock.h"
#include "game_state.h"
#include "xrt/perf.h"

#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <android/log.h>
#include <dlfcn.h>

#include <algorithm>
#include <cmath>
#include <thread>
#include <chrono>
#include <cstring>
#include <ctime>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "ThorRaider", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "ThorRaider", __VA_ARGS__)

namespace thor {

AndroidPlatform& androidPlatform() {
    static AndroidPlatform p;
    return p;
}

void AndroidPlatform::setWindow(ANativeWindow* w) {
    std::lock_guard g(windowMu_);
    if (window_ == w) return;
    if (window_) ANativeWindow_release(window_);
    window_ = w;
    if (window_) ANativeWindow_acquire(window_);
    windowChanged_ = context_ != EGL_NO_CONTEXT;
    windowCv_.notify_all();
}

void AndroidPlatform::recreateSurfaceIfNeeded() {
    std::unique_lock lock(windowMu_);
    if (!windowChanged_) return;
    windowCv_.wait(lock, [&] { return window_ != nullptr; });
    windowChanged_ = false;
    eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (surface_ != EGL_NO_SURFACE) eglDestroySurface(display_, surface_);
    const EGLint srgb[] = {EGL_GL_COLORSPACE_KHR, EGL_GL_COLORSPACE_SRGB_KHR, EGL_NONE};
    surface_ = eglCreateWindowSurface(display_, config_, window_, srgb);
    if (surface_ == EGL_NO_SURFACE) surface_ = eglCreateWindowSurface(display_, config_, window_, nullptr);
    eglMakeCurrent(display_, surface_, surface_, context_);
    eglSwapInterval(display_, swapInterval_);
    LOGI("EGL surface recreated for new window");
}

void AndroidPlatform::windowSize(int& w, int& h) {
    std::lock_guard g(windowMu_);
    w = window_ ? ANativeWindow_getWidth(window_) : 1920;
    h = window_ ? ANativeWindow_getHeight(window_) : 1080;
}

void AndroidPlatform::displaySize(int& w, int& h) { windowSize(w, h); }

bool AndroidPlatform::createGLContext() {
    if (context_ != EGL_NO_CONTEXT) return true;
    std::unique_lock lock(windowMu_);
    windowCv_.wait(lock, [&] { return window_ != nullptr; });
    display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(display_, nullptr, nullptr)) {
        LOGE("eglInitialize failed");
        return false;
    }
    const EGLint cfg[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RED_SIZE, 8,
                          EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8,
                          EGL_NONE};
    EGLint n = 0;
    if (!eglChooseConfig(display_, cfg, &config_, 1, &n) || n < 1) {
        LOGE("eglChooseConfig failed");
        return false;
    }
    const EGLint srgb[] = {EGL_GL_COLORSPACE_KHR, EGL_GL_COLORSPACE_SRGB_KHR, EGL_NONE};
    surface_ = eglCreateWindowSurface(display_, config_, window_, srgb);
    if (surface_ == EGL_NO_SURFACE) {
        LOGE("sRGB window surface unavailable (%#x), falling back to linear", eglGetError());
        surface_ = eglCreateWindowSurface(display_, config_, window_, nullptr);
    }
    const EGLint ctx[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    context_ = eglCreateContext(display_, config_, EGL_NO_CONTEXT, ctx);
    if (surface_ == EGL_NO_SURFACE || context_ == EGL_NO_CONTEXT) {
        LOGE("EGL surface/context creation failed: %#x", eglGetError());
        return false;
    }
    eglMakeCurrent(display_, surface_, surface_, context_);
    eglSwapInterval(display_, swapInterval_);
    const char* ext = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    bptc_ = ext && strstr(ext, "GL_EXT_texture_compression_bptc");
    glInfo_ = std::string(reinterpret_cast<const char*>(glGetString(GL_RENDERER))) + " / " +
              reinterpret_cast<const char*>(glGetString(GL_VERSION));
    LOGI("GL: %s, BPTC %s", glInfo_.c_str(), bptc_ ? "native" : "decoded");
    gles_ = dlopen("libGLESv3.so", RTLD_NOW | RTLD_LOCAL);
    return true;
}

bool AndroidPlatform::makeCurrent(bool current) {
    if (context_ == EGL_NO_CONTEXT) return false;
    return current ? eglMakeCurrent(display_, surface_, surface_, context_)
                   : eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

void AndroidPlatform::swapBuffers() {
    recreateSurfaceIfNeeded();
    if (surface_ == EGL_NO_SURFACE) return;
    int fps = fps_.load();
    int milliHz = displayMilliHz_.load();
    if (fps != appliedFps_ || milliHz != appliedMilliHz_) {
        // Let vsync pace the game when the limit divides the refresh rate
        // (60 fps on 60 Hz: interval 1, on 120 Hz: interval 2). A software
        // timer on top of vsync drifts against it and drops a frame every
        // second or two, which reads as a small regular stutter.
        double ratio = fps > 0 ? milliHz / (1000.0 * fps) : 0;
        int whole = int(ratio + 0.5);
        if (fps <= 0) {
            swapInterval_ = 0;
            softwarePacing_ = false;
        } else if (whole >= 1 && std::abs(ratio - whole) < 0.05) {
            swapInterval_ = whole;
            softwarePacing_ = false;
        } else {
            swapInterval_ = 1;
            softwarePacing_ = true;
        }
        eglSwapInterval(display_, swapInterval_);
        LOGI("frame pacing: limit %d fps on %.2f Hz display -> swap interval %d%s", fps, milliHz / 1000.0, swapInterval_,
             softwarePacing_ ? " + timer" : "");
        appliedFps_ = fps;
        appliedMilliHz_ = milliHz;
        nextFrameNs_ = 0;
    }
    if (softwarePacing_) {
        timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        int64_t now = int64_t(ts.tv_sec) * 1000000000 + ts.tv_nsec;
        int64_t period = 1000000000 / fps;
        if (nextFrameNs_ == 0 || now - nextFrameNs_ > period * 4) nextFrameNs_ = now;
        nextFrameNs_ += period;
        if (nextFrameNs_ > now) {
            timespec until{time_t(nextFrameNs_ / 1000000000), long(nextFrameNs_ % 1000000000)};
            clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &until, nullptr);
        }
    }
    if (captureCountdown_ > 0 && thor::photoCaptureReady() && --captureCountdown_ == 0) captureFrame();
    eglSwapBuffers(display_, surface_);
    {
        // Frame pacing stats, logged every 2 s: average fps, worst frame and
        // how many frames took longer than 30 ms (the hitches players notice).
        static int64_t windowStart = 0, last = 0, worst = 0;
        static int frames = 0, hitches = 0;
        static int hist[6];
        timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        int64_t now = int64_t(ts.tv_sec) * 1000000000 + ts.tv_nsec;
        int64_t ns[xrt::perf::kCostCount], calls[xrt::perf::kCostCount];
        xrt::perf::take(ns, calls);
        if (last) {
            int64_t dt = now - last;
            worst = std::max(worst, dt);
            int ms = int(dt / 1000000);
            hist[ms < 15 ? 0 : ms < 18 ? 1 : ms < 25 ? 2 : ms < 31 ? 3 : ms < 40 ? 4 : 5]++;
            if (dt > 30000000) {
                hitches++;
                LOGI("hitch: %.1f ms frame; file %.1f ms (%lld calls), shader translate %.1f ms, shader compile/link "
                     "%.1f ms (%lld), textures %.1f ms (%lld)",
                     dt / 1e6, ns[xrt::perf::File] / 1e6, (long long)calls[xrt::perf::File],
                     ns[xrt::perf::ShaderTranslate] / 1e6, ns[xrt::perf::ShaderCompile] / 1e6,
                     (long long)calls[xrt::perf::ShaderCompile], ns[xrt::perf::Texture] / 1e6,
                     (long long)calls[xrt::perf::Texture]);
            }
        }
        last = now;
        if (!windowStart) windowStart = now;
        frames++;
        if (now - windowStart >= 2000000000) {
            LOGI("frames: %.1f fps, worst %.1f ms, %d over 30 ms [<15:%d 15-18:%d 18-25:%d 25-31:%d 31-40:%d >40:%d]",
                 frames * 1e9 / double(now - windowStart), worst / 1e6, hitches, hist[0], hist[1], hist[2], hist[3], hist[4],
                 hist[5]);
            for (int& h : hist) h = 0;
            windowStart = now;
            frames = hitches = 0;
            worst = 0;
        }
    }
    if (xrt::gamePaused()) {
        xrt::waitWhileGamePaused();
        nextFrameNs_ = 0;
    }
}

void AndroidPlatform::setSwapInterval(int) {
    if (display_ != EGL_NO_DISPLAY) eglSwapInterval(display_, swapInterval_);
}

void* AndroidPlatform::glProc(const char* name) {
    void* p = nullptr;
    if (gles_) p = dlsym(gles_, name);
    if (!p) p = reinterpret_cast<void*>(eglGetProcAddress(name));
    return p;
}

void AndroidPlatform::pushEvent(const xrt::InputEvent& e) {
    std::lock_guard g(eventMu_);
    events_.push_back(e);
}

void AndroidPlatform::pollEvents(std::vector<xrt::InputEvent>& out) {
    std::lock_guard g(eventMu_);
    while (!events_.empty()) {
        out.push_back(events_.front());
        events_.pop_front();
    }
}

void AndroidPlatform::setPad(const xrt::PadState& p) {
    std::lock_guard g(padMu_);
    latched_ |= uint16_t(p.buttons & ~pad_.buttons);
    pad_ = p;
}

xrt::PadState AndroidPlatform::pad(int index) {
    std::lock_guard g(padMu_);
    if (index != 0) return xrt::PadState{};
    xrt::PadState s = pad_;
    s.connected = true;
    s.buttons |= latched_;
    latched_ = 0;
    return s;
}

aaudio_data_callback_result_t AndroidPlatform::audioCallback(AAudioStream*, void* user, void* data, int32_t frames) {
    auto* self = static_cast<AndroidPlatform*>(user);
    size_t want = size_t(frames) * size_t(self->frameBytes_);
    auto* out = static_cast<uint8_t*>(data);
    std::lock_guard g(self->audioMu_);
    size_t n = std::min(want, self->ringFill_);
    size_t cap = self->ring_.size();
    for (size_t i = 0; i < n;) {
        size_t chunk = std::min(n - i, cap - self->ringRead_);
        std::memcpy(out + i, self->ring_.data() + self->ringRead_, chunk);
        self->ringRead_ = (self->ringRead_ + chunk) % cap;
        i += chunk;
    }
    self->ringFill_ -= n;
    if (n < want) std::memset(out + n, 0, want - n);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

bool AndroidPlatform::audioOpen(int rate, int channels, int bits) {
    std::lock_guard g(streamMu_);
    if (stream_) return true;
    frameBytes_ = channels * (bits / 8);
    rate_ = rate;
    channels_ = channels;
    {
        std::lock_guard a(audioMu_);
        ring_.assign(size_t(rate) * size_t(frameBytes_), 0);
        ringRead_ = 0;
        ringFill_ = 0;
    }
    return openStream();
}

bool AndroidPlatform::openStream() {
    AAudioStreamBuilder* b = nullptr;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return false;
    AAudioStreamBuilder_setSampleRate(b, rate_);
    AAudioStreamBuilder_setChannelCount(b, channels_);
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_NONE);
    AAudioStreamBuilder_setUsage(b, AAUDIO_USAGE_MEDIA);
    AAudioStreamBuilder_setContentType(b, AAUDIO_CONTENT_TYPE_MUSIC);
    AAudioStreamBuilder_setDataCallback(b, &AndroidPlatform::audioCallback, this);
    AAudioStreamBuilder_setErrorCallback(b, &AndroidPlatform::audioError, this);
    aaudio_result_t r = AAudioStreamBuilder_openStream(b, &stream_);
    AAudioStreamBuilder_delete(b);
    if (r != AAUDIO_OK) {
        LOGE("AAudio open failed: %d", r);
        stream_ = nullptr;
        return false;
    }
    AAudioStream_requestStart(stream_);
    return true;
}

void AndroidPlatform::audioError(AAudioStream*, void* user, aaudio_result_t error) {
    auto* self = static_cast<AndroidPlatform*>(user);
    LOGI("AAudio stream error %d, reopening", error);
    if (self->reopening_.exchange(true)) return;
    std::thread([self] { self->reopenStream(); }).detach();
}

void AndroidPlatform::reopenStream() {
    {
        std::lock_guard g(streamMu_);
        if (stream_) {
            AAudioStream_requestStop(stream_);
            AAudioStream_close(stream_);
            stream_ = nullptr;
        }
        for (int attempt = 0; attempt < 20 && rate_ > 0; ++attempt) {
            if (openStream()) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
    }
    reopening_ = false;
}

void AndroidPlatform::audioQueue(const void* data, size_t bytes) {
    std::lock_guard g(audioMu_);
    size_t cap = ring_.size();
    if (!cap) return;
    const auto* in = static_cast<const uint8_t*>(data);
    bytes = std::min(bytes, cap - ringFill_);
    size_t write = (ringRead_ + ringFill_) % cap;
    for (size_t i = 0; i < bytes;) {
        size_t chunk = std::min(bytes - i, cap - write);
        std::memcpy(ring_.data() + write, in + i, chunk);
        write = (write + chunk) % cap;
        i += chunk;
    }
    ringFill_ += bytes;
}

size_t AndroidPlatform::audioQueuedBytes() {
    std::lock_guard g(audioMu_);
    return ringFill_;
}

void AndroidPlatform::audioClose() {
    std::lock_guard g(streamMu_);
    rate_ = 0;
    if (stream_) {
        AAudioStream_requestStop(stream_);
        AAudioStream_close(stream_);
        stream_ = nullptr;
    }
}

// The photo menu is hidden first (setPhotoCapture) and the frame is read a few swaps after the game has hidden it,
// so the shot shows only the scene. Read from the default framebuffer right before it is presented.
void AndroidPlatform::requestCapture() {
    thor::setPhotoCapture(true);
    captureCountdown_ = 3;
}

void AndroidPlatform::captureFrame() {
    int w = 0, h = 0;
    windowSize(w, h);
    if (w <= 0 || h <= 0) {
        thor::setPhotoCapture(false);
        return;
    }
    GLint fb = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    std::vector<uint8_t> rgba(size_t(w) * size_t(h) * 4);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    glBindFramebuffer(GL_FRAMEBUFFER, GLuint(fb));
    thor::setPhotoCapture(false);
    std::vector<uint32_t> argb(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y) {
        const uint8_t* src = rgba.data() + size_t(h - 1 - y) * size_t(w) * 4;
        uint32_t* dst = argb.data() + size_t(y) * size_t(w);
        for (int x = 0; x < w; ++x, src += 4) dst[x] = 0xff000000u | (uint32_t(src[0]) << 16) | (uint32_t(src[1]) << 8) | src[2];
    }
    std::lock_guard g(captureMu_);
    capture_ = std::move(argb);
    captureW_ = w;
    captureH_ = h;
    captureReady_ = true;
}

bool AndroidPlatform::takeCapture(std::vector<uint32_t>& argb, int& w, int& h) {
    std::lock_guard g(captureMu_);
    if (!captureReady_) return false;
    argb = std::move(capture_);
    w = captureW_;
    h = captureH_;
    captureReady_ = false;
    return true;
}

}
