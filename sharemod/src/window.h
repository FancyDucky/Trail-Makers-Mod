// In-game style resource panel. Runs on its own thread and never touches game objects: it reads a
// snapshot and queues requests, both of which the game's main thread handles (see Tick in sharemod.cpp).
#pragma once
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <algorithm>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>
namespace Gdiplus { using std::min; using std::max; }   // its headers expect the macros that NOMINMAX removes
#include <gdiplus.h>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "gdiplus.lib")
namespace gp = Gdiplus;

struct PlayerView { std::wstring id, name; bool host = false, vehicle = false, seat = false; int ride = 0; std::map<int, int> amounts; };
struct Snapshot { std::vector<PlayerView> players; std::map<int, std::wstring> names, icons; ULONGLONG time = 0; bool teleport = false; };
struct Request { enum Kind { Move, Teleport } kind; std::wstring from, to; int type; int amount; };   // Move: amount < 0 = everything. Teleport: from goes to to.
struct Event { std::wstring icon, text; ULONGLONG time; };

static std::mutex g_lock;             // guards the four below
static Snapshot g_snap;
static std::vector<Request> g_requests;
static std::wstring g_status;
static std::deque<Event> g_feed;      // newest first
static std::filesystem::path g_ui;    // icons and fonts; everything still works without them

enum { WM_SHAREMOD_TOGGLE = WM_APP + 1, WM_SHAREMOD_BITMAP, WM_SHAREMOD_FIND };   // the last two are for the offline tests
enum Id { None, Close, Player, Mine, Theirs, Minus, Plus, Add10, Add100, Max, Go, Bring, Visit };
struct Hit { gp::RectF r; int id, arg; };
static const int kW = 1040, kH = 830;

static HWND w_game; static int w_key = VK_F8; static bool w_hotkey;
static float w_scale = 1; static HBITMAP w_bmp; static HDC w_dc;
static std::vector<Hit> w_hits; static int w_hot = None, w_hotArg;
static std::wstring w_target, w_amount; static int w_side = Mine; static std::set<int> w_sel; static ULONGLONG w_confirm;
static Snapshot w_s; static std::wstring w_status; static std::deque<Event> w_feed;
static std::unique_ptr<gp::PrivateFontCollection> w_bold, w_regular;
static std::map<std::wstring, std::unique_ptr<gp::Image>> w_images;

static const PlayerView* HostView() { for (auto& p : w_s.players) if (p.host) return &p; return nullptr; }
static const PlayerView* TargetView() { for (auto& p : w_s.players) if (!p.host && p.id == w_target) return &p; return nullptr; }
static int Has(const PlayerView* p, int t) { if (!p) return 0; auto i = p->amounts.find(t); return i == p->amounts.end() ? 0 : i->second; }
static const PlayerView* Giver() { return w_side == Mine ? HostView() : TargetView(); }
static int Amount() { return w_amount.empty() ? 0 : _wtoi(w_amount.c_str()); }

