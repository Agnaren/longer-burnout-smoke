// Tests on the PC, without the game: they build effects in memory the way the game lays them out, run the mod on them
// and look at every byte that changed.
//
//   smoke_tests                     the mod's own code
//   smoke_tests --blend <game exe>  the game's own code for values that change with speed, on changed values
//   smoke_tests --dll <dll>         the finished .dll, loaded the way the game's loader does it
#include "settings.hpp"
#include <cstdio>
#include <map>
#include <random>
#include <share.h>

using smoke::Addr;
using smoke::Factors;
using smoke::Vec4;

static int g_ok = 0, g_bad = 0;
#define CHECK(x) do { if (x) ++g_ok; else { ++g_bad; std::printf("  FAILED line %d: %s\n", __LINE__, #x); } } while (0)

static bool near_(float a, float b) { return std::fabs(a - b) <= 1e-4f * (std::max)(1.0f, std::fabs(b)); }

// ---- a world like the game's; all places are written out here again, so a slip in the mod shows ----------------------
struct World {
    unsigned char* game = nullptr;
    unsigned char* arena = nullptr;
    size_t used = 0x1000;
    static constexpr size_t kArena = 0x400000;
    std::vector<std::string> log;

    // How a loader can keep the game's memory: its own, shared with a second address, or in one block of more than 1 GB.
    enum class Kept { own, shared, big, card };
    HANDLE section = nullptr;
    unsigned char* second = nullptr;
    static constexpr size_t kBig = 0x48000000;

    explicit World(Addr where = 0x1900000000, uint32_t stamp = 0x6AF783D4, Kept kept = Kept::own, uint32_t imageSize = 0x0B06D000) {
        game = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x0B06D000, MEM_RESERVE, PAGE_READWRITE));
        VirtualAlloc(game, 0x1000, MEM_COMMIT, PAGE_READWRITE);
        VirtualAlloc(game + 0x66D0000, 0x3000, MEM_COMMIT, PAGE_READWRITE);
        game[0] = 'M'; game[1] = 'Z';
        put<uint32_t>(game + 0x3C, 0x80);
        std::memcpy(game + 0x80, "PE\0\0", 4);
        put<uint32_t>(game + 0x88, stamp);
        put<uint32_t>(game + 0x80 + 24 + 56, imageSize);
        for (size_t t : {0x66D0B08, 0x66D1590, 0x66D0CA8, 0x66D0FD0}) put<Addr>(game + t, base() + 0x1234);
        if (kept == Kept::shared) {
            section = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kArena, nullptr);
            arena = static_cast<unsigned char*>(MapViewOfFileEx(section, FILE_MAP_WRITE, 0, 0, kArena, reinterpret_cast<void*>(where)));
            second = static_cast<unsigned char*>(MapViewOfFile(section, FILE_MAP_WRITE, 0, 0, kArena));
        } else {
            arena = static_cast<unsigned char*>(VirtualAlloc(reinterpret_cast<void*>(where), kept == Kept::big ? kBig : kArena, MEM_RESERVE | MEM_COMMIT,
                                                             PAGE_READWRITE | (kept == Kept::card ? PAGE_WRITECOMBINE : 0)));
        }
        if (!arena) { std::printf("no memory for the test\n"); std::exit(2); }
    }
    ~World() {
        VirtualFree(game, 0, MEM_RELEASE);
        if (section) { UnmapViewOfFile(arena); UnmapViewOfFile(second); CloseHandle(section); }
        else VirtualFree(arena, 0, MEM_RELEASE);
    }

    Addr base() const { return reinterpret_cast<Addr>(game); }
    template <class T> static void put(void* at, T v) { std::memcpy(at, &v, sizeof(T)); }
    template <class T> static T get(const void* at) { T v; std::memcpy(&v, at, sizeof(T)); return v; }
    unsigned char* room(size_t size) { used = (used + 15) & ~size_t{15}; auto* p = arena + used; used += size; return p; }
    unsigned char* text(const char* s) { auto* p = room(std::strlen(s) + 1); std::memcpy(p, s, std::strlen(s) + 1); return p; }
    unsigned char* keys(const std::vector<Vec4>& values) {
        auto* p = room(0x20 * values.size());
        for (size_t i = 0; i < values.size(); ++i) {
            put<float>(p + 0x20 * i, values.size() == 1 ? 0.0f : static_cast<float>(i) / static_cast<float>(values.size() - 1));
            put<Vec4>(p + 0x20 * i + 0x10, values[i]);
        }
        return p;
    }
    unsigned char* standard(Vec4 v) { auto* p = room(16); put(p, v); return p; }

    struct Extra { std::vector<Vec4> values; bool multiplies = false; unsigned char* standard = nullptr; };
    struct Changing { uint32_t id; uint8_t way; std::vector<Extra> extras; };

    unsigned char* changing(const std::vector<Changing>& all) {
        auto* list = room(0x40);
        auto* props = room(0x18 * all.size());
        put(list + 0x10, props);
        put<uint16_t>(list + 0x18, static_cast<uint16_t>(all.size()));
        for (size_t i = 0; i < all.size(); ++i) {
            auto* e = room(0x30 * all[i].extras.size());
            put(props + 0x18 * i, e);
            put<uint16_t>(props + 0x18 * i + 8, static_cast<uint16_t>(all[i].extras.size()));
            put<uint32_t>(props + 0x18 * i + 0x10, all[i].id);
            props[0x18 * i + 0x14] = all[i].way;
            for (size_t j = 0; j < all[i].extras.size(); ++j) {
                const auto& x = all[i].extras[j];
                auto* one = e + 0x30 * j;
                if (!x.values.empty()) put(one, keys(x.values));
                put<uint16_t>(one + 8, static_cast<uint16_t>(x.values.size()));
                put(one + 0x18, x.standard);
                put<uint32_t>(one + 0x20, static_cast<uint32_t>(j));
                one[0x26] = x.multiplies ? 1 : 0;
            }
        }
        return list;
    }

    unsigned char* emitter(const std::map<int, std::vector<Vec4>>& own, const std::map<int, unsigned char*>& standards) {
        static const uint32_t ids[10] = {0x61C50318, 0xE00E5025, 0x9FC4652B, 0x60855078, 0xC9FE6ABB, 0x4AF0FFA1, 1, 2, 3, 4};
        auto* e = room(0x300);
        put<Addr>(e, base() + 0x66D0CA8);
        put<uint32_t>(e + 0x18, 0x40833333);
        auto* list = room(80);
        put(e + 0x2C8, list);
        put<uint16_t>(e + 0x2D0, 10);
        for (int i = 0; i < 10; ++i) {
            auto* s = e + 0x48 + 0x40 * i;
            put<Addr>(s, base() + 0x66D0FD0);
            put<uint32_t>(s + 0x28, ids[i]);
            if (const auto o = own.find(i); o != own.end()) { put(s + 8, keys(o->second)); put<uint16_t>(s + 0x10, static_cast<uint16_t>(o->second.size())); }
            if (const auto d = standards.find(i); d != standards.end()) put(s + 0x20, d->second);
            put(list + 8 * i, s);
        }
        return e;
    }

    struct Part { const char* emitterName; const char* particleName; unsigned char* emitter; unsigned char* changing = nullptr; };
    unsigned char* effect(const char* name, const std::vector<Part>& parts) {
        auto* r = room(0x240);
        auto* list = room(8 * parts.size());
        for (size_t i = 0; i < parts.size(); ++i) {
            auto* p = room(0x88);
            put<Addr>(p, base() + 0x66D1590);
            put(p + 0x30, parts[i].changing);
            put(p + 0x40, text(parts[i].emitterName));
            put(p + 0x48, text(parts[i].particleName));
            put(p + 0x50, parts[i].emitter);
            put(list + 8 * i, p);
        }
        put<uint32_t>(r + 0x18, 0x40866666);
        put(r + 0x20, text(name));
        put(r + 0x38, list);
        put<uint16_t>(r + 0x40, static_cast<uint16_t>(parts.size()));
        put<Addr>(r, base() + 0x66D0B08);
        return r;
    }
    // the values of an emitter's setting, as the game would read them
    Vec4 value(unsigned char* e, int setting, size_t key = 0) const {
        auto* s = e + 0x48 + 0x40 * setting;
        if (get<uint16_t>(s + 0x10) == 0) return get<Vec4>(get<unsigned char*>(s + 0x20));
        return get<Vec4>(get<unsigned char*>(s + 8) + 0x20 * key + 0x10);
    }
    Vec4 extra(unsigned char* list, int prop, int which, size_t key = 0) const {
        auto* one = get<unsigned char*>(get<unsigned char*>(list + 0x10) + 0x18 * prop) + 0x30 * which;
        if (get<uint16_t>(one + 8) == 0) return get<Vec4>(get<unsigned char*>(one + 0x18));
        return get<Vec4>(get<unsigned char*>(one) + 0x20 * key + 0x10);
    }
    std::vector<unsigned char> picture() const { return {arena, arena + kArena}; }
    bool said(const char* what) const { for (const auto& l : log) if (l.find(what) != std::string::npos) return true; return false; }
    smoke::Smoke::Log logger() { return [this](const std::string& l) { log.push_back(l); }; }
};

