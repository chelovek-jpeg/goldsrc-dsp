#include "delay_line.h"

#include <algorithm>

#include "resampler.h"

namespace hldsp {

size_t paint_samples(double sec, double sample_rate)
{
    // The engine's own multiply: it truncates sec at half the grid rate and doubles the count back
    // (hw.dll.c:447801,447842,447901,447973), and that halving is exact (22050 / 2 = 11025), so a time
    // landing on a whole paint step truncates the same way here.
    const double paint_rate = sample_rate / static_cast<double>(kPaintSteps);
    return static_cast<size_t>(sec * paint_rate) * static_cast<size_t>(kPaintSteps);
}

// Allocates for the maximum delay once, so automation does not hit the allocator.
void DelayLine::ensure_max_capacity(float max_delay_sec, float sample_rate) {
    const size_t len = paint_samples(max_delay_sec, sample_rate) + 1;
    if (buf.size() >= len)
        return;
    buf.assign(len, 0.0f);
    input_ptr = 0;
    output_ptr = 0;
    xfade = 0;
    delay_samples = 0;
    lp0 = 0.0f;
    lp1 = 0.0f;
    lp2 = 0.0f;
}

// Updates the length without reallocating and without clearing: a length change arms the
// engine's crossfade instead of snapping the read pointer.
void DelayLine::reconfigure_delay_sec(float delay_sec, float max_delay, float sample_rate,
                                      int32_t xfade_len) {
    const size_t len = buf.size();
    const float d = std::max(0.001f, std::min(delay_sec, max_delay));
    const size_t samples = std::min(paint_samples(d, sample_rate), len - 1);
    const size_t output = (input_ptr + len - samples) % len;

    if (delay_samples == 0) { // a fresh line is armed directly: hw.dll.c:447843, :447974
        delay_samples = samples;
        output_ptr = output;
        xfade = 0;
        return;
    }
    if (samples == delay_samples)
        return;

    delay_samples = samples;
    output_xf = output;
    xfade = xfade_len;
}

void DelayLine::free() { buf.clear(); }

void DelayLine::advance() {
    const size_t len = buf.size();
    if (len == 0)
        return;
    input_ptr = (input_ptr + 1) % len;
    output_ptr = (output_ptr + 1) % len;
}

} // namespace hldsp
