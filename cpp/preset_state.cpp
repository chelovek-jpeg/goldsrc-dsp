#include "preset_state.h"

#include <cctype>
#include <charconv>
#include <cstdlib>
#include <sstream>

#include "params.h"

namespace hldsp {
namespace {

size_t skip_space(const std::string& s, size_t i) {
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i])))
        ++i;
    return i;
}

// serde_json writes f32 through ryu, which always keeps a fractional mark: 1 -> "1.0".
std::string json_f32(float v) {
    char buf[32];
    const auto res = std::to_chars(buf, buf + sizeof(buf), v);
    std::string s(buf, res.ptr);
    if (s.find('.') == std::string::npos && s.find('e') == std::string::npos &&
        s.find('E') == std::string::npos && s.find("inf") == std::string::npos &&
        s.find("nan") == std::string::npos)
        s += ".0";
    return s;
}

} // namespace

std::string plugin_state_json(const RoomPreset& p, int preset, int sample_rate, int game_mono,
                              int hl_alpha, int bit_depth, int dither, const char* version) {
    struct KV {
        const char* key;
        float value;
    };
    // Sorted like the BTreeMap serde_json iterates.
    const KV kv[] = {
        {kBitDepthKey, static_cast<float>(bit_depth)},
        {kDitherKey, static_cast<float>(dither)},
        {kGameMonoKey, static_cast<float>(game_mono)},
        {kAlphaKey, static_cast<float>(hl_alpha)},
        {kPresetKey, static_cast<float>(preset)},
        {"room_delay", p.room_delay},
        {"room_dlylp", p.room_dlylp},
        {"room_feedback", p.room_feedback},
        {"room_left", p.room_left},
        {"room_lp", p.room_lp},
        {"room_mod", p.room_mod},
        {"room_refl", p.room_refl},
        {"room_rvblp", p.room_rvblp},
        {"room_size", p.room_size},
        {kSampleRateKey, static_cast<float>(sample_rate)},
    };

    std::ostringstream o;
    o << "{\"version\":\"" << version << "\",\"params\":{";
    for (size_t i = 0; i < sizeof(kv) / sizeof(kv[0]); ++i) {
        if (i)
            o << ',';
        o << "\"" << kv[i].key << "\":" << json_f32(kv[i].value);
    }
    o << "},\"fields\":{}}";
    return o.str();
}

bool plugin_state_lookup(const char* json, size_t len, const char* key, float* out) {
    if (!json || len == 0 || !out)
        return false;

    const std::string s(json, len);
    const std::string needle = std::string("\"") + key + "\"";

    for (size_t pos = s.find(needle); pos != std::string::npos; pos = s.find(needle, pos + 1)) {
        size_t i = pos + needle.size();
        i = skip_space(s, i);
        if (i >= s.size() || s[i] != ':')
            continue; // the ID appeared somewhere other than a `"key": value` pair
        i = skip_space(s, i + 1);

        // serde encodes newtype-wrapped floats as {"f32":0.02}; this port writes a bare 0.02.
        if (i < s.size() && s[i] == '{') {
            const size_t colon = s.find(':', i);
            if (colon == std::string::npos)
                continue;
            i = skip_space(s, colon + 1);
        }

        char* stop = nullptr;
        const float value = std::strtof(s.c_str() + i, &stop);
        if (stop == s.c_str() + i)
            continue;
        *out = value;
        return true;
    }
    return false;
}

} // namespace hldsp