// An effect like the burnout: smoke with values that change with speed, rubber bits, and the standard size.
struct Scene {
    unsigned char *sizeStandard, *noneStandard, *smokeE, *bitsE, *driftE, *evo, *burnout, *drift;
    explicit Scene(World& w) {
        sizeStandard = w.standard({100, 100, 100, 0});
        noneStandard = w.standard({0, 0, 0, 0});
        smokeE = w.emitter({{0, {{10, 20, 80, 7}, {30, 40, 80, 7}}}, {2, {{2, 3, 5, 6}, {4, 5, 5, 6}}}}, {{1, noneStandard}, {5, sizeStandard}, {3, sizeStandard}});
        bitsE = w.emitter({{0, {{5, 5, 0, 0}}}, {2, {{1, 1, 0, 0}}}}, {{1, noneStandard}, {5, sizeStandard}});
        driftE = w.emitter({{0, {{9, 9, 50, 0}}}, {2, {{2, 2, 0, 0}}}}, {{1, noneStandard}, {5, sizeStandard}});
        evo = w.changing({{0x61C50318, 1, {{{{50, 60, 200, 1}}, false}, {{{0.5f, 0.5f, 1, 1}}, true}}},
                          {0x9FC4652B, 0, {{{{6, 7, 0, 0}, {8, 9, 0, 0}}, false}}},
                          {0x4AF0FFA1, 2, {{{}, false, w.standard({150, 150, 150, 0})}}},
                          {0xC9FE6ABB, 0, {{{{3, 3, 3, 3}}, false}}}});
        burnout = w.effect("wheel_burnout_hard", {{"wheel_burnout_smoke", "smoke_tyre", smokeE, evo}, {"wheel_burnout_rubber", "bits", bitsE}});
        drift = w.effect("wheel_fric_generic_hard", {{"wheel_fric_smoke", "smoke_tyre", driftE}});
    }
};

