#include "fh2mod.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <string_view>
#include <map>
#include <mutex>
#include <vector>

namespace {
using Address = std::uintptr_t;
constexpr unsigned missing = ~0u;
constexpr auto player_site = 0x2A9431;
constexpr auto light_site = 0x13B6E73;
constexpr auto light_end_site = 0x13B6F0A;
constexpr auto destroy_site = 0x10E3680;
constexpr auto allocate_preset = 0x10BE480;
constexpr auto allocate_beam = 0x10C7F20;
constexpr auto attach_preset = 0x10F1EB0;
constexpr auto free_beam = 0x10E37A0;
constexpr auto free_preset = 0x10E3F90;
constexpr std::array<const char*, 7> profiles{
    "AUTO", "Toyota relay", "Classic relay", "Nissan relay", "Peugeot relay", "Jeep cabin", "Kia cabin"
};
const FH2ModApi* api;
FH2Mod* mod;
Address base;
HMODULE module;
void* destroy_original;
wchar_t ini[MAX_PATH]{};
std::atomic<int> volume{55}, forced_profile{0}, automatic_profile{1};
std::atomic<Address> player{0};
std::atomic<ULONGLONG> player_seen{0}, lamp_lit{0};
std::atomic<unsigned> signal_mask{0};
std::atomic<bool> in_cockpit{false};
std::atomic<bool> logged_light{false}, logged_camera{false}, logged_audio{false};
std::atomic<bool> logged_signal{false};

template<class T>
bool read(Address address, T& value) {
    SIZE_T size = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address),
                             &value, sizeof(value), &size) && size == sizeof(value);
}

template<class T>
bool write(Address address, const T& value) {
    SIZE_T size = 0;
    return WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(address),
                              &value, sizeof(value), &size) && size == sizeof(value);
}

template<class T>
T get(Address address) {
    T value{};
    read(address, value);
    return value;
}

template<class Function>
Function game(Address rva) {
    return reinterpret_cast<Function>(base + rva);
}

template<std::size_t N>
bool matches(Address rva, const unsigned char (&bytes)[N]) {
    unsigned char live[N]{};
    return read(base + rva, live) && std::memcmp(live, bytes, N) == 0;
}

struct Range {
    Address begin, end;
    bool valid(std::size_t stride, std::size_t limit) const {
        return begin && end >= begin && (end - begin) % stride == 0 && (end - begin) / stride <= limit;
    }
    Address at(unsigned index, std::size_t stride) const {
        return index < (end - begin) / stride ? begin + index * stride : 0;
    }
};

Address record(Address vector, unsigned index, std::size_t stride) {
    Range range{};
    return read(vector, range) && range.valid(stride, 100000) ? range.at(index, stride) : 0;
}

bool cockpit() {
    const auto manager = get<Address>(base + 0x34ABA60);
    const auto simulation = get<Address>(manager + 0x48);
    const auto view_manager = get<Address>(simulation + 0x98);
    const auto view = get<Address>(get<Address>(view_manager + 0x2D0));
    const auto method = get<Address>(get<Address>(view) + 0x38);
    if (!view || method < base + 0x1000 || method >= base + 0x1DB4000) return false;
    const auto director = reinterpret_cast<Address (*)(Address)>(method)(view);
    if (get<Address>(director) != base + 0x2C6C840) return false;
    return get<Address>(get<Address>(director + 0x208)) == base + 0x2E78120;
}

