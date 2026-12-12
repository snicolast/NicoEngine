#include "raw_mice.h"

#include "controls.h"
#include "settings.h"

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
    // (without a window of this program in front no report comes, so a
    // button let go meanwhile would stay held, a player's COIN or START
    // among them: none is held while another program has the focus)
    if (window_ && !in_front()) release_all();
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

bool RawMice::in_front() const {
    const HWND front = GetForegroundWindow();
    DWORD process = 0;
    if (front) GetWindowThreadProcessId(front, &process);
    return front && process == GetCurrentProcessId();
}

void RawMice::release_all() {
    for (Mouse& m : mice_) m.d.left = m.d.right = m.d.middle = m.d.x1 = m.d.x2 = false;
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

int InputListener::hear(const Devices* devices, RawMice* mice, std::string* refused) {
    int heard = 0;
    std::string why;
    // A joystick's button, a gamepad's too: by the device's name ("BUTTON 9 @ GUN4IR Pro Micro")
    if (devices) {
        const std::vector<Joystick>& sticks = devices->joystick_buttons();
        std::vector<DeviceName> names;
        for (const Joystick& j : sticks) names.push_back({j.name, j.vendor, j.product});
        const std::vector<std::string> labels = device_labels(names);
        for (size_t i = 0; i < sticks.size() && !heard; i++)
            if (!sticks[i].pressed.empty()) heard = joy_input(labels[i], sticks[i].pressed.front());
    }
    // A mouse's or a light gun's button, by its device (raw input: even
    // pointing off the window). The left one stays the gun's trigger; the
    // right one may be a player's key (then it reloads that gun no more).
    // A mouse's left and right as the hand has them, as the game reads them:
    // the other way round for a left-handed one (a light gun's as they come)
    static const std::vector<RawMice::Device> NONE;
    const std::vector<RawMice::Device>& all = mice ? mice->devices() : NONE;
    std::vector<DeviceName> names;
    for (const RawMice::Device& d : all) names.push_back({d.name, 0, 0});
    const std::vector<std::string> labels = device_labels(names);
    const bool swapped = GetSystemMetrics(SM_SWAPBUTTON) != 0;
    static constexpr int KEY_OF[5] = {0, KEY_MOUSE_RIGHT, KEY_MOUSE_MIDDLE, KEY_MOUSE_4, KEY_MOUSE_5};
    std::vector<std::pair<std::string, std::array<unsigned, 5>>> downs;
    for (size_t i = 0; i < all.size(); i++) {
        const RawMice::Device& d = all[i];
        std::array<unsigned, 5> now{};
        std::copy(std::begin(d.downs), std::end(d.downs), now.begin());
        const auto was = std::find_if(downs_.begin(), downs_.end(), [&](const auto& m) { return m.first == d.id; });
        for (int b = 0; was != downs_.end() && b < 5 && !heard && why.empty(); b++) {
            if (now[size_t(b)] == was->second[size_t(b)]) continue;
            const int as = swapped && !d.absolute && b < 2 ? 1 - b : b;
            if (KEY_OF[as]) heard = mouse_input(labels[i], KEY_OF[as]);
            else why = "That was the left button of " + labels[i] + ": the gun's trigger, kept. Press another";
        }
        downs.push_back({d.id, now});
    }
    downs_ = std::move(downs);
    // Without raw input, the mouse's buttons as keys: of any mouse
    // (GetAsyncKeyState tells them as they are on the mouse)
    const int MOUSE_KEYS[4] = {swapped ? VK_LBUTTON : VK_RBUTTON, VK_MBUTTON, VK_XBUTTON1, VK_XBUTTON2};
    for (int b = 0; b < 4; b++) {
        const bool down = (GetAsyncKeyState(MOUSE_KEYS[b]) & 0x8000) != 0;
        if (down && !keys_were_[b] && all.empty() && !heard) heard = b ? MOUSE_KEYS[b] : KEY_MOUSE_RIGHT;
        keys_were_[b] = down;
    }
    if (refused) *refused = heard ? std::string() : why;
    return heard;
}

}   // namespace nico
