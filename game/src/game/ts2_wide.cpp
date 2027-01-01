// TimeSplitters 2: a 16:9 picture. The Xbox game has no widescreen mode; here its cameras see more at the sides, and
// what it draws flat on the screen (the HUD, menus, text, glows) keeps its proportions.
#include <algorithm>
#include <cstdint>
#include <cstring>

#include "app/app.h"
#include "cpu/x86_context.h"
#include "gpu/backend.h"
#include "kernel/kernel.h"

using kernel::R32;
using kernel::W32;

namespace {

// how much wider than the console's 4:3 the picture is: 1.333 on a 16:9 screen, 1 with the setting off
float Wide() { return app::Widescreen() ? app::FrameAspect() / (4.0f / 3.0f) : 1.0f; }

// the frame is drawn at the wide picture's own resolution, not stretched to it
const bool g_targets = gpu::g_wide_targets = true;

float RF(uint32_t a) {
    float f;
    std::memcpy(&f, kernel::HostPtr(a), 4);
    return f;
}
void WF(uint32_t a, float f) { std::memcpy(kernel::HostPtr(a), &f, 4); }

}  // namespace

// Every camera's lens: 0xE6A00(matrix, width / height, angle, near, far). The game still draws on its 640 x 480
// picture, which is shown wider.
X86_EXTERN_FUNC(__imp__sub_000E6A00);
X86_FUNC(sub_000E6A00) {
    const uint32_t m = R32(ctx.esp + 4);
    // the menus' hexagons end where the 4:3 picture did: there the top and bottom are cut instead (0xA4C86's call)
    const bool cut = R32(ctx.esp) == 0xA4C8B;
    if (!cut) WF(ctx.esp + 8, RF(ctx.esp + 8) * Wide());
    __imp__sub_000E6A00(ctx, base);
    if (cut) WF(m + 0x14, RF(m + 0x14) * Wide());
}
// half the width seen at a distance of 1, which the game keeps beside the lens (to leave out what can't be seen, and
// to find what is aimed at)
void TS2_WideSceneCamera(X86Context& ctx, uint8_t*) { WF(ctx.eax + 0x320, RF(ctx.eax + 0x320) * Wide()); }
void TS2_WidePlayerCamera(X86Context& ctx, uint8_t*) { WF(ctx.edx + 0x248, RF(ctx.edx + 0x248) * Wide()); }

// Flat shapes. The game asks for room in the vertex buffer (0x1C8E35: kind, format, flags, corners) and writes the
// corners there in pixels; flag 0x20 says they are already on the screen. When the next shape starts, or the ones so
// far are drawn, the corners are all there and are moved.
namespace {
constexpr uint32_t kView = 0x483F28, kCursor = 0x47C61C, kStride = 0x34A88C;
struct Flat {
    uint32_t at = 0, count = 0, stride = 0;
    float left = 0, right = 0;  // the view's
    float middle = 0;           // narrowed about this x
    bool own = false;           // ... or about its own middle: it marks a place in the world
    bool edges = false;         // corners at the view's edges stay there
} g_flat;
enum class Place { View, Aim, Leave };
Place g_place = Place::View;

// runs a function of the game's with its flat shapes placed another way
template <class F>
void With(Place place, F run) {
    const Place before = g_place;
    g_place = place;
    run();
    g_place = before;
}
}  // namespace

void TS2_FlatStart(X86Context& ctx, uint8_t*) {
    const uint32_t flags = R32(ctx.ebp + 0x10);
    if (!(flags & 0x20) || g_place == Place::Leave || Wide() == 1.0f) return;
    const uint32_t view = R32(kView);
    g_flat.at = R32(kCursor);
    g_flat.count = R32(ctx.ebp + 0x14);
    g_flat.stride = R32(kStride);
    g_flat.left = float(int32_t(R32(view)));
    g_flat.right = float(int32_t(R32(view + 4)));
    g_flat.middle = (g_flat.left + g_flat.right) / 2;
    g_flat.edges = g_place == Place::Aim;
    if (g_place == Place::Aim) {  // where the player aims, as the game works it out (0xC840A)
        const float half = float(int32_t(R32(view + 0x10)));
        g_flat.middle = g_flat.left + half - half * RF(0x22020C) * RF(R32(0x497100) + 0x894);
    }
    const uint32_t by = R32(ctx.ebp + 4);  // glows, sparks and the like: 0x1BC902 to 0x1C11E2
    g_flat.own = by > 0x1BC902 && by < 0x1C11E2;
}
void TS2_FlatDone(X86Context&, uint8_t*) {
    if (!g_flat.at) return;
    const Flat f = g_flat;
    g_flat.at = 0;
    const uint32_t end = R32(kCursor);
    if (!f.stride || end <= f.at) return;
    const uint32_t n = std::min(f.count, (end - f.at) / f.stride);
    float lo = 1e30f, hi = -1e30f, top = 1e30f, bottom = -1e30f;
    for (uint32_t i = 0; i < n; i++) {
        const float x = RF(f.at + i * f.stride), y = RF(f.at + i * f.stride + 4);
        lo = std::min(lo, x);
        hi = std::max(hi, x);
        top = std::min(top, y);
        bottom = std::max(bottom, y);
    }
    if (hi - lo >= 0.9f * (f.right - f.left)) return;  // across the whole view: a fade, a tint, a background
    if (hi - lo <= 10 && bottom - top >= 200) return;        // the line at a view's edge
    const float k = 1.0f / Wide(), middle = f.own ? (lo + hi) / 2 : f.middle;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t a = f.at + i * f.stride;
        const float x = RF(a);
        if (f.edges && (x <= f.left + 1 || x >= f.right - 1)) continue;
        WF(a, middle + (x - middle) * k);
    }
}

// the temporal uplink's map is drawn into a picture of its own, which its screen then shows
X86_EXTERN_FUNC(__imp__sub_000E60C0);
X86_FUNC(sub_000E60C0) {
    With(Place::Leave, [&] { __imp__sub_000E60C0(ctx, base); });
}

// the crosshair, and the sniper rifle's sight with the black around it
X86_EXTERN_FUNC(__imp__sub_000C83B0);
X86_FUNC(sub_000C83B0) {
    With(Place::Aim, [&] { __imp__sub_000C83B0(ctx, base); });
}
X86_EXTERN_FUNC(__imp__sub_000C8A20);
X86_FUNC(sub_000C8A20) {
    With(Place::Aim, [&] { __imp__sub_000C8A20(ctx, base); });
}