int profile_for(Address car) {
    if (api->api_version < 13 ||
        api->size < offsetof(FH2ModApi, car_info) + sizeof(api->car_info) || !api->car_info) return 2;
    FH2CarInfo info{};
    info.size = sizeof(info);
    if (api->car_info(get<int>(car + 0x118), &info) < 0) return 2;
    const std::string_view media(info.media, strnlen(info.media, sizeof(info.media)));
    const auto first = media.find('_');
    const auto last = media.rfind('_');
    const auto make = media.substr(0, first);
    int year = 0;
    if (last != std::string_view::npos && last + 3 == media.size() &&
        media[last + 1] >= '0' && media[last + 1] <= '9' && media[last + 2] >= '0' && media[last + 2] <= '9') {
        year = 10 * (media[last + 1] - '0') + media[last + 2] - '0';
        year += year >= 30 ? 1900 : 2000;
    }
    if (year && year < 1985) return 2;
    if (make == "TOY" || make == "toy" || make == "LEX" || make == "lex") return 1;
    if (make == "NIS" || make == "nis" || make == "INF" || make == "inf") return 3;
    if (make == "VW" || make == "vw" || make == "AUD" || make == "aud" ||
        make == "BMW" || make == "bmw") return 4;
    if (make == "JEE" || make == "jee" || make == "JEP" || make == "jep") return 5;
    if (make == "KIA" || make == "kia" || make == "HYU" || make == "hyu") return 6;
    if (!year || year < 1998) return 2;
    if (year < 2006) return 3;
    return year < 2013 ? 4 : 6;
}

void observe_player(FH2Context* ctx, void*) {
    const auto car = ctx->rbx;
    unsigned kind = missing;
    if (!read(car + 0x4D08, kind) || kind != 0) return;
    if (player.exchange(car) != car) {
        lamp_lit = 0;
        automatic_profile = profile_for(car);
    }
    const auto signals = get<std::array<std::uint8_t, 3>>(car + 0x51BB);
    signal_mask = signals[0] == 1 ? 3u : (signals[1] == 1 ? 1u : 0u) | (signals[2] == 1 ? 2u : 0u);
    if (signal_mask.load() && !logged_signal.exchange(true)) api->log(mod, "Read the first Extra Options signal command.");
    in_cockpit = cockpit();
    if (in_cockpit && !logged_camera.exchange(true)) api->log(mod, "Detected the driver's cockpit camera.");
    player_seen = GetTickCount64();
}

unsigned signal_side(std::uint16_t type) {
    switch (type) {
    case 20: case 41: case 43: case 45: case 54: case 57: case 59:
    case 62: case 64: case 66: case 68: return 2;
    case 21: case 40: case 42: case 44: case 53: case 56: case 58:
    case 61: case 63: case 65: case 67: return 1;
    case 22: return 3;
    default: return 0;
    }
}

Address player_renderer() {
    const auto proxy = get<Address>(player.load() + 0x4D38);
    const auto renderer = get<Address>(proxy) == base + 0x2EBEF68 ? get<Address>(proxy + 8) : proxy;
    const auto table = get<Address>(renderer);
    return table == base + 0x2EC1450 || table == base + 0x2EC2B70 ? renderer : 0;
}

Address template_preset(Address asset, Address manager, Address beams) {
    Range instances{};
    if (!read(asset + 0x4BE0, instances) || !instances.valid(8, 512)) return 0;
    Address fallback = 0;
    for (auto entry = instances.begin; entry < instances.end; entry += 8) {
        const auto lamp = get<Address>(entry);
        const auto type = get<std::uint16_t>(lamp + 4);
        if (type != 32 && type != 69 && type != 0 && type != 13) continue;
        unsigned handle = missing, beam = missing, preset = missing;
        if (!read(lamp + 0x50, handle) || !read(record(manager + 0x28, handle, 24), beam) ||
            !read(record(beams, beam, 0x40) + 0x30, preset)) continue;
        const auto address = record(beams + 0x38, preset, 0xC0);
        if (!address) continue;
        if (type != 13) return address;
        fallback = address;
    }
    return fallback;
}

using Position = std::array<float, 3>;
using Millimetres = std::array<int, 3>;
constexpr std::uint16_t reverse_light = 1;

struct RepeaterLocation {
    Millimetres front;
    Millimetres marker;
};

constexpr RepeaterLocation repeater_locations[] = {
#include "repeater_locations.inc"
};

const RepeaterLocation* find_repeater(const Position& position) {
    Millimetres front{};
    for (unsigned axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(position[axis]) || std::abs(position[axis]) > 10.0f) return nullptr;
        front[axis] = static_cast<int>(std::lround(position[axis] * 1000.0f));
    }
    const auto entry = std::lower_bound(std::begin(repeater_locations), std::end(repeater_locations), front,
                                       [](const auto& location, const auto& key) { return location.front < key; });
    return entry != std::end(repeater_locations) && entry->front == front ? entry : nullptr;
}

