#pragma once

#include <array>
#include <atomic>
#include <cstdint>

#include "clap/clap.h"

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"

#include "../params.h"
#include "../plugin/hldspcontroller.h"
#include "../plugin/hldspprocessor.h"

namespace hldsp {
namespace clapwrap {

// Own plug-in id, for the same reason hldspids.h gives for the VST3 class ids: it has to never collide
// with the Rust original's CLAP build, which is "com.gitlab.elektrovolk232.hl-dsp".
inline constexpr const char* kClapId = "com.github.chelovek-jpeg.goldsrc-dsp";

class Product;

// The clap_plugin_gui_t the host is handed for CLAP_EXT_GUI, built entirely in clapgui.cpp.
const clap_plugin_gui_t* gui_table();

// The three host-side objects the VST3 classes insist on being handed. Nothing outside this module ever
// holds one, so addRef and release are stubs: they live inside the Product and are torn down with it.
// A real ref count here would let the SDK's IPtr<> members delete them out from under that owner.

// The controller talks to the host through this. Every call arrives on the thread that runs the editor,
// which in CLAP is the main thread, so a value written here is read back by the audio thread through the
// atomic plain store below and reaches the host as a parameter event on the next process or flush.
class HandlerShim final : public Steinberg::Vst::IComponentHandler
{
public:
    explicit HandlerShim(Product* owner) : owner_(owner) {}

    Steinberg::tresult PLUGIN_API beginEdit(Steinberg::Vst::ParamID id) override;
    Steinberg::tresult PLUGIN_API performEdit(Steinberg::Vst::ParamID id,
                                              Steinberg::Vst::ParamValue valueNormalized) override;
    Steinberg::tresult PLUGIN_API endEdit(Steinberg::Vst::ParamID id) override;
    Steinberg::tresult PLUGIN_API restartComponent(Steinberg::int32 flags) override;

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** obj) override;
    Steinberg::uint32 PLUGIN_API addRef() override { return 1u; }
    Steinberg::uint32 PLUGIN_API release() override { return 1u; }

private:
    Product* owner_;
};

// The view asks this to resize itself when its own layout changes. Nothing else in the SDK editor is
// reached from a CLAP host, so this is the only IPlugFrame method with something to do.
class FrameShim final : public Steinberg::IPlugFrame
{
public:
    explicit FrameShim(Product* owner) : owner_(owner) {}

    Steinberg::tresult PLUGIN_API resizeView(Steinberg::IPlugView* view,
                                            Steinberg::ViewRect* newSize) override;

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** obj) override;
    Steinberg::uint32 PLUGIN_API addRef() override { return 1u; }
    Steinberg::uint32 PLUGIN_API release() override { return 1u; }

private:
    Product* owner_;
};

// One point per parameter, which is all the processor reads: it takes the last point of every queue
// (hldspprocessor.cpp), so a queue of one is the whole story.
class QueueShim final : public Steinberg::Vst::IParamValueQueue
{
public:
    Steinberg::Vst::ParamID id = 0;
    Steinberg::Vst::ParamValue normalized = 0.0;

    Steinberg::Vst::ParamID PLUGIN_API getParameterId() override { return id; }
    Steinberg::int32 PLUGIN_API getPointCount() override { return 1; }
    Steinberg::tresult PLUGIN_API getPoint(Steinberg::int32 index, Steinberg::int32& sampleOffset,
                                           Steinberg::Vst::ParamValue& value) override;
    Steinberg::tresult PLUGIN_API addPoint(Steinberg::int32 sampleOffset,
                                           Steinberg::Vst::ParamValue value,
                                           Steinberg::int32& index) override;

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID, void** obj) override
    {
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1u; }
    Steinberg::uint32 PLUGIN_API release() override { return 1u; }
};

// The set of queues actually filled for one block, handed to the processor as inputParameterChanges.
class ChangesShim final : public Steinberg::Vst::IParameterChanges
{
public:
    void reset() { count_ = 0; }
    void push(Steinberg::Vst::ParamID id, Steinberg::Vst::ParamValue normalized, QueueShim* queue);

    Steinberg::int32 PLUGIN_API getParameterCount() override { return count_; }
    Steinberg::Vst::IParamValueQueue* PLUGIN_API getParameterData(Steinberg::int32 index) override;
    Steinberg::Vst::IParamValueQueue* PLUGIN_API addParameterData(const Steinberg::Vst::ParamID& id,
                                                                  Steinberg::int32& index) override;

    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID, void** obj) override
    {
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1u; }
    Steinberg::uint32 PLUGIN_API release() override { return 1u; }

private:
    QueueShim* queues_[kVstParamCount] = {};
    Steinberg::int32 count_ = 0;
};

// One plug-in instance: the CLAP tables the host walks, the two VST3 objects that do the work, and the
// mailboxes between them. The CLAP side keeps only plain values - the format has no normalized scale -
// in `plain_`, which is the single place a value lives once the instance is running:
//
//   host -> plugin   process/flush input events   -> plain_ + feed_ + to_view_
//   gui  -> plugin   HandlerShim::performEdit      -> plain_ (read back from the controller) + feed_
//   gui  -> host     HandlerShim::performEdit      -> out_ + out_begin_/out_end_, sent as events
//   plugin -> view   flush (main thread) / on_main_thread (audio thread) -> controller
//
// The nine room_* values follow a preset row inside the controller's own parameter list, so a row pick
// moves ten values here while the host is told about one of them, exactly as in the VST3 build.
class Product final
{
public:
    Product(const clap_host_t* host, const clap_plugin_descriptor_t* desc);
    ~Product();

