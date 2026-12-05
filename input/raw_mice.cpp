#include "raw_mice.h"

#include <hidsdi.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cwchar>

namespace nico {

namespace {

double now_seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// The device's path, and the name its USB descriptor gives (else its numbers)
void identify(HANDLE handle, RawMice::Device& d) {
    UINT len = 0;
    GetRawInputDeviceInfoW(handle, RIDI_DEVICENAME, nullptr, &len);
    std::wstring path(len, L'\0');
    if (len && GetRawInputDeviceInfoW(handle, RIDI_DEVICENAME, path.data(), &len) != UINT(-1)) {
        path.resize(wcslen(path.c_str()));
        for (wchar_t c : path) d.id += char(tolower(c < 128 ? int(c) : '_'));
    }
    HANDLE h = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        wchar_t product[128] = {};
        if (HidD_GetProductString(h, product, sizeof(product))) {
            char utf8[384] = {};
            WideCharToMultiByte(CP_UTF8, 0, product, -1, utf8, int(sizeof(utf8)) - 1, nullptr, nullptr);
            d.name = utf8;
        }
        CloseHandle(h);
    }
    if (d.name.empty()) {   // "VID 2341  PID 8042" from the path
        const size_t v = d.id.find("vid_"), p = d.id.find("pid_");
        if (v != std::string::npos && p != std::string::npos && v + 8 <= d.id.size() && p + 8 <= d.id.size()) {
            d.name = "VID " + d.id.substr(v + 4, 4) + "  PID " + d.id.substr(p + 4, 4);
            for (char& c : d.name) c = char(toupper(c));
        } else {
            d.name = "Mouse";
        }
    }
}

}   // namespace

bool RawMice::init(HWND window) {
    window_ = window;
    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;   // generic desktop
    rid.usUsage = 0x02;       // mouse
    rid.hwndTarget = window;
    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid))) {
        printf("[mouse] no raw input: a single mouse\n");
        return false;
    }
    list_all();
    return true;
}

RawMice::Mouse& RawMice::find(HANDLE handle) {
    for (Mouse& m : mice_)
        if (m.handle == handle) return m;
    mice_.push_back({});
    Mouse& m = mice_.back();
    m.handle = handle;
    identify(handle, m.d);
    return m;
}

void RawMice::list_all() {
    listed_.clear();
    UINT n = 0;
    if (GetRawInputDeviceList(nullptr, &n, sizeof(RAWINPUTDEVICELIST)) != 0 || !n) return;
    std::vector<RAWINPUTDEVICELIST> list(n);
    n = GetRawInputDeviceList(list.data(), &n, sizeof(RAWINPUTDEVICELIST));
    if (n == UINT(-1)) return;
    for (UINT i = 0; i < n; i++)
        if (list[i].dwType == RIM_TYPEMOUSE) {
            listed_.push_back(list[i].hDevice);
            find(list[i].hDevice);
        }
}

void RawMice::area() {
    RECT rc{};
    POINT tl{0, 0};
    if (!window_ || !GetClientRect(window_, &rc) || !ClientToScreen(window_, &tl)) {
        have_area_ = false;
        return;
    }
    area_ = {tl.x, tl.y, tl.x + rc.right, tl.y + rc.bottom};
    have_area_ = rc.right > 0 && rc.bottom > 0;
}

void RawMice::on_input(HRAWINPUT input) {
    RAWINPUT ri;
    UINT size = sizeof(ri);
    if (GetRawInputData(input, RID_INPUT, &ri, &size, sizeof(RAWINPUTHEADER)) == UINT(-1)) return;
    if (ri.header.dwType != RIM_TYPEMOUSE || !ri.header.hDevice) return;   // (no device: input sent by a program)
    Mouse& m = find(ri.header.hDevice);
    const RAWMOUSE& rm = ri.data.mouse;
    m.d.heard = now_seconds();
    if (rm.usFlags & MOUSE_MOVE_ABSOLUTE) {   // light guns, tablets: 0..65535 over the screen
        m.d.absolute = true;
        const bool virt = (rm.usFlags & MOUSE_VIRTUAL_DESKTOP) != 0;
        const int left = virt ? GetSystemMetrics(SM_XVIRTUALSCREEN) : 0, top = virt ? GetSystemMetrics(SM_YVIRTUALSCREEN) : 0;
        const int w = GetSystemMetrics(virt ? SM_CXVIRTUALSCREEN : SM_CXSCREEN), h = GetSystemMetrics(virt ? SM_CYVIRTUALSCREEN : SM_CYSCREEN);
        m.x = left + MulDiv(rm.lLastX, w, 65535);
        m.y = top + MulDiv(rm.lLastY, h, 65535);
        m.d.placed = true;
    } else if (rm.lLastX || rm.lLastY) {   // a count a pixel, without the pointer's acceleration
        if (!m.d.placed) {
            POINT p{};
            GetCursorPos(&p);
            m.x = p.x, m.y = p.y;
            m.d.placed = true;
        }
        m.x += rm.lLastX;
        m.y += rm.lLastY;
        if (have_area_) {
            m.x = std::clamp(m.x, area_.left, area_.right - 1);
            m.y = std::clamp(m.y, area_.top, area_.bottom - 1);
        }
    }
    const USHORT b = rm.usButtonFlags;
    if (b & RI_MOUSE_LEFT_BUTTON_DOWN) m.d.left = true, m.d.presses++, m.d.downs[0]++;
    if (b & RI_MOUSE_LEFT_BUTTON_UP) m.d.left = false;
    if (b & RI_MOUSE_RIGHT_BUTTON_DOWN) m.d.right = true, m.d.downs[1]++;
    if (b & RI_MOUSE_RIGHT_BUTTON_UP) m.d.right = false;
    if (b & RI_MOUSE_MIDDLE_BUTTON_DOWN) m.d.middle = true, m.d.downs[2]++;
    if (b & RI_MOUSE_MIDDLE_BUTTON_UP) m.d.middle = false;
    // (4 and 5: a light gun's START or SELECT, which a key's row may take)
    if (b & RI_MOUSE_BUTTON_4_DOWN) m.d.x1 = true, m.d.downs[3]++;
    if (b & RI_MOUSE_BUTTON_4_UP) m.d.x1 = false;
    if (b & RI_MOUSE_BUTTON_5_DOWN) m.d.x2 = true, m.d.downs[4]++;
    if (b & RI_MOUSE_BUTTON_5_UP) m.d.x2 = false;
}

const std::vector<RawMice::Device>& RawMice::devices() {
    area();
    if (const double now = now_seconds(); listed_at_ < 0 || now - listed_at_ >= 0.25) listed_at_ = now, list_all();
    out_.clear();
    for (HANDLE h : listed_) {
        const Mouse& m = find(h);
        if (m.d.id.find("rdp_mou") != std::string::npos) continue;   // (Remote Desktop's, never a real one)
        Device d = m.d;
        POINT p{m.x, m.y};
        if (window_) ScreenToClient(window_, &p);
        d.at = p;
        out_.push_back(std::move(d));
    }
    return out_;
}

void RawMice::confine(bool on) {
    if (on) {
        area();
        if (have_area_) {
            ClipCursor(&area_);
            confined_ = true;
            return;
        }
    }
    if (confined_) ClipCursor(nullptr);
    confined_ = false;
}

}   // namespace nico
