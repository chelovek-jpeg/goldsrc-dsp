#include "params.h"

#include <cmath>

#include "factory_tables.h"

namespace hldsp {

namespace {

struct ParamMeta {
    const char* name;
    float min;
    float max;
    // Four room_* cvars are gates, not levels. rvblp and dlylp land in the `int lp` field the engine
    // assigns the cvar float into, so they truncate and switch at 1.0; room_lp and room_mod are float
    // cvars the engine tests against zero directly (`if (sxmod_lowpass.value)`). Either way the chain
    // only ever answers on or off, so a continuous knob there offers states that do not exist.
    bool flag;
};

constexpr ParamMeta kMeta[kParamCount] = {
    {"room_lp", 0.0f, 1.0f, true},
    {"room_mod", 0.0f, 1.0f, true},
    {"room_size", 0.0f, 0.15f, false},
    {"room_refl", 0.0f, 1.0f, false},
    {"room_rvblp", 0.0f, 1.0f, true},
    {"room_delay", 0.0f, 0.4f, false},
    {"room_feedback", 0.0f, 1.0f, false},
    {"room_dlylp", 0.0f, 1.0f, true},
    {"room_left", 0.0f, 0.1f, false},
};

// Both tests are asked in the direction that a non-number fails, which is the whole difference from the
// other way round: `v < 0` and `v > 1` are both false for a NaN, so it left the clamp holding its shape and
// settled in a room parameter for the rest of the session, from where the room's filters never give it back.
float clamp01(float v) { return v >= 0.0f ? (v <= 1.0f ? v : 1.0f) : 0.0f; }

// One clamp for every plain value that comes out of a factory row or a host. The tables spell the delay
// switch 2.0, which the engine truncates to a flag just the same, so the wider spelling lands on the top
// of the switch rather than outside the parameter. A value that is not a number lands at the bottom.
float clamp_plain(int index, float plain) {
    const float lo = kMeta[index].min;
    const float hi = kMeta[index].max;
    return plain >= lo ? (plain <= hi ? plain : hi) : lo;
}

} // namespace

const char* param_name(int index) { return kMeta[index].name; }

float param_min(int index) { return kMeta[index].min; }

float param_max(int index) { return kMeta[index].max; }

bool param_is_flag(int index) { return kMeta[index].flag; }

float param_default(int index) {
    // Same order as the fields of RoomPreset / kMeta.
    const float values[] = {DEFAULT_ROOM.room_lp,      DEFAULT_ROOM.room_mod,   DEFAULT_ROOM.room_size,
                            DEFAULT_ROOM.room_refl,   DEFAULT_ROOM.room_rvblp, DEFAULT_ROOM.room_delay,
                            DEFAULT_ROOM.room_feedback, DEFAULT_ROOM.room_dlylp, DEFAULT_ROOM.room_left};
    return clamp_plain(index, values[index]);
}

float param_normalize(int index, float plain) {
    const float lo = kMeta[index].min;
    const float hi = kMeta[index].max;
    return (clamp_plain(index, plain) - lo) / (hi - lo);
}

float param_denormalize(int index, float normalized) {
    const float lo = kMeta[index].min;
    const float hi = kMeta[index].max;
    return (clamp01(normalized) * (hi - lo)) + lo;
}

int32_t Smoother::num_steps(float sample_rate, float time_ms) {
    return static_cast<int32_t>(std::round(sample_rate * time_ms / 1000.0f));
}

float Smoother::step_size(uint32_t steps) {
    return static_cast<float>(std::pow(0.0001, 1.0 / static_cast<double>(steps)));
}

void Smoother::reset(float value) {
    target_ = value;
    current_ = value;
    steps_left_ = 0;
}

void Smoother::set_target(float sample_rate, float target) {
    target_ = target;
    steps_left_ = num_steps(sample_rate, HlRoomParams::kSmoothingMs);
    step_size_ = steps_left_ > 0 ? step_size(static_cast<uint32_t>(steps_left_)) : 0.0f;
}

float Smoother::next() {
    if (steps_left_ <= 0)
        return target_;

    if (steps_left_ == 1) {
        steps_left_ = 0;
        current_ = target_;
    } else {
        --steps_left_;
        current_ = (current_ * step_size_) + (target_ * (1.0f - step_size_));
    }
    return current_;
}

HlRoomParams::HlRoomParams() {
    for (int i = 0; i < kParamCount; ++i) {
        Entry& e = entries_[i];
        e.plain = param_default(i);
        e.smoothed.reset(e.plain);
    }
}

void HlRoomParams::set_sample_rate(float sample_rate) { sample_rate_ = sample_rate; }

bool HlRoomParams::set_plain(int index, float plain) {
    // Clamped here rather than at the callers, because three of them reach this one entry: a factory row, a
    // host's setParamNormalized and a float read back out of a saved file, and only the last two arrive in
    // shape. A saved file is the untrusted one, so it comes through the same bounds as everything else.
    Entry& e = entries_[index];
    const float bounded = clamp_plain(index, plain);
    if (bounded == e.plain)
        return false;
    e.plain = bounded;
    e.smoothed.set_target(sample_rate_, bounded);
    return true;
}

bool HlRoomParams::set_normalized(int index, float normalized) {
    return set_plain(index, param_denormalize(index, normalized));
}

void HlRoomParams::reset_smothers() {
    for (int i = 0; i < kParamCount; ++i)
        entries_[i].smoothed.reset(entries_[i].plain);
}

RoomPreset HlRoomParams::plain_preset() const {
    RoomPreset p;
    p.room_lp = entries_[kRoomLp].plain;
    p.room_mod = entries_[kRoomMod].plain;
    p.room_size = entries_[kRoomSize].plain;
    p.room_refl = entries_[kRoomRefl].plain;
    p.room_rvblp = entries_[kRoomRvblp].plain;
    p.room_delay = entries_[kRoomDelay].plain;
    p.room_feedback = entries_[kRoomFeedback].plain;
    p.room_dlylp = entries_[kRoomDlylp].plain;
    p.room_left = entries_[kRoomLeft].plain;
    return p;
}

RoomPreset HlRoomParams::smoothed_preset() {
    RoomPreset p;
    p.room_lp = entries_[kRoomLp].smoothed.next();
    p.room_mod = entries_[kRoomMod].smoothed.next();
    p.room_size = entries_[kRoomSize].smoothed.next();
    p.room_refl = entries_[kRoomRefl].smoothed.next();
    p.room_rvblp = entries_[kRoomRvblp].smoothed.next();
    p.room_delay = entries_[kRoomDelay].smoothed.next();
    p.room_feedback = entries_[kRoomFeedback].smoothed.next();
    p.room_dlylp = entries_[kRoomDlylp].smoothed.next();
    p.room_left = entries_[kRoomLeft].smoothed.next();
    return p;
}

} // namespace hldsp