// Dust the way the game has it: two effects that share an emitter, grains of sand out of the same emitter as some dust,
// stones, and effects for roads and wet sand that use the same names for their parts.
struct Dust {
    unsigned char *backE, *skidE, *stoneE, *roadE, *evoBack, *evoSkid, *evoGrain, *sand, *dirt;
    Dust(World& w, const Scene& s) {
        backE = w.emitter({{0, {{4, 4, 4, 0}}}, {1, {{0.5f, 0.5f, 0, 0}}}, {2, {{2, 2.6f, 0, 0}}}}, {{5, s.sizeStandard}});
        skidE = w.emitter({{2, {{0.8f, 1.8f, 0, 0}}}}, {{0, s.noneStandard}, {1, s.noneStandard}, {5, s.sizeStandard}});
        stoneE = w.emitter({{0, {{8, 8, 0, 0}}}, {2, {{1, 1, 0, 0}}}}, {{1, s.noneStandard}, {5, s.sizeStandard}});
        roadE = w.emitter({{0, {{12, 18, 0, 0}}}, {2, {{2, 2, 0, 0}}}}, {{1, s.noneStandard}, {5, s.sizeStandard}});
        evoBack = w.changing({{0xE00E5025, 0, {{{{3, 3, 0, 0}}, false}, {{{0.5f, 0.5f, 0, 0}}, true}}}});
        evoSkid = w.changing({{0x9FC4652B, 0, {{{{1.2f, 2.4f, 0, 0}}, false}}}});
        evoGrain = w.changing({{0xE00E5025, 0, {{{{40, 50, 0, 0}}, false}}}});
        sand = w.effect("wheel_fric_sand", {{"wheel_fric_sand_dust_back", "wheel_fric_sand_dust_back", backE, evoBack}, {"wheel_fric_stones", "wheel_fric_stone", stoneE}});
        dirt = w.effect("wheel_fric_dirt_dry_bike", {{"wheel_fric_sand_dust_back", "wheel_fric_sand_dust_back", backE},
                                                      {"wheel_fric_bike_dust_skid", "wheel_fric_bike_dust_skid", skidE, evoSkid},
                                                      {"wheel_fric_bike_dust_skid", "wheel_fric_bike_grain_skid", skidE, evoGrain}});
        w.effect("wheel_fric_generic_hard_dusty", {{"wheel_fric_generic_hard_dusty", "wheel_fric_generic_hard_dusty", roadE}});
        w.effect("wheel_disp_sand_wet", {{"wheel_disp_sand_dust", "wheel_disp_sand_dust", roadE}});
        w.effect("wheel_disp_grass_short", {{"wheel_disp_grass_blades", "wheel_disp_grass_blades", stoneE}});
        w.effect("veh_grd_disturb_dust", {{"veh_grd_disturb_dust", "veh_grd_disturb_dust", roadE}});
    }
};

static void testDust() {
    using smoke::Kind;
    using smoke::kindOf;
    for (const char* n : {"wheel_disp_sand", "wheel_disp_sand_open_lrg", "wheel_disp_dirt_dry_bike", "wheel_disp_gravel_dry", "wheel_disp_mud_hard", "wheel_displod_dust_dirt", "wheel_fric_sand", "wheel_fric_dirt_dry_open_lrg", "wheel_fric_grass_dry"})
        CHECK(kindOf(n) == Kind::dust);
    for (const char* n : {"wheel_burnout_hard", "wheel_burnout_hard_open_lrg"}) CHECK(kindOf(n) == Kind::burnout);
    for (const char* n : {"wheel_fric_generic_hard", "wheel_fric_generic_hard_dusty", "wheel_disp_sand_wet", "wheel_fric_mud_soft_uw", "wheel_disp_liquid_water_uw", "wheel_spray_water", "wheel_susp_damage", "veh_grd_disturb_dust", "ped_foot_sand", ""})
        CHECK(kindOf(n) == Kind::other);

    World w; Scene s(w); Dust d(w, s);
    const auto before = w.picture();
    smoke::Smoke m(w.logger());
    m.setGame(w.base());
    m.use({3, 1.5f, 1.25f}, {2, 1.5f, 1.25f});
    CHECK(m.find(false, true) == 3 && m.effects(Kind::burnout) == 1 && m.effects(Kind::dust) == 2);
    CHECK(near_(w.value(s.smokeE, 2)[0], 6)); // the burnout keeps its own numbers
    // two effects share this one: changed once
    CHECK(near_(w.value(d.backE, 2)[0], 4) && near_(w.value(d.backE, 2)[1], 5.2f) && near_(w.value(d.backE, 0)[0], 6) && near_(w.value(d.backE, 0)[2], 12) && near_(w.value(d.backE, 1)[0], 0.75f) && near_(w.value(d.backE, 5)[0], 125));
    CHECK(near_(w.extra(d.evoBack, 0, 0)[0], 4.5f) && w.extra(d.evoBack, 0, 1)[0] == 0.5f);
    // the grains share this one: what it says for both stays, what is only for the dust changes
    CHECK(w.value(d.skidE, 2)[1] == 1.8f && w.value(d.skidE, 5)[0] == 100 && near_(w.extra(d.evoSkid, 0, 0)[1], 4.8f) && w.extra(d.evoGrain, 0, 0)[0] == 40);
    // stones, roads and wet sand
    CHECK(w.value(d.stoneE, 2)[0] == 1 && w.value(d.stoneE, 0)[0] == 8 && w.value(d.roadE, 2)[0] == 2 && w.value(d.roadE, 0)[1] == 18 && w.value(d.roadE, 5)[0] == 100);
    CHECK(w.said("left alone, not dust") && w.said("life shared") && !w.said("generic") && !w.said("grass_short"));
    const auto once = w.picture();
    CHECK(m.find(false, true) == 0 && m.keep().others == 0 && w.picture() == once);
    // each has its own switch
    m.use({}, {2, 1.5f, 1.25f});
    CHECK(w.value(s.smokeE, 2)[0] == 2 && near_(w.value(d.backE, 2)[0], 4));
    m.use({3, 1.5f, 1.25f}, {});
    CHECK(near_(w.value(s.smokeE, 2)[0], 6) && w.value(d.backE, 2)[0] == 2 && w.value(d.backE, 5)[0] == 100 && w.extra(d.evoSkid, 0, 0)[1] == 2.4f);
    m.use({3, 1.5f, 1.25f}, {5, 1, 1});
    CHECK(near_(w.value(d.backE, 2)[0], 10) && w.value(d.backE, 0)[0] == 4);
    m.use({});
    CHECK(w.picture() == before);
    // one of the two goes: the other keeps its dust, and everything still comes back
    m.use({}, {2, 1, 1});
    const Addr type = World::get<Addr>(d.sand);
    World::put<Addr>(d.sand, 0);
    CHECK(m.keep().gone == 1);
    World::put<Addr>(d.sand, type);
    CHECK(m.find(false, true) == 1 && near_(w.value(d.backE, 2)[0], 4));
    m.use({});
    CHECK(w.picture() == before);
}

