// Trailmakers ShareMod: shares resource pickups and chest unlocks between everyone in a co-op session.
//
// Loaded as a version.dll proxy. All game logic lives on the host's server process, so only the host
// needs this. Everything is looked up by name at runtime; if any lookup fails (e.g. after a game
// update) the mod installs nothing and the game runs unmodified.
#include <windows.h>
#include <shlobj.h>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <string>
#include <vector>
#include <set>
#include <algorithm>
#include <filesystem>
#include <system_error>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#include <windowsx.h>
#include "window.h"
namespace fs = std::filesystem;
typedef void* P;

// ---------------------------------------------------------------- version.dll forwarding
static HMODULE g_self;
static FARPROC RealVersion(const char* n) {
    static HMODULE real = [] {
        wchar_t p[MAX_PATH]; GetSystemDirectoryW(p, MAX_PATH);
        return LoadLibraryW((std::wstring(p) + L"\\version.dll").c_str());
    }();
    return real ? GetProcAddress(real, n) : nullptr;
}
#define FWD(ret, name, params, args)                                              \
    extern "C" ret WINAPI X_##name params {                                       \
        static auto f = (ret(WINAPI*) params)RealVersion(#name);                  \
        return f ? f args : (ret)0;                                               \
    }
FWD(BOOL, GetFileVersionInfoA, (LPCSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
FWD(BOOL, GetFileVersionInfoW, (LPCWSTR a, DWORD b, DWORD c, LPVOID d), (a, b, c, d))
FWD(int, GetFileVersionInfoByHandle, (P a, P b, P c, P d), (a, b, c, d))
FWD(BOOL, GetFileVersionInfoExA, (DWORD f_, LPCSTR a, DWORD b, DWORD c, LPVOID d), (f_, a, b, c, d))
FWD(BOOL, GetFileVersionInfoExW, (DWORD f_, LPCWSTR a, DWORD b, DWORD c, LPVOID d), (f_, a, b, c, d))
FWD(DWORD, GetFileVersionInfoSizeA, (LPCSTR a, LPDWORD b), (a, b))
FWD(DWORD, GetFileVersionInfoSizeW, (LPCWSTR a, LPDWORD b), (a, b))
FWD(DWORD, GetFileVersionInfoSizeExA, (DWORD f_, LPCSTR a, LPDWORD b), (f_, a, b))
FWD(DWORD, GetFileVersionInfoSizeExW, (DWORD f_, LPCWSTR a, LPDWORD b), (f_, a, b))
FWD(DWORD, VerFindFileA, (DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPSTR e, PUINT g, LPSTR h, PUINT i), (a, b, c, d, e, g, h, i))
FWD(DWORD, VerFindFileW, (DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPWSTR e, PUINT g, LPWSTR h, PUINT i), (a, b, c, d, e, g, h, i))
FWD(DWORD, VerInstallFileA, (DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPCSTR e, LPCSTR g, LPSTR h, PUINT i), (a, b, c, d, e, g, h, i))
FWD(DWORD, VerInstallFileW, (DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPCWSTR e, LPCWSTR g, LPWSTR h, PUINT i), (a, b, c, d, e, g, h, i))
FWD(DWORD, VerLanguageNameA, (DWORD a, LPSTR b, DWORD c), (a, b, c))
FWD(DWORD, VerLanguageNameW, (DWORD a, LPWSTR b, DWORD c), (a, b, c))
FWD(BOOL, VerQueryValueA, (LPCVOID a, LPCSTR b, LPVOID* c, PUINT d), (a, b, c, d))
FWD(BOOL, VerQueryValueW, (LPCVOID a, LPCWSTR b, LPVOID* c, PUINT d), (a, b, c, d))

// ---------------------------------------------------------------- folders, log, settings
static fs::path g_data;   // Documents\TrailMakersShareMod
static FILE* g_log;
static void Log(const char* f, ...) {
    if (!g_log) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(g_log, "%02d:%02d:%02d ", t.wHour, t.wMinute, t.wSecond);
    va_list a; va_start(a, f); vfprintf(g_log, f, a); va_end(a);
    fputc('\n', g_log); fflush(g_log);
}
static fs::path Known(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr; fs::path r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) r = p;
    CoTaskMemFree(p); return r;
}
static int Setting(const wchar_t* k, int def) {
    return (int)GetPrivateProfileIntW(L"ShareMod", k, def, (g_data / L"settings.ini").c_str());
}

// ---------------------------------------------------------------- save backup
static bool SameBytes(const fs::path& a, const fs::path& b) {
    FILE *x = _wfopen(a.c_str(), L"rb"), *y = _wfopen(b.c_str(), L"rb");
    bool ok = x && y; char p[8192], q[8192];
    while (ok) {
        size_t n = fread(p, 1, sizeof p, x), m = fread(q, 1, sizeof q, y);
        if (n != m || memcmp(p, q, n)) ok = false;
        if (!n) break;
    }
    if (x) fclose(x); if (y) fclose(y);
    return ok;
}
static int CopyVerified(const fs::path& from, const fs::path& to) {   // file count, throws on any failure
    int n = 0;
    for (auto& e : fs::recursive_directory_iterator(from)) {
        if (!e.is_regular_file()) continue;
        fs::path dst = to / fs::relative(e.path(), from);
        fs::create_directories(dst.parent_path());
        fs::copy_file(e.path(), dst);
        if (!SameBytes(e.path(), dst)) throw std::runtime_error("copy does not match original");
        n++;
    }
    return n;
}
static bool Backup() {
    try {
        fs::path saves = Known(FOLDERID_Documents) / L"TrailMakers";
        fs::path profile = Known(FOLDERID_LocalAppDataLow) / L"Flashbulb" / L"Trailmakers" / L"BackendProfile";
        if (!fs::exists(saves / L"SaveGames")) { Log("Backup: no saves exist yet, nothing to back up"); return true; }
        SYSTEMTIME t; GetLocalTime(&t); wchar_t name[64];
        swprintf(name, 64, L"%04d-%02d-%02d_%02d-%02d-%02d_%lu", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, GetCurrentProcessId());
        fs::path root = g_data / L"backups", tmp = root / (std::wstring(L"incomplete_") + name), dst = root / name;
        int n = CopyVerified(saves, tmp / L"TrailMakers");
        if (fs::exists(profile)) n += CopyVerified(profile, tmp / L"BackendProfile");
        fs::rename(tmp, dst);
        Log("Backup: %d files saved and verified in %ls", n, dst.c_str());
        // Prune only folders this mod named itself ("2026-..."), oldest first.
        int keep = (std::max)(5, Setting(L"BackupsToKeep", 40));
        std::vector<fs::path> all;
        for (auto& e : fs::directory_iterator(root)) {
            auto s = e.path().filename().wstring();
            if (e.is_directory() && s.size() > 20 && s[0] == L'2' && s[4] == L'-' && s[7] == L'-' && s[10] == L'_') all.push_back(e.path());
        }
        std::sort(all.begin(), all.end());
        std::error_code ec;
        for (size_t i = 0; i + keep < all.size(); i++) fs::remove_all(all[i], ec);
        return true;
    } catch (const std::exception& e) { Log("Backup FAILED: %s", e.what()); return false; }
}

// ---------------------------------------------------------------- il2cpp API
static BYTE* g_ga;
static void* Export(BYTE* m, const char* n) {
    auto nt = (IMAGE_NT_HEADERS*)(m + ((IMAGE_DOS_HEADER*)m)->e_lfanew);
    auto ex = (IMAGE_EXPORT_DIRECTORY*)(m + nt->OptionalHeader.DataDirectory[0].VirtualAddress);
    auto names = (DWORD*)(m + ex->AddressOfNames); auto ords = (WORD*)(m + ex->AddressOfNameOrdinals); auto fns = (DWORD*)(m + ex->AddressOfFunctions);
    for (DWORD i = 0; i < ex->NumberOfNames; i++) if (!strcmp((char*)m + names[i], n)) return m + fns[ords[i]];
    return nullptr;
}
#define API(X) \
    X(P, il2cpp_domain_get, ()) X(P*, il2cpp_domain_get_assemblies, (P, size_t*)) X(P, il2cpp_assembly_get_image, (P)) \
    X(const char*, il2cpp_image_get_name, (P)) X(P, il2cpp_class_from_name, (P, const char*, const char*)) \
    X(P, il2cpp_class_get_methods, (P, P*)) X(const char*, il2cpp_method_get_name, (P)) X(uint32_t, il2cpp_method_get_param_count, (P)) \
    X(P, il2cpp_method_get_param, (P, uint32_t)) X(P, il2cpp_method_get_return_type, (P)) X(char*, il2cpp_type_get_name, (P)) X(void, il2cpp_free, (void*)) \
    X(P, il2cpp_class_get_field_from_name, (P, const char*)) X(size_t, il2cpp_field_get_offset, (P)) \
    X(P, il2cpp_field_get_type, (P)) X(P, il2cpp_class_from_type, (P)) \
    X(P, il2cpp_object_get_class, (P)) X(P, il2cpp_object_get_virtual_method, (P, P)) X(void, il2cpp_field_static_get_value, (P, void*)) X(P, il2cpp_object_new, (P))
#define X(r, n, a) static r(*n) a;
API(X)
#undef X
static bool g_ok;
static P Class(const char* name, const char* ns = "", const char* image = "Assembly-CSharp.dll") {
    size_t n; P* as = il2cpp_domain_get_assemblies(il2cpp_domain_get(), &n);
    for (size_t i = 0; i < n; i++) {
        P im = il2cpp_assembly_get_image(as[i]);
        if (strcmp(il2cpp_image_get_name(im), image)) continue;
        if (P c = il2cpp_class_from_name(im, ns, name)) return c;
    }
    Log("Lookup failed: class %s", name); g_ok = false; return nullptr;
}
static size_t FieldOf(P c, const char* cls, const char* f) {
    P x = c ? il2cpp_class_get_field_from_name(c, f) : nullptr;
    size_t o = x ? il2cpp_field_get_offset(x) : 0;
    if (o < 0x10) { Log("Lookup failed: field %s.%s", cls, f); g_ok = false; return 0; }   // 0x10 = object header
    return o;
}
static size_t Field(const char* cls, const char* f, const char* ns = "", const char* image = "Assembly-CSharp.dll") {
    return FieldOf(Class(cls, ns, image), cls, f);
}
// params: comma separated exact type names, so a changed signature is treated as "not found".
static P MethodIn(P c, const char* cls, const char* name, const char* params) {   // returns the MethodInfo
    P it = nullptr; if (!c) return nullptr;
    while (P m = il2cpp_class_get_methods(c, &it)) {
        if (strcmp(il2cpp_method_get_name(m), name)) continue;
        std::string s;
        for (uint32_t i = 0; i < il2cpp_method_get_param_count(m); i++) {
            char* t = il2cpp_type_get_name(il2cpp_method_get_param(m, i));
            if (i) s += ","; s += t; il2cpp_free(t);
        }
        if (s == params && *(void**)m) return m;
    }
    Log("Lookup failed: method %s.%s(%s)", cls, name, params); g_ok = false; return nullptr;
}

static void* Code(P m) { return m ? *(void**)m : nullptr; }   // MethodInfo::methodPointer is the first member
static void* Method(const char* cls, const char* name, const char* params, const char* ns = "", const char* image = "Assembly-CSharp.dll") {
    return Code(MethodIn(Class(cls, ns, image), cls, name, params));
}

// ---------------------------------------------------------------- inline hooks
static BYTE* Near(BYTE* t) {   // executable memory within rel32 range of GameAssembly code
    static BYTE* page; static size_t used;
    if (!page || used + 64 > 4096) {
        page = nullptr; used = 0;
        for (intptr_t d = 0x10000; d < 0x70000000 && !page; d += 0x10000) {
            BYTE* base = (BYTE*)((intptr_t)t & ~0xFFFFll);
            page = (BYTE*)VirtualAlloc(base - d, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
            if (!page) page = (BYTE*)VirtualAlloc(base + d, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
        }
        if (!page) return nullptr;
    }
    BYTE* r = page + used; used += 64; return r;
}
// Length of one position-independent prologue instruction; 0 = not recognised, so refuse to hook.
static int PrologueLen(const BYTE* p) {
    int i = 0; bool rex = (p[0] & 0xF0) == 0x40; if (rex) i = 1;
    BYTE op = p[i];
    if (op >= 0x50 && op <= 0x57) return i + 1;                                   // push reg
    if (rex && op == 0x83 && p[i + 1] == 0xEC) return i + 3;                      // sub rsp, imm8
    if (rex && op == 0x81 && p[i + 1] == 0xEC) return i + 6;                      // sub rsp, imm32
    if (op == 0x89 || op == 0x8B) {                                               // mov
        BYTE m = p[i + 1]; int mod = m >> 6, rm = m & 7;
        if (mod == 3) return i + 2;
        if (mod == 0) return 0;
        return i + 2 + (rm == 4 ? 1 : 0) + (mod == 1 ? 1 : 4);
    }
    return 0;
}
struct Hook { void* target; void* detour; void** original; BYTE* tramp; int len; const char* name; };
static void Jmp64(BYTE* at, void* to) { at[0] = 0xFF; at[1] = 0x25; *(DWORD*)(at + 2) = 0; *(void**)(at + 6) = to; }
static bool Prepare(Hook& h) {     // builds the trampoline, changes no game code
    BYTE* t = (BYTE*)h.target; int n = 0;
    while (n < 5) { int l = PrologueLen(t + n); if (!l) { Log("Cannot hook %s: unfamiliar code", h.name); return false; } n += l; }
    BYTE* b = Near(t); if (!b) { Log("Cannot hook %s: no memory nearby", h.name); return false; }
    Jmp64(b, h.detour);                          // +0  relay to detour
    memcpy(b + 16, t, n); Jmp64(b + 16 + n, t + n);   // +16 original prologue, then back
    h.tramp = b; h.len = n; *h.original = b + 16; return true;
}
static void Commit(Hook& h) {
    BYTE* t = (BYTE*)h.target; DWORD old;
    VirtualProtect(t, h.len, PAGE_EXECUTE_READWRITE, &old);
    t[0] = 0xE9; *(int32_t*)(t + 1) = (int32_t)(h.tramp - (t + 5));
    for (int i = 5; i < h.len; i++) t[i] = 0x90;
    VirtualProtect(t, h.len, old, &old); FlushInstructionCache(GetCurrentProcess(), t, h.len);
}

// ---------------------------------------------------------------- game layout
static size_t oTypeId, oSeatUser, oProxy, oUserName, oPlatformId, oHostId, oWorldOwner, oResInv, oInvList, oInvItems, oInvSize, oItemType, oItemAmount, oParticipant, oSession, oPlayers, oItems, oSize, oCached, oPickupPlayer, oGold, oPlayerBlocks, oPlayerRes;
static const size_t kArrayData = 0x20;   // Il2CppArray header size on x64
template <class T> static T& At(P o, size_t off) { return *(T*)((char*)o + off); }
static bool Alive(P o) { return o && At<P>(o, oCached); }   // Unity objects lose m_CachedPtr when destroyed
static std::vector<P> Others(P player) {
    std::vector<P> r; if (!Alive(player)) return r;
    P session = At<P>(player, oSession); if (!Alive(session)) return r;
    P list = At<P>(session, oPlayers); if (!list) return r;
    P arr = At<P>(list, oItems); int n = At<int>(list, oSize);
    for (int i = 0; arr && i < n; i++) { P p = At<P>(arr, kArrayData + 8 * i); if (p != player && Alive(p)) r.push_back(p); }
    return r;
}

static thread_local bool t_sharing;            // true while we hand out copies, so copies are not copied again
static thread_local int t_mute;                // >0 inside save migration / level rewards
static thread_local P t_pickupPlayer;          // set while a resource pickup is being collected
static thread_local P t_lootPlayer;            // set while a chest or node hands out parts
static thread_local P t_shareFrom;             // whose find is being copied to the others
static thread_local bool t_capture; static thread_local P t_types, t_amounts;
template <class T> struct Scoped { T& v; T old; Scoped(T& r, T n) : v(r), old(r) { r = n; } ~Scoped() { v = old; } };

static std::wstring Str(P s) { return s ? std::wstring((wchar_t*)((char*)s + 0x14), At<int>(s, 0x10)) : std::wstring(); }
static std::string Utf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr); std::string b(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &b[0], n, nullptr, nullptr); return b;
}
static std::wstring PlayerId(P p) { P x = At<P>(p, oProxy); return Alive(x) ? Str(At<P>(x, oPlatformId)) : L""; }
static std::wstring PlayerName(P p) { P x = p ? At<P>(p, oProxy) : nullptr; std::wstring n = Alive(x) ? Str(At<P>(x, oUserName)) : L""; return n.empty() ? L"Player" : n; }
static void Feed(const std::wstring& icon, const std::wstring& text) {
    std::lock_guard<std::mutex> l(g_lock); g_feed.push_front({icon, text, GetTickCount64()}); if (g_feed.size() > 8) g_feed.pop_back();
}

template <class Fn> static void Share(const std::wstring& what, P player, Fn give, const std::wstring& icon = L"chest") {
    Scoped<bool> s(t_sharing, true); Scoped<P> f(t_shareFrom, player);
    int n = 0;
    auto others = Others(player); std::wstring who = PlayerName(player); std::string w = Utf8(what);
    if (others.empty()) { Log("Got %s (nobody else to share with)", w.c_str()); Feed(icon, who + L" got " + what); return; }
    for (P o : others) {
        try { give(o); n++; }
        catch (...) { Log("Sharing %s with one player failed (game threw an exception)", w.c_str()); }
    }
    if (n) { Log("Shared %s from %s with %d other player(s)", w.c_str(), Utf8(who).c_str(), n); Feed(icon, who + L" got " + what + L", shared"); }
}

// ---------------------------------------------------------------- names
static std::map<int, std::wstring> g_names;    // main thread only
static P(*getResourceName)(P, int, P); static P(*getResourceType)(P, int, P); static P(*getObjectName)(P, P);
static std::wstring ResourceName(P component, int type) {
    auto it = g_names.find(type); if (it != g_names.end()) return it->second;
    std::wstring n;
    try { n = Str(getResourceName(component, type, nullptr)); } catch (...) {}
    if (n.empty()) try { if (P t = getResourceType(component, type, nullptr)) n = Str(getObjectName(t, nullptr)); } catch (...) {}
    if (n.empty()) return L"Resource #" + std::to_wstring(type);   // not cached: names may simply not be loaded yet
    return g_names[type] = n;
}

static std::wstring IconName(P component, int type) {   // asset name, e.g. CollectibleResourceType_Iron -> Iron
    static std::map<int, std::wstring> cache; auto it = cache.find(type); if (it != cache.end()) return it->second;
    std::wstring n; try { if (P t = getResourceType(component, type, nullptr)) n = Str(getObjectName(t, nullptr)); } catch (...) {}
    if (n.empty()) return n;
    size_t u = n.find(L'_'); return cache[type] = u == std::wstring::npos ? n : n.substr(u + 1);
}

// ---------------------------------------------------------------- resources
static P(*getResources)(P, P); static P(*getBlocks)(P, P); static P(*getCharPlayer)(P, P);
static void(*addResources)(P, int, int, bool, P);
static void(*oFixedUpdate)(P, P);
static void hFixedUpdate(P self, P mi) { Scoped<P> s(t_pickupPlayer, At<P>(self, oPickupPlayer)); oFixedUpdate(self, mi); }

static int(*oAddAmount)(P, int, int, P);
static int hAddAmount(P self, int type, int amount, P mi) {
    int r = oAddAmount(self, type, amount, mi);
    P who = t_pickupPlayer;
    if (who && !t_sharing && amount > 0) {
        P mine = getResources(who, nullptr);
        Share(std::to_wstring(amount) + L" x " + (mine ? ResourceName(mine, type) : L"resource"), who,
              [&](P o) { if (P c = getResources(o, nullptr)) addResources(c, type, amount, true, nullptr); }, mine ? IconName(mine, type) : L"");
    }
    return r;
}
static void(*oConsume)(P, P, P);               // repair tokens, charge berries
static void hConsume(P self, P type, P mi) {
    oConsume(self, type, mi);
    P who = t_pickupPlayer;
    if (who && !t_sharing) {
        int id = type ? At<int>(type, oTypeId) : -1;
        Share(L"1 x " + ResourceName(self, id), who, [&](P o) { if (P c = getResources(o, nullptr)) oConsume(c, type, mi); }, IconName(self, id));
    }
}
// The game gives *nearby* players their own copy of node loot. We already share every collected pickup
// with everyone, so return an empty list here or nearby players would be paid twice.
static P(*oFilter)(P, P, P, int, P);
static P hFilter(P mode, P players, P origin, int type, P mi) {
    P r = oFilter(mode, players, origin, type, mi);
    return r ? il2cpp_object_new(il2cpp_object_get_class(r)) : r;   // zeroed List<T>: Count == 0
}

// ---------------------------------------------------------------- parts from chests and nodes
static void(*oGenerate)(P, P*, P*, P);
static void hGenerate(P self, P* types, P* amounts, P mi) {
    oGenerate(self, types, amounts, mi);
    if (t_capture) { t_types = *types; t_amounts = *amounts; t_capture = false; }
}
static void(*addBlockLists)(P, P, P, bool, P);
static bool SamePool(P a, P b); static P PoolOwner(P component);   // see "shared crafted parts"
static void(*oAddLoot)(P, P, bool, P);
static void hAddLoot(P self, P table, bool show, P mi) {
    P who = t_lootPlayer;
    if (t_sharing && SamePool(t_shareFrom, PoolOwner(self))) return;   // the pool passes these parts on; a second copy would count double
    if (!who || t_sharing) return oAddLoot(self, table, show, mi);
    t_types = t_amounts = nullptr;
    { Scoped<bool> c(t_capture, true); oAddLoot(self, table, show, mi); }
    P types = t_types, amounts = t_amounts;   // same roll for everyone
    if (types && amounts) Share(L"parts from a chest", who, [&](P o) { if (P c = SamePool(who, o) ? nullptr : getBlocks(o, nullptr)) addBlockLists(c, types, amounts, true, nullptr); });
}
static void(*oCrateEnter)(P, P, P);
static void hCrateEnter(P self, P character, P mi) { Scoped<P> s(t_lootPlayer, character ? getCharPlayer(character, nullptr) : nullptr); oCrateEnter(self, character, mi); }
static void(*oSpawnPickups)(P, int, int, P, P, P);
static void hSpawnPickups(P self, int cur, int prev, P player, P damage, P mi) { Scoped<P> s(t_lootPlayer, player); oSpawnPickups(self, cur, prev, player, damage, mi); }

// ---------------------------------------------------------------- one-time unlocks (the game ignores repeats per player)
static void(*oVehicle)(P, P, P);
static void hVehicle(P self, P player, P mi) {
    oVehicle(self, player, mi);
    if (!t_sharing) Share(L"a vehicle/blueprint chest", player, [&](P o) { oVehicle(self, o, mi); });
}
static void(*oPower)(P, P, bool, P);
static void hPower(P self, P player, bool announced, P mi) {
    oPower(self, player, announced, mi);
    if (!t_sharing && !t_mute) Share(L"a power core crate", player, [&](P o) { oPower(self, o, announced, mi); });
}
static void(*oBlockCrate)(P, P, bool, P);
static void hBlockCrate(P self, P player, bool announced, P mi) {
    oBlockCrate(self, player, announced, mi);
    if (!t_sharing && !t_mute) Share(L"a part crate", player, [&](P o) { oBlockCrate(self, o, announced, mi); });
}
static P(*getGoldPlayer)(P, P);
static bool(*oGoldUnlock)(P, P, bool, P);
static bool hGoldUnlock(P self, P pickup, bool announced, P mi) {
    bool r = oGoldUnlock(self, pickup, announced, mi);
    if (r && !t_sharing) if (P who = getGoldPlayer(self, nullptr))
        Share(L"a gold chest", who, [&](P o) { if (P g = At<P>(o, oGold)) oGoldUnlock(g, pickup, announced, mi); });
    return r;
}
static void(*oMigrate)(P, uint32_t, P, P);
static void hMigrate(P self, uint32_t xp, P player, P mi) { Scoped<int> m(t_mute, t_mute + 1); oMigrate(self, xp, player, mi); }
static void(*oLevelCrates)(P, P, P);
static void hLevelCrates(P types, P player, P mi) { Scoped<int> m(t_mute, t_mute + 1); oLevelCrates(types, player, mi); }

// ---------------------------------------------------------------- resource window, game side
static int(*getAmount)(P, int, P); static void(*subtract)(P, int, int, P); static void(*scheduleSave)(P, P);
static const int kMaxStack = 9999;             // cap applied by the game's own AddAmount
static void Save(P component) { P inv = At<P>(component, oResInv), part = Alive(inv) ? At<P>(inv, oParticipant) : nullptr; if (Alive(part)) scheduleSave(part, nullptr); }
// Moves resources. The giver loses exactly what the receiver's count went up by, so nothing is duplicated or lost.
static int Transfer(P from, P to, int type, int amount) {
    P a = getResources(from, nullptr), b = getResources(to, nullptr); if (!Alive(a) || !Alive(b) || a == b) return 0;
    int have = getAmount(a, type, nullptr), before = getAmount(b, type, nullptr);
    if (amount < 0) amount = have;
    amount = (std::min)({amount, have, kMaxStack - before}); if (amount <= 0) return 0;
    Scoped<bool> s(t_sharing, true);
    try { addResources(b, type, amount, true, nullptr); } catch (...) { Log("Give: the game threw while adding; counting what arrived"); }
    int moved = getAmount(b, type, nullptr) - before; if (moved <= 0) return 0;
    subtract(a, type, moved, nullptr);
    Save(a); Save(b);
    return moved;
}

// ---------------------------------------------------------------- teleport
// The same steps the game's own mod API uses to seat a player: leave the current seat, then enter the
// first free one in the other vehicle (distance does not matter). Without a free seat: appear next to it.
struct V3 { float x, y, z; };
static bool g_teleport;                        // all lookups for this section succeeded
static P(*getVehicle)(P, P); static P(*getGraph)(P, P); static P(*findSeat)(P, P); static bool(*leaveSeat)(P, P, P);
static P(*getCharacter)(P, P); static P(*getMovement)(P, P); static P(*getInSeat)(P, P); static void(*enterSeat)(P, P, P);
static void(*moveTo)(P, const V3*, const V3*, P); static V3*(*getPosition)(V3*, P, P); static V3*(*getForward)(V3*, P, P);
static bool(*isDead)(P, P); static bool(*isBuilding)(P, P);
static P Vehicle(P player) { P v = getVehicle(player, nullptr); return Alive(v) ? v : nullptr; }
static P FreeSeat(P vehicle) { P g = vehicle ? getGraph(vehicle, nullptr) : nullptr, s = Alive(g) ? findSeat(g, nullptr) : nullptr; return Alive(s) ? s : nullptr; }
static std::wstring TeleportPlayer(P who, P to) {
    std::wstring a = PlayerName(who), b = PlayerName(to);
    for (P p : {who, to}) {
        if (isDead(p, nullptr)) return PlayerName(p) + L" is respawning. Try again in a moment.";
        if (isBuilding(p, nullptr)) return PlayerName(p) + L" is in the builder. Leave it first, then teleport.";
    }
    P ch = getCharacter(who, nullptr), tch = getCharacter(to, nullptr), mv = Alive(ch) ? getMovement(ch, nullptr) : nullptr;
    if (!Alive(mv) || !Alive(tch)) return L"Teleport is not possible right now.";
    P car = Vehicle(to); if (car && Vehicle(who) == car) return a + L" and " + b + L" are already in the same vehicle.";
    V3 pos, f; getPosition(&pos, to, nullptr); getForward(&f, tch, nullptr);
    P seat = FreeSeat(car);
    leaveSeat(who, nullptr, nullptr);
    if (seat) {
        try { if (P st = getInSeat(mv, nullptr)) enterSeat(st, seat, nullptr); } catch (...) { Log("Teleport: the game refused the seat"); }
        if (At<P>(seat, oSeatUser) == mv) return a + L" is now in " + b + L"'s vehicle.";
    }
    // On foot: just above the other player, a spot known to be free. By a vehicle: off to its right and a little higher.
    float side = car ? 5.f : 0.f, up = car ? 3.f : 2.2f; V3 dst{pos.x + f.z * side, pos.y + up, pos.z - f.x * side};
    moveTo(mv, &dst, &f, nullptr);
    return a + L" teleported to " + b + (car ? L". The vehicle had no free seat." : L".");
}

// ---------------------------------------------------------------- unlock sync
// Every player keeps their own unlocks, so things opened apart stay missing. Once after somebody joins,
// each player is given what any other player already has. It only ever adds. Every step goes through the
// game's own "try unlock", which ignores what a player already owns.
static bool g_sync;                            // all lookups for this section succeeded
static size_t oBlockSys, oPowerSys, oVehicleSys, oBlockSet, oSetSlots, oSetLast, oGuidSet, oGuidSlots, oGuidLast, oPowerIds, oGoldIds, oBlockTags, oPowerMgr, oGoldMgr, oCrates, oCrateId, oPickups;
static int g_accountTags;                      // blocks tied to an account, not to a world
static P g_pickupId;                           // IGoldPickup.get_Id
static bool(*unlockBlock)(P, P, bool, P); static bool(*needsDlc)(P, P, P); static bool(*unlockVehicle)(P, P, bool, P); static bool(*canSave)(P, P);
static std::vector<P> Items(P list) {
    std::vector<P> r; P a = list ? At<P>(list, oItems) : nullptr;   // List<T> has the same layout for every reference type
    for (int i = 0, n = a ? At<int>(list, oSize) : 0; i < n; i++) if (P x = At<P>(a, kArrayData + 8 * i)) r.push_back(x);
    return r;
}
static std::vector<P> SetItems(P set, size_t slots, size_t last) {   // HashSet<T>: slots of { int hash (-1 = free); int next; T value }
    std::vector<P> r; P a = set ? At<P>(set, slots) : nullptr;
    for (int i = 0, n = a ? At<int>(set, last) : 0; i < n; i++) { size_t o = kArrayData + 16 * i; if (At<int>(a, o) >= 0) if (P x = At<P>(a, o + 8)) r.push_back(x); }
    return r;
}
static std::set<std::wstring> Ids(const std::vector<P>& strings) { std::set<std::wstring> r; for (P x : strings) r.insert(Str(x)); return r; }
struct Joined { ULONGLONG since; bool done; int blocks, cores, vehicles, gold; };
static std::map<P, Joined> g_joined;           // player -> progress, main thread only
static std::set<std::pair<P, P>> g_tried;      // player, item: never retry something the game turned down
static P Participant(P p) { P c = getResources(p, nullptr), inv = Alive(c) ? At<P>(c, oResInv) : nullptr, x = Alive(inv) ? At<P>(inv, oParticipant) : nullptr; return Alive(x) ? x : nullptr; }
// A joining player's save is restored before their character exists, and restoring replaces the lists.
static bool Settled(P p) {
    if (GetTickCount64() - g_joined[p].since < 10000) return false;
    try { P x = Participant(p); return x && Alive(getCharacter(p, nullptr)) && canSave(x, nullptr); } catch (...) { return false; }   // half loaded: not yet
}
static bool GiveMissing(P session, P to, P from, int& budget) {   // false = stopped early, continue next time
    Scoped<P> f(t_shareFrom, from);
    Joined& j = g_joined[to]; auto offer = [&](P item) { return g_tried.insert({to, item}).second; };
    auto attempt = [&](int& count, const char* what, auto unlock) { budget--; try { if (unlock()) count++; } catch (...) { Log("Unlock sync: the game refused a %s", what); } };
    P tb = At<P>(to, oBlockSys), fb = At<P>(from, oBlockSys), tp = At<P>(to, oPowerSys), fp = At<P>(from, oPowerSys), tv = At<P>(to, oVehicleSys), fv = At<P>(from, oVehicleSys), tg = At<P>(to, oGold), fg = At<P>(from, oGold);
    if (Alive(tb) && Alive(fb)) {
        auto have = SetItems(At<P>(tb, oBlockSet), oSetSlots, oSetLast); std::set<P> mine(have.begin(), have.end());
        for (P b : SetItems(At<P>(fb, oBlockSet), oSetSlots, oSetLast)) {
            if (mine.count(b) || (At<int>(b, oBlockTags) & g_accountTags)) continue;
            if (budget <= 0) return false;
            if (!offer(b)) continue;
            bool dlc = true; try { dlc = needsDlc(tb, b, nullptr); } catch (...) {}
            if (!dlc) attempt(j.blocks, "block", [&] { return unlockBlock(tb, b, false, nullptr); });   // never hands out DLC the receiver does not own
        }
    }
    P mgr = At<P>(session, oPowerMgr);
    if (Alive(tp) && Alive(fp) && Alive(mgr)) {
        auto mine = Ids(Items(At<P>(tp, oPowerIds))), theirs = Ids(Items(At<P>(fp, oPowerIds)));
        for (P c : Items(At<P>(mgr, oCrates))) {
            std::wstring id = Alive(c) ? Str(At<P>(c, oCrateId)) : L""; if (id.empty() || mine.count(id) || !theirs.count(id)) continue;
            if (budget <= 0) return false;
            if (offer(c)) attempt(j.cores, "power core crate", [&] { oPower(c, to, false, nullptr); return true; });
        }
    }
    if (Alive(tv) && Alive(fv)) {
        auto mine = Ids(SetItems(At<P>(tv, oGuidSet), oGuidSlots, oGuidLast));
        for (P g : SetItems(At<P>(fv, oGuidSet), oGuidSlots, oGuidLast)) {
            if (mine.count(Str(g))) continue;
            if (budget <= 0) return false;
            if (offer(g)) attempt(j.vehicles, "vehicle", [&] { return unlockVehicle(tv, g, false, nullptr); });   // false: blocks are handled above
        }
    }
    mgr = At<P>(session, oGoldMgr);
    if (Alive(tg) && Alive(fg) && Alive(mgr)) {
        auto mine = Ids(Items(At<P>(tg, oGoldIds))), theirs = Ids(Items(At<P>(fg, oGoldIds)));
        if (!std::includes(mine.begin(), mine.end(), theirs.begin(), theirs.end())) for (P c : Items(At<P>(mgr, oPickups))) {
            if (!Alive(c)) continue;
            P m = il2cpp_object_get_virtual_method(c, g_pickupId); std::wstring id = m ? Str(((P(*)(P, P))Code(m))(c, m)) : L"";
            if (id.empty() || mine.count(id) || !theirs.count(id)) continue;
            if (budget <= 0) return false;
            if (offer(c)) attempt(j.gold, "gold chest", [&] { return oGoldUnlock(tg, c, false, nullptr); });
        }
    }
    return true;
}
static void SyncUnlocks(P session, const std::vector<P>& ps) {   // 4x per second
    std::vector<P> ready; bool news = false;
    for (P p : ps) if (Settled(p)) { ready.push_back(p); news |= !g_joined[p].done; }
    if (!news || ready.size() < 2) return;
    Scoped<bool> s(t_sharing, true); int budget = 10;   // spread over time, so nobody gets hundreds of messages at once
    for (P to : ready) for (P from : ready) if (to != from && !GiveMissing(session, to, from, budget)) return;
    for (P p : ready) {
        Joined& j = g_joined[p]; std::wstring got; j.done = true;
        auto add = [&](int n, const wchar_t* one, const wchar_t* many) { if (n) got += (got.empty() ? L"" : L", ") + std::to_wstring(n) + L" " + (n == 1 ? one : many); };
        add(j.blocks, L"block", L"blocks"); add(j.cores, L"power core crate", L"power core crates"); add(j.vehicles, L"vehicle", L"vehicles"); add(j.gold, L"gold chest", L"gold chests");
        std::wstring line = PlayerName(p) + (got.empty() ? L" is already up to date" : L" caught up: " + got);
        Log("Unlock sync: %s", Utf8(line).c_str()); Feed(L"chest", line);
        if (!got.empty()) Save(getResources(p, nullptr));
        j.blocks = j.cores = j.vehicles = j.gold = 0;
    }
    g_tried.clear();
}

// ---------------------------------------------------------------- shared crafted parts
// The game stores per player how many of each part they own; building does not lower that number, it only
// compares it with that player's own vehicles. Here one pool follows every gain and loss of its members,
// and every member's own count is kept equal to it. The host's count is the pool; others join it.
static bool g_poolOk;                          // all lookups for this section succeeded
static size_t oParts, oPartItems, oPartSize, oPartAmount, oCraftOn, oWorldId;
typedef std::vector<int> Counts;
static P IntList(const Counts& v);
static P g_intList, g_intListNew, g_intListAdd;
// The game's network message for part counts is strict: a long list (1.4), or an amount above 50 in one
// entry (1.4.1: "amounts has value 89 ... allowed range [-1, 50]"), stops the server. The amounts are
// additions, so each part type is sent on its own, 50 at a time at most.
static const int kMaxPerMessage = 50;
template <class Fn> static void InPieces(const Counts& ids, const Counts& amounts, Fn send) {
    for (size_t i = 0; i < ids.size(); i++)
        for (int left = amounts[i]; left > 0; left -= kMaxPerMessage) send(IntList({ids[i]}), IntList({(std::min)(left, kMaxPerMessage)}));
}
static void(*tellCounts)(P, P, P, bool, P); static void(*tellClear)(P, P); static void(*tellSpend)(P, int, bool, P);
struct Member { P component, list; Counts last; };
static std::map<P, Member> g_pool; static Counts g_parts; static std::set<P> g_wiped;
static bool SamePool(P a, P b) { return a && b && g_pool.count(a) && g_pool.count(b); }
static P PoolOwner(P component) { for (auto& m : g_pool) if (m.second.component == component) return m.first; return nullptr; }
static void(*oClearParts)(P, P); static void hClearParts(P self, P mi) { g_wiped.insert(self); oClearParts(self, mi); }   // a reset by the game, not a loss
static P PartItem(P list, int i) { P a = At<P>(list, oPartItems); return a ? At<P>(a, kArrayData + 8 * i) : nullptr; }
static Counts ReadParts(P list) { Counts c((std::min)(At<int>(list, oPartSize), 500)); for (size_t i = 0; i < c.size(); i++) if (P it = PartItem(list, (int)i)) c[i] = (std::max)(0, At<int>(it, oPartAmount)); return c; }
static P IntList(const Counts& v) {
    P l = il2cpp_object_new(g_intList); if (!l) throw 1; ((void(*)(P, P))Code(g_intListNew))(l, g_intListNew);
    for (int x : v) ((void(*)(P, int, P))Code(g_intListAdd))(l, x, g_intListAdd);
    return l;
}
// Remembers what each player's parts looked like when last in the pool, so rejoining does not add them again.
static std::wstring PartsMark(const Counts& c) {
    uint64_t h = 1469598103934665603ull; for (size_t i = 0; i < c.size(); i++) if (int n = (std::min)(c[i], 1000)) for (uint64_t x : {(uint64_t)i, (uint64_t)n}) h = (h ^ x) * 1099511628211ull;
    return std::to_wstring(h);
}
static fs::path PoolFile(P session) { std::wstring w = Str(At<P>(session, oWorldId)); for (auto& c : w) if (!iswalnum(c)) c = L'_'; return g_data / (L"shared-parts_" + w + L".ini"); }
static void Remember(P session, P player, const Counts& c) { std::wstring id = PlayerId(player); if (!id.empty()) WritePrivateProfileStringW(L"LastInPool", id.c_str(), PartsMark(c).c_str(), PoolFile(session).c_str()); }
static void ApplyPool(P player, Member& m) {
    Counts up, upN; int down = 0;
    for (size_t i = 0; i < m.last.size(); i++) { int d = g_parts[i] - m.last[i]; if (d > 0) { up.push_back((int)i); upN.push_back(d); } else down -= d; }
    if (up.empty() && !down) return;
    Scoped<bool> s(t_sharing, true);
    if (down > 30) {                           // only when someone returns to a much smaller pool: send the whole list
        Counts all, allN;
        for (size_t i = 0; i < m.last.size(); i++) if (P it = PartItem(m.list, (int)i)) { At<int>(it, oPartAmount) = g_parts[i]; if (g_parts[i]) { all.push_back((int)i); allN.push_back(g_parts[i]); } }
        tellClear(m.component, nullptr); InPieces(all, allN, [&](P a, P b) { tellCounts(m.component, a, b, false, nullptr); });
    } else {
        for (size_t i = 0; i < m.last.size(); i++) for (int n = m.last[i] - g_parts[i]; n > 0; n--) if (P it = PartItem(m.list, (int)i)) { At<int>(it, oPartAmount)--; tellSpend(m.component, (int)i, true, nullptr); }
        InPieces(up, upN, [&](P a, P b) { addBlockLists(m.component, a, b, false, nullptr); });
    }
    m.last = ReadParts(m.list); Save(getResources(player, nullptr));
    if (m.last != g_parts) throw 1;            // counted as a failure by the caller
}
static void SyncParts(P session, const std::vector<P>& ps, P host) {   // 4x per second
    static P current; static std::set<P> restarted; if (current != session) { current = session; g_pool.clear(); g_wiped.clear(); restarted.clear(); }
    auto look = [&](P p, Member& m) { m.component = getBlocks(p, nullptr); if (!Alive(m.component) || !At<bool>(m.component, oCraftOn)) return false; m.list = At<P>(m.component, oParts); return m.list && At<int>(m.list, oPartSize) > 0; };
    std::set<P> members; for (auto& e : g_pool) members.insert(e.first);
    for (auto i = g_pool.begin(); i != g_pool.end();) {
        Member now; bool here = std::find(ps.begin(), ps.end(), i->first) != ps.end() && look(i->first, now) && now.component == i->second.component && now.list == i->second.list && !g_wiped.count(now.component);
        if (here) ++i; else i = g_pool.erase(i);
    }
    g_wiped.clear();
    if (!host || !g_pool.count(host)) {        // the host's own parts are the start of the pool
        restarted.insert(members.begin(), members.end());   // my parts were reset: never pass that on to the others
        g_pool.clear(); Member m; if (!host || !look(host, m) || !Settled(host)) return;
        m.last = g_parts = ReadParts(m.list); g_pool[host] = m;
    }
    static ULONGLONG written; bool changed = false;
    Counts before = g_parts;
    for (auto& e : g_pool) {
        Counts c = ReadParts(e.second.list); int gained = 0, lost = 0;
        if (c.size() != g_parts.size()) throw 1;
        for (size_t i = 0; i < c.size(); i++) { int d = c[i] - e.second.last[i]; g_parts[i] += d; if (d > 0) gained += d; else lost -= d; }
        e.second.last = c; if (g_pool.size() < 2 || (!gained && !lost)) continue;
        changed = true; std::wstring who = PlayerName(e.first);
        if (gained) { std::wstring line = who + L" added " + std::to_wstring(gained) + (gained == 1 ? L" part" : L" parts") + L" to the shared parts"; Log("Shared parts: %s", Utf8(line).c_str()); Feed(L"chest", line); }
        if (lost) Log("Shared parts: %s lost %d", Utf8(who).c_str(), lost);
    }
    for (int& n : g_parts) n = (std::max)(n, 0);
    for (P p : ps) if (!g_pool.count(p)) {
        Member m; if (!look(p, m) || !Settled(p)) continue;
        std::wstring id = PlayerId(p); if (id.empty()) continue;
        m.last = ReadParts(m.list); if (m.last.size() != g_parts.size()) throw 1;
        wchar_t mark[32]; GetPrivateProfileStringW(L"LastInPool", id.c_str(), L"", mark, 32, PoolFile(session).c_str());
        // First time: add both together. Came back unchanged: take the pool as it is now. Came back changed
        // (an older save, or a session without the mod): keep the higher count, so nothing is lost or doubled.
        bool first = !*mark, same = !restarted.erase(p) && PartsMark(m.last) == mark;
        const char* how = first ? "first time, parts added together" : same ? "back again" : "back with different parts, higher counts kept";
        for (size_t i = 0; i < g_parts.size(); i++) { if (first) g_parts[i] += m.last[i]; else if (!same) g_parts[i] = (std::max)(g_parts[i], m.last[i]); }
        g_pool[p] = m; changed = true; int total = 0; for (int n : g_parts) total += n;
        Log("Shared parts: %s joined (%s); the pool holds %d parts", Utf8(PlayerName(p)).c_str(), how, total);
        Feed(L"chest", PlayerName(p) + L" now shares parts with you: " + std::to_wstring(total) + L" in total");
        written = 0;   // remembered below, only once the pool really reached them
    }
    for (auto& e : g_pool) ApplyPool(e.first, e.second);
    static bool dirty; dirty |= changed || before != g_parts;
    if (dirty && GetTickCount64() - written > 3000) { dirty = false; written = GetTickCount64(); for (auto& e : g_pool) if (e.first != host) Remember(session, e.first, g_parts); }
}

static void Tick(P session) {                  // game main thread, every frame
    static bool window; if (!window) { window = true; w_key = Setting(L"HotKey", VK_F8); g_ui = g_data / L"ui"; CloseHandle(CreateThread(nullptr, 0, WindowThread, g_self, 0, nullptr)); Log("Resource window ready"); }
    static ULONGLONG last; std::vector<Request> q; { std::lock_guard<std::mutex> l(g_lock); q.swap(g_requests); }
    ULONGLONG now = GetTickCount64(); if (q.empty() && now - last < 250) return; last = now;
    P list = At<P>(session, oPlayers), arr = list ? At<P>(list, oItems) : nullptr; if (!arr) return;
    std::wstring hostId = Str(At<P>(session, oHostId)); P owner = At<P>(session, oWorldOwner);
    std::vector<P> ps; P host = nullptr;
    for (int i = 0, n = At<int>(list, oSize); i < n; i++) if (P p = At<P>(arr, kArrayData + 8 * i); Alive(p) && Alive(getResources(p, nullptr))) ps.push_back(p);
    for (P p : ps) if (!hostId.empty() && PlayerId(p) == hostId) host = p;
    if (!host && owner) for (P p : ps) if (At<P>(p, oProxy) == owner) host = p;
    std::wstring status; int done = 0;
    for (auto& r : q) {
        P from = nullptr, to = nullptr; for (P p : ps) { std::wstring id = PlayerId(p); if (id.empty()) continue; if (id == r.from) from = p; if (id == r.to) to = p; }
        if (!host || !from || !to || from == to || (from != host && to != host)) { status = L"That player is no longer here. Nothing happened."; continue; }
        if (r.kind == Request::Teleport) {
            if (!g_teleport) continue;
            try { status = TeleportPlayer(from, to); } catch (...) { status = L"The game refused the teleport."; }
            Log("Teleport: %s", Utf8(status).c_str()); Feed(L"seat", status); continue;
        }
        P c = getResources(host, nullptr); std::wstring res = ResourceName(c, r.type), a = PlayerName(from), b = PlayerName(to); int n = Transfer(from, to, r.type, r.amount);
        std::wstring line = n ? a + L" gave " + std::to_wstring(n) + L" x " + res + L" to " + b : L"No " + res + L" moved: " + a + L" has none, or " + b + L" is full.";
        Log("%s%s", Utf8(line).c_str(), n && from != host ? " (taken by the host)" : ""); if (n) { done++; Feed(IconName(c, r.type), line); }
        status = done > 1 ? a + L" gave " + std::to_wstring(done) + L" resources to " + b : line;
    }
    for (auto i = g_joined.begin(); i != g_joined.end();) if (std::find(ps.begin(), ps.end(), i->first) == ps.end()) i = g_joined.erase(i); else ++i;
    for (P p : ps) g_joined.insert({p, {now, false}});
    static bool pool = Setting(L"ShareParts", 1) != 0;
    if (g_poolOk && pool) try { SyncParts(session, ps, host); } catch (...) { Log("Shared parts failed; switched off until the game restarts. Everyone keeps the parts they have now."); pool = false; g_pool.clear(); }
    static bool sync = Setting(L"SyncUnlocks", 1) != 0; static int failures;
    if (g_sync && sync && failures < 5) try { SyncUnlocks(session, ps); } catch (...) { Log("Unlock sync failed%s", ++failures == 5 ? "; stopped" : ""); }
    Snapshot s; s.time = now; s.teleport = g_teleport; std::vector<P> cars;
    for (P p : ps) {
        PlayerView v; v.id = PlayerId(p); v.name = PlayerName(p); v.host = p == host;
        if (g_teleport) try {
            if (P car = Vehicle(p)) { auto i = std::find(cars.begin(), cars.end(), car); v.ride = (int)(i - cars.begin()) + 1; if (i == cars.end()) cars.push_back(car); v.vehicle = true; v.seat = FreeSeat(car) != nullptr; }
        } catch (...) {}
        P c = getResources(p, nullptr), inv = At<P>(c, oResInv), il = Alive(inv) ? At<P>(inv, oInvList) : nullptr, ia = il ? At<P>(il, oInvItems) : nullptr;
        for (int i = 0, n = ia ? At<int>(il, oInvSize) : 0; i < n; i++) if (P it = At<P>(ia, kArrayData + 8 * i)) {
            int t = At<int>(it, oItemType), a = At<int>(it, oItemAmount); if (a > 0) { v.amounts[t] += a; s.names[t] = ResourceName(c, t); s.icons[t] = IconName(c, t); }
        }
        s.players.push_back(std::move(v));
    }
    std::lock_guard<std::mutex> l(g_lock); g_snap = std::move(s); if (!status.empty()) g_status = status;
}
static void(*oRunUpdate)(P, P);
static void hRunUpdate(P self, P mi) {
    oRunUpdate(self, mi);
    static int failures;
    if (failures < 5) try { Tick(self); } catch (...) { Log("Resource window update failed%s", ++failures == 5 ? "; window data stopped" : ""); }
}

static P FieldClass(const char* cls, const char* f) {   // concrete class of a field's type, e.g. List<Player>
    P c = Class(cls), x = c ? il2cpp_class_get_field_from_name(c, f) : nullptr; return x ? il2cpp_class_from_type(il2cpp_field_get_type(x)) : nullptr;
}
static P InterfaceMethod(const char* cls, const char* name) {   // has no code of its own, so MethodIn would skip it
    P c = Class(cls), it = nullptr; if (c) while (P m = il2cpp_class_get_methods(c, &it)) if (!strcmp(il2cpp_method_get_name(m), name)) return m;
    Log("Lookup failed: method %s.%s", cls, name); g_ok = false; return nullptr;
}
static void Install() {
    g_ok = true;
#define X(r, n, a) n = (decltype(n))Export(g_ga, #n); if (!n) { Log("Missing API %s", #n); g_ok = false; }
    API(X)
#undef X
    if (!g_ok) return;
    oSession = Field("TrailMakersPlayer", "m_playSession");
    oGold = Field("TrailMakersPlayer", "m_goldSystem");
    oPlayers = Field("PlaySession_Server", "m_players");
    oPickupPlayer = Field("ResourcePickup", "m_pickupSequencePlayer");
    // Offsets are only meaningful on the concrete List<TrailMakersPlayer_Server>, not on the open List<T>.
    P list = FieldClass("PlaySession_Server", "m_players"), inv = FieldClass("CollectibleResourceInventory", "m_inventory");
    oItems = FieldOf(list, "List<player>", "_items");
    oSize = FieldOf(list, "List<player>", "_size");
    oInvItems = FieldOf(inv, "List<item>", "_items");
    oInvSize = FieldOf(inv, "List<item>", "_size");
    oProxy = Field("TrailMakersPlayer", "m_networkUserProxy");
    oUserName = Field("NetworkUserProxy", "m_userName");
    oPlatformId = Field("NetworkUserProxy", "m_platformUserId");
    oHostId = Field("PlaySession_Server", "m_originalHostPlatformUserId");
    oWorldOwner = Field("PlaySession_Server", "WorldOwner");
    oResInv = Field("CollectibleResourceInventoryComponent", "m_resourceInventory");
    oInvList = Field("CollectibleResourceInventory", "m_inventory");
    oParticipant = Field("CollectibleResourceInventory", "m_participant");
    oItemType = Field("CollectibleResourceInventoryItem", "ResourceTypeSessionID");
    oItemAmount = Field("CollectibleResourceInventoryItem", "Amount");
    oTypeId = Field("CollectibleResourceType", "m_sessionId");
    oCached = Field("Object", "m_CachedPtr", "UnityEngine", "UnityEngine.CoreModule.dll");
#define M(v, c, n, p) v = (decltype(v))Method(c, n, p)
    M(getResources, "TrailMakersPlayer_Server", "get_CollectibleResourcesInventoryComponent", "");
    M(getBlocks, "TrailMakersPlayer_Server", "get_BlockInventoryComponent", "");
    M(getCharPlayer, "TrailMakersCharacter_Server", "get_Player", "");
    M(getGoldPlayer, "GoldPlayerSystem_Server", "get_Player", "");
    M(addResources, "CollectibleResourceInventoryComponent_Server", "AddResources", "System.Int32,System.Int32,System.Boolean");
    M(addBlockLists, "BlockInventoryComponent", "AddSynchronizedBlocks", "System.Collections.Generic.List<System.Int32>,System.Collections.Generic.List<System.Int32>,System.Boolean");
    M(getAmount, "CollectibleResourceInventoryComponent", "GetAmountOfType", "System.Int32");
    M(getResourceName, "CollectibleResourceInventoryComponent", "GetResourceName", "System.Int32");
    M(getResourceType, "CollectibleResourceInventoryComponent", "GetResourceType", "System.Int32");
    M(subtract, "CollectibleResourceInventoryComponent_Server", "SubtractResources", "System.Int32,System.Int32");
    M(scheduleSave, "PioneersParticipant_Server", "ScheduleSaveProgress", "");
    getObjectName = (decltype(getObjectName))Method("Object", "get_name", "", "UnityEngine", "UnityEngine.CoreModule.dll");
    std::vector<Hook> hooks;
#define H(c, n, p, d, o) hooks.push_back({Method(c, n, p), (void*)d, (void**)&o, nullptr, 0, c "." n})
    H("PlaySession_Server", "RunUpdate", "", hRunUpdate, oRunUpdate);
    H("ResourcePickup_Server", "FixedUpdate", "", hFixedUpdate, oFixedUpdate);
    H("CollectibleResourceInventory_Server", "AddAmount", "System.Int32,System.Int32", hAddAmount, oAddAmount);
    H("CollectibleResourceInventoryComponent_Server", "Consume", "CollectibleResourceType", hConsume, oConsume);
    H("PioneersGameModeExtensions", "FilterPlayersByDistance", "PioneersGameMode,System.Collections.Generic.List<TrailMakersPlayer_Server>,UnityEngine.Vector3,PioneersProximitySettings.ProximityType", hFilter, oFilter);
    H("BlockLootTable", "GenerateResult", "System.Collections.Generic.List<System.Int32>&,System.Collections.Generic.List<System.Int32>&", hGenerate, oGenerate);
    H("BlockInventoryComponent", "AddSynchronizedBlocks", "BlockLootTable,System.Boolean", hAddLoot, oAddLoot);
    H("PioneersBlockCrate_Server", "OnCharacterTriggerEnter", "TrailMakersCharacter_Server", hCrateEnter, oCrateEnter);
    H("ResourceNode_Server", "SpawnPickups", "System.Int32,System.Int32,TrailMakersPlayer_Server,DamageSystem.Damage", hSpawnPickups, oSpawnPickups);
    H("VehiclePodInteractable_Server", "UnlockVehicle", "TrailMakersPlayer", hVehicle, oVehicle);
    H("PowerCrate_Server", "TryUnlock", "TrailMakersPlayer_Server,System.Boolean", hPower, oPower);
    H("BlockCrate_Server", "TryUnlock", "TrailMakersPlayer_Server,System.Boolean", hBlockCrate, oBlockCrate);
    H("GoldPlayerSystem_Server", "TryUnlockPickup", "IGoldPickup,System.Boolean", hGoldUnlock, oGoldUnlock);
    H("PioneersSettlement_Server", "HandleLevelToPowerCoreSaveGameMigration", "System.UInt32,TrailMakersPlayer_Server", hMigrate, oMigrate);
    H("TrailmakersLevelPlayerComponent_Server", "UnlockBlockCrates", "System.Collections.Generic.IEnumerable<BlockMetadata>,TrailMakersPlayer_Server", hLevelCrates, oLevelCrates);
    if (g_ok) for (auto& h : hooks) if (!Prepare(h)) { g_ok = false; break; }
    // Two methods compiled to the same code would be hooked twice; treat that as unsupported too.
    std::set<void*> uniq; for (auto& h : hooks) if (!uniq.insert(h.target).second) { Log("Duplicate target %s", h.name); g_ok = false; }
    if (!g_ok) { Log("SHARING IS OFF: this game version does not match the mod. The game is unmodified."); return; }
    for (auto& h : hooks) Commit(h);
    Log("SHARING IS ON (%d hooks)", (int)hooks.size());
    // Teleport is an extra: if any of this is missing, only the teleport buttons stay off.
    M(getVehicle, "TrailMakersPlayer_Server", "get_OccupiedStructure", "");
    M(getGraph, "Structure_Server", "get_StructureGraph", "");
    M(findSeat, "SpawnPoint", "FindFirstAvailableInputSeat", "StructureGraph");
    M(leaveSeat, "SpawnPoint", "TryForceExitSeat", "TrailMakersPlayer_Server,Structure");
    M(getCharacter, "TrailMakersPlayer_Server", "get_Character", "");
    M(getMovement, "TrailMakersCharacter_Server", "get_CharacterMovement", "");
    M(moveTo, "CharacterMovement_Server", "TeleportImmediate", "UnityEngine.Vector3,UnityEngine.Vector3");
    M(getPosition, "TrailMakersPlayer", "get_Position", "");
    M(getForward, "TrailMakersCharacter", "get_Forward", "");
    M(isDead, "TrailMakersPlayer", "get_Dead", "");
    M(isBuilding, "TrailMakersPlayer", "get_IsBuilding", "");
    oSeatUser = Field("InputSeat", "m_characterMovementInSeat");
    P inSeat = MethodIn(Class("CharacterMovement_Server"), "CharacterMovement_Server", "get_InSeat", ""); getInSeat = (decltype(getInSeat))Code(inSeat);
    P state = inSeat ? il2cpp_class_from_type(il2cpp_method_get_return_type(inSeat)) : nullptr;   // a nested class, reachable only through this
    enterSeat = (decltype(enterSeat))Code(MethodIn(state, "InSeat.Server", "EnterSeat", "InputSeat_Server"));
    g_teleport = g_ok && enterSeat; Log("Teleport %s", g_teleport ? "available" : "is off: this game version does not match");
    // Unlock sync is an extra in the same way.
    g_ok = true;
    P blockSet = FieldClass("BlockUnlockingSystem", "m_unlockedBlockTypesSet"), guidSet = FieldClass("TemplateVehicleUnlockingSystem", "m_unlockedVehicleGuids");
    oSetSlots = FieldOf(blockSet, "HashSet<block>", "_slots"); oSetLast = FieldOf(blockSet, "HashSet<block>", "_lastIndex");
    oGuidSlots = FieldOf(guidSet, "HashSet<string>", "_slots"); oGuidLast = FieldOf(guidSet, "HashSet<string>", "_lastIndex");
    oBlockSys = Field("TrailMakersPlayer", "m_blockUnlockingSystem"); oPowerSys = Field("TrailMakersPlayer", "m_buildPowerSystem"); oVehicleSys = Field("TrailMakersPlayer", "m_templateVehicleUnlockingSystem");
    oBlockSet = Field("BlockUnlockingSystem", "m_unlockedBlockTypesSet"); oGuidSet = Field("TemplateVehicleUnlockingSystem", "m_unlockedVehicleGuids");
    oPowerIds = Field("BuildPowerSystem", "m_unlockedIds"); oGoldIds = Field("GoldPlayerSystem", "m_unlockedIds"); oBlockTags = Field("BlockMetadata", "m_blockTags");
    oPowerMgr = Field("PlaySession", "m_powerCrateManager"); oGoldMgr = Field("PlaySession", "m_goldManager"); oCrates = Field("PowerCrateManager", "m_powerCrates"); oCrateId = Field("PowerCrate", "m_crateId"); oPickups = Field("GoldManager", "m_pickups");
    P tags = FieldClass("BlockMetadata", "m_blockTags"); g_accountTags = 0;
    for (const char* t : {"ProfileStored", "UnlockedByBackend"}) { int v = 0; if (P f = tags ? il2cpp_class_get_field_from_name(tags, t) : nullptr) il2cpp_field_static_get_value(f, &v); if (!v) { Log("Lookup failed: block tag %s", t); g_ok = false; } g_accountTags |= v; }
    M(unlockBlock, "BlockUnlockingSystem_Server", "TryUnlockBlockType", "BlockMetadata,System.Boolean");
    M(needsDlc, "BlockUnlockingSystem", "RequireDLCPurchase", "BlockMetadata");
    M(unlockVehicle, "TemplateVehicleUnlockingSystem_Server", "TryUnlockTemplateVehicle", "System.String,System.Boolean");
    M(canSave, "PioneersParticipant_Server", "CanSave", "");
    g_pickupId = InterfaceMethod("IGoldPickup", "get_Id");
    g_sync = g_ok && getCharacter; Log("Unlock sync %s", g_sync ? "available" : "is off: this game version does not match");
    // Shared crafted parts are an extra in the same way.
    g_ok = true;
    P parts = FieldClass("BlockInventoryComponent", "m_inventory"); g_intList = FieldClass("CraftBlockBuildOperation", "Amounts");
    oParts = Field("BlockInventoryComponent", "m_inventory"); oPartItems = FieldOf(parts, "List<part>", "_items"); oPartSize = FieldOf(parts, "List<part>", "_size");
    oPartAmount = Field("BlockInventoryItem", "Amount"); oCraftOn = Field("BlockInventoryComponent", "IsCraftingEnabled"); oWorldId = Field("PlaySession", "m_worldID");
    g_intListNew = MethodIn(g_intList, "List<int>", ".ctor", ""); g_intListAdd = MethodIn(g_intList, "List<int>", "Add", "System.Int32");
    M(tellCounts, "BlockInventoryComponent_Server", "ServerToClient_UpdateBlockCount", "System.Collections.Generic.List<System.Int32>,System.Collections.Generic.List<System.Int32>,System.Boolean");
    M(tellClear, "BlockInventoryComponent_Server", "ServerToClient_ClearBlockCounts", "");
    M(tellSpend, "BlockInventoryComponent_Server", "ServerToClient_SpendABlock", "System.Int32,System.Boolean");
    Hook wipe{Method("BlockInventoryComponent_Server", "ClearBlocks", ""), (void*)hClearParts, (void**)&oClearParts, nullptr, 0, "BlockInventoryComponent_Server.ClearBlocks"};
    g_poolOk = g_ok && getCharacter && canSave && Prepare(wipe); if (g_poolOk) Commit(wipe);
    Log("Shared parts %s", g_poolOk ? "available" : "are off: this game version does not match");
}

// ---------------------------------------------------------------- startup
// Runs on the game's main thread right after il2cpp starts and before any game code, so the backup is
// always taken before the game can touch a save.
static void Start() {
    static bool done; if (done) return; done = true;
    try {
        fs::path docs = Known(FOLDERID_Documents); if (docs.empty()) return;
        g_data = docs / L"TrailMakersShareMod"; fs::create_directories(g_data / L"backups"); fs::create_directories(g_data / L"logs");
        SYSTEMTIME t; GetLocalTime(&t); wchar_t n[64];
        swprintf(n, 64, L"%04d-%02d-%02d_%02d-%02d-%02d_%lu.log", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, GetCurrentProcessId());
        g_log = _wfopen((g_data / L"logs" / n).c_str(), L"w");
        Log("ShareMod 1.4.2");
        if (!Backup()) { Log("SHARING IS OFF because the save backup failed."); return; }
        if (!Setting(L"Enabled", 1)) { Log("SHARING IS OFF (Enabled=0 in settings.ini)"); return; }
        Install();
    } catch (const std::exception& e) { Log("Startup error: %s", e.what()); }
}
static int(*oInit)(const char*); static int hInit(const char* a) { int r = oInit(a); Start(); return r; }
static int(*oInit16)(const wchar_t*); static int hInit16(const wchar_t* a) { int r = oInit16(a); Start(); return r; }
static void OnGameAssembly(BYTE* base) {
    if (g_ga) return; g_ga = base;
    Hook a{Export(base, "il2cpp_init"), (void*)hInit, (void**)&oInit, nullptr, 0, "il2cpp_init"};
    Hook b{Export(base, "il2cpp_init_utf16"), (void*)hInit16, (void**)&oInit16, nullptr, 0, "il2cpp_init_utf16"};
    if (a.target && Prepare(a)) Commit(a);
    if (b.target && Prepare(b)) Commit(b);
}
struct USTR { USHORT len, max; PWSTR buf; };
struct LoadData { ULONG flags; const USTR *full, *base; PVOID dll; ULONG size; };
static void CALLBACK OnDll(ULONG reason, const LoadData* d, void*) {
    static const wchar_t n[] = L"GameAssembly.dll";
    if (reason == 1 && d->base->len == sizeof n - 2 && !_wcsnicmp(d->base->buf, n, 16)) OnGameAssembly((BYTE*)d->dll);
}
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID) {
    if (r == DLL_PROCESS_ATTACH) {
        g_self = h; DisableThreadLibraryCalls(h);
        // UnityCrashHandler and other helpers may also load version.dll; they never load GameAssembly, so nothing happens there.
        typedef LONG(NTAPI * Reg)(ULONG, void*, void*, void**);
        auto reg = (Reg)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrRegisterDllNotification"); void* c;
        if (HMODULE g = GetModuleHandleW(L"GameAssembly.dll")) OnGameAssembly((BYTE*)g);
        else if (reg) reg(0, (void*)OnDll, nullptr, &c);
    }
    return TRUE;
}