// Keep geometry separate from the renderer. The reverse locator is a
// lifetime anchor and is never used as the source of the indicator pulse.
struct MeshIndicatorLayout {
    Millimetres anchor;
    std::array<Position, 3> centres; // front, side, rear; positive X mirrored for the left side
};

constexpr MeshIndicatorLayout mesh_indicator_layouts[] = {
    {{593, 562, -1920}, {{{0.767f, 0.477f, 1.655f}, {0.857f, 0.543f, 0.778f}, {0.742f, 0.600f, -1.729f}}}}, // Z4
    {{517, 752, -2385}, {{{0.658f, 0.549f, 2.001f}, {0.925f, 0.620f, 1.019f}, {0.785f, 0.756f, -2.162f}}}}, // Model S
};

const MeshIndicatorLayout* mesh_layout(const Position& anchor) {
    for (const auto& layout : mesh_indicator_layouts) {
        if (std::abs(std::abs(anchor[0]) - layout.anchor[0] * 0.001f) < 0.001f &&
            std::abs(anchor[1] - layout.anchor[1] * 0.001f) < 0.001f &&
            std::abs(anchor[2] - layout.anchor[2] * 0.001f) < 0.001f) return &layout;
    }
    return nullptr;
}

struct Projection {
    unsigned beam = missing;
    unsigned preset = missing;
};

struct OwnedBeam {
    Projection main;
    Projection repeater;
    Position repeater_offset;
    Projection front;
    Position front_offset;
    float outward;
    bool main_is_repeater;
};
std::map<std::pair<Address, unsigned>, OwnedBeam> owned_beams;
std::map<std::pair<Address, unsigned>, std::array<Projection, 3>> mesh_beams;
std::mutex beam_mutex;

Projection create_projection(Address beams, std::array<std::uint8_t, 0xC0> preset,
                             Position colour, bool repeater, bool reverse = false) {
    const float range = repeater ? 1.15f : (reverse ? 2.7f : 2.1f);
    const float power = repeater ? 1.6f : 2.2f;
    const float inner = repeater ? 22.0f : 24.0f;
    const float outer = repeater ? 95.0f : 104.0f;
    for (auto& channel : colour) channel *= repeater ? 0.045f : 0.16f;
    const std::uint64_t zero = 0;
    std::memcpy(preset.data() + 0x30, &zero, 8);
    std::memcpy(preset.data() + 0x50, colour.data(), sizeof(colour));
    std::memcpy(preset.data() + 0x60, &range, 4);
    std::memcpy(preset.data() + 0x64, &power, 4);
    std::memcpy(preset.data() + 0x68, &inner, 4);
    std::memcpy(preset.data() + 0x6C, &outer, 4);
    std::memcpy(preset.data() + 0x9C, &zero, 8);

    unsigned index = game<unsigned (*)(Address)>(allocate_preset)(beams + 0x38);
    if (index == missing) return {};
    const auto allocated = record(beams + 0x38, index, 0xC0);
    std::array<std::uint8_t, 0xB0> values{};
    std::memcpy(values.data(), preset.data() + 0x10, values.size());
    unsigned beam = missing;
    if (allocated && write(allocated + 0x10, values)) {
        game<void (*)(Address, unsigned*)>(allocate_beam)(beams, &beam);
    }
    if (beam == missing) {
        game<void (*)(Address, unsigned*)>(free_preset)(beams, &index);
        return {};
    }
    game<void (*)(Address, unsigned, unsigned)>(attach_preset)(beams, beam, index);
    write(beams + 0x100, std::uint8_t{1});
    return {beam, index};
}

void release_projection(Address beams, Projection projection, bool detached) {
    if (projection.preset == missing) return;
    if (!detached) game<void (*)(Address, unsigned*)>(free_beam)(beams, &projection.beam);
    const auto preset = record(beams + 0x38, projection.preset, 0xC0);
    unsigned users = missing;
    if (preset && read(preset + 0x30, users) && users == 0) {
        game<void (*)(Address, unsigned*)>(free_preset)(beams, &projection.preset);
        write(beams + 0x100, std::uint8_t{1});
    }
}

