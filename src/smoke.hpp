// Longer burnout smoke: finds the game's own burnout smoke and wheel dust in memory and changes how long they stay and
// how much of them there is.
//
// The game keeps every effect as a record: a name and a list of parts. Each part points to an emitter, which says how
// many puffs come out, how long each one lives and how big it is. The game reads those numbers again every frame, so
// changing them changes the smoke right away. This multiplies them for the effects named wheel_burnout... and for the
// dust in wheel_disp... (rolling), wheel_displod... (far away) and wheel_fric... (spinning and sliding), and can put the
// game's own numbers back at any time.
//
// All places are those of one build of the game (1.0.2.1). Every pointer, type and number is checked before anything is
// changed, and a number is only ever replaced if it is still exactly the one that was read. No game code is changed.
#pragma once
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace smoke {
using Addr = uintptr_t;
using Vec4 = std::array<float, 4>;

// ---- reading and writing the game's memory ---------------------------------------------------------------------------
namespace mem {
// Reads that fail instead of crashing when the memory is gone.
inline bool read(Addr at, void* out, size_t size) noexcept {
    SIZE_T got = 0;
    return at >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), out, size, &got) && got == size;
}
template <class T> bool get(Addr at, T& out) noexcept { return read(at, &out, sizeof(T)); }

inline bool plain(const MEMORY_BASIC_INFORMATION& page) noexcept { return page.Protect == PAGE_READWRITE || page.Protect == PAGE_EXECUTE_READWRITE; }
// Some loaders keep the game's memory in shared blocks and mark what the game hasn't written to lately as read-only. A
// write there is noticed by the loader, which lets it through.
inline bool watched(const MEMORY_BASIC_INFORMATION& page) noexcept { return page.Type == MEM_MAPPED && page.Protect == PAGE_READONLY; }

inline bool writable(Addr at, size_t size) noexcept {
    MEMORY_BASIC_INFORMATION page{};
    return VirtualQuery(reinterpret_cast<const void*>(at), &page, sizeof(page)) && page.State == MEM_COMMIT
        && (plain(page) || watched(page)) && at + size <= reinterpret_cast<Addr>(page.BaseAddress) + page.RegionSize;
}

// Puts `after` in place of `before`, in one go, and only if `before` is still there.
inline bool replace(Addr at, uint64_t before, uint64_t after, bool wide) noexcept {
    if (at % (wide ? 8 : 4) != 0 || !writable(at, wide ? 8 : 4)) return false;
    __try {
        if (wide) return InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(at), static_cast<LONG64>(after), static_cast<LONG64>(before)) == static_cast<LONG64>(before);
        return InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(at), static_cast<LONG>(after), static_cast<LONG>(before)) == static_cast<LONG>(before);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
} // namespace mem

// ---- where things are (game 1.0.2.1) ---------------------------------------------------------------------------------
namespace at {
constexpr uint32_t kBuild = 0x6AF783D4, kImageSize = 0x0B06D000;
// types, as an offset from the start of the game's program
constexpr Addr kEffect = 0x66D0B08, kPart = 0x66D1590, kEmitter = 0x66D0CA8, kSetting = 0x66D0FD0;
// an effect
constexpr size_t kEffectVersion = 0x18, kEffectName = 0x20, kEffectParts = 0x38, kEffectPartCount = 0x40;
// one of its parts
constexpr size_t kPartChanging = 0x30, kPartEmitterName = 0x40, kPartParticleName = 0x48, kPartEmitter = 0x50;
// an emitter: its settings follow each other, 0x40 bytes each
constexpr size_t kEmitterVersion = 0x18, kEmitterSettings = 0x48, kEmitterList = 0x2C8, kEmitterListCount = 0x2D0;
// a setting: its values over time, or one standard value when it has none
constexpr size_t kSettingSize = 0x40, kKeys = 0x08, kKeyCount = 0x10, kStandard = 0x20, kSettingId = 0x28;
constexpr size_t kKeySize = 0x20, kKeyValue = 0x10;
// what changes with speed, damage and so on: for some settings, more values
constexpr size_t kChangingList = 0x10, kChangingCount = 0x18, kChangingSize = 0x18, kChangingId = 0x10;
constexpr size_t kExtraSize = 0x30, kExtraKeyCount = 0x08, kExtraStandard = 0x18, kExtraMultiplies = 0x26;
constexpr uint32_t kEffectVersionIs = 0x40866666, kEmitterVersionIs = 0x40833333; // 4.2 and 4.1
constexpr float kMostPuffs = 51200.0f; // the game's own limit for one emitter
} // namespace at

