// A video or a piece of music played by Windows (media_player.h), as The
// Lost World's own splash plays (its src/ui/splash_video.cpp)
#include "media_player.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dxgiformat.h>
#include <mfapi.h>
#include <mfmediaengine.h>
#include <wincodec.h>

#include <algorithm>
#include <atomic>
#include <cstdio>

namespace viewer {

namespace {

// What the media engine tells, from its own threads
class Notify : public IMFMediaEngineNotify {
public:
    virtual ~Notify() = default;
    std::atomic<bool> failed{false}, ended{false};

    STDMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMFMediaEngineNotify)) {
            *out = static_cast<IMFMediaEngineNotify*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    STDMETHODIMP_(ULONG) Release() override {
        const ULONG n = --refs_;
        if (n == 0) delete this;
        return n;
    }
    STDMETHODIMP EventNotify(DWORD event, DWORD_PTR param1, DWORD param2) override {
        if (event == MF_MEDIA_ENGINE_EVENT_ERROR) {
            printf("[menu] Windows could not play the video or the music (error %u, 0x%08lX)\n", unsigned(param1), param2);
            failed = true;
        } else if (event == MF_MEDIA_ENGINE_EVENT_ENDED) {
            ended = true;
        }
        return S_OK;
    }

private:
    std::atomic<ULONG> refs_{1};
};

template <class T> void release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

}   // namespace

struct MediaPlayer::Impl {
    bool started = false;   // (MFStartup done)
    Notify* notify = nullptr;
    IMFMediaEngine* engine = nullptr;
    IWICImagingFactory* wic = nullptr;
    IWICBitmap* bitmap = nullptr;   // the picture is copied into it, at the size asked
    int bw = 0, bh = 0;
};

bool MediaPlayer::open(const std::string& path, bool loop) {
    close();
    char full[MAX_PATH];
    const DWORD n = GetFullPathNameA(path.c_str(), MAX_PATH, full, nullptr);
    if (n == 0 || n >= MAX_PATH || GetFileAttributesA(full) == INVALID_FILE_ATTRIBUTES) return false;
    wchar_t wide[MAX_PATH];
    if (MultiByteToWideChar(CP_ACP, 0, full, -1, wide, MAX_PATH) == 0) return false;
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);   // (any mode will do)
    impl_ = new Impl;
    Impl& m = *impl_;
    IMFMediaEngineClassFactory* factory = nullptr;
    IMFAttributes* attributes = nullptr;
    HRESULT hr = MFStartup(MF_VERSION);
    m.started = SUCCEEDED(hr);
    if (SUCCEEDED(hr)) hr = CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (SUCCEEDED(hr)) hr = MFCreateAttributes(&attributes, 3);
    if (SUCCEEDED(hr)) {
        m.notify = new Notify;
        attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, m.notify);
        // (no window and no Direct3D device: the pictures are copied out)
        attributes->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);
        attributes->SetUINT32(MF_MEDIA_ENGINE_AUDIO_CATEGORY, 4 /* AudioCategory_GameEffects */);
        hr = factory->CreateInstance(0, attributes, &m.engine);
    }
    if (SUCCEEDED(hr)) hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&m.wic));
    if (SUCCEEDED(hr)) {
        BSTR url = SysAllocString(wide);
        m.engine->SetAutoPlay(FALSE);
        m.engine->SetLoop(loop ? TRUE : FALSE);
        m.engine->SetPreload(MF_MEDIA_ENGINE_PRELOAD_AUTOMATIC);
        hr = m.engine->SetSource(url);   // (it keeps its own copy)
        SysFreeString(url);
    }
    release(attributes);
    release(factory);
    if (FAILED(hr)) {
        printf("[menu] %s is not played: Windows has no media engine (0x%08lX)\n", path.c_str(), static_cast<unsigned long>(hr));
        close();
        return false;
    }
    return true;
}

void MediaPlayer::close() {
    if (!impl_) return;
    Impl& m = *impl_;
    if (m.engine) m.engine->Shutdown();
    release(m.engine);
    release(m.bitmap);
    release(m.wic);
    release(m.notify);
    if (m.started) MFShutdown();
    delete impl_;
    impl_ = nullptr;
}

void MediaPlayer::play() {
    if (impl_) impl_->engine->Play();
}
void MediaPlayer::pause() {
    if (impl_) impl_->engine->Pause();
}
void MediaPlayer::set_volume(float v) {
    if (impl_) impl_->engine->SetVolume(double(std::clamp(v, 0.0f, 1.0f)));
}
bool MediaPlayer::failed() const { return impl_ && impl_->notify->failed; }
bool MediaPlayer::ended() const { return impl_ && (impl_->notify->ended || impl_->engine->IsEnded()); }
double MediaPlayer::position() const { return impl_ ? impl_->engine->GetCurrentTime() : 0; }

bool MediaPlayer::size(int& w, int& h) const {
    DWORD x = 0, y = 0;
    if (!impl_ || FAILED(impl_->engine->GetNativeVideoSize(&x, &y)) || x == 0 || y == 0) return false;
    w = int(x), h = int(y);
    return true;
}

bool MediaPlayer::picture(int w, int h, std::vector<uint8_t>& rgba) {
    if (!impl_ || w <= 0 || h <= 0) return false;
    Impl& m = *impl_;
    LONGLONG at = 0;
    if (m.engine->OnVideoStreamTick(&at) != S_OK) return false;
    if (!m.bitmap || m.bw != w || m.bh != h) {
        release(m.bitmap);
        if (FAILED(m.wic->CreateBitmap(UINT(w), UINT(h), GUID_WICPixelFormat32bppBGRA, WICBitmapCacheOnLoad, &m.bitmap))) return false;
        m.bw = w, m.bh = h;
    }
    const MFVideoNormalizedRect from{0, 0, 1, 1};
    const RECT to{0, 0, w, h};
    const MFARGB border{0, 0, 0, 255};
    if (FAILED(m.engine->TransferVideoFrame(m.bitmap, &from, &to, &border))) return false;
    const WICRect all{0, 0, w, h};
    IWICBitmapLock* lock = nullptr;
    if (FAILED(m.bitmap->Lock(&all, WICBitmapLockRead, &lock))) return false;
    UINT stride = 0, bytes = 0;
    BYTE* data = nullptr;
    lock->GetStride(&stride);
    lock->GetDataPointer(&bytes, &data);
    rgba.resize(size_t(w) * size_t(h) * 4);
    for (int y = 0; data && y < h; y++) {
        const BYTE* row = data + size_t(y) * stride;
        uint8_t* out = &rgba[size_t(y) * size_t(w) * 4];
        for (int x = 0; x < w; x++, row += 4, out += 4) out[0] = row[2], out[1] = row[1], out[2] = row[0], out[3] = 255;
    }
    lock->Release();
    return data != nullptr;
}

}   // namespace viewer