void add_beam(Address asset, Address instance, Address manager, unsigned handle, Address mapping) {
    const auto key = std::make_pair(manager, handle);
    if (owned_beams.find(key) != owned_beams.end()) return;
    const auto beams = get<Address>(manager + 8);
    const auto glows = get<Address>(manager + 0x18);
    unsigned glow = missing, glow_preset = missing;
    if (!beams || !glows || !read(mapping + 4, glow) ||
        !read(record(glows + 0x678, glow, 0x40) + 0xC, glow_preset)) return;
    const auto source = record(glows + 0x6B0, glow_preset & 0x7FFF, 0x120);
    Position colour{};
    std::array<std::uint8_t, 0xC0> preset{};
    const auto pattern = template_preset(asset, manager, beams);
    if (!source || !read(source + 0x10, colour) || !pattern || !read(pattern, preset) ||
        !std::all_of(colour.begin(), colour.end(), [](float v) { return std::isfinite(v) && v >= 0 && v <= 8; })) return;
    const auto type = get<std::uint16_t>(instance + 4);
    const bool reverse = type == reverse_light;
    const auto local = get<Position>(instance + 0x10);
    const auto rotation = get<std::array<float, 4>>(instance + 0x20);
    const float lateral = 2.0f * (rotation[0] * rotation[2] + rotation[1] * rotation[3]);
    const bool side = !reverse && std::abs(local[0]) > 0.45f &&
                      (std::abs(local[2]) < 1.30f || lateral * std::copysign(1.0f, local[0]) > 0.8f);
    const auto main = create_projection(beams, preset, colour, side, reverse);
    if (main.beam == missing) return;
    if (!write(mapping, main.beam)) {
        release_projection(beams, main, false);
        return;
    }
    const float outward = std::copysign(1.0f, local[0]);
    auto& entry = owned_beams.emplace(key, OwnedBeam{main, {}, {}, {}, {}, outward, side}).first->second;
    if (const auto* location = !reverse && !side ? find_repeater(local) : nullptr) {
        entry.repeater = create_projection(beams, preset, colour, true);
        for (unsigned axis = 0; axis < 3; ++axis) {
            entry.repeater_offset[axis] = location->marker[axis] * 0.001f - local[axis];
        }
    }
    // The Delta has a native rear flasher on each side and two mesh-only
    // indicators. Match its rear locator and use its pulse for both meshes.
    const bool delta_rear = (type == 20 || type == 21) &&
        std::abs(std::abs(local[0]) - 0.674f) < 0.001f &&
        std::abs(local[1] - 0.557f) < 0.001f && std::abs(local[2] + 1.745f) < 0.001f;
    if (delta_rear) {
        const Position front{outward * 0.682f, 0.300f, 1.921f};
        const Position marker{outward * 0.775f, 0.591f, 0.896f};
        entry.front = create_projection(beams, preset, colour, false);
        entry.repeater = create_projection(beams, preset, colour, true);
        for (unsigned axis = 0; axis < 3; ++axis) {
            entry.front_offset[axis] = front[axis] - local[axis];
            entry.repeater_offset[axis] = marker[axis] - local[axis];
        }
    }
    if (!logged_light.exchange(true)) api->log(mod, "Attached the first projected indicator beam.");
}

float indicator_intensity(FH2Context* ctx, std::uint16_t type, unsigned side, float native) {
    if (type >= 53 && native > 0) {
        return get<float>(ctx->r14 + 0x1B70 + (side == 2 ? 20 : 21) * 4);
    }
    return native;
}

