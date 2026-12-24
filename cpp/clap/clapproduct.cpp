#include "clapproduct.h"

#include <cstring>
#include <vector>

#include "base/source/fstring.h"
#include "public.sdk/source/common/memorystream.h"

#include "../plugin/presets.h"
#include "claploop.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace hldsp {
namespace clapwrap {
namespace {

// The plug-in ids are the VST3 tags, 0..14, so one bit each is the whole mailbox.
uint32_t only(clap_id id) { return 1u << id; }

const uint32_t kAllParams = (1u << kVstParamCount) - 1u;
const uint32_t kRoomParams = (1u << kParamCount) - 1u;

Product* owner(const clap_plugin_t* plugin) { return Product::self(plugin); }

void put(char* out, uint32_t capacity, const char* from)
{
    if (capacity == 0)
        return;
    std::strncpy(out, from, capacity - 1);
    out[capacity - 1] = '\0';
}

// utf16 -> utf8, the same conversion the controller does in the other direction when it builds its
// parameter titles.
void put_utf8(char* out, uint32_t capacity, const TChar* from)
{
    String text(from);
    text.toMultiByte(kCP_Utf8);
    put(out, capacity, text.text8());
}

// --- clap_plugin_t trampolines ---------------------------------------------------------------

bool CLAP_ABI tr_init(const clap_plugin_t* self) { return owner(self)->init(); }

void CLAP_ABI tr_destroy(const clap_plugin_t* self) { delete owner(self); }

bool CLAP_ABI tr_activate(const clap_plugin_t* self, double rate, uint32_t min_frames,
                          uint32_t max_frames)
{
    return owner(self)->activate(rate, min_frames, max_frames);
}

void CLAP_ABI tr_deactivate(const clap_plugin_t* self) { owner(self)->deactivate(); }

bool CLAP_ABI tr_start(const clap_plugin_t* self) { return owner(self)->start_processing(); }

void CLAP_ABI tr_stop(const clap_plugin_t* self) { owner(self)->stop_processing(); }

void CLAP_ABI tr_reset(const clap_plugin_t* self) { owner(self)->reset(); }

clap_process_status CLAP_ABI tr_process(const clap_plugin_t* self, const clap_process_t* process)
{
    return owner(self)->process(process);
}

const void* CLAP_ABI tr_get_extension(const clap_plugin_t* self, const char* id)
{
    return owner(self)->extension(id);
}

void CLAP_ABI tr_on_main_thread(const clap_plugin_t* self) { owner(self)->on_main_thread(); }

// The three extensions this file answers, and the one clapgui.cpp builds. Declared here so the tables can
// be filled where the instance is; the bodies are with the calls they dispatch.
uint32_t CLAP_ABI tr_param_count(const clap_plugin_t* self);
bool CLAP_ABI tr_param_info(const clap_plugin_t* self, uint32_t index, clap_param_info_t* out);
bool CLAP_ABI tr_param_value(const clap_plugin_t* self, clap_id id, double* out);
bool CLAP_ABI tr_value_text(const clap_plugin_t* self, clap_id id, double value, char* out,
                            uint32_t capacity);
bool CLAP_ABI tr_text_value(const clap_plugin_t* self, clap_id id, const char* text, double* out);
void CLAP_ABI tr_param_flush(const clap_plugin_t* self, const clap_input_events_t* in,
                             const clap_output_events_t* out);
bool CLAP_ABI tr_state_save(const clap_plugin_t* self, const clap_ostream_t* stream);
bool CLAP_ABI tr_state_load(const clap_plugin_t* self, const clap_istream_t* stream);
uint32_t CLAP_ABI tr_port_count(const clap_plugin_t* self, bool is_input);
bool CLAP_ABI tr_port_get(const clap_plugin_t* self, uint32_t index, bool is_input,
                          clap_audio_port_info_t* info);

} // namespace

// --- the VST3-side shims ---------------------------------------------------------------------

tresult PLUGIN_API HandlerShim::beginEdit(ParamID id)
{
    owner_->gesture_begin(id);
    return kResultOk;
}

tresult PLUGIN_API HandlerShim::performEdit(ParamID id, ParamValue)
{
    // ParameterChangeListener::performEdit has already written the value into the controller and the
    // controller has already moved whatever follows from it, so there is nothing to take from the
    // argument; what has to be found out is which of the fifteen values now differs from ours.
    owner_->gui_edit(id);
    return kResultOk;
}

tresult PLUGIN_API HandlerShim::endEdit(ParamID id)
{
    owner_->gesture_end(id);
    return kResultOk;
}

tresult PLUGIN_API HandlerShim::restartComponent(int32)
{
    // Nothing asks: neither VST3 class of this plug-in ever calls restartComponent on its handler, so
    // there is no change here that a CLAP host would need to be told about.
    return kResultOk;
}

tresult PLUGIN_API HandlerShim::queryInterface(const TUID iid, void** obj)
{
    if (!obj)
        return kInvalidArgument;
    *obj = nullptr;
    if (iid && std::memcmp(iid, IComponentHandler::iid, sizeof(TUID)) == 0)
    {
        *obj = static_cast<IComponentHandler*>(this);
        return kResultOk;
    }
    return kNoInterface;
}

tresult PLUGIN_API FrameShim::resizeView(IPlugView* view, ViewRect* newSize)
{
    if (view && newSize)
        owner_->gui_request_resize(newSize->getWidth(), newSize->getHeight());
    return kResultOk;
}

tresult PLUGIN_API FrameShim::queryInterface(const TUID iid, void** obj)
{
    if (!obj)
        return kInvalidArgument;
    *obj = nullptr;
    if (iid && std::memcmp(iid, IPlugFrame::iid, sizeof(TUID)) == 0)
    {
        *obj = static_cast<IPlugFrame*>(this);
        return kResultOk;
    }
#if defined(__linux__)
    // This is the query vst3editor.cpp:1354 makes on its way into X11::FrameConfig::runLoop, and the answer
    // to it is the only reason a CLAP host can show this editor on Linux at all: the format hands over a
    // window and no pump, so the module supplies its own. See claploop.h.
    if (iid && std::memcmp(iid, Linux::IRunLoop::iid, sizeof(TUID)) == 0)
    {
        *obj = static_cast<Linux::IRunLoop*>(&RunLoop::instance());
        return kResultOk;
    }
#endif
    return kNoInterface;
}

tresult PLUGIN_API QueueShim::getPoint(int32 index, int32& sampleOffset, ParamValue& value)
{
    if (index != 0)
        return kResultFalse;
    sampleOffset = 0;
    value = normalized;
    return kResultTrue;
}

tresult PLUGIN_API QueueShim::addPoint(int32, ParamValue value, int32& index)
{
    normalized = value;
    index = 0;
    return kResultOk;
}

void ChangesShim::push(ParamID id, ParamValue value, QueueShim* queue)
{
    queue->id = id;
    queue->normalized = value;
    queues_[count_++] = queue;
}

IParamValueQueue* PLUGIN_API ChangesShim::getParameterData(int32 index)
{
    return (index >= 0 && index < count_) ? queues_[index] : nullptr;
}

IParamValueQueue* PLUGIN_API ChangesShim::addParameterData(const ParamID&, int32& index)
{
    // The processor reads its queues and never writes one; an editor cannot reach this object at all.
    index = -1;
    return nullptr;
}

// --- parameter shapes ------------------------------------------------------------------------

Product::Shape Product::shape(clap_id id)
{
    Shape s;
    if (id < static_cast<clap_id>(kParamCount))
    {
        s.min = param_min(static_cast<int>(id));
        s.max = param_max(static_cast<int>(id));
        s.stepped = param_is_flag(static_cast<int>(id));
        return s;
    }
    s.stepped = true;
    switch (id)
    {
        case kPresetTag: s.items = static_cast<int>(FACTORY_PRESET_NAMES.size()); break;
        case kSampleRateTag: s.items = kSampleRateCount; break;
        case kGameMonoTag: s.items = kGameMonoCount; break;
        case kAlphaTag: s.items = 2; break;
        case kBitDepthTag: s.items = kBitDepthCount; break;
        case kDitherTag: s.items = 2; break;
        default: s.stepped = false; break;
    }
    s.max = s.items > 0 ? static_cast<double>(s.items - 1) : 1.0;
    return s;
}

// A room parameter speaks plain numbers through param_normalize/param_denormalize; the six switches and
// popups are item indexes, which is what the controller's StringListParameters map 0..1 onto.
double Product::to_plain(clap_id id, const Shape& s, double normalized)
{
    if (id < static_cast<clap_id>(kParamCount))
        return param_denormalize(static_cast<int>(id), static_cast<float>(normalized));
    return static_cast<double>(game_index(static_cast<float>(normalized), s.items));
}

double Product::to_normalized(clap_id id, const Shape& s, double plain_value)
{
    if (id < static_cast<clap_id>(kParamCount))
        return param_normalize(static_cast<int>(id), static_cast<float>(plain_value));
    return s.items > 1 ? plain_value / static_cast<double>(s.items - 1) : 0.0;
}

// --- the instance ----------------------------------------------------------------------------

Product::Product(const clap_host_t* host, const clap_plugin_descriptor_t* desc)
    : host_(host), handler_(this), frame_(this)
{
    clap_ = {};
    clap_.desc = desc;
    clap_.plugin_data = this;
    clap_.init = &tr_init;
    clap_.destroy = &tr_destroy;
    clap_.activate = &tr_activate;
    clap_.deactivate = &tr_deactivate;
    clap_.start_processing = &tr_start;
    clap_.stop_processing = &tr_stop;
    clap_.reset = &tr_reset;
    clap_.process = &tr_process;
    clap_.get_extension = &tr_get_extension;
    clap_.on_main_thread = &tr_on_main_thread;

    clap_params_ = {&tr_param_count,  &tr_param_info,  &tr_param_value,
                    &tr_value_text,   &tr_text_value,  &tr_param_flush};
    clap_state_ = {&tr_state_save, &tr_state_load};
    clap_audio_ = {&tr_port_count, &tr_port_get};

    setup_ = {};
}

Product::~Product()
{
    // The view first: it is the listener on the controller's parameters, and neither VST3Editor nor
    // VSTGUIEditor holds a reference of its own to the controller it was built with.
    gui_destroy();
    if (active_.exchange(false))
        proc_->setActive(false);
    if (ctrl_)
    {
        ctrl_->terminate();
        ctrl_->release();
        ctrl_ = nullptr;
    }
    if (proc_)
    {
        proc_->terminate();
        proc_->release();
        proc_ = nullptr;
    }
}

bool Product::init()
{
    host_params_ = static_cast<const clap_host_params_t*>(host_->get_extension(host_, CLAP_EXT_PARAMS));
    if (!host_params_)
        return false;
    host_gui_ = static_cast<const clap_host_gui_t*>(host_->get_extension(host_, CLAP_EXT_GUI));

    proc_ = new HLRoomProcessor();
    if (proc_->initialize(nullptr) != kResultTrue)
        return false;
    ctrl_ = new HLRoomController();
    if (ctrl_->initialize(nullptr) != kResultTrue)
        return false;
    // The one object the controller needs from a host, and the reason this file exists: the editor has no
    // other way to say that a value moved.
    ctrl_->setComponentHandler(&handler_);

    for (clap_id id = 0; id < kVstParamCount; id++)
        plain_[id].store(to_plain(id, shape(id), ctrl_->getParamNormalized(id)));
    return true;
}

const void* Product::extension(const char* id)
{
    if (id == nullptr)
        return nullptr;
    if (std::strcmp(id, CLAP_EXT_PARAMS) == 0)
        return &clap_params_;
    if (std::strcmp(id, CLAP_EXT_STATE) == 0)
        return &clap_state_;
    if (std::strcmp(id, CLAP_EXT_AUDIO_PORTS) == 0)
        return &clap_audio_;
    if (std::strcmp(id, CLAP_EXT_GUI) == 0)
        return gui_table();
    return nullptr;
}

bool Product::activate(double sample_rate, uint32_t, uint32_t max_frames)
{
    setup_.processMode = kRealtime;
    setup_.symbolicSampleSize = kSample32;
    setup_.maxSamplesPerBlock = static_cast<int32>(max_frames);
    setup_.sampleRate = sample_rate;
    if (proc_->setupProcessing(setup_) != kResultTrue)
        return false;
    if (proc_->setActive(true) != kResultTrue)
        return false;
    active_.store(true, std::memory_order_release);
    return true;
}

void Product::deactivate()
{
    active_.store(false, std::memory_order_release);
    proc_->setActive(false);
}

bool Product::start_processing()
{
    // Nothing to ask: VST3 has no start and stop pair, the room is allocated by setActive in activate()
    // above and freed there, so these two CLAP calls only say that blocks are coming and going.
    return true;
}

void Product::stop_processing() {}

void Product::reset() { restart_.store(true, std::memory_order_release); }

clap_process_status Product::process(const clap_process_t* process)
{
    // setActive releases the room and rebuilds it on the same clock, which is everything reset asks
    // for: the buffers are cleared, the parameters stay. Done here rather than in the reset callback
    // because reset arrives on this thread and this is the one place its work cannot race a deactivate.
    if (restart_.exchange(false, std::memory_order_acq_rel))
    {
        proc_->setActive(false);
        proc_->setActive(true);
    }

    take_input(process->in_events);

    AudioBusBuffers in;
    in.numChannels = static_cast<int32>(process->audio_inputs[0].channel_count);
    in.channelBuffers32 = process->audio_inputs[0].data32;
    AudioBusBuffers out;
    out.numChannels = static_cast<int32>(process->audio_outputs[0].channel_count);
    out.channelBuffers32 = process->audio_outputs[0].data32;

    ProcessData data;
    data.processMode = kRealtime;
    data.symbolicSampleSize = kSample32;
    data.numSamples = static_cast<int32>(process->frames_count);
    data.numInputs = 1;
    data.numOutputs = 1;
    data.inputs = &in;
    data.outputs = &out;
    // Only 32-bit buffers are ever handed here: the port declares no 64-bit support and no in-place
    // pairing. Should one be missing, zero frames is the block the processor already reads as a parameter
    // hand-off, so the edits still reach it and no sample is touched.
    if (in.channelBuffers32 == nullptr || out.channelBuffers32 == nullptr)
        data.numSamples = 0;
    feed_processor();
    data.inputParameterChanges = &changes_;
    proc_->process(data);

    push_output(process->out_events);
    // The controller is main-thread property, so an automation move heard here waits for the callback.
    if (to_view_.load(std::memory_order_acquire) && !asked_.exchange(true, std::memory_order_acq_rel))
        host_->request_callback(host_);
    return CLAP_PROCESS_CONTINUE;
}

void Product::on_main_thread()
{
    asked_.store(false, std::memory_order_release);
    // On Linux this is also the editor's pump: what the watching thread found ready on the XCB connection
    // and on the redraw timers is run here, on the thread every other call into the view arrives on. On
    // Windows the host's message loop already did it, and this does nothing.
    run_loop_pump();
    apply_to_controller(to_view_.exchange(0, std::memory_order_acq_rel));
}

// --- the mailboxes -----------------------------------------------------------------------------

namespace {

// One event at a time, straight onto the host's queue. A queue that is full is not retried: the value
// still lives in the plain store, which is what clap.params.get_value reads, so the host's own display
// catches up on the next flush.
void push_gesture(const clap_output_events_t* out, clap_id id, uint16_t type)
{
    clap_event_param_gesture_t evt = {};
    evt.header.size = sizeof(evt);
    evt.header.type = type;
    evt.header.time = 0;
    evt.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    evt.header.flags = CLAP_EVENT_IS_LIVE;
    evt.param_id = id;
    out->try_push(out, &evt.header);
}

void push_value(const clap_output_events_t* out, clap_id id, double value)
{
    clap_event_param_value_t evt = {};
    evt.header.size = sizeof(evt);
    evt.header.type = CLAP_EVENT_PARAM_VALUE;
    evt.header.time = 0;
    evt.header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    evt.header.flags = CLAP_EVENT_IS_LIVE;
    evt.param_id = id;
    evt.cookie = nullptr;
    // Everything below says "not a note event": these fields are -1 when a value belongs to no voice, and
    // a zero there would mean the note with id 0 instead.
    evt.note_id = -1;
    evt.port_index = -1;
    evt.channel = -1;
    evt.key = -1;
    evt.value = value;
    out->try_push(out, &evt.header);
}

} // namespace

void Product::gesture_begin(clap_id id)
{
    if (id < static_cast<clap_id>(kVstParamCount))
        out_begin_.fetch_or(only(id), std::memory_order_release);
}

void Product::gesture_end(clap_id id)
{
    if (id < static_cast<clap_id>(kVstParamCount))
        out_end_.fetch_or(only(id), std::memory_order_release);
}

void Product::gui_edit(clap_id id)
{
    if (id >= static_cast<clap_id>(kVstParamCount))
        return;
    // The controller already holds the finished edit: its own hook moved the values that follow from a row
    // pick or a table switch before performEdit was ever called. So the plain store is filled by reading
    // the controller, and only the control the user touched is handed on from here.
    refresh_from_controller(kAllParams);
    feed_.fetch_or(only(id), std::memory_order_release);
    out_.fetch_or(only(id), std::memory_order_release);
    // The editor's thread, which is never the audio thread, so the host is free to call flush right away
    // rather than wait for the plug-in to notice on the next block.
    host_params_->request_flush(host_);
}

void Product::refresh_from_controller(uint32_t mask)
{
    for (clap_id id = 0; id < kVstParamCount; id++)
    {
        if (!(mask & only(id)))
            continue;
        plain_[id].store(to_plain(id, shape(id), ctrl_->getParamNormalized(id)),
                         std::memory_order_release);
    }
}

void Product::take_input(const clap_input_events_t* in)
{
    if (in == nullptr)
        return;
    const uint32_t count = in->size(in);
    for (uint32_t i = 0; i < count; i++)
    {
        const clap_event_header_t* head = in->get(in, i);
        if (head == nullptr || head->space_id != CLAP_CORE_EVENT_SPACE_ID ||
            head->type != CLAP_EVENT_PARAM_VALUE || head->size < sizeof(clap_event_param_value_t))
            continue;
        // A gesture bracket says nothing about a value, and the plain store already holds the value it
        // brackets, so the two are dropped rather than turned into a redundant event.
        const clap_event_param_value_t* evt = reinterpret_cast<const clap_event_param_value_t*>(head);
        const clap_id id = evt->param_id;
        if (id >= static_cast<clap_id>(kVstParamCount))
            continue;
        const Shape s = shape(id);
        double value = evt->value;
        if (value < s.min)
            value = s.min;
        else if (value > s.max)
            value = s.max;
        if (plain_[id].load(std::memory_order_acquire) == value)
            continue;
        plain_[id].store(value, std::memory_order_relaxed);
        // The release belongs on the flag, not the value: it is the exchange on feed_ and to_view_ that an
        // audio or main thread waits on, and it has to carry the store above with it.
        feed_.fetch_or(only(id), std::memory_order_release);
        to_view_.fetch_or(only(id), std::memory_order_release);
    }
}

void Product::feed_processor()
{
    changes_.reset();
    const uint32_t mask = feed_.exchange(0, std::memory_order_acq_rel);
    if (mask == 0)
        return;
    // room_* first, then the row and the five output switches. A host replaying a whole state sends the row
    // together with the nine values read from its table, and the row's own exact table read has to be the
    // one that stands, which it does only if it is applied last (hldspprocessor.cpp reads the last point of
    // every queue).
    for (int pass = 0; pass < 2; pass++)
    {
        const clap_id lo = pass == 0 ? 0 : static_cast<clap_id>(kParamCount);
        const clap_id hi = pass == 0 ? static_cast<clap_id>(kParamCount) : kVstParamCount;
        for (clap_id id = lo; id < hi; id++)
        {
            if (!(mask & only(id)))
                continue;
            changes_.push(id, to_normalized(id, shape(id), plain(id)), &queues_[id]);
        }
    }
}

void Product::sync_processor()
{
    if (feed_.load(std::memory_order_acquire) == 0)
        return;
    // An empty block, which is the one the VST3 side uses for the same purpose: the processor consumes its
    // queues before it looks at the frame count (hldspprocessor.cpp), so the values land and no sample is
    // touched. Only the main thread gets here and only while nothing is processing, which is what keeps
    // changes_ and the queues owned by a single caller.
    AudioBusBuffers bus;
    bus.numChannels = 2;
    bus.channelBuffers32 = nullptr;
    ProcessData data;
    data.processMode = kRealtime;
    data.symbolicSampleSize = kSample32;
    data.numSamples = 0;
    data.numInputs = 1;
    data.numOutputs = 1;
    data.inputs = &bus;
    data.outputs = &bus;
    feed_processor();
    data.inputParameterChanges = &changes_;
    proc_->process(data);
}

void Product::push_output(const clap_output_events_t* out)
{
    const uint32_t values = out_.exchange(0, std::memory_order_acq_rel);
    const uint32_t begins = out_begin_.exchange(0, std::memory_order_acq_rel);
    const uint32_t ends = out_end_.exchange(0, std::memory_order_acq_rel);
    if (out == nullptr)
        return;
    const uint32_t all = values | begins | ends;
    for (clap_id id = 0; id < kVstParamCount; id++)
    {
        if (!(all & only(id)))
            continue;
        if (begins & only(id))
            push_gesture(out, id, CLAP_EVENT_PARAM_GESTURE_BEGIN);
        if (values & only(id))
            push_value(out, id, plain(id));
        if (ends & only(id))
            push_gesture(out, id, CLAP_EVENT_PARAM_GESTURE_END);
    }
}

void Product::apply_to_controller(uint32_t mask)
{
    if (mask == 0)
        return;
    for (clap_id id = 0; id < kVstParamCount; id++)
    {
        if (!(mask & only(id)))
            continue;
        ctrl_->setParamNormalized(id, to_normalized(id, shape(id), plain(id)));
    }
    // A row or a table switch drags the nine room values along inside the controller. The processor derives
    // the same numbers from the same table on its own, so they are read back only to keep the copy the host
    // reads honest; no feed bit is set for them.
    refresh_from_controller(kRoomParams);
}

// --- clap.params -------------------------------------------------------------------------------

namespace {

uint32_t CLAP_ABI tr_param_count(const clap_plugin_t* self) { return owner(self)->param_count(); }

bool CLAP_ABI tr_param_info(const clap_plugin_t* self, uint32_t index, clap_param_info_t* out)
{
    return out != nullptr && owner(self)->param_info(index, out);
}

bool CLAP_ABI tr_param_value(const clap_plugin_t* self, clap_id id, double* out)
{
    return out != nullptr && owner(self)->param_value(id, out);
}

bool CLAP_ABI tr_value_text(const clap_plugin_t* self, clap_id id, double value, char* out,
                            uint32_t capacity)
{
    return owner(self)->value_to_text(id, value, out, capacity);
}

bool CLAP_ABI tr_text_value(const clap_plugin_t* self, clap_id id, const char* text, double* out)
{
    return text != nullptr && out != nullptr && owner(self)->text_to_value(id, text, out);
}

void CLAP_ABI tr_param_flush(const clap_plugin_t* self, const clap_input_events_t* in,
                             const clap_output_events_t* out)
{
    owner(self)->params_flush(in, out);
}

// --- clap.state --------------------------------------------------------------------------------

bool CLAP_ABI tr_state_save(const clap_plugin_t* self, const clap_ostream_t* stream)
{
    return stream != nullptr && owner(self)->state_save(stream);
}

bool CLAP_ABI tr_state_load(const clap_plugin_t* self, const clap_istream_t* stream)
{
    return stream != nullptr && owner(self)->state_load(stream);
}

// --- clap.audio-ports --------------------------------------------------------------------------

uint32_t CLAP_ABI tr_port_count(const clap_plugin_t* self, bool is_input)
{
    return owner(self)->port_count(is_input);
}

bool CLAP_ABI tr_port_get(const clap_plugin_t* self, uint32_t index, bool is_input,
                          clap_audio_port_info_t* info)
{
    return info != nullptr && owner(self)->port_get(index, is_input, info);
}

} // namespace

uint32_t Product::param_count() const { return kVstParamCount; }

bool Product::param_info(uint32_t index, clap_param_info_t* info) const
{
    if (index >= static_cast<uint32_t>(kVstParamCount))
        return false;
    // The titles and the default come from the controller's own registration, which is the same list a
    // VST3 host walks; only the scale is translated, because CLAP states a range in the parameter's units.
    ParameterInfo vpi;
    if (ctrl_->getParameterInfo(static_cast<int32>(index), vpi) != kResultTrue)
        return false;
    const clap_id id = static_cast<clap_id>(index);
    const Shape s = shape(id);
    uint32_t flags = CLAP_PARAM_IS_AUTOMATABLE;
    if (s.stepped)
        flags |= CLAP_PARAM_IS_STEPPED;
    if (s.items > 0)
        flags |= CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_ENUM;
    *info = {};
    info->id = id;
    info->flags = flags;
    info->cookie = nullptr;
    put_utf8(info->name, sizeof(info->name), vpi.title);
    info->module[0] = '\0';
    info->min_value = s.min;
    info->max_value = s.max;
    info->default_value = to_plain(id, s, vpi.defaultNormalizedValue);
    return true;
}

bool Product::param_value(clap_id id, double* out) const
{
    if (id >= static_cast<clap_id>(kVstParamCount))
        return false;
    *out = plain(id);
    return true;
}

bool Product::value_to_text(clap_id id, double value, char* out, uint32_t capacity) const
{
    if (id >= static_cast<clap_id>(kVstParamCount) || out == nullptr || capacity == 0)
        return false;
    // Every label is the controller's: the popups print their compiled-in item name, the switches their two
    // states, the room numbers their decimals. Feeding it the value on the parameter's own scale rather than
    // a CLAP-side format is what keeps this text identical to the one a VST3 host shows.
    Vst::String128 text = {};
    const double normalized = to_normalized(id, shape(id), value);
    if (ctrl_->getParamStringByValue(id, normalized, text) != kResultTrue)
        return false;
    put_utf8(out, capacity, text);
    return true;
}

bool Product::text_to_value(clap_id id, const char* text, double* out) const
{
    if (id >= static_cast<clap_id>(kVstParamCount) || out == nullptr)
        return false;
    // The controller compares against its item names in TChar, which is UTF-16 here, so the host's UTF-8
    // goes through the same conversion the VST3 editor applies to a typed-in string (vst3editor.cpp).
    String utf8(text);
    utf8.toWideString(kCP_Utf8);
    ParamValue normalized = 0.0;
    if (ctrl_->getParamValueByString(id, const_cast<TChar*>(utf8.text16()), normalized) != kResultTrue)
        return false;
    *out = to_plain(id, shape(id), normalized);
    return true;
}

void Product::params_flush(const clap_input_events_t* in, const clap_output_events_t* out)
{
    take_input(in);
    push_output(out);
    // flush runs on the main thread only while the plug-in is idle; during processing the same call arrives
    // on the audio thread, where the controller must not be touched, so those values wait for the callback
    // process() asked the host for.
    if (!active_.load(std::memory_order_acquire))
        apply_to_controller(to_view_.exchange(0, std::memory_order_acq_rel));
}

// --- clap.state --------------------------------------------------------------------------------

bool Product::state_save(const clap_ostream_t* stream)
{
    // The blob is the processor's own copy of the values. While the plug-in is not running there is no
    // audio block that would carry a pending edit into it, so the edits are handed over first; a running
    // one takes them on its next process(), exactly as in the VST3 build.
    if (!active_.load(std::memory_order_acquire))
        sync_processor();
    // The one blob the VST3 build writes: the processor's own getState, which already carries every value
    // the controller mirrors back out of it, so a CLAP host and a VST3 host exchange the same file body.
    MemoryStream ms;
    if (proc_->getState(&ms) != kResultTrue)
        return false;
    const char* data = ms.getData();
    const TSize size = ms.getSize();
    if (data == nullptr || size <= 0)
        return false;
    TSize done = 0;
    while (done < size)
    {
        const int64 wrote = stream->write(stream, data + done, static_cast<uint64_t>(size - done));
        if (wrote <= 0)
            return false;
        done += static_cast<TSize>(wrote);
    }
    return true;
}

bool Product::state_load(const clap_istream_t* stream)
{
    std::vector<char> blob;
    char chunk[4096];
    for (;;)
    {
        // Zero is end of stream and minus one is the host's error; neither is a partial read to keep.
        const int64 got = stream->read(stream, chunk, sizeof(chunk));
        if (got <= 0)
            break;
        blob.insert(blob.end(), chunk, chunk + got);
    }
    if (blob.empty())
        return false;
    // Two streams over one buffer, in the order a VST3 component hands its single stream to the processor
    // and then to the controller (vstcomponent.cpp). The controller's setComponentState only reads.
    MemoryStream proc_stream(blob.data(), static_cast<TSize>(blob.size()));
    if (proc_->setState(&proc_stream) != kResultTrue)
        return false;
    MemoryStream ctrl_stream(blob.data(), static_cast<TSize>(blob.size()));
    if (ctrl_->setComponentState(&ctrl_stream) != kResultTrue)
        return false;
    // The processor took its numbers out of the blob directly, so nothing is queued for it; the store only
    // has to agree with what the controller now shows.
    refresh_from_controller(kAllParams);
    // load() sends no events of its own, and a row in the blob moved nine values the host never heard
    // about, so it is told to read the whole set again rather than keep the values it had.
    host_params_->rescan(host_, CLAP_PARAM_RESCAN_VALUES);
    return true;
}

// --- clap.audio-ports --------------------------------------------------------------------------

uint32_t Product::port_count(bool) const { return 1; }

bool Product::port_get(uint32_t index, bool is_input, clap_audio_port_info_t* info) const
{
    if (index != 0)
        return false;
    *info = {};
    info->id = is_input ? 0u : 1u;
    // The bus names the VST3 component registers, so a host that shows port labels shows the same words.
    put(info->name, sizeof(info->name), is_input ? "AudioInput" : "AudioOutput");
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->channel_count = 2;
    info->port_type = nullptr; // stereo, the only kind this plug-in reads or writes
    // 32-bit only, and no in-place pairing is offered: nothing in the chain needs the wet signal written
    // over the dry one, so the two buses are simply kept apart.
    info->in_place_pair = CLAP_INVALID_ID;
    return true;
}

} // namespace clapwrap
} // namespace hldsp
