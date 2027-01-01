// TimeSplitters 2: the story with three and four players.
//
// The Xbox game offers Story Co-op to two players only. Its engine draws four views, reads four controllers and keeps
// its tables by player (Arcade uses all of it), and most of the story's own code counts the players too; what follows
// is the rest: the menu entry that is greyed out for three and four, and the few places that know players one and two
// by name. With one or two players nothing here changes what the game does.
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "core/log.h"
#include "cpu/x86_context.h"
#include "kernel/kernel.h"

using kernel::R32;
using kernel::W32;

namespace {

constexpr uint32_t kMenuPlayers = 0x4ADD68;  // the players chosen on the title screen
constexpr uint32_t kPlayers = 0x4A46F0;      // the players in the level
constexpr uint32_t kGameType = 0x4AD80C;     // 4: the story
constexpr uint32_t kStory = 4;
constexpr uint32_t kCurrent = 0x497100;  // the player being worked on
constexpr uint32_t kPlayer = 0x497028, kPlayerSize = 0xD3C;      // the players: +0 number, +4 view, +0x1BC model
constexpr uint32_t kChr = 0x356668, kChrSize = 0x1580;           // the characters, the players first
constexpr uint32_t kSaved = 0x3A73C4, kSavedSize = 0x13C;        // what each player had at the checkpoint
constexpr uint32_t kAware = 0x35821C, kAwareRow = 70;            // which characters each player is seen by, and when

float RF(uint32_t a) {
    uint32_t v = R32(a);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}
void WF(uint32_t a, float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    W32(a, v);
}
void Copy(uint32_t to, uint32_t from, uint32_t bytes) {
    std::memcpy(kernel::HostPtr(to), kernel::HostPtr(from), bytes);
}

// three or four in the story
bool Crowd() { return R32(kPlayers) > 2 && R32(kGameType) == kStory; }

uint32_t PlayerAt(uint32_t i) { return R32(kPlayer) + i * kPlayerSize; }
uint32_t ChrAt(uint32_t i) { return R32(kChr) + i * kChrSize; }

}  // namespace

// The main menu's first entry (0x99CF0) reads "Story" unless exactly two play: eax is the text's number, "Story
// Co-op" the one after "Story"
void TS2_StoryName(X86Context& ctx, uint8_t* base) {
    (void)base;
    if (R32(kMenuPlayers) > 2) ctx.eax = 0x1AA;
}

// ... and is greyed out with more than two
bool TS2_StoryOpen(X86Context& ctx, uint8_t* base) {
    (void)ctx;
    (void)base;
    return true;
}

// A level's objects, weapons and enemies can be marked as only for one player or only for two (0xDF210: eax is the
// number of players). Three and four get what two do.
void TS2_LevelFor(X86Context& ctx, uint8_t* base) {
    (void)base;
    if (ctx.eax > 2 && R32(kGameType) == kStory) ctx.eax = 2;
}

// The story's levels have a starting place for each of two players at every checkpoint; the next in the list is an
// enemy's or the next checkpoint's (0x142D8B: edx is the player's number). Players three and four start from the
// first two's.
void TS2_StartPlace(X86Context& ctx, uint8_t* base) {
    (void)base;
    if (Crowd()) ctx.edx &= 1;
}

// An enemy that is after a player turns to the other one when it loses the first, or when the other is nearer
// (0x5F4F0): players one and two by name, so players three and four were never chosen, and were let go at once. The
// same choice among all of them.
X86_EXTERN_FUNC(__imp__sub_0005F4F0);
X86_FUNC(sub_0005F4F0) {  // (character, whether it may turn to another): whether it sees who it is after
    const uint32_t enemy = R32(ctx.esp + 4), turn = R32(ctx.esp + 8);
    const uint32_t players = R32(kPlayers);
    const uint32_t model = Crowd() && turn ? R32(enemy + 0x1300) : 0;
    const uint32_t target = model && R32(model + 0xC) == 8 ? R32(model + 0x124) : 0;
    if (!target || (R32(0x4AD818) & 0x40000000) || (R32(target + 0x12AC) & 0xC000) || R32(target) >= players) {
        __imp__sub_0005F4F0(ctx, base);
        return;
    }
    const uint32_t now = R32(target), self = R32(enemy), body = R32(enemy + 0x13D0);
    auto sees = [&](uint32_t p) { return R32(R32(kAware) + (p * kAwareRow + self) * 12) != 0; };
    auto away = [&](uint32_t p) {
        const uint32_t m = R32(ChrAt(p) + 0x13D0);
        float d = 0;
        for (uint32_t k = 0x58; k <= 0x60; k += 4) d += (RF(body + k) - RF(m + k)) * (RF(body + k) - RF(m + k));
        return d;
    };
    int other = -1;
    float nearest = 0;
    for (uint32_t p = 0; p < players; p++) {
        if (p == now || !sees(p)) continue;
        const float d = away(p);
        if (other < 0 || d < nearest) other = int(p), nearest = d;
    }
    const bool seen = sees(now);
    bool change = !seen && other >= 0;
    if (seen && other >= 0 && away(now) - nearest > 36.0f)  // (the game's own margin)
        change = kernel::CallGuest(ctx, 0x5DC80, {body, PlayerAt(uint32_t(other)) + 0xF0, 0}) != 0;  // in plain view
    if (change) W32(enemy + 0x1300, R32(ChrAt(uint32_t(other)) + 0x13D0));
    ctx.eax = seen || other >= 0;
    ctx.esp += 4;  // ret
}