void observe_light(FH2Context* ctx, void*) {
    const auto instance = ctx->rdi;
    const auto type = get<std::uint16_t>(instance + 4);
    const auto side = signal_side(type);
    if (!side && type != reverse_light) return;
    const auto native = ctx->xmm[9].f[0];
    const auto pulse = indicator_intensity(ctx, type, side, native);
    if (!std::isfinite(pulse) || pulse <= 0.0f) return;

    const auto now = GetTickCount64();
    if (side && (side & signal_mask.load()) && now - player_seen.load() < 200 &&
        ctx->r14 == player_renderer() && pulse > 0.1f) lamp_lit = now;

    // The light loop supplies the presentation and asset for every rendered
    // vehicle, including traffic, Drivatars and remote players.
    const std::lock_guard<std::mutex> lock(beam_mutex);
    const auto manager = ctx->r12;
    unsigned handle = missing, existing = missing;
    if (!read(instance + 0x50, handle)) return;
    const auto mapping = record(manager + 0x28, handle, 24);
    if (mapping && read(mapping, existing) && existing == missing) add_beam(ctx->rsi, instance, manager, handle, mapping);
}

using Rotation = std::array<float, 4>;

Rotation compose(const Rotation& a, const Rotation& b) {
    return {
        a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
        a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
        a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
        a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]
    };
}

Rotation repeater_rotation(const Rotation& car, float outward) {
    // Yaw 90 degrees toward the side, then pitch the projector down 45 degrees.
    return compose(car, {0.27059805f, outward * 0.65328148f,
                         -outward * 0.27059805f, 0.65328148f});
}

Position rotate(const Rotation& rotation, const Position& v) {
    const auto r = compose(compose(rotation, {v[0], v[1], v[2], 0.0f}),
                           {-rotation[0], -rotation[1], -rotation[2], rotation[3]});
    return {r[0], r[1], r[2]};
}

Rotation aim_along(const Position& direction) {
    const float length = std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] +
                                   direction[2] * direction[2]);
    if (length < 0.0001f) return {0.0f, 0.0f, 0.0f, 1.0f};
    const float w = std::sqrt(std::max(0.0f, (1.0f + direction[2] / length) * 0.5f));
    if (w < 0.0001f) return {0.0f, 1.0f, 0.0f, 0.0f};
    return {-direction[1] / (2 * w * length), direction[0] / (2 * w * length), 0.0f, w};
}

void update_mesh_indicators(FH2Context* ctx, Address manager, unsigned handle) {
    const auto anchor = get<Position>(ctx->rdi + 0x10);
    const auto* layout = mesh_layout(anchor);
    if (!layout || handle == missing) return;
    const bool left = anchor[0] < 0.0f;
    const unsigned side = left ? 1 : 2;
    const float outward = left ? -1.0f : 1.0f;
    const auto native = get<float>(ctx->r14 + 0x1B70 + (left ? 21 : 20) * 4);
    const auto intensity = std::isfinite(native) ? std::clamp(native, 0.0f, 1.0f) : 0.0f;
    const auto beams = get<Address>(manager + 8);
    const auto key = std::make_pair(manager, handle);
    auto entry = mesh_beams.find(key);
    if (entry == mesh_beams.end()) {
        if (intensity <= 0.0f) return;
        entry = mesh_beams.try_emplace(key).first;
        api->log(mod, "Detected an active material indicator at a mesh-only lamp layout.");
    }
    if (intensity > 0.1f && (signal_mask.load() & side) && ctx->r14 == player_renderer()) {
        lamp_lit = GetTickCount64();
    }
    Rotation car{};
    Position origin{};
    std::copy_n(ctx->xmm[12].f, car.size(), car.begin());
    std::copy_n(ctx->xmm[13].f, origin.size(), origin.begin());
    for (std::size_t i = 0; i < entry->second.size(); ++i) {
        auto& projection = entry->second[i];
        if (projection.beam == missing && intensity > 0.0f) {
            std::array<std::uint8_t, 0xC0> preset{};
            const auto pattern = template_preset(ctx->rsi, manager, beams);
            if (!pattern || !read(pattern, preset)) continue;
            projection = create_projection(beams, preset, {1.0f, 0.33f, 0.025f}, i == 1);
        }
        const auto lamp = record(beams, projection.beam, 0x40);
        if (!lamp || get<unsigned>(lamp + 0x30) != projection.preset) continue;
        write(lamp + 0x10, intensity);
        if (intensity <= 0.0f) continue;
        auto local = layout->centres[i];
        local[0] *= outward;
        auto world = rotate(car, local);
        for (std::size_t axis = 0; axis < world.size(); ++axis) world[axis] += origin[axis];
        const auto direction = rotate(car, {outward * 0.47f, -0.42f, i == 2 ? -1.0f : 1.0f});
        write(lamp + 0x14, world);
        write(lamp + 0x20, i == 1 ? repeater_rotation(car, outward) : aim_along(direction));
    }
}