struct Setting { const char* name; size_t index; uint32_t id; float most; };
constexpr std::array<Setting, 4> kSettings{{
    {"amount", 0, 0x61C50318, 1.0e6f},          // puffs a second, least and most; third: how many there can be at once, 0 is no limit
    {"amount by distance", 1, 0xE00E5025, 1.0e6f},
    {"life", 2, 0x9FC4652B, 3600.0f},           // seconds, least and most
    {"size", 5, 0x4AF0FFA1, 1.0e6f},            // percent: width, height, depth
}};

// What the player picked. 1 is like the game.
struct Factors {
    float life = 1, amount = 1, size = 1;
    bool same() const noexcept { return life == 1 && amount == 1 && size == 1; }
    bool operator==(const Factors& o) const noexcept { return life == o.life && amount == o.amount && size == o.size; }
};

inline Vec4 scaled(size_t setting, Vec4 v, const Factors& f) noexcept {
    switch (setting) {
    case 0:
        v[0] *= f.amount; v[1] *= f.amount;
        // Longer smoke means more puffs at once. Without more room the game would stop making new ones for a while.
        if (v[2] > 0 && v[2] < at::kMostPuffs) v[2] = std::min(v[2] * f.amount * f.life, at::kMostPuffs);
        break;
    case 1: v[0] *= f.amount; v[1] *= f.amount; break;
    case 2: v[0] *= f.life; v[1] *= f.life; break;
    default: v[0] *= f.size; v[1] *= f.size; v[2] *= f.size; break;
    }
    return v;
}

inline bool startsWith(const std::string& s, const char* with) { return s.rfind(with, 0) == 0; }

// What an effect is for. Roads, water and wet ground are none of these: they have their own effects.
enum class Kind { other, burnout, dust };
inline Kind kindOf(const std::string& effect) {
    if (startsWith(effect, "wheel_burnout")) return Kind::burnout;
    if (!startsWith(effect, "wheel_disp_") && !startsWith(effect, "wheel_displod_") && !startsWith(effect, "wheel_fric_")) return Kind::other;
    for (const char* not_ : {"generic", "wet", "_uw", "liquid"})
        if (effect.find(not_) != std::string::npos) return Kind::other;
    return Kind::dust;
}

// Parts of a burnout that aren't smoke stay as they are.
inline bool isSmoke(const std::string& emitter, const std::string& particle) {
    for (const char* other : {"spark", "debris", "chunk", "rubber", "bits", "ember", "flame", "fire", "flash", "light",
                              "decal", "splash", "water", "gravel", "stone", "glow", "shred"})
        if (emitter.find(other) != std::string::npos || particle.find(other) != std::string::npos) return false;
    return true;
}

// Of what the wheels throw up, only the dust: not the stones, the grass or the grains of sand.
inline bool isDust(const std::string& particle) { return particle.find("dust") != std::string::npos; }

// A name of small letters, digits and underscores; empty if it isn't one.
inline std::string nameAt(Addr where) {
    std::string out;
    while (out.size() < 96) {
        char part[96];
        // never past the end of the memory page: what follows may not be there
        const size_t room = std::min<size_t>(0x1000 - (where & 0xFFF), sizeof(part) - out.size());
        if (!mem::read(where, part, room)) return {};
        for (size_t i = 0; i < room; ++i) {
            const char c = part[i];
            if (c == 0) return out;
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) return {};
            out += static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
        }
        where += room;
    }
    return {};
}