// ... and goes by the player it saw last (0x805FD: ebx is that player), again of the first two
void TS2_SeenLast(X86Context& ctx, uint8_t* base) {
    (void)base;
    if (!Crowd()) return;
    const uint32_t self = R32(0x4B1ED8), players = R32(kPlayers);
    auto when = [&](uint32_t p) { return int32_t(R32(R32(kAware) + (p * kAwareRow + self) * 12 + 4)); };
    for (uint32_t p = 2; p < players; p++)
        if (when(p) > when(ctx.ebx)) ctx.ebx = p;
}

// A checkpoint keeps what the player who reached it has, and the other player's (0x142A20); what players past those
// two have is kept here, and given back with theirs when the level starts again from there (0x1427C0).
X86_EXTERN_FUNC(__imp__sub_00142A20);
X86_FUNC(sub_00142A20) {
    const uint32_t self = R32(R32(kCurrent));
    const bool before = Crowd() && R32(R32(kSaved) + self * kSavedSize + 4);
    __imp__sub_00142A20(ctx, base);
    if (!Crowd() || before || !R32(R32(kSaved) + self * kSavedSize + 4)) return;
    for (uint32_t p = 0; p < R32(kPlayers); p++) {
        const uint32_t to = R32(kSaved) + p * kSavedSize, model = R32(PlayerAt(p) + 0x1BC);
        if (p == self || p == (self ? 0u : 1u) || !model) continue;
        const uint32_t chr = R32(model + 0x124);
        Copy(to + 0x8, chr + 0x10, 8);
        Copy(to + 0x10, chr + 0xC8, 8);
        Copy(to + 0x18, chr + 0x984, 0xA8);
        Copy(to + 0xC0, chr + 0xA2C, 0x70);
        Copy(to + 0x130, model + 0x19C, 12);  // health, its full value, armour
        W32(to + 4, 1);
        const uint32_t text = R32(R32(0x335EA8 + R32(0x3864FC) * 4) + 0x2378);  // "Checkpoint reached", in the language
        kernel::CallGuest(ctx, 0xBB650, {R32(PlayerAt(p) + 4), 2, text, 0});
    }
}
X86_EXTERN_FUNC(__imp__sub_001427C0);
X86_FUNC(sub_001427C0) {
    const uint32_t self = R32(R32(kCurrent));
    __imp__sub_001427C0(ctx, base);
    if (!Crowd() || !R32(R32(kSaved) + self * kSavedSize + 4)) return;
    for (uint32_t p = 0; p < R32(kPlayers); p++) {
        const uint32_t from = R32(kSaved) + p * kSavedSize, model = R32(PlayerAt(p) + 0x1BC);
        if (p == self || p == (self ? 0u : 1u) || !model || !R32(from + 4)) continue;
        const uint32_t chr = R32(model + 0x124);
        Copy(chr + 0x10, from + 0x8, 8);
        Copy(chr + 0xC8, from + 0x10, 8);
        Copy(chr + 0x984, from + 0x18, 0xA8);
        Copy(chr + 0xA2C, from + 0xC0, 0x70);
        Copy(model + 0x19C, from + 0x130, 12);
        const float least = RF(from + 0x134) * RF(0x21FF4C);  // the game starts nobody with less than this share
        if (RF(model + 0x19C) < least) WF(model + 0x19C, least);
    }
}

// What a player carries for the mission (keys and the like) is kept at a checkpoint too, in tables of twenty things for
// each of two players (0x3565C0, 0x354848), with the pointer to the characters right behind: a third player's would be
// written over it. With more than two, everybody's is kept here instead. 0x43E90 keeps it, 0x43D70 makes the things
// anew and hands them out.
namespace {
constexpr uint32_t kThingSize = 0x8C;
struct Thing {
    uint32_t data[kThingSize / 4];
};
std::vector<Thing> g_carried[4];
}  // namespace