static void testChange() {
    World w; Scene s(w);
    const auto before = w.picture();
    smoke::Smoke m(w.logger());
    m.use({3, 1.5f, 1.25f});
    CHECK(smoke::findGame() == w.base());
    m.setGame(w.base());
    CHECK(m.find(false, true) == 1);
    CHECK(m.effects() == 1 && m.seen() == 2);
    // life, amount, room for more puffs, size
    CHECK(near_(w.value(s.smokeE, 2, 0)[0], 6) && near_(w.value(s.smokeE, 2, 0)[1], 9) && near_(w.value(s.smokeE, 2, 1)[1], 15));
    CHECK(w.value(s.smokeE, 2, 0)[2] == 5 && w.value(s.smokeE, 2, 0)[3] == 6);
    CHECK(near_(w.value(s.smokeE, 0, 0)[0], 15) && near_(w.value(s.smokeE, 0, 1)[1], 60) && near_(w.value(s.smokeE, 0, 1)[2], 360) && w.value(s.smokeE, 0, 1)[3] == 7);
    CHECK(near_(w.value(s.smokeE, 5)[0], 125) && near_(w.value(s.smokeE, 5)[2], 125));
    // what changes with speed: amounts follow, multipliers and other settings don't
    CHECK(near_(w.extra(s.evo, 0, 0)[1], 90) && near_(w.extra(s.evo, 0, 0)[2], 900));
    CHECK(w.extra(s.evo, 0, 1)[0] == 0.5f && w.extra(s.evo, 0, 1)[2] == 1);
    CHECK(near_(w.extra(s.evo, 1, 0, 1)[1], 27) && near_(w.extra(s.evo, 2, 0)[0], 187.5f) && w.extra(s.evo, 3, 0)[0] == 3);
    // everything shared or not smoke is as it was
    CHECK(World::get<Vec4>(s.sizeStandard)[0] == 100 && w.value(s.smokeE, 3)[0] == 100);
    CHECK(w.value(s.bitsE, 2)[0] == 1 && w.value(s.bitsE, 0)[0] == 5 && w.value(s.bitsE, 5)[0] == 100);
    CHECK(w.value(s.driftE, 2)[0] == 2 && w.value(s.driftE, 0)[2] == 50 && w.value(s.driftE, 5)[0] == 100);
    CHECK(w.said("wheel_burnout_hard: ") && w.said("left alone, not smoke") && !w.said("fric"));
    // nothing changes twice
    const auto once = w.picture();
    CHECK(m.find(false, true) == 0 && m.effects() == 1);
    auto k = m.keep();
    CHECK(k.changed > 10 && k.again == 0 && k.others == 0 && k.gone == 0 && w.picture() == once);
    // other numbers, while it runs: from the game's own, not on top
    m.use({2, 1, 1});
    CHECK(near_(w.value(s.smokeE, 2, 0)[0], 4) && w.value(s.smokeE, 0, 0)[0] == 10 && near_(w.value(s.smokeE, 0, 0)[2], 160) && w.value(s.smokeE, 5)[0] == 100);
    m.use({3, 1.5f, 1.25f});
    CHECK(near_(w.value(s.smokeE, 2, 0)[0], 6) && near_(w.value(s.smokeE, 5)[0], 125));
    // off: every byte as before
    m.use({});
    CHECK(w.picture() == before);
    m.use({10, 4, 2.5f});
    CHECK(w.picture() != before);
    CHECK(m.restore() == 0 && w.picture() == before);
}

static void testReload() {
    World w; Scene s(w);
    smoke::Smoke m(w.logger());
    m.setGame(w.base());
    m.use({3, 1.5f, 1.25f});
    m.find(false, true);
    // the game puts one number back
    World::put<float>(World::get<unsigned char*>(s.smokeE + 0x48 + 0x80 + 8) + 0x10, 2.0f);
    auto k = m.keep();
    CHECK(k.again == 1 && k.others == 0 && near_(w.value(s.smokeE, 2)[0], 6));
    // something else changes one: left alone, also when switched off
    World::put<float>(World::get<unsigned char*>(s.smokeE + 0x48 + 0x80 + 8) + 0x10, 77.0f);
    k = m.keep();
    CHECK(k.others == 1 && w.value(s.smokeE, 2)[0] == 77);
    World::put<float>(World::get<unsigned char*>(s.smokeE + 0x48 + 0x80 + 8) + 0x10, 6.0f);
    // the effect goes, its emitter stays, the effect comes back: still three times, not nine
    const Addr type = World::get<Addr>(s.burnout);
    World::put<Addr>(s.burnout, 0);
    k = m.keep();
    CHECK(k.gone == 1 && m.effects() == 0);
    World::put<Addr>(s.burnout, type);
    CHECK(m.find(false, true) == 1);
    CHECK(near_(w.value(s.smokeE, 2)[0], 6) && near_(w.value(s.smokeE, 0)[0], 15) && near_(w.value(s.smokeE, 5)[0], 125) && near_(w.extra(s.evo, 2, 0)[0], 187.5f));
    CHECK(m.keep().changed > 10);
    m.use({});
    CHECK(w.value(s.smokeE, 2)[0] == 2 && w.value(s.smokeE, 0)[0] == 10 && w.value(s.smokeE, 5)[0] == 100 && w.extra(s.evo, 2, 0)[0] == 150);
    // comes back with other settings while its emitter still holds ours
    m.use({3, 1, 1});
    World::put<Addr>(s.burnout, 0); m.keep(); m.use({5, 1, 1});
    World::put<Addr>(s.burnout, type); m.find(false, true);
    CHECK(near_(w.value(s.smokeE, 2)[0], 10));
    World::put<Addr>(s.burnout, 0); m.keep(); m.use({});
    World::put<Addr>(s.burnout, type); m.find(false, true);
    CHECK(w.value(s.smokeE, 2)[0] == 2 && w.value(s.smokeE, 5)[0] == 100);
    // the memory goes away completely
    m.use({3, 1.5f, 1.25f});
    VirtualFree(w.arena, 0, MEM_RELEASE); w.arena = nullptr;
    k = m.keep();
    CHECK(k.gone == 1 && m.effects() == 0 && m.restore() == 0);
}