    bool init();

    const clap_plugin_t* clap() const { return &clap_; }
    const void* extension(const char* id);

    // The view has already moved the controller's own value when these arrive, so they only record which
    // parameter the host is to hear about and which ones the processor has not been handed yet.
    void gesture_begin(clap_id id);
    void gesture_end(clap_id id);
    void gui_edit(clap_id id);

    // CLAP entry points
    bool activate(double sample_rate, uint32_t min_frames, uint32_t max_frames);
    void deactivate();
    bool start_processing();
    void stop_processing();
    void reset();
    clap_process_status process(const clap_process_t* process);
    void on_main_thread();

    // clap.params
    uint32_t param_count() const;
    bool param_info(uint32_t index, clap_param_info_t* info) const;
    bool param_value(clap_id id, double* out) const;
    bool value_to_text(clap_id id, double value, char* out, uint32_t capacity) const;
    bool text_to_value(clap_id id, const char* text, double* out) const;
    void params_flush(const clap_input_events_t* in, const clap_output_events_t* out);

    // clap.state
    bool state_save(const clap_ostream_t* stream);
    bool state_load(const clap_istream_t* stream);

    // clap.audio-ports
    uint32_t port_count(bool input) const;
    bool port_get(uint32_t index, bool input, clap_audio_port_info_t* info) const;

    // clap.gui, implemented in clapgui.cpp
    bool gui_api_supported(const char* api, bool floating) const;
    bool gui_preferred_api(const char** api, bool* floating) const;
    bool gui_create(const char* api, bool floating);
    void gui_destroy();
    bool gui_set_scale(double scale);
    // Not const: the size reported here is also the one the window is opened at, because a CLAP host asks
    // for it before it has a window to push a size into (ext/gui.h steps 10 and 11).
    bool gui_get_size(uint32_t* width, uint32_t* height);
    bool gui_can_resize() const;
    bool gui_resize_hints(clap_gui_resize_hints_t* hints) const;
    bool gui_adjust_size(uint32_t* width, uint32_t* height) const;
    bool gui_set_size(uint32_t width, uint32_t height);
    bool gui_set_parent(const clap_window_t* window);
    bool gui_show();
    bool gui_hide();
    void gui_request_resize(Steinberg::int32 width, Steinberg::int32 height);

    // shared with clapgui.cpp
    static Product* self(const clap_plugin_t* plugin)
    {
        return static_cast<Product*>(plugin->plugin_data);
    }
    // Plain value of one parameter, and the two conversions between a parameter's own scale and the
    // 0..1 the VST3 objects speak.
    double plain(clap_id id) const { return plain_[id].load(std::memory_order_acquire); }

private:
    struct Shape
    {
        double min = 0.0;
        double max = 1.0;
        int items = 0;    // enumerated values, 0 for a continuous or two-state parameter
        bool stepped = false;
    };
    static Shape shape(clap_id id);
    static double to_plain(clap_id id, const Shape& s, double normalized);
    static double to_normalized(clap_id id, const Shape& s, double plain_value);

    void take_input(const clap_input_events_t* in);
    void feed_processor();
    // Hands the processor the values still waiting in feed_, on an empty block, for when no audio thread
    // is coming to take them.
    void sync_processor();
    void push_output(const clap_output_events_t* out);
    void apply_to_controller(uint32_t mask);
    // Reads the controller's own values back into the plain store. A preset row moves the nine room
    // values inside the controller, and the switch moves them with it; these are the copies the host
    // reads and the audio thread is not allowed to ask the controller anything.
    void refresh_from_controller(uint32_t mask);
    // Embeds the editor in parent_ and hands it the agreed size, both only the first time round. The one
    // path set_parent and show share, so neither can open the frame twice.
    bool gui_embed();

    const clap_host_t* host_;
    const clap_host_params_t* host_params_ = nullptr;
    // Absent on a host without CLAP_EXT_GUI, which is every headless one; only a resize request needs it.
    const clap_host_gui_t* host_gui_ = nullptr;

    clap_plugin_t clap_;
    clap_plugin_params_t clap_params_;
    clap_plugin_state_t clap_state_;
    clap_plugin_audio_ports_t clap_audio_;

    HLRoomProcessor* proc_ = nullptr;
    HLRoomController* ctrl_ = nullptr;
    HandlerShim handler_;
    FrameShim frame_;
    ChangesShim changes_;
    std::array<QueueShim, kVstParamCount> queues_;
    Steinberg::Vst::ProcessSetup setup_;

    std::array<std::atomic<double>, kVstParamCount> plain_;
    std::atomic<uint32_t> feed_{0};      // values the processor has not been handed yet
    std::atomic<uint32_t> to_view_{0};   // values the controller has not been handed yet
    std::atomic<uint32_t> out_{0};       // values the host has not been told about yet
    std::atomic<uint32_t> out_begin_{0}; // gesture brackets for those values
    std::atomic<uint32_t> out_end_{0};
    std::atomic<bool> active_{false};
    std::atomic<bool> restart_{false};
    std::atomic<bool> asked_{false}; // a host callback is already on its way

    Steinberg::IPlugView* view_frame_ = nullptr;
    void* parent_ = nullptr; // the window the editor is embedded in, for show() after hide()
    bool attached_ = false;  // an open frame behind parent_, so attached() is not called twice
    // The size the host and the skin last agreed on, which is what the frame is opened at. Zero until one
    // has been agreed.
    uint32_t sized_w_ = 0;
    uint32_t sized_h_ = 0;
};

} // namespace clapwrap
} // namespace hldsp
