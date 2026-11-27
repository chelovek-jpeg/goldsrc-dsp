#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hldsp {

// src/dsp/delay_line.rs
struct DelayLine {
    // Rust holds Option<Vec<f32>>; an empty vector means the line is deallocated.
    std::vector<float> buf;
    size_t input_ptr = 0;
    size_t output_ptr = 0;
    size_t output_xf = 0;
    int32_t xfade = 0;
    size_t delay_samples = 0;
    float delay_feedback = 0.0f;
    bool lp = false;
    float lp0 = 0.0f;
    float lp1 = 0.0f;
    float lp2 = 0.0f;
    int32_t mod_ = 0;
    int32_t mod_cur = 0;

    bool has_buf() const { return !buf.empty(); }

    void ensure_max_capacity(float max_delay_sec, float sample_rate);
    void reconfigure_delay_sec(float delay_sec, float max_delay, float sample_rate,
                               int32_t xfade_len);
    void free();
    void advance();
};

// hw.dll.c:447801,447842,447901,447973: a room time is truncated at the paint rate and doubled back onto
// the grid the room runs on, so a line length is always an even count of grid samples rather than a rounded
// one: (int)(0.03 * 11025) * 2 is 660 where (int)(0.03 * 22050) gives 661.
size_t paint_samples(double sec, double sample_rate);

} // namespace hldsp