// ---- finding the game ------------------------------------------------------------------------------------------------
inline bool isGame(Addr base) noexcept {
    unsigned char head[0x400];
    if (!mem::read(base, head, sizeof(head)) || head[0] != 'M' || head[1] != 'Z') return false;
    uint32_t pe = 0, stamp = 0, size = 0;
    std::memcpy(&pe, head + 0x3C, 4);
    if (pe > sizeof(head) - 0x60 || std::memcmp(head + pe, "PE\0\0", 4) != 0) return false;
    std::memcpy(&stamp, head + pe + 8, 4);
    std::memcpy(&size, head + pe + 24 + 56, 4);
    // bigger is fine: some loaders add parts of their own at the end
    if (stamp != at::kBuild || size < at::kImageSize) return false;
    // the types this looks for: each starts with a pointer into the same program
    for (Addr type : {at::kEffect, at::kPart, at::kEmitter, at::kSetting}) {
        Addr first = 0;
        if (!mem::get(base + type, first) || first <= base || first >= base + size) return false;
    }
    return true;
}

// Where the game's program starts, or 0 if it isn't the build this knows.
inline Addr findGame() noexcept {
    MEMORY_BASIC_INFORMATION page{};
    for (Addr where = 0x10000; where < 0x7FFFFFFF0000 && VirtualQuery(reinterpret_cast<const void*>(where), &page, sizeof(page));) {
        const Addr base = reinterpret_cast<Addr>(page.BaseAddress);
        if (page.State == MEM_COMMIT && page.RegionSize >= 0x1000 && !(page.Protect & (PAGE_NOACCESS | PAGE_GUARD)) && isGame(base)) return base;
        if (base + page.RegionSize <= where) break;
        where = base + page.RegionSize;
    }
    return 0;
}