void update_projections(FH2Context* ctx, void*) {
    const auto instance = ctx->rdi;
    const auto type = get<std::uint16_t>(instance + 4);
    const auto side = signal_side(type);
    const bool reverse = type == reverse_light;
    if (!side && !reverse) return;
    const auto handle = get<unsigned>(instance + 0x50);
    const auto manager = ctx->r12;
    const std::lock_guard<std::mutex> lock(beam_mutex);
    if (reverse) update_mesh_indicators(ctx, manager, handle);
    const auto owned = owned_beams.find({manager, handle});
    if (owned == owned_beams.end()) return;
    const auto& entry = owned->second;
    const auto beams = get<Address>(manager + 8);
    const auto lamp = record(beams, entry.main.beam, 0x40);
    if (!lamp || get<unsigned>(lamp + 0x30) != entry.main.preset) return;
    const auto repeater = record(beams, entry.repeater.beam, 0x40);
    const bool has_repeater = repeater && get<unsigned>(repeater + 0x30) == entry.repeater.preset;

    const auto front = record(beams, entry.front.beam, 0x40);
    const bool has_front = front && get<unsigned>(front + 0x30) == entry.front.preset;

    // The native intensity is zero on the off path even when position updates
    // are skipped. The shared housings also need the dedicated indicator pulse.
    const auto pulse = indicator_intensity(ctx, type, side, get<float>(lamp + 0x10));
    const auto intensity = std::isfinite(pulse) ? std::clamp(pulse, 0.0f, 1.0f) : 0.0f;
    write(lamp + 0x10, intensity);
    if (has_repeater) write(repeater + 0x10, intensity);
    if (has_front) write(front + 0x10, intensity);
    if (intensity <= 0.0f) return;

    Rotation car{};
    std::copy_n(ctx->xmm[12].f, car.size(), car.begin());
    if (entry.main_is_repeater) {
        write(lamp + 0x20, repeater_rotation(car, entry.outward));
    } else {
        const auto native = get<Rotation>(lamp + 0x20);
        auto direction = rotate(native, {0.0f, 0.0f, 1.0f});
        // Add an outward component in car space so mirrored rear lamp
        // orientations cannot turn the cone toward the centreline.
        const auto bias = rotate(car, {reverse ? 0.0f : entry.outward * 0.47f, -0.42f, 0.0f});
        for (unsigned axis = 0; axis < 3; ++axis) direction[axis] += bias[axis];
        write(lamp + 0x20, aim_along(direction));
    }
    if (!has_repeater && !has_front) return;

    const auto anchor = get<Position>(lamp + 0x14);
    const auto place = [&](Address target, const Position& offset, const Rotation& rotation) {
        const auto delta = rotate(car, offset);
        auto position = anchor;
        for (unsigned axis = 0; axis < 3; ++axis) position[axis] += delta[axis];
        write(target + 0x14, position);
        write(target + 0x20, rotation);
    };
    if (has_repeater) place(repeater, entry.repeater_offset, repeater_rotation(car, entry.outward));
    if (has_front) {
        const auto direction = rotate(car, {entry.outward * 0.47f, -0.42f, 1.0f});
        place(front, entry.front_offset, aim_along(direction));
    }
}