static void testShared() {
    World w; Scene s(w);
    auto* second = w.effect("wheel_burnout_hard_bike", {{"wheel_burnout_smoke", "smoke_tyre", s.smokeE, s.evo}, {"wheel_burnout_smoke", "smoke_b", s.smokeE}});
    const auto before = w.picture();
    smoke::Smoke m(w.logger());
    m.setGame(w.base());
    m.use({3, 1.5f, 1.25f});
    CHECK(m.find(false, true) == 2 && second);
    CHECK(near_(w.value(s.smokeE, 2)[0], 6) && near_(w.value(s.smokeE, 5)[0], 125));
    m.use({});
    CHECK(w.picture() == before);
    // no limit stays no limit, and a big one isn't made smaller
    CHECK(smoke::scaled(0, {1, 2, 0, 0}, {3, 2, 1})[2] == 0 && smoke::scaled(0, {1, 2, -1, 0}, {3, 2, 1})[2] == -1);
    CHECK(smoke::scaled(0, {1, 2, 60000, 0}, {3, 2, 1})[2] == 60000 && smoke::scaled(0, {1, 2, 40000, 0}, {3, 2, 1})[2] == 51200);
}

// Anything that isn't exactly as expected: nothing at all gets changed.
static void testRefused() {
    struct Break { const char* what; std::function<void(World&, Scene&)> how; };
    const std::vector<Break> all = {
        {"effect version", [](World&, Scene& s) { World::put<uint32_t>(s.burnout + 0x18, 0); }},
        {"name", [](World&, Scene& s) { World::put<Addr>(s.burnout + 0x20, 0x10); }},
        {"another name", [](World&, Scene& s) { std::memcpy(World::get<unsigned char*>(s.burnout + 0x20), "wheel_xurnout", 13); }},
        {"list of parts", [](World&, Scene& s) { World::put<Addr>(s.burnout + 0x38, 0x5); }},
        {"count of parts", [](World&, Scene& s) { World::put<uint16_t>(s.burnout + 0x40, 5000); }},
        {"a part", [](World&, Scene& s) { World::put<Addr>(World::get<unsigned char*>(World::get<unsigned char*>(s.burnout + 0x38) + 8), 1); }},
        {"no emitter yet", [](World&, Scene& s) { World::put<Addr>(World::get<unsigned char*>(World::get<unsigned char*>(s.burnout + 0x38)) + 0x50, 0); }},
        {"emitter version", [](World&, Scene& s) { World::put<uint32_t>(s.smokeE + 0x18, 1); }},
        {"a setting's id", [](World&, Scene& s) { World::put<uint32_t>(s.smokeE + 0x48 + 0x80 + 0x28, 9); }},
        {"a setting's place", [](World&, Scene& s) { World::put<Addr>(World::get<unsigned char*>(s.smokeE + 0x2C8) + 16, 9); }},
        {"game", [](World& w, Scene&) { World::put<Addr>(w.game + 0x66D0B08, 0); }},
    };
    for (const auto& b : all) {
        World w; Scene s(w);
        b.how(w, s);
        const auto before = w.picture();
        smoke::Smoke m(w.logger());
        m.setGame(smoke::findGame());
        m.use({3, 1.5f, 1.25f});
        m.find(false, true); m.find(true, true); m.keep();
        const bool same = w.picture() == before;
        if (!same) std::printf("  changed something although this was broken: %s\n", b.what);
        CHECK(same && m.effects() == 0);
    }
    // one strange number only leaves that setting alone
    World w; Scene s(w);
    World::put<float>(World::get<unsigned char*>(s.smokeE + 0x48 + 0x80 + 8) + 0x10, std::nanf(""));
    smoke::Smoke m(w.logger());
    m.setGame(w.base()); m.use({3, 1.5f, 1.25f}); m.find(false, true);
    CHECK(w.value(s.smokeE, 2, 1)[1] == 5 && near_(w.value(s.smokeE, 0)[0], 15));
    // an effect that is finished later is found then
    World w2(0x1A00000000); Scene s2(w2);
    auto* where = World::get<unsigned char*>(World::get<unsigned char*>(s2.burnout + 0x38)) + 0x50;
    World::put<Addr>(where, 0);
    smoke::Smoke m2(w2.logger());
    m2.setGame(w2.base()); m2.use({3, 1, 1});
    CHECK(m2.find(false, true) == 0 && w2.said("not changed, one of its emitters"));
    World::put(where, s2.smokeE);
    CHECK(m2.find(false, false) == 1 && near_(w2.value(s2.smokeE, 2)[0], 6));
}

static void testOtherGame() {
    World w(0x1900000000, 0x12345678); Scene s(w);
    CHECK(smoke::findGame() == 0);
    // outside the usual place it is only found when looking everywhere
    World far_(0x5000000000); Scene f(far_);
    smoke::Smoke m(far_.logger());
    m.setGame(far_.base()); m.use({3, 1, 1});
    CHECK(m.find(false, true) == 0 && m.find(true, true) == 1 && near_(far_.value(f.smokeE, 2)[0], 6));
}