X86_EXTERN_FUNC(__imp__sub_00043E90);
X86_FUNC(sub_00043E90) {
    if (!Crowd()) {
        __imp__sub_00043E90(ctx, base);
        return;
    }
    for (uint32_t p = 0; p < 4; p++) {
        g_carried[p].clear();
        const uint32_t model = p < R32(kPlayers) ? R32(PlayerAt(p) + 0x1BC) : 0;
        if (!model) continue;
        for (uint32_t link = R32(R32(model + 0x124) + 0x974); link; link = R32(link + 0x18)) {
            const uint32_t thing = R32(link + 0x10);
            if (!R32(thing + 8)) break;  // (the game's list ends at the first without a kind)
            Thing t;
            std::memcpy(t.data, kernel::HostPtr(R32(thing + 0x124)), sizeof t.data);
            g_carried[p].push_back(t);
        }
    }
    ctx.esp += 4;  // ret
}
X86_EXTERN_FUNC(__imp__sub_00043D70);
X86_FUNC(sub_00043D70) {
    if (!Crowd()) {
        __imp__sub_00043D70(ctx, base);
        return;
    }
    const uint32_t esp = ctx.esp;
    ctx.esp -= 0x20;
    const uint32_t place = ctx.esp;  // where the thing is: nowhere, it is in somebody's pocket
    for (uint32_t k = 0; k < 16; k += 4) W32(place + k, 0);
    for (uint32_t p = 0; p < R32(kPlayers); p++) {
        const uint32_t model = R32(PlayerAt(p) + 0x1BC);
        if (!model) continue;
        for (const Thing& t : g_carried[p]) {
            const uint32_t* d = t.data;
            const uint32_t thing = kernel::CallGuest(
                ctx, 0x13FA30, {d[4], d[3], d[5], d[7], place, d[6], d[13], d[14], d[15], d[16]});
            if (!thing) continue;
            std::memcpy(kernel::HostPtr(R32(thing + 0x124)), d, sizeof t.data);
            kernel::CallGuest(ctx, 0xD9F90, {R32(model + 0x124) + 0x744, thing});
        }
    }
    ctx.esp = esp + 4;  // ret
}

// The story's weapons and ammunition are laid out for two, one's lot for each, and what a player takes is gone: with
// more, whoever came third and fourth would start unarmed. So players are paired, one with three and two with four, and
// the weapons and ammunition one of a pair picks up (0x13F660: the thing, the character) go to the other as well.
// Health, armour and the mission's objects stay with whoever takes them.
X86_EXTERN_FUNC(__imp__sub_0013F660);
X86_FUNC(sub_0013F660) {
    constexpr uint32_t kWeapons = 0x984, kAmmo = 0xA2C, kWeaponKinds = 42, kAmmoKinds = 28;
    const uint32_t chr = Crowd() ? R32(R32(ctx.esp + 8) + 0x124) : 0;
    const uint32_t who = chr ? R32(chr) : ~0u, partner = who ^ 2;
    if (who >= 4 || who >= R32(kPlayers) || partner >= R32(kPlayers)) {
        __imp__sub_0013F660(ctx, base);
        return;
    }
    uint32_t had[kWeaponKinds + kAmmoKinds], has[kWeaponKinds + kAmmoKinds];
    static_assert(kAmmo == kWeapons + kWeaponKinds * 4);
    std::memcpy(had, kernel::HostPtr(chr + kWeapons), sizeof had);
    __imp__sub_0013F660(ctx, base);
    const uint32_t other = ChrAt(partner);
    if (!R32(other + 0x13D0) || R32(other + 8) || (R32(other + 0x12AC) & 0xC000)) return;  // not there, or down
    std::memcpy(has, kernel::HostPtr(chr + kWeapons), sizeof has);
    const uint32_t eax = ctx.eax;
    for (uint32_t k = 0; k < kAmmoKinds; k++)
        if (int32_t(has[kWeaponKinds + k] - had[kWeaponKinds + k]) > 0)
            kernel::CallGuest(ctx, 0xB04D0, {other, k, has[kWeaponKinds + k] - had[kWeaponKinds + k]});
    for (uint32_t k = 0; k < kWeaponKinds; k++)
        if (has[k] && !had[k] && !R32(other + kWeapons + k * 4)) kernel::CallGuest(ctx, 0xB5E90, {other, k});
    ctx.eax = eax;
}