void destroy_light(Address manager, unsigned* handle) {
    unsigned value = missing;
    if (handle) read(reinterpret_cast<Address>(handle), value);
    const std::lock_guard<std::mutex> lock(beam_mutex);
    const auto entry = owned_beams.find({manager, value});
    reinterpret_cast<void (*)(Address, unsigned*)>(destroy_original)(manager, handle);
    const auto beams = get<Address>(manager + 8);
    const auto mesh = mesh_beams.find({manager, value});
    if (mesh != mesh_beams.end()) {
        for (const auto& projection : mesh->second) release_projection(beams, projection, false);
        mesh_beams.erase(mesh);
    }
    if (entry == owned_beams.end()) return;
    release_projection(beams, entry->second.main, true);
    release_projection(beams, entry->second.repeater, false);
    release_projection(beams, entry->second.front, false);
    owned_beams.erase(entry);
}

void play_click(int selected, bool active, int level, std::vector<char>& buffer) {
    const int id = 101 + (selected - 1) * 2 + (active ? 0 : 1);
    const auto resource = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
    const auto loaded = resource ? LoadResource(module, resource) : nullptr;
    const auto data = loaded ? static_cast<const char*>(LockResource(loaded)) : nullptr;
    const auto size = resource ? SizeofResource(module, resource) : 0;
    // The bundled recordings have a standard 44-byte PCM WAV header.
    if (!data || size <= 44 || std::memcmp(data + 36, "data", 4) != 0) return;
    PlaySoundA(nullptr, nullptr, 0);
    buffer.assign(data, data + size);
    for (std::size_t offset = 44; offset + 1 < buffer.size(); offset += 2) {
        std::int16_t sample = 0;
        std::memcpy(&sample, data + offset, sizeof(sample));
        sample = static_cast<std::int16_t>(sample * level / 100);
        std::memcpy(buffer.data() + offset, &sample, sizeof(sample));
    }
    if (PlaySoundA(buffer.data(), nullptr, SND_ASYNC | SND_MEMORY | SND_NODEFAULT) &&
        !logged_audio.exchange(true)) api->log(mod, "Played a recorded cockpit indicator click.");
}

DWORD WINAPI audio_worker(void*) {
    bool was_lit = false, audible = false;
    Address last_car = 0;
    std::vector<char> buffer;
    for (;;) {
        const auto now = GetTickCount64();
        const auto car = player.load();
        const bool active = car && signal_mask.load() && now - player_seen.load() < 160;
        const auto lit_at = lamp_lit.load();
        const bool lit = active && lit_at && now - lit_at < 90;
        const int level = volume.load();
        const bool allowed = active && in_cockpit.load() && level > 0;
        if (audible && (!allowed || last_car != car)) PlaySoundA(nullptr, nullptr, 0);
        if (allowed && lit != was_lit && last_car == car) {
            const int forced = forced_profile.load();
            play_click(forced ? forced : automatic_profile.load(), lit, level, buffer);
        }
        last_car = car;
        was_lit = lit;
        audible = allowed;
        Sleep(12);
    }
}

void save_setting(const wchar_t* name, int value) {
    if (!*ini) return;
    wchar_t text[16]{};
    swprintf(text, std::size(text), L"%d", value);
    WritePrivateProfileStringW(L"Audio", name, text, ini);
}

void on_volume(void*, const char*, float value) {
    const int level = std::clamp(static_cast<int>(std::lround(value)), 0, 100);
    volume = level;
    save_setting(L"Volume", level);
}

void on_profile(void*, const char*, int value) {
    forced_profile = std::clamp(value, 0, 6);
    save_setting(L"Profile", forced_profile.load());
}