// ---- drawing
static gp::Color Rgb(DWORD c, BYTE a = 255) { return gp::Color(a, BYTE(c >> 16), BYTE(c >> 8), BYTE(c)); }
static const DWORD kNavy = 0x0F1A30, kPanel = 0x16233F, kTile = 0x22335A, kTileHot = 0x2D4375, kGold = 0xFFC23E, kGoldLow = 0xF59E17, kBlue = 0x55DFFF, kBlueLow = 0x2BA9F2, kWhite = 0xFFFFFF, kDim = 0x92A4C8, kInk = 0x14203A;
static gp::Image* Pic(const std::wstring& n) {
    auto it = w_images.find(n); if (it != w_images.end()) return it->second.get();
    std::unique_ptr<gp::Image> i; std::error_code ec; auto f = g_ui / (n + L".png");
    if (!n.empty() && std::filesystem::exists(f, ec)) { i.reset(gp::Image::FromFile(f.c_str())); if (i && i->GetLastStatus() != gp::Ok) i.reset(); }
    return (w_images[n] = std::move(i)).get();
}
static bool DrawPic(gp::Graphics& g, const std::wstring& n, gp::RectF r, float alpha = 1, bool ink = false) {
    gp::Image* i = Pic(n); if (!i) return false;
    float k = (std::min)(r.Width / i->GetWidth(), r.Height / i->GetHeight()), w = i->GetWidth() * k, h = i->GetHeight() * k;
    gp::ColorMatrix m = {{{1, 0, 0, 0, 0}, {0, 1, 0, 0, 0}, {0, 0, 1, 0, 0}, {0, 0, 0, alpha, 0}, {0, 0, 0, 0, 1}}};
    if (ink) { m.m[0][0] = m.m[1][1] = m.m[2][2] = 0; m.m[4][0] = .08f; m.m[4][1] = .125f; m.m[4][2] = .23f; }
    gp::ImageAttributes a; a.SetColorMatrix(&m);
    g.DrawImage(i, gp::RectF(r.X + (r.Width - w) / 2, r.Y + (r.Height - h) / 2, w, h), 0, 0, (float)i->GetWidth(), (float)i->GetHeight(), gp::UnitPixel, &a);
    return true;
}
static void Rounded(gp::GraphicsPath& p, gp::RectF r, float d) {
    d *= 2; p.AddArc(r.X, r.Y, d, d, 180, 90); p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90); p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90); p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90); p.CloseFigure();
}
static void Box(gp::Graphics& g, gp::RectF r, float radius, gp::Color fill, gp::Color line = gp::Color(0, 0, 0, 0), float width = 0) {
    gp::GraphicsPath p; Rounded(p, r, radius); gp::SolidBrush b(fill); g.FillPath(&b, &p);
    if (width > 0) { gp::Pen q(line, width); g.DrawPath(&q, &p); }
}
static void Label(gp::Graphics& g, const std::wstring& s, gp::RectF r, float size, bool bold, gp::Color c, int align = 0, bool wrap = false) {
    bool latin = std::all_of(s.begin(), s.end(), [](wchar_t ch) { return ch < 0x250; });   // the game font has no other scripts
    auto& pc = bold ? w_bold : w_regular; gp::FontFamily fam, seg(L"Segoe UI"); INT n = 0;
    if (latin && pc) pc->GetFamilies(1, &fam, &n);
    const gp::FontFamily* f = n ? &fam : &seg;
    int st = n ? (fam.IsStyleAvailable(gp::FontStyleRegular) ? gp::FontStyleRegular : gp::FontStyleBold) : bold ? gp::FontStyleBold : gp::FontStyleRegular;
    gp::Font font(f, size, st, gp::UnitPixel); gp::SolidBrush b(c); gp::StringFormat sf;
    sf.SetAlignment((gp::StringAlignment)align); sf.SetLineAlignment(gp::StringAlignmentCenter); sf.SetTrimming(gp::StringTrimmingEllipsisCharacter);
    sf.SetFormatFlags(wrap ? gp::StringFormatFlagsLineLimit : gp::StringFormatFlagsNoWrap);
    g.DrawString(s.c_str(), (INT)s.size(), &font, r, &sf, &b);
}
static std::wstring Upper(std::wstring s) { if (!s.empty()) CharUpperBuffW(&s[0], (DWORD)s.size()); return s; }
// The game's buttons are two flat tones split across the middle.
static void Push(gp::Graphics& g, gp::RectF r, int id, const std::wstring& label, bool on, bool gold, float size = 18, const wchar_t* icon = nullptr, const std::wstring& sub = L"") {
    float rad = 7; Box(g, r, rad, on ? Rgb(gold ? kGoldLow : kBlueLow) : Rgb(0x2A3858));
    if (on) {
        gp::GraphicsPath p; Rounded(p, r, rad); g.SetClip(&p); gp::SolidBrush b(Rgb(gold ? kGold : kBlue)), w(Rgb(0xFFFFFF, 70));
        g.FillRectangle(&b, r.X, r.Y, r.Width, r.Height / 2); if (w_hot == id) g.FillRectangle(&w, r);
        g.ResetClip(); w_hits.push_back({r, id, 0});
    }
    gp::Color ink = on ? Rgb(kInk) : Rgb(0x8B9BC0); gp::RectF t = r;
    if (icon) { float k = r.Height - 14; DrawPic(g, icon, {r.X + 10, r.Y + 7, k, k}, on ? 1.f : .35f, on); t.X += k + 12; t.Width -= k + 18; }
    if (sub.empty()) Label(g, label, t, size, true, ink, icon ? 0 : 1);
    else { Label(g, label, {t.X, t.Y + 3, t.Width, t.Height * .55f}, size, true, ink); Label(g, sub, {t.X, t.Y + t.Height * .52f, t.Width, t.Height * .42f}, 13, false, ink); }
}
static void Grid(gp::Graphics& g, gp::RectF p, int side, const PlayerView* who, const std::wstring& title, const std::vector<int>& types) {
    Box(g, p, 10, Rgb(kPanel));
    Label(g, title, {p.X + 16, p.Y + 4, p.Width - 32, 38}, 20, true, Rgb(side == Mine ? kGold : kBlue));
    if (!who || types.empty()) {
        Label(g, who ? L"No resources yet." : side == Mine ? L"Load into a world you host to see your resources." : L"Nobody else is here. When someone joins, you can trade and teleport.",
              {p.X + 40, p.Y + 120, p.Width - 80, 120}, 18, false, Rgb(kDim), 1, true);
        return;
    }
    int cols = types.size() > 20 ? 6 : 5, rows = (std::max)(4, ((int)types.size() + cols - 1) / cols); float gap = 8, m = 12;
    float tw = (p.Width - 2 * m - gap * (cols - 1)) / cols, th = (p.Height - 44 - m - gap * (rows - 1)) / rows;
    for (size_t i = 0; i < types.size(); i++) {
        int t = types[i], n = Has(who, t); gp::RectF r(p.X + m + (i % cols) * (tw + gap), p.Y + 44 + (i / cols) * (th + gap), tw, th);
        bool sel = n && side == w_side && w_sel.count(t), hot = n && w_hot == side && w_hotArg == t;
        Box(g, r, 8, n ? Rgb(sel ? 0x35508C : hot ? kTileHot : kTile) : Rgb(0x1B2948), Rgb(side == Mine ? kGold : kBlue), sel ? 3.f : 0.f);
        std::wstring name = w_s.names[t];
        if (!DrawPic(g, w_s.icons[t], {r.X + 10, r.Y + 23, tw - 20, th - 58}, n ? 1.f : .22f)) Label(g, name.substr(0, 2), {r.X, r.Y + 20, tw, th - 54}, 26, true, Rgb(kDim, n ? 255 : 80), 1);
        Label(g, std::to_wstring(n), {r.X + 4, r.Y + 2, tw - 8, 22}, 17, true, n ? Rgb(kWhite) : Rgb(0x6C7DA3), 2);
        Label(g, name, {r.X, r.Y + th - 34, tw, 33}, 12, false, n ? Rgb(0xD5DEF2) : Rgb(0x6C7DA3), 1, true);
        if (n) w_hits.push_back({r, side, t});
    }
}
static void Draw(HWND h) {
    int w = (int)(kW * w_scale), hh = (int)(kH * w_scale);
    DIBSECTION d{}; if (w_bmp) GetObject(w_bmp, sizeof d, &d);
    if (d.dsBm.bmWidth != w || d.dsBm.bmHeight != hh) {
        if (!w_dc) w_dc = CreateCompatibleDC(nullptr);
        BITMAPINFO bi{}; bi.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -hh, 1, 32}; void* bits;
        HBITMAP n = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0); if (!n) return;
        SelectObject(w_dc, n); if (w_bmp) DeleteObject(w_bmp); w_bmp = n; GetObject(n, sizeof d, &d);
    }
    GdiFlush(); w_hits.clear();
    gp::Bitmap surface(w, hh, w * 4, PixelFormat32bppPARGB, (BYTE*)d.dsBm.bmBits); gp::Graphics g(&surface);
    g.Clear(gp::Color(0, 0, 0, 0)); g.SetSmoothingMode(gp::SmoothingModeAntiAlias); g.SetInterpolationMode(gp::InterpolationModeHighQualityBicubic); g.SetTextRenderingHint(gp::TextRenderingHintAntiAlias); g.ScaleTransform(w_scale, w_scale);
    const PlayerView *me = HostView(), *to = TargetView();
    Box(g, {1, 1, kW - 2.f, kH - 2.f}, 16, Rgb(kNavy, 244), Rgb(0x3A4F80), 2);
    // Header
    DrawPic(g, L"backpack", {24, 14, 38, 40}); Label(g, L"RESOURCES", {72, 10, 400, 48}, 30, true, Rgb(kWhite));
    gp::RectF x(kW - 60.f, 14, 36, 36); Box(g, x, 8, Rgb(w_hot == Close ? 0xFF4B3E : kTile)); Label(g, L"X", x, 20, true, Rgb(kWhite), 1); w_hits.push_back({x, Close, 0});
    { gp::SolidBrush b(Rgb(kGold)); g.FillRectangle(&b, 24.f, 64.f, kW - 48.f, 3.f); }
    // Players and teleport
    float px = 24; int idx = 0; std::vector<const PlayerView*> others; for (auto& p : w_s.players) if (!p.host) others.push_back(&p);
    float pw = others.size() > 1 ? (std::min)(170.f, 462.f / others.size() - 8) : 300.f;
    for (auto p : others) {
        bool on = p == to; gp::RectF r(px, 80, pw, 52); Box(g, r, 8, Rgb(on ? 0x2A4478 : w_hot == Player && w_hotArg == idx ? kTileHot : kTile), Rgb(kBlue), on ? 2.f : 0.f);
        Label(g, p->name, {r.X + 10, r.Y, r.Width - 20, r.Height}, 19, true, Rgb(kWhite), 1); w_hits.push_back({r, Player, idx++}); px += pw + 8;
    }
    if (others.empty()) Label(g, L"Playing solo", {28, 80, 400, 52}, 18, false, Rgb(kDim));
    bool tp = w_s.teleport && me && to, same = tp && me->ride && me->ride == to->ride;
    auto where = [&](const PlayerView* p, const wchar_t* seat) { return std::wstring(!w_s.teleport && me ? L"Not available in this game version" : !tp ? L"Needs another player" : same ? L"Already in the same vehicle" : p->seat ? seat : p->vehicle ? L"No free seat: lands beside it" : L"Lands next to the player"); };
    Push(g, {498, 80, 255, 52}, Bring, L"BRING TO ME", tp && !same, true, 18, L"seat", where(me, L"Into a seat in your vehicle"));
    Push(g, {761, 80, 255, 52}, Visit, L"GO TO THEM", tp && !same, false, 18, L"seat", where(to, L"Into a seat in their vehicle"));
    // Both inventories in the same order, so amounts line up
    std::vector<int> types; for (auto& n : w_s.names) if (Has(me, n.first) || Has(to, n.first)) types.push_back(n.first);
    std::sort(types.begin(), types.end(), [](int a, int b) { return w_s.names[a] < w_s.names[b]; });
    for (auto i = w_sel.begin(); i != w_sel.end();) if (!Has(Giver(), *i)) i = w_sel.erase(i); else ++i;
    Grid(g, {24, 146, 484, 500}, Mine, me, L"YOU", types); Grid(g, {532, 146, 484, 500}, Theirs, to, to ? Upper(to->name) : L"OTHER PLAYER", types);
    // Action bar
    Box(g, {24, 658, kW - 48.f, 64}, 10, Rgb(kPanel)); bool one = w_sel.size() == 1, many = w_sel.size() > 1, can = me && to && !w_sel.empty();
    if (one) { int t = *w_sel.begin(); DrawPic(g, w_s.icons[t], {36, 666, 48, 48}); Label(g, w_s.names[t], {94, 658, 190, 64}, 18, true, Rgb(kWhite), 0, true); }
    else Label(g, many ? std::to_wstring(w_sel.size()) + L" resources selected" : L"Click a resource on either side. Ctrl+click picks several.", {40, 658, many ? 400.f : 720.f, 64}, 18, many, Rgb(many ? kWhite : kDim));
    if (one) {
        Push(g, {294, 670, 40, 40}, Minus, L"-", true, false, 24); gp::RectF f(340, 670, 92, 40); Box(g, f, 6, Rgb(0x0A1224), Rgb(kDim), 1.5f);
        Label(g, w_amount.empty() ? L"0" : w_amount, f, 22, true, Rgb(w_amount.empty() ? kDim : kWhite), 1);
        Push(g, {438, 670, 40, 40}, Plus, L"+", true, false, 24); Push(g, {486, 670, 56, 40}, Add10, L"+10", true, false, 16); Push(g, {548, 670, 62, 40}, Add100, L"+100", true, false, 16); Push(g, {616, 670, 62, 40}, Max, L"MAX", true, false, 16);
    }
    std::wstring who = to ? Upper(to->name) : L""; bool sure = many && GetTickCount64() - w_confirm < 4000;
    std::wstring act = sure ? L"CLICK AGAIN TO CONFIRM" : (w_side == Mine ? (many ? L"GIVE ALL TO " : L"GIVE TO ") : (many ? L"TAKE ALL FROM " : L"TAKE FROM ")) + who;
    if (can) Push(g, {690, 668, 316, 44}, Go, act, many || Amount() > 0, w_side == Mine, 18);
    // Result line and recent pickups
    if (!w_status.empty()) Label(g, w_status, {28, 724, kW - 56.f, 28}, 17, true, Rgb(kGold)); else Label(g, L"RECENT", {28, 724, 200, 28}, 15, true, Rgb(kDim));
    ULONGLONG now = GetTickCount64();
    for (size_t i = 0; i < w_feed.size() && i < 4; i++) {
        auto& e = w_feed[i]; float fx = 28 + (i % 2) * 508.f, fy = 752 + (i / 2) * 32.f; ULONGLONG s = now > e.time ? (now - e.time) / 1000 : 0;
        DrawPic(g, e.icon, {fx, fy + 2, 26, 26}); Label(g, e.text, {fx + 34, fy, 384, 30}, 15, false, Rgb(0xD5DEF2));
        Label(g, s < 60 ? std::to_wstring(s) + L"s" : std::to_wstring(s / 60) + L"m", {fx + 420, fy, 56, 30}, 13, false, Rgb(kDim), 2);
    }
    g.Flush(gp::FlushIntentionSync);
    SIZE sz{w, hh}; POINT src{0, 0}; BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA}; UpdateLayeredWindow(h, nullptr, nullptr, &sz, w_dc, &src, 0, &bf, ULW_ALPHA);
}