// A loader that marks memory read-only to notice what gets written, and lets the write through when it does.
static unsigned char* g_watched = nullptr;
static int g_noticed = 0;
static LONG CALLBACK notice(EXCEPTION_POINTERS* e) {
    const auto& r = *e->ExceptionRecord;
    if (r.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r.ExceptionInformation[0] != 1 || !g_watched) return EXCEPTION_CONTINUE_SEARCH;
    auto* at = reinterpret_cast<unsigned char*>(r.ExceptionInformation[1]);
    if (at < g_watched || at >= g_watched + World::kArena) return EXCEPTION_CONTINUE_SEARCH;
    DWORD old = 0;
    VirtualProtect(at, 1, PAGE_READWRITE, &old);
    ++g_noticed;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static void watch(World& w) {
    g_watched = w.arena;
    DWORD old = 0;
    VirtualProtect(w.arena, World::kArena, PAGE_READONLY, &old);
}

static void testLoaders() {
    using Kept = World::Kept;
    const auto normal = [](World& w, Scene& s, Dust& d, bool on) {
        return near_(w.value(s.smokeE, 2)[0], on ? 6.0f : 2.0f) && near_(w.value(d.backE, 2)[0], on ? 4.0f : 2.0f) && near_(w.extra(d.evoSkid, 0, 0)[1], on ? 4.8f : 2.4f);
    };
    for (const Addr where : {Addr{0x1900000000}, Addr{0x300000000}}) { // shared memory, also lower than usual
        World w(where, 0x6AF783D4, Kept::shared); Scene s(w); Dust d(w, s);
        const auto before = w.picture();
        smoke::Smoke m(w.logger());
        m.setGame(w.base()); m.use({3, 1.5f, 1.25f}, {2, 1.5f, 1.25f});
        CHECK(m.find(false, true) == 0);
        CHECK(m.find(true, true) == 3 && normal(w, s, d, true)); // once each, though all of it is there twice
        CHECK(m.looked().shared >= 2 * World::kArena);
        CHECK(m.keep().others == 0);
        // one that comes later is found without being told to look everywhere
        auto* lateE = w.emitter({{2, {{2, 3, 0, 0}}}}, {{0, s.noneStandard}, {1, s.noneStandard}, {5, s.sizeStandard}});
        w.effect("wheel_burnout_hard_open", {{"wheel_burnout_smoke_open", "smoke_tyre", lateE}});
        CHECK(m.find(false, true) == 1 && near_(w.value(lateE, 2)[0], 6));
        m.use({});
        CHECK(normal(w, s, d, false) && w.value(lateE, 2)[0] == 2 && std::memcmp(before.data() + 0x1000, w.arena + 0x1000, 0x1000) == 0);
    }
    { // the same, and read-only until something writes to it
        void* h = AddVectoredExceptionHandler(1, notice);
        World w(0x1900000000, 0x6AF783D4, Kept::shared); Scene s(w); Dust d(w, s);
        const auto before = w.picture();
        watch(w);
        smoke::Smoke m(w.logger());
        m.setGame(w.base()); m.use({3, 1.5f, 1.25f}, {2, 1.5f, 1.25f});
        CHECK(m.find(true, true) == 3 && g_noticed > 0 && normal(w, s, d, true) && !w.said(", 1 not"));
        watch(w);
        CHECK(m.keep().others == 0);
        m.use({});
        CHECK(w.picture() == before);
        // nobody lets the write through: nothing changes and nothing crashes
        g_watched = nullptr;
        DWORD old = 0;
        VirtualProtect(w.arena, World::kArena, PAGE_READONLY, &old);
        m.use({3, 1.5f, 1.25f}, {2, 1.5f, 1.25f});
        CHECK(w.picture() == before && m.numbers() == 0);
        RemoveVectoredExceptionHandler(h);
    }
    { // one block of more than 1 GB
        World w(0x1900000000, 0x6AF783D4, Kept::big); Scene s(w); Dust d(w, s);
        smoke::Smoke m(w.logger());
        m.setGame(w.base()); m.use({3, 1.5f, 1.25f}, {2, 1.5f, 1.25f});
        CHECK(m.find(false, true) == 0 && m.find(true, true) == 3 && normal(w, s, d, true));
        m.use({});
        CHECK(normal(w, s, d, false));
    }
    { // the graphics card's memory is left out, and that is said
        World w(0x1900000000, 0x6AF783D4, Kept::card); Scene s(w);
        smoke::Smoke m(w.logger());
        m.setGame(w.base()); m.use({3, 1, 1});
        CHECK(m.find(true, true) == 0 && m.looked().skipped >= World::kArena);
    }
    { // the game's program with parts added at the end, and one that is too small to be it
        World w(0x1900000000, 0x6AF783D4, Kept::own, 0x0B0F0000); Scene s(w);
        CHECK(smoke::findGame() == w.base());
        smoke::Smoke m(w.logger());
        m.setGame(smoke::findGame()); m.use({3, 1, 1});
        CHECK(m.find(false, true) == 1 && near_(w.value(s.smokeE, 2)[0], 6));
    }
    { World w(0x1900000000, 0x6AF783D4, Kept::own, 0x0B06C000); CHECK(smoke::findGame() == 0); }
}

static void testSettings() {
    using smoke::parse;
    auto s = parse(smoke::settingsText());
    CHECK(s.on && s.longer == 3 && s.thicker == 1.5f);
    CHECK(s.dustThere && s.dustOn && s.dustLonger == 2.5f && s.dustThicker == 1.25f);
    s = parse(smoke::kSmokeText); // a file from version 1.0
    CHECK(!s.dustThere && s.dustOn && s.dustLonger == 2.5f && s.dustThicker == 1.25f);
    s = parse("DustOn=0\nDustLonger=4\ndustthicker=50\nLonger=2");
    CHECK(s.dustThere && !s.dustOn && s.dust().same() && s.dustLonger == 4 && s.dustThicker == 4 && s.longer == 2 && s.on && s.thicker == 1.5f);
    s = parse("on = 0\nLONGER=2,5 ; comment\n thicker=99");
    CHECK(!s.on && s.longer == 2.5f && s.thicker == 4);
    s = parse("Longer=abc\nThicker=\nOn\n=\nLonger=nan\nLonger=1e99");
    CHECK(s.on && s.longer == 3 && s.thicker == 1.5f);
    s = parse("\xEF\xBB\xBF[Smoke]\r\nLonger=0\r\nThicker=-3\r\n");
    CHECK(s.longer == 1 && s.thicker == 1 && s.factors().same());
    CHECK(parse("On=0").factors().same() && !parse("").factors().same());
    std::mt19937 r(7);
    for (int i = 0; i < 20000; ++i) {
        std::string t;
        for (int n = static_cast<int>(r() % 60); n > 0; --n) t += "onlogerthick=.,;-+e019 \r\n\t[]dus"[r() % 33];
        const auto x = parse(t);
        if (!(x.longer >= 1 && x.longer <= 10 && x.thicker >= 1 && x.thicker <= 4 && x.dustLonger >= 1 && x.dustLonger <= 10 && x.dustThicker >= 1 && x.dustThicker <= 4)) { CHECK(false); break; }
    }
}

// Random worlds: broken anywhere, it never crashes, and switching off always gives back every byte it changed.
static void testRandom(unsigned seed, int rounds) {
    std::mt19937 r(seed);
    for (int i = 0; i < rounds; ++i) {
        World w; Scene s(w); Dust d(w, s);
        const int broken = static_cast<int>(r() % 4);
        // where they are is read before the damage: a broken pointer is for the mod to handle, not for the test
        unsigned char* const spots[] = {s.burnout, s.smokeE, s.evo, World::get<unsigned char*>(s.burnout + 0x38), World::get<unsigned char*>(s.evo + 0x10),
                                        d.dirt, d.backE, d.evoSkid, World::get<unsigned char*>(d.dirt + 0x38), World::get<unsigned char*>(d.evoSkid + 0x10)};
        for (int b = 0; b < broken; ++b) {
            const size_t sizes[] = {0x80, 0x300, 0x40, 0x10, 0x60};
            const size_t n = r() % 10;
            auto* at = spots[n] + (r() % sizes[n % 5] & ~size_t{3});
            const uint32_t values[] = {0, 1, 0xFFFFFFFF, static_cast<uint32_t>(r()), 0x7FC00000};
            World::put<uint32_t>(at, values[r() % 5]);
        }
        const auto before = w.picture();
        smoke::Smoke m(w.logger());
        m.setGame(w.base());
        for (int step = 0; step < 6; ++step) {
            const auto any = [&] { return Factors{1 + static_cast<float>(r() % 90) / 10, 1 + static_cast<float>(r() % 30) / 10, 1 + static_cast<float>(r() % 15) / 10}; };
            const Factors burnout = any();
            m.use(burnout, any());
            m.find(false, r() % 2);
            m.keep();
        }
        m.use({});
        if (w.picture() != before) { std::printf("  seed %u round %d: not everything came back\n", seed, i); CHECK(false); return; }
    }
    ++g_ok;
}

// ---- the game's own code -------------------------------------------------------------------------------------------
// Does scaling the values give scaled smoke? The game mixes the values that change with speed in four ways. This runs
// its own function for that on random values, before and after the mod's change.
static void testBlend(const char* exe) {
    const HANDLE f = CreateFileA(exe, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(f != INVALID_HANDLE_VALUE);
    if (f == INVALID_HANDLE_VALUE) return;
    auto* image = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x0B06D000, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    const auto part = [&](DWORD from, size_t to, DWORD size) { DWORD got = 0; SetFilePointer(f, static_cast<LONG>(from), nullptr, FILE_BEGIN); return ReadFile(f, image + to, size, &got, nullptr) && got == size; };
    CHECK(part(0x400, 0x1000, 0x5F3F966) && part(0x5F3FE00, 0x5F41000, 0x8A0E00));
    CloseHandle(f);
    using Blend = void (*)(void* property, Vec4* out, const Vec4* value, const Vec4* time, const unsigned char* amounts);
    const auto blend = reinterpret_cast<Blend>(image + 0x4E4BF10);
    std::mt19937 r(11);
    const auto any = [&](float most) { return static_cast<float>(r() % 10000) / 10000 * most; };
    int same = 0, other = 0, moved = 0;
    for (int i = 0; i < 40000; ++i) {
        const Factors k{1 + any(9), 1 + any(3), 1 + any(1.5f)};
        const auto& s = smoke::kSettings[r() % 4];
        const auto scale = [&](Vec4 v) { return smoke::scaled(s.index, v, k); };
        const float most = s.index == 0 ? 60.0f : 200.0f; // below the limit on puffs, where the scale is a plain factor
        const auto value = [&] { return Vec4{any(most), any(most), any(most), any(most)}; };
        alignas(16) unsigned char property[0x20] = {}, extras[3 * 0x30] = {}, keysA[3][4 * 0x20] = {}, keysB[3][4 * 0x20] = {}, amounts[16] = {};
        alignas(16) Vec4 base = value(), time{}, outA{}, outB{};
        const float t = any(1);
        time = {t, t, t, t};
        const int count = 1 + static_cast<int>(r() % 3);
        World::put(property, extras);
        World::put<uint16_t>(property + 8, static_cast<uint16_t>(count));
        property[0x14] = static_cast<unsigned char>(r() % 4);
        for (int e = 0; e < count; ++e) {
            auto* one = extras + 0x30 * e;
            const int keys = 1 + static_cast<int>(r() % 4);
            const bool multiplies = r() % 3 == 0;
            for (int n = 0; n < keys; ++n) {
                const float at = keys == 1 ? 0 : static_cast<float>(n) / static_cast<float>(keys - 1);
                const Vec4 v = multiplies ? Vec4{any(2), any(2), any(2), any(2)} : value();
                for (auto* to : {keysA[e], keysB[e]}) {
                    World::put(to + 0x20 * n, at);
                    World::put(to + 0x20 * n + 4, static_cast<float>(keys - 1));
                    World::put(to + 0x20 * n + 0x10, to == keysB[e] && !multiplies ? scale(v) : v);
                }
            }
            World::put(one, keysA[e]);
            World::put<uint16_t>(one + 8, static_cast<uint16_t>(keys));
            World::put<uint32_t>(one + 0x20, static_cast<uint32_t>(e));
            one[0x26] = multiplies ? 1 : 0;
            amounts[e] = static_cast<unsigned char>(r() % 3 == 0 ? 0 : r() % 256);
        }
        blend(property, &outA, &base, &time, amounts);
        alignas(16) Vec4 bigger = scale(base);
        for (int e = 0; e < count; ++e) World::put(extras + 0x30 * e, keysB[e]);
        blend(property, &outB, &bigger, &time, amounts);
        const Vec4 want = scale(outA);
        bool good = true;
        for (int n = 0; n < 3; ++n) {
            if (s.index == 0 && n == 2 && outA[n] <= 0) good = good && outB[n] <= 0; // no limit on puffs: stays that way
            else good = good && std::fabs(outB[n] - want[n]) <= 2e-3f * (std::max)(1.0f, std::fabs(want[n]));
        }
        good ? ++same : ++other;
        if (outA != base) ++moved;
        if (!good && other <= 5) std::printf("  way %d, %s: %g %g %g instead of %g %g %g\n", property[0x14], s.name, outB[0], outB[1], outB[2], want[0], want[1], want[2]);
    }
    std::printf("  the game's own code: %d mixes came out right, %d not (in %d the extra values mattered)\n", same, other, moved);
    CHECK(other == 0 && moved > 20000);
}

// ---- the finished .dll ---------------------------------------------------------------------------------------------
// `like`: the finished .dll with a loader that keeps the game's memory shared and watched, and adds to its program.
static void testDll(const char* dll, bool like = false) {
    char folder[MAX_PATH], temp[MAX_PATH];
    GetTempPathA(MAX_PATH, temp);
    std::snprintf(folder, sizeof(folder), like ? "%slbs_test_like_%lu" : "%slbs_test_%lu", temp, GetCurrentProcessId());
    CreateDirectoryA(folder, nullptr);
    const std::string there = std::string(folder) + "\\LongerBurnoutSmoke";
    CHECK(CopyFileA(dll, (there + ".dll").c_str(), TRUE));
    World w(0x1900000000, 0x6AF783D4, like ? World::Kept::shared : World::Kept::own, like ? 0x0B0F0000 : 0x0B06D000); Scene s(w); Dust d(w, s);
    const auto before = w.picture();
    if (like) { AddVectoredExceptionHandler(1, notice); watch(w); }
    const auto until = [&](const std::function<bool()>& done) { for (int i = 0; i < (like ? 600 : 130); ++i) { if (done()) return true; Sleep(100); } return false; };
    const auto write = [&](const char* text) { FILE* f = nullptr; if (!fopen_s(&f, (there + ".ini").c_str(), "wb") && f) { std::fputs(text, f); std::fclose(f); } };
    const auto fileText = [&] { std::string t; FILE* f = nullptr; if (!fopen_s(&f, (there + ".ini").c_str(), "rb") && f) { char part[4096]; t.assign(part, std::fread(part, 1, sizeof(part), f)); std::fclose(f); } return t; };
    // a settings file from version 1.0, with other numbers in it
    const std::string old = "; mine\r\n[Smoke]\r\nOn=1\r\nLonger=4\r\nThicker=1.5";
    write(old.c_str());
    const HMODULE h = LoadLibraryA((there + ".dll").c_str());
    CHECK(h != nullptr);
    CHECK(h && GetProcAddress(h, "DllMain") != nullptr);
    CHECK(until([&] { return near_(w.value(s.smokeE, 2)[0], 8) && near_(w.value(s.smokeE, 5)[0], 125) && near_(w.value(d.backE, 2)[0], 5) && near_(w.value(d.backE, 5)[0], 112.5f); }));
    CHECK(fileText() == old + "\r\n" + smoke::kDustText); // it kept its lines and got the ones for the dust
    write("Longer=5\r\nThicker=1\r\nDustOn=0\r\n");
    CHECK(until([&] { return near_(w.value(s.smokeE, 2)[0], 10) && w.value(s.smokeE, 5)[0] == 100 && w.value(d.backE, 2)[0] == 2; }));
    CHECK(fileText().find("[Dust]") == std::string::npos); // never written to while it is being edited
    write("On=0\r\nDustLonger=3\r\nDustThicker=1\r\n");
    CHECK(until([&] { return w.value(s.smokeE, 2)[0] == 2 && near_(w.value(d.backE, 2)[0], 6) && w.value(d.backE, 5)[0] == 100; }));
    write("On=0\r\nDustOn=0\r\n");
    CHECK(until([&] { return w.picture() == before; }));
    // one that the game loads later, into memory that was there already
    auto* lateE = w.emitter({{0, {{10, 20, 80, 0}}}, {2, {{2, 3, 0, 0}}}}, {{1, s.noneStandard}, {5, s.sizeStandard}});
    w.effect("wheel_burnout_hard_open", {{"wheel_burnout_smoke_open", "smoke_tyre", lateE}});
    write("On=1\r\nLonger=2\r\nThicker=2\r\n");
    CHECK(until([&] { return near_(w.value(s.smokeE, 2)[0], 4) && near_(w.value(s.smokeE, 5)[0], 150); }));
    CHECK(until([&] { return near_(w.value(lateE, 2)[0], 4) && near_(w.value(lateE, 5)[0], 150); }));
    // taking the .dll out doesn't leave a thread without its code
    FreeLibrary(h);
    CHECK(GetModuleHandleA("LongerBurnoutSmoke.dll") == h);
    write("On=0\r\n");
    CHECK(until([&] { return w.value(s.smokeE, 2)[0] == 2 && w.value(lateE, 2)[0] == 2 && w.value(lateE, 5)[0] == 100; }));
    if (FILE* f = _fsopen((there + ".log").c_str(), "rb", _SH_DENYNO)) { // the mod still writes to it
        char part[8192];
        const size_t n = std::fread(part, 1, sizeof(part) - 1, f);
        part[n] = 0;
        std::fclose(f);
        std::printf("---- its log ----\n%s-----------------\n", part);
    } else CHECK(false);
    std::printf("folder: %s\n", folder);
    std::fflush(stdout);
    std::printf("%d checks passed, %d failed\n", g_ok, g_bad);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), g_bad ? 1u : 0u); // its thread would otherwise still use the test's memory
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc == 3 && !std::strcmp(argv[1], "--dll")) testDll(argv[2]);
    if (argc == 3 && !std::strcmp(argv[1], "--dll-like")) testDll(argv[2], true);
    if (argc == 3 && !std::strcmp(argv[1], "--blend")) testBlend(argv[2]);
    else {
        const auto run = [](const char* what, auto&& test) { std::printf("  %s\n", what); test(); };
        run("settings", testSettings);
        run("change and back", testChange);
        run("dust", testDust);
        run("effects that go and come back", testReload);
        run("shared emitters", testShared);
        run("anything unexpected", testRefused);
        run("another game version", testOtherGame);
        run("other loaders", testLoaders);
        run("random damage", [] { for (unsigned seed = 1; seed <= 4; ++seed) testRandom(seed, 60); });
    }
    std::printf("%d checks passed, %d failed\n", g_ok, g_bad);
    return g_bad ? 1 : 0;
}