void add_settings() {
    if (api->azimuth_dir && *api->azimuth_dir) {
        const int count = swprintf(ini, std::size(ini), L"%ls\\fh2-mods\\BetterBlinkers.ini", api->azimuth_dir);
        if (count < 0 || count >= static_cast<int>(std::size(ini))) *ini = 0;
    }
    if (*ini) {
        volume = std::min(GetPrivateProfileIntW(L"Audio", L"Volume", 55, ini), 100u);
        forced_profile = std::min(GetPrivateProfileIntW(L"Audio", L"Profile", 0, ini), 6u);
    }
    if (!api->add_setting) return;
    FH2Setting sound{};
    sound.size = sizeof(sound);
    sound.key = "Volume";
    sound.label = "Cockpit indicator volume";
    sound.description = "Adjust the sound heard inside the car.";
    sound.kind = FH2_SETTING_SLIDER;
    sound.min = 0;
    sound.max = 100;
    sound.step = 5;
    sound.slider_value = static_cast<float>(volume.load());
    sound.on_slide = on_volume;
    api->add_setting(mod, &sound);

    FH2Setting profile{};
    profile.size = sizeof(profile);
    profile.key = "Sound";
    profile.label = "Indicator sound";
    profile.description = "AUTO chooses a click for your car. A named profile applies to every car.";
    profile.kind = FH2_SETTING_CHOICE;
    profile.value = forced_profile.load();
    profile.on_change = on_profile;
    profile.choices = profiles.data();
    profile.choice_count = profiles.size();
    api->add_setting(mod, &profile);
}

DWORD WINAPI install(LPVOID) {
    base = reinterpret_cast<Address>(api->wait_for_code(INFINITE));
    if (!base) return 0;
    Sleep(8000);
    // The following instruction is a separate shared platform hook.
    if (!matches(player_site, {0xE8,0xBA,0x55,0xCD,0x00}) ||
        !matches(light_site, {0x49,0x8B,0x04,0x24,0x4C,0x8D,0x44,0x24}) ||
        !matches(light_end_site, {0xFF,0xC5,0x49,0x83,0xC7,0x08}) ||
        !matches(destroy_site, {0x48,0x89,0x74,0x24,0x10,0x48,0x89,0x7C}) ||
        !matches(allocate_preset, {0x48,0x8B,0x51,0x18,0x41,0x83,0xCA,0xFF}) ||
        !matches(allocate_beam, {0x40,0x57,0x48,0x83,0xEC,0x20,0x4C,0x8B}) ||
        !matches(attach_preset, {0x48,0x83,0xEC,0x28,0x44,0x8B,0xCA,0x4C}) ||
        !matches(free_preset, {0x4C,0x8B,0xD9,0x8B,0x0A,0x4C,0x8B,0xCA})) {
        api->log(mod, "Indicator hooks were skipped because the game bytes did not match.");
        return 0;
    }
    if (!api->hook_function(mod, "Release private indicator beams", game<void*>(destroy_site),
                            reinterpret_cast<void*>(destroy_light), &destroy_original) ||
        !api->hook_instruction(mod, "Local indicator state", game<void*>(player_site), observe_player, nullptr) ||
        !api->hook_instruction(mod, "Project native indicator bulbs", game<void*>(light_site), observe_light, nullptr) ||
        !api->hook_instruction(mod, "Update indicator projections", game<void*>(light_end_site), update_projections, nullptr)) return 0;
    api->enable_hooks(mod, nullptr);
    if (HANDLE audio = CreateThread(nullptr, 0, audio_worker, nullptr, 0, nullptr)) CloseHandle(audio);
    api->log(mod, "BetterBlinkers is ready. Enable turn signals and hazards in Extra Options.");
    return 0;
}
} // namespace

FH2MOD_EXPORT int fh2mod_init(const FH2ModApi* platform) {
    if (!platform || platform->api_version < 10 ||
        platform->size < offsetof(FH2ModApi, wait_for_code) + sizeof(platform->wait_for_code) ||
        !platform->register_mod || !platform->wait_for_code || !platform->hook_instruction ||
        !platform->hook_function || !platform->enable_hooks || !platform->log) return 0;
    api = platform;
    FH2ModInfo info{};
    info.size = sizeof(info);
    info.name = "FH2 BetterBlinkers";
    info.version = BETTER_BLINKERS_VERSION;
    info.platform_version = "2.9.10";
    info.github_repo = "suderek22/FH2-BetterBlinkers";
    info.check_updates = 1;
    info.description = "Indicator light spill and recorded cockpit clicks. Requires Extra Options.";
    mod = api->register_mod(&info);
    if (!mod) return 0;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&fh2mod_init), &module)) return 0;
    add_settings();
    if (HANDLE thread = CreateThread(nullptr, 0, install, nullptr, 0, nullptr)) CloseHandle(thread);
    return 0;
}