// ---- input
static void Refresh(HWND h) {
    { std::lock_guard<std::mutex> l(g_lock); w_s = g_snap; w_status = g_status; w_feed = g_feed; }
    if (!w_s.time || GetTickCount64() - w_s.time > 5000) w_s = Snapshot();
    if (!TargetView()) {   // the player we were trading with left: never carry a selection over to someone else
        w_target.clear(); w_confirm = 0; if (w_side == Theirs) { w_side = Mine; w_sel.clear(); }
        for (auto& p : w_s.players) if (!p.host) { w_target = p.id; break; }
    }
    Draw(h);
}
static void ClearStatus() { std::lock_guard<std::mutex> l(g_lock); g_status.clear(); }
static void SetAmount(int n) { int have = w_sel.size() == 1 ? Has(Giver(), *w_sel.begin()) : 0; n = (std::max)(0, (std::min)(n, have)); w_amount = n ? std::to_wstring(n) : L""; }
static void Submit() {
    auto me = HostView(), to = TargetView(); if (!me || !to || w_sel.empty()) return;
    bool many = w_sel.size() > 1; if (!many && Amount() <= 0) return;
    if (many && GetTickCount64() - w_confirm >= 4000) { w_confirm = GetTickCount64(); return; }
    w_confirm = 0; std::lock_guard<std::mutex> l(g_lock); g_status.clear();
    for (int t : w_sel) g_requests.push_back({Request::Move, w_side == Mine ? me->id : to->id, w_side == Mine ? to->id : me->id, t, many ? -1 : Amount()});
}
static void AskTeleport(bool bring) {
    auto me = HostView(), to = TargetView(); if (!me || !to) return;
    std::lock_guard<std::mutex> l(g_lock); g_status.clear(); g_requests.push_back({Request::Teleport, bring ? to->id : me->id, bring ? me->id : to->id, 0, 0});
}
static bool IsGame(HWND f) {
    DWORD pid = 0; GetWindowThreadProcessId(f, &pid); if (!pid || pid == GetCurrentProcessId()) return false;
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid); if (!p) return false;
    wchar_t n[MAX_PATH]; DWORD c = MAX_PATH; bool r = QueryFullProcessImageNameW(p, 0, n, &c) && c >= 16 && !_wcsicmp(n + c - 16, L"\\Trailmakers.exe"); CloseHandle(p); return r;
}
static void Toggle(HWND h) {
    if (IsWindowVisible(h)) { ShowWindow(h, SW_HIDE); if (IsWindow(w_game)) SetForegroundWindow(w_game); return; }
    HWND f = GetForegroundWindow(); if (IsGame(f)) w_game = f;
    RECT r; if (!IsWindow(w_game) || !GetClientRect(w_game, &r) || r.bottom < 300) { MONITORINFO mi{sizeof mi}; GetMonitorInfoW(MonitorFromWindow(f, MONITOR_DEFAULTTOPRIMARY), &mi); r = mi.rcMonitor; }
    else MapWindowPoints(w_game, nullptr, (POINT*)&r, 2);
    w_scale = (std::max)(.5f, (std::min)(2.5f, (std::min)((r.bottom - r.top) / 1080.f, (r.right - r.left) / 1200.f)));
    w_sel.clear(); w_amount.clear(); w_hot = None; w_confirm = 0; ClearStatus();
    int w = (int)(kW * w_scale), hh = (int)(kH * w_scale);
    SetWindowPos(h, HWND_TOPMOST, r.left + (r.right - r.left - w) / 2, r.top + (r.bottom - r.top - hh) / 2, w, hh, SWP_NOACTIVATE);
    Refresh(h); ShowWindow(h, SW_SHOW); SetForegroundWindow(h); SetFocus(h);
}
static void Click(HWND h, int id, int arg, bool ctrl) {
    if (id == Close) return Toggle(h);
    if (id != Go) { w_confirm = 0; ClearStatus(); }
    if (id == Player) { int i = 0; for (auto& p : w_s.players) if (!p.host && i++ == arg && p.id != w_target) { w_target = p.id; w_confirm = 0; if (w_side == Theirs) { w_side = Mine; w_sel.clear(); } w_amount.clear(); break; } }
    if (id == Mine || id == Theirs) {
        if (id != w_side || !ctrl) { bool again = id == w_side && w_sel.size() == 1 && w_sel.count(arg); w_sel.clear(); if (!again) w_sel.insert(arg); }
        else if (!w_sel.erase(arg)) w_sel.insert(arg);
        w_side = id; w_amount.clear();
    }
    if (id == Minus) SetAmount(Amount() - 1);
    if (id == Plus) SetAmount(Amount() + 1);
    if (id == Add10) SetAmount(Amount() + 10);
    if (id == Add100) SetAmount(Amount() + 100);
    if (id == Max) SetAmount(INT_MAX);
    if (id == Go) Submit();
    if (id == Bring || id == Visit) AskTeleport(id == Bring);
    Refresh(h);
}
static const Hit* HitAt(LPARAM l) { float x = GET_X_LPARAM(l) / w_scale, y = GET_Y_LPARAM(l) / w_scale; for (auto& k : w_hits) if (k.r.Contains(x, y)) return &k; return nullptr; }
static LRESULT CALLBACK WndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: SetTimer(h, 1, 100, nullptr); return 0;
    case WM_TIMER: {   // the hotkey is only taken while the game or this window is in front
        HWND f = GetForegroundWindow(); bool want = f == h || IsGame(f);
        if (want && !w_hotkey) w_hotkey = RegisterHotKey(h, 1, MOD_NOREPEAT, w_key) != 0;
        if (!want && w_hotkey) { UnregisterHotKey(h, 1); w_hotkey = false; }
        if (IsWindowVisible(h)) Refresh(h);
        return 0;
    }
    case WM_HOTKEY: case WM_SHAREMOD_TOGGLE: Toggle(h); return 0;
    case WM_NCHITTEST: { POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ScreenToClient(h, &p); return p.y < 62 * w_scale && p.x < (kW - 70) * w_scale ? HTCAPTION : HTCLIENT; }   // drag by the header
    case WM_MOUSEMOVE: {
        const Hit* k = HitAt(l); int id = k ? k->id : None, a = k ? k->arg : 0;
        if (id != w_hot || a != w_hotArg) { w_hot = id; w_hotArg = a; Draw(h); }
        TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); return 0;
    }
    case WM_MOUSELEAVE: w_hot = None; Draw(h); return 0;
    case WM_LBUTTONDOWN: if (const Hit* k = HitAt(l)) { Hit c = *k; Click(h, c.id, c.arg, (w & MK_CONTROL) != 0); } return 0;
    case WM_CHAR:
        if (w_sel.size() == 1 && w >= '0' && w <= '9' && w_amount.size() < 5) { SetAmount(Amount() * 10 + (int)(w - '0')); ClearStatus(); Refresh(h); }
        if (w == VK_BACK && !w_amount.empty()) { w_amount.pop_back(); Refresh(h); }
        if (w == VK_RETURN && w_sel.size() == 1) { Submit(); Refresh(h); }
        if (w == VK_ESCAPE) Toggle(h);
        return 0;
    case WM_SHAREMOD_BITMAP: return (LRESULT)w_bmp;
    case WM_SHAREMOD_FIND: for (auto& k : w_hits) if (k.id == (int)w && k.arg == (int)l) return MAKELPARAM((k.r.X + k.r.Width / 2) * w_scale, (k.r.Y + k.r.Height / 2) * w_scale); return 0;
    case WM_CLOSE: ShowWindow(h, SW_HIDE); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static std::unique_ptr<gp::PrivateFontCollection> LoadUiFont(const wchar_t* f) {
    auto c = std::make_unique<gp::PrivateFontCollection>(); if (c->AddFontFile((g_ui / f).c_str()) != gp::Ok || c->GetFamilyCount() < 1) c.reset(); return c;
}
static DWORD WINAPI WindowThread(LPVOID module) {
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    gp::GdiplusStartupInput in; ULONG_PTR token; if (gp::GdiplusStartup(&token, &in, nullptr) != gp::Ok) return 0;
    w_bold = LoadUiFont(L"font-bold.ttf"); w_regular = LoadUiFont(L"font-regular.ttf");
    WNDCLASSW c{}; c.lpfnWndProc = WndProc; c.hInstance = (HMODULE)module; c.lpszClassName = L"ShareModResources"; c.hCursor = LoadCursor(nullptr, IDC_ARROW); RegisterClassW(&c);
    HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TOOLWINDOW, c.lpszClassName, L"Trailmakers resources", WS_POPUP, 0, 0, kW, kH, nullptr, nullptr, c.hInstance, nullptr);
    MSG m; while (h && GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    return 0;
}
