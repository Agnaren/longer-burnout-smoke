// Longer burnout smoke: the part that starts with the game. One quiet thread looks for the smoke, keeps it changed and
// follows the settings file.
#include "settings.hpp"

namespace {
HMODULE g_self = nullptr;

std::wstring nextToMe(const wchar_t* ending) {
    wchar_t path[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(g_self, path, static_cast<DWORD>(std::size(path)));
    std::wstring out(path, n);
    const size_t dot = out.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > out.find_last_of(L"\\/")) out.resize(dot);
    return out + ending;
}

class LogFile {
public:
    explicit LogFile(const std::wstring& path)
        : file_(CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr)) {}
    void line(const std::string& text) {
        if (file_ == INVALID_HANDLE_VALUE || lines_ > 2000) return;
        ++lines_;
        SYSTEMTIME t;
        GetLocalTime(&t);
        char time[32];
        std::snprintf(time, sizeof(time), "%02u:%02u:%02u  ", t.wHour, t.wMinute, t.wSecond);
        const std::string all = time + text + "\r\n";
        DWORD done = 0;
        WriteFile(file_, all.data(), static_cast<DWORD>(all.size()), &done, nullptr);
    }
private:
    HANDLE file_;
    int lines_ = 0;
};

bool readAll(const std::wstring& path, std::string& out) {
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    char part[4096];
    DWORD got = 0;
    out.clear();
    while (out.size() < 65536 && ReadFile(f, part, sizeof(part), &got, nullptr) && got) out.append(part, got);
    CloseHandle(f);
    return true;
}

// A new file, or more at the end of the one that is there. Never changes what is in it.
void add(const std::wstring& path, const std::string& text, bool isNew) {
    const HANDLE f = CreateFileW(path.c_str(), isNew ? GENERIC_WRITE : FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, isNew ? CREATE_NEW : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    DWORD done = 0;
    WriteFile(f, text.data(), static_cast<DWORD>(text.size()), &done, nullptr);
    CloseHandle(f);
}

std::string say(const smoke::Settings& s) {
    const auto one = [](const char* what, bool on, float longer, float thicker) {
        char out[96];
        if (!on) return std::string(what) + " like the game";
        std::snprintf(out, sizeof(out), "%s %g times longer, %g times thicker", what, longer, thicker);
        return std::string(out);
    };
    return "Settings: " + one("smoke", s.on, s.longer, s.thicker) + "; " + one("dust", s.dustOn, s.dustLonger, s.dustThicker);
}

DWORD WINAPI run(void*) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    LogFile log(nextToMe(L".log"));
    log.line("Longer burnout smoke 1.2 by Agnaren");

    const std::wstring file = nextToMe(L".ini");
    std::string text, before;
    if (!readAll(file, text)) { text = smoke::settingsText(); add(file, text, true); }
    smoke::Settings settings = smoke::parse(text);
    if (!settings.dustThere) {
        // From version 1.0: it keeps its numbers and gets the lines for the dust.
        const std::string more = (text.empty() || text.back() == '\n' ? "" : "\r\n") + std::string(smoke::kDustText);
        add(file, more, false);
        text += more;
    }
    before = text;
    log.line(say(settings));

    smoke::Smoke work([&](const std::string& l) { log.line(l); });
    work.use(settings.factors(), settings.dust());

    // The game first: it is in memory long before its effects are.
    smoke::Addr game = 0;
    for (int tries = 0; !(game = smoke::findGame()); ++tries) {
        if (tries == 24) log.line("This isn't game version 1.0.2.1, or it isn't loaded yet. Nothing gets changed until it is.");
        Sleep(tries < 24 ? 5000 : 60000);
    }
    log.line("Game version 1.0.2.1 found");
    work.setGame(game);

    ULONGLONG nextLook = 0;
    int looks = 0, quiet = 0, again = 0;
    bool lost = true, othersSaid = false;
    for (;;) {
        const ULONGLONG now = GetTickCount64();
        if (now >= nextLook) {
            // Until the first effect is found: every few seconds, and after a while in more places. Then a few more
            // times, because the game may still be loading the rest of it. Then once a minute in memory that is new,
            // and every ten minutes in all of it. If the game takes its effects away, from the start.
            const bool all = lost || again > 0 || looks % 10 == 0;
            const bool wide = lost && quiet >= 8 && quiet % 4 == 0;
            const size_t added = work.find(wide, all);
            const ULONGLONG took = GetTickCount64() - now;
            ++looks;
            if (added || looks == 1 || wide)
                log.line("Looked at " + std::to_string(work.seen()) + " effects in " + std::to_string(took) + " ms: " + std::to_string(work.effects(smoke::Kind::burnout)) + " for burnouts, " + std::to_string(work.effects(smoke::Kind::dust)) + " for dust, " + std::to_string(work.numbers()) + " numbers changed");
            if (wide && !work.effects()) {
                const auto& in = work.looked();
                const auto mb = [](size_t bytes) { return std::to_string(bytes >> 20) + " MB"; };
                log.line("Looked through " + mb(in.own) + " of the game's own memory and " + mb(in.shared) + " of shared memory, left out " + mb(in.skipped));
            }
            if (added) again = 3;
            else if (again > 0) --again;
            if (work.effects()) { lost = false; quiet = 0; }
            else if (++quiet == 12) log.line("No burnout or dust effect yet, still looking");
            nextLook = GetTickCount64() + (work.effects() ? (again > 0 ? 10000 : 60000) : quiet < 60 ? 5000 : 30000);
        }

        const auto kept = work.keep();
        if (kept.gone) { log.line("The game took " + std::to_string(kept.gone) + " effects out of memory, looking again"); lost = true; nextLook = 0; }
        if (kept.again) log.line(std::to_string(kept.again) + " numbers were back to the game's own, changed again");
        if (kept.others && !othersSaid) { othersSaid = true; log.line(std::to_string(kept.others) + " numbers were changed by something else, left alone"); }

        Sleep(1000);

        if (readAll(file, text) && text != before) {
            before = text;
            settings = smoke::parse(text);
            log.line(say(settings));
            work.use(settings.factors(), settings.dust());
            log.line(std::to_string(work.numbers()) + " numbers changed");
        }
    }
}
} // namespace

// Exported by name as well: some loaders look for it.
extern "C" __declspec(dllexport) BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = self;
        DisableThreadLibraryCalls(self);
        // Stay loaded as long as the game runs: the thread below never ends.
        HMODULE pinned = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&run), &pinned);
        if (const HANDLE t = CreateThread(nullptr, 0, run, nullptr, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