// ---- the smoke -------------------------------------------------------------------------------------------------------
class Smoke {
public:
    using Log = std::function<void(const std::string&)>;
    explicit Smoke(Log log) : log_(std::move(log)) {
        buffer_ = static_cast<unsigned char*>(VirtualAlloc(nullptr, kChunk, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    }
    ~Smoke() {
        restore();
        if (buffer_) VirtualFree(buffer_, 0, MEM_RELEASE);
        // The standard values made here are never freed: the game may be reading one right now.
    }
    Smoke(const Smoke&) = delete;
    Smoke& operator=(const Smoke&) = delete;

    void setGame(Addr base) noexcept { game_ = base; }
    size_t effects() const noexcept { return effects_.size(); }
    size_t effects(Kind kind) const noexcept {
        return static_cast<size_t>(std::count_if(effects_.begin(), effects_.end(), [&](const Effect& e) { return e.kind == kind; }));
    }
    size_t numbers() const noexcept { size_t n = 0; for (const auto& e : effects_) n += e.changes.size(); return n; }
    size_t seen() const noexcept { return seen_; }

    // What the last look went through, in bytes: for the log, when nothing is found.
    struct Looked { size_t own = 0, shared = 0, skipped = 0; };
    const Looked& looked() const noexcept { return looked_; }

    // Looks for the burnout and dust effects. `wide`: everywhere and in every kind of memory a loader may give the game, not
    // just where the game usually keeps them. Once something is found that way, every look is a wide one. `all`: also in
    // memory looked at before. Returns how many new ones it found.
    size_t find(bool wide, bool all) {
        if (!game_ || !buffer_) return 0;
        const Addr type = game_ + at::kEffect;
        size_t added = 0;
        if (all) seen_ = 0;
        wide = wide || far_;
        looked_ = {};
        MEMORY_BASIC_INFORMATION page{};
        for (Addr where = wide ? 0x10000 : kUsualFrom; where < (wide ? 0x7FFFFFFF0000 : kUsualTo)
             && VirtualQuery(reinterpret_cast<const void*>(where), &page, sizeof(page));) {
            const Addr base = reinterpret_cast<Addr>(page.BaseAddress);
            const size_t size = page.RegionSize;
            const bool usual = page.Type == MEM_PRIVATE && page.Protect == PAGE_READWRITE && size <= 0x40000000;
            const bool looks = page.State == MEM_COMMIT && page.AllocationBase != buffer_ && (usual || (wide && mayHold(page)));
            if (looks) (page.Type == MEM_PRIVATE ? looked_.own : looked_.shared) += size;
            else if (page.State == MEM_COMMIT && page.Type != MEM_IMAGE && !(page.Protect & (PAGE_NOACCESS | PAGE_GUARD))) looked_.skipped += size;
            if (looks) {
                const auto known = regions_.find(base);
                if (all || known == regions_.end() || known->second != size) {
                    regions_[base] = size;
                    for (size_t done = 0; done < size; done += kChunk) {
                        const size_t part = std::min(kChunk, size - done);
                        if (!mem::read(base + done, buffer_, part)) continue;
                        const auto* words = reinterpret_cast<const Addr*>(buffer_);
                        for (size_t i = 0; i < part / 8; ++i)
                            if (words[i] == type) added += look(base + done + i * 8);
                    }
                }
            }
            if (base + size <= where) break;
            where = base + size;
        }
        if (added && wide) far_ = true;
        return added;
    }

    // Uses other factors from now on, also for the effects that are found already.
    void use(const Factors& burnout, const Factors& dust = {}) {
        if (burnout == burnout_ && dust == dust_) return;
        restore();
        burnout_ = burnout;
        dust_ = dust;
        for (auto& e : effects_)
            if (isThere(e)) change(e, false);
    }

    struct Kept { size_t changed = 0, again = 0, others = 0, gone = 0; };
    // Checks that the numbers are still the ones set here. An effect that isn't there any more is forgotten; a number
    // something else changed is left alone.
    Kept keep() {
        Kept k;
        for (size_t i = 0; i < effects_.size();) {
            if (!isThere(effects_[i])) {
                forget(effects_[i]);
                effects_.erase(effects_.begin() + static_cast<ptrdiff_t>(i));
                ++k.gone;
                continue;
            }
            for (auto& c : effects_[i].changes) {
                uint64_t now = 0;
                if (!mem::read(c.at, &now, c.wide ? 8 : 4) || !guarded(c)) { ++k.others; continue; }
                if (now == c.ours) ++k.changed;
                else if (now == c.games && mem::replace(c.at, c.games, c.ours, c.wide)) { ++k.changed; ++k.again; }
                else ++k.others;
            }
            ++i;
        }
        return k;
    }

    // Puts all of the game's own numbers back. Returns how many couldn't be.
    size_t restore() {
        size_t left = 0;
        for (auto& e : effects_) {
            const bool there = isThere(e);
            for (auto& c : e.changes)
                if (there && guarded(c)) {
                    uint64_t now = 0;
                    if (mem::replace(c.at, c.ours, c.games, c.wide) || (mem::read(c.at, &now, c.wide ? 8 : 4) && now == c.games)) ours_.erase(c.at);
                    else ++left;
                }
            forget(e);
        }
        return left;
    }

private:
    // One number (or one pointer to a standard value) that was changed.
    struct Change {
        Addr at;
        uint64_t games, ours;
        bool wide;
        Addr guard;           // a pointer that says the number still belongs to the same setting
        uint64_t guardIs;
        uint64_t from;        // what is there right now: the game's number, or ours from before
    };
    struct Effect {
        Addr at;
        Addr name, parts;     // to know it again
        std::string is;
        std::vector<Change> changes;
        Kind kind = Kind::other;
    };

    // Not files the game has open, and not memory that is slow to read because it is for the graphics card.
    static bool mayHold(const MEMORY_BASIC_INFORMATION& page) noexcept {
        if (page.Type == MEM_IMAGE || page.RegionSize > kMost) return false;
        return mem::plain(page) || (mem::watched(page) && page.AllocationProtect != PAGE_READONLY);
    }

    static constexpr size_t kChunk = 0x400000;
    static constexpr size_t kMost = size_t{16} << 30;
    static constexpr Addr kUsualFrom = 0x1000000000, kUsualTo = 0x4000000000;

    Log log_;
    Addr game_ = 0;
    unsigned char* buffer_ = nullptr;
    const char* why_ = "";
    bool nothing_ = false; // the effect looked at last has no part this changes
    bool far_ = false; // found where only a wide look gets
    Looked looked_;
    size_t seen_ = 0; // effects of any kind: says whether the game has loaded them
    Factors burnout_, dust_;
    Factors factors_; // of the effect being changed right now
    std::vector<Effect> effects_;
    std::unordered_set<Addr> changed_; // two effects can share an emitter: never change a number twice
    std::unordered_map<Addr, size_t> regions_;
    std::unordered_map<Addr, Change> ours_; // everything changed and not put back yet, also of effects that are gone
    std::unordered_set<Addr> refused_;

    // The game's own number for what is at a place now: if it is still ours from before, the one it replaced.
    uint64_t gamesOwn(Addr where, uint64_t now, uint64_t guardIs) const {
        const auto known = ours_.find(where);
        return known != ours_.end() && known->second.ours == now && known->second.guardIs == guardIs ? known->second.games : now;
    }

    static bool guarded(const Change& c) noexcept {
        uint64_t now = 0;
        return mem::get(c.guard, now) && now == c.guardIs;
    }

    bool isThere(const Effect& e) const {
        Addr type = 0, name = 0, parts = 0;
        return mem::get(e.at, type) && type == game_ + at::kEffect && mem::get(e.at + at::kEffectName, name) && name == e.name
            && mem::get(e.at + at::kEffectParts, parts) && parts == e.parts && nameAt(name) == e.is;
    }

    void forget(Effect& e) {
        for (const auto& c : e.changes) changed_.erase(c.at);
        e.changes.clear();
    }

    size_t look(Addr where) {
        uint32_t version = 0;
        Effect e{where, 0, 0, {}, {}, Kind::other};
        if (!mem::get(where + at::kEffectVersion, version) || version != at::kEffectVersionIs
            || !mem::get(where + at::kEffectName, e.name) || !mem::get(where + at::kEffectParts, e.parts)) return 0;
        ++seen_;
        e.is = nameAt(e.name);
        e.kind = kindOf(e.is);
        if (e.kind == Kind::other) return 0;
        // the same one again, or the same memory shown at a second address
        for (const auto& known : effects_) if (known.at == where || (known.name == e.name && known.parts == e.parts)) return 0;
        if (!change(e, true)) {
            // Not finished loading, or not the way it should be: look again later.
            if (refused_.insert(where).second) log_(e.is + ": not changed, " + why_);
            if (refused_.size() < 50) regions_.clear();
            return 0;
        }
        refused_.erase(where);
        if (nothing_) return 0; // wheels throw up a lot that has no dust in it, like mud and grass
        effects_.push_back(std::move(e));
        return 1;
    }

    // Changes everything about one effect. False if it isn't a complete one, and then nothing is changed.
    bool change(Effect& e, bool say) {
        uint16_t count = 0;
        why_ = "its list of parts isn't ready";
        if (!mem::get(e.at + at::kEffectPartCount, count) || count == 0 || count > 64) return false;
        std::vector<Addr> parts(count);
        if (!mem::read(e.parts, parts.data(), count * sizeof(Addr))) return false;
        factors_ = e.kind == Kind::dust ? dust_ : burnout_;

        std::vector<Change> plan;
        std::vector<std::string> lines;
        std::unordered_set<Addr> planned;
        const auto wanted = [&](const std::string& en, const std::string& pn) { return e.kind == Kind::dust ? isDust(pn) : isSmoke(en, pn); };
        // Grains of sand can come out of the same emitter as the dust. What such an emitter says for both stays.
        std::unordered_set<Addr> others;
        nothing_ = true;
        for (const Addr part : parts) {
            Addr emitterName = 0, particleName = 0, emitter = 0;
            if (!mem::get(part + at::kPartEmitterName, emitterName) || !mem::get(part + at::kPartParticleName, particleName)
                || !mem::get(part + at::kPartEmitter, emitter)) return false;
            if (wanted(nameAt(emitterName), nameAt(particleName))) nothing_ = false;
            else others.insert(emitter);
        }
        if (nothing_) return true;
        for (const Addr part : parts) {
            Addr type = 0, emitterName = 0, particleName = 0, emitter = 0, changing = 0;
            if (!mem::get(part, type) || type != game_ + at::kPart || !mem::get(part + at::kPartEmitterName, emitterName)
                || !mem::get(part + at::kPartParticleName, particleName) || !mem::get(part + at::kPartEmitter, emitter)
                || !mem::get(part + at::kPartChanging, changing)) return false;
            if (!isEmitter(emitter)) { why_ = "one of its emitters isn't ready or isn't one this knows"; return false; }
            const std::string en = nameAt(emitterName), pn = nameAt(particleName);
            if (!wanted(en, pn)) {
                lines.push_back("  " + en + " / " + pn + ": left alone, not " + (e.kind == Kind::dust ? "dust" : "smoke"));
                continue;
            }
            std::string line = "  " + en + " / " + pn + ":";
            for (const auto& s : kSettings) {
                const Addr setting = emitter + at::kEmitterSettings + s.index * at::kSettingSize;
                if (others.count(emitter)) line += std::string(" [") + s.name + " shared]";
                else line += setting_(setting, s, plan, planned);
                if (changing) line += extras(changing, s, plan, planned);
            }
            lines.push_back(line);
        }

        size_t failed = 0;
        for (const auto& c : plan) {
            if (!mem::replace(c.at, c.from, c.ours, c.wide)) { ++failed; continue; }
            changed_.insert(c.at);
            ours_.insert_or_assign(c.at, c);
            e.changes.push_back(c);
        }
        if (say) {
            log_(e.is + ": " + std::to_string(e.changes.size()) + " numbers changed" + (failed ? ", " + std::to_string(failed) + " not" : ""));
            for (const auto& l : lines) log_(l);
        }
        return true;
    }

    bool isEmitter(Addr where) const {
        Addr type = 0, list = 0;
        uint32_t version = 0;
        uint16_t count = 0;
        if (!mem::get(where, type) || type != game_ + at::kEmitter || !mem::get(where + at::kEmitterVersion, version) || version != at::kEmitterVersionIs
            || !mem::get(where + at::kEmitterList, list) || !mem::get(where + at::kEmitterListCount, count) || count < 6 || count > 32) return false;
        for (const auto& s : kSettings) {
            const Addr expected = where + at::kEmitterSettings + s.index * at::kSettingSize;
            Addr listed = 0;
            uint32_t id = 0;
            if (!mem::get(list + 8 * s.index, listed) || listed != expected || !mem::get(expected, type) || type != game_ + at::kSetting
                || !mem::get(expected + at::kSettingId, id) || id != s.id) return false;
        }
        return true;
    }

    // An emitter's setting: its values over time, or its standard value.
    std::string setting_(Addr where, const Setting& s, std::vector<Change>& plan, std::unordered_set<Addr>& planned) {
        return values(where + at::kKeys, where + at::kKeyCount, where + at::kStandard, where, game_ + at::kSetting, s, s.name, plan, planned);
    }

    // The values a setting takes with speed, damage and so on. The ones that multiply stay: what they multiply is
    // changed already.
    std::string extras(Addr list, const Setting& s, std::vector<Change>& plan, std::unordered_set<Addr>& planned) {
        std::string line;
        Addr first = 0;
        uint16_t count = 0;
        if (!mem::get(list + at::kChangingList, first) || !mem::get(list + at::kChangingCount, count) || count > 64) return line;
        for (uint16_t i = 0; i < count; ++i) {
            const Addr one = first + i * at::kChangingSize;
            uint32_t id = 0;
            Addr extra = 0;
            uint16_t extraCount = 0;
            if (!mem::get(one + at::kChangingId, id) || id != s.id || !mem::get(one, extra) || !mem::get(one + 8, extraCount) || extraCount > 16) continue;
            for (uint16_t j = 0; j < extraCount; ++j) {
                const Addr at = extra + j * at::kExtraSize;
                uint8_t multiplies = 1;
                if (!mem::get(at + at::kExtraMultiplies, multiplies)) continue;
                if (multiplies != 0) { line += std::string(" [") + s.name + " also multiplies]"; continue; }
                line += values(at, at + at::kExtraKeyCount, at + at::kExtraStandard, one, extra, s, "+", plan, planned);
            }
        }
        return line;
    }

    std::string values(Addr keysAt, Addr countAt, Addr standardAt, Addr owner, uint64_t ownerIs, const Setting& s, const char* label,
                       std::vector<Change>& plan, std::unordered_set<Addr>& planned) {
        Addr keys = 0, standard = 0;
        uint16_t count = 0;
        if (!mem::get(keysAt, keys) || !mem::get(countAt, count) || !mem::get(standardAt, standard)) return {};
        if (count == 0) {
            Vec4 v{};
            const Addr from = standard;
            standard = static_cast<Addr>(gamesOwn(standardAt, standard, ownerIs));
            if (!standard || !mem::get(standard, v) || !sane(v, s) || changed_.count(standardAt) || planned.count(standardAt)) return {};
            const Vec4 to = scaled(s.index, v, factors_);
            // Every effect without its own values shares this one, so it gets a copy instead of a change.
            if (to != v)
                if (Vec4* own = copy(to)) {
                    plan.push_back({standardAt, standard, reinterpret_cast<uint64_t>(own), true, owner, ownerIs, from});
                    planned.insert(standardAt);
                }
            if (to == v && from != standard) {
                plan.push_back({standardAt, standard, standard, true, owner, ownerIs, from});
                planned.insert(standardAt);
            }
            return text(label, v, to, s);
        }
        if (count > 64) return {};
        std::vector<Change> mine;
        Vec4 low{}, high{};
        for (uint16_t i = 0; i < count; ++i) {
            const Addr value = keys + i * at::kKeySize + at::kKeyValue;
            float time = 0;
            std::array<uint32_t, 4> there{}, games{}, to{};
            if (!mem::get(keys + i * at::kKeySize, time) || !(time >= 0 && time <= 1) || !mem::get(value, there)) return {};
            for (size_t n = 0; n < 4; ++n) games[n] = static_cast<uint32_t>(gamesOwn(value + 4 * n, there[n], keys));
            Vec4 v{}, w{};
            std::memcpy(&v, &games, sizeof(v));
            if (!sane(v, s)) return {};
            w = scaled(s.index, v, factors_);
            std::memcpy(&to, &w, sizeof(to));
            for (size_t n = 0; n < 4; ++n)
                if ((to[n] != there[n] || games[n] != there[n]) && !changed_.count(value + 4 * n) && !planned.count(value + 4 * n))
                    mine.push_back({value + 4 * n, games[n], to[n], false, keysAt, keys, there[n]});
            if (i == 0 || v[1] > low[1]) { low = v; high = w; }
        }
        for (const auto& c : mine) planned.insert(c.at);
        plan.insert(plan.end(), mine.begin(), mine.end());
        return text(label, low, high, s);
    }

    static bool sane(const Vec4& v, const Setting& s) noexcept {
        for (size_t i = 0; i < (s.index == 5 ? 3u : 2u); ++i) if (!std::isfinite(v[i]) || v[i] < 0 || v[i] > s.most) return false;
        return s.index != 0 || std::isfinite(v[2]);
    }

    static std::string text(const char* label, const Vec4& from, const Vec4& to, const Setting& s) {
        char out[160];
        if (s.index == 0) std::snprintf(out, sizeof(out), " %s %g-%g (most %g) -> %g-%g (most %g);", label, from[0], from[1], from[2], to[0], to[1], to[2]);
        else std::snprintf(out, sizeof(out), " %s %g-%g -> %g-%g;", label, from[0], from[1], to[0], to[1]);
        return out;
    }

    // A value of our own that the game can read for as long as it runs.
    static Vec4* copy(const Vec4& v) noexcept {
        static unsigned char* page = nullptr;
        static size_t used = 0;
        if (!page || used + 16 > 0x10000) {
            page = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x10000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
            used = 0;
            if (!page) return nullptr;
        }
        auto* out = reinterpret_cast<Vec4*>(page + used);
        used += 16;
        *out = v;
        return out;
    }
};
} // namespace smoke
