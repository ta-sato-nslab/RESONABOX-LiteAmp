#include <cassert>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <map>
#include "../src/app.cpp"

namespace {
unsigned char storage[4096];
uint32_t stored_bytes = sizeof(storage);
int sequence = 0, mute_sequence = 0, write_sequence = 0;
int reboots = 0, graph_begins = 0, next_handle = 1;
bool fail_write = false;
unsigned enabled = 0, effect_enabled = 0;
uint16_t screen[172 * 320];
bool show_screen = false;
int draw_calls = 0;
struct ParamCall { resona_effect_handle handle; uint32_t index; float value; };
std::vector<ParamCall> params;
std::map<uint32_t, uint32_t> input_flags;
std::vector<std::pair<uint32_t, uint32_t>> input_configs;
std::vector<resona_effect_route> routes;
std::vector<std::vector<resona_effect_route>> commits;
std::map<std::pair<uint32_t, uint32_t>, float> values;
std::vector<decltype(values)> commit_values;
std::vector<resona_effect_handle> destroyed;
std::map<resona_effect_handle, uint32_t> live_nams;
std::map<resona_effect_handle, bool> running;
bool allow_second_nam = false;
std::vector<std::vector<uint8_t>> sent_midi;
std::vector<uint32_t> sent_midi_ports;
std::map<uint32_t, int32_t> mock_settings;
uint32_t mock_geq_en = 0u;
int8_t mock_geq_bands[5] = {0, 0, 0, 0, 0};
int8_t mock_geq_level = 0;
bool use_model_catalog = false;
resona_rgb_config last_rgb{};
int rgb_calls = 0;

int mock_rgb_set(const resona_rgb_config *cfg) {
    if (cfg) last_rgb = *cfg;
    ++rgb_calls;
    return RESONA_OK;
}

uint32_t graph_ticks = 400, effect_ticks = 100;

int mock_setting_get(uint32_t id, int32_t *out) {
    auto it = mock_settings.find(id);
    if (it == mock_settings.end()) return RESONA_ERR_ARG;
    *out = it->second;
    return RESONA_OK;
}
int mock_setting_set(uint32_t id, int32_t val) {
    mock_settings[id] = val;
    return RESONA_OK;
}
int mock_geq_set(uint32_t en, const int8_t bands[5], int8_t lvl, uint32_t) {
    mock_geq_en = en;
    std::memcpy(mock_geq_bands, bands, 5);
    mock_geq_level = lvl;
    return RESONA_OK;
}
int mock_geq_get(uint32_t *en, int8_t bands[5], int8_t *lvl) {
    *en = mock_geq_en;
    std::memcpy(bands, mock_geq_bands, 5);
    *lvl = mock_geq_level;
    return RESONA_OK;
}
int mock_midi_send(uint32_t port, const uint8_t *data, uint32_t len) {
    sent_midi_ports.push_back(port);
    sent_midi.emplace_back(data, data + len);
    return RESONA_OK;
}
int read_store(uint32_t off, void *dst, uint32_t len) {
    assert(off + len <= sizeof(storage));
    if (off + len > stored_bytes) return RESONA_ERR_STORAGE;
    std::memcpy(dst, storage + off, len);
    return RESONA_OK;
}
int write_store(uint32_t off, const void *src, uint32_t len) {
    write_sequence = ++sequence;
    if (fail_write) return -1;
    assert(off + len <= sizeof(storage));
    std::memcpy(storage + off, src, len);
    if (off + len > stored_bytes) stored_bytes = off + len;
    return RESONA_OK;
}
int entry_count() { return use_model_catalog ? 5 : 1; }
int entry_info(uint32_t i, resona_entry_info *out) {
    *out = {};
    if (!use_model_catalog) {
        assert(i == 0);
        out->kind = RESONA_ENTRY_PACK;
        out->id = (RESONA_ENTRY_PACK << 8) | 1;
        std::strcpy(out->name, "Unused fixture");
        return RESONA_OK;
    }
    if (i == 0) {
        out->kind = RESONA_ENTRY_PACK; out->id = (RESONA_ENTRY_PACK << 8) | 1;
        std::strcpy(out->name, "Unused fixture");
    } else if (i == 1) {
        out->kind = RESONA_ENTRY_NAM; out->id = (RESONA_ENTRY_NAM << 8) | 10u;
        std::strcpy(out->name, "CustomBassAmp");
    } else if (i == 2) {
        out->kind = RESONA_ENTRY_NAM; out->id = (RESONA_ENTRY_NAM << 8) | 28u;
        std::strcpy(out->name, "SonicDrive");
    } else if (i == 3) {
        out->kind = RESONA_ENTRY_IR; out->id = (RESONA_ENTRY_IR << 8) | 5u;
        std::strcpy(out->name, "MyVintage412");
    } else if (i == 4) {
        out->kind = RESONA_ENTRY_IR; out->id = (RESONA_ENTRY_IR << 8) | 28u;
        std::strcpy(out->name, "Straight");
    }
    return RESONA_OK;
}
int begin_graph() { ++graph_begins; return RESONA_OK; }
int create_effect(const resona_effect_source *source, resona_effect_handle *out) {
    const bool nam = source->kind == RESONA_EFFECT_FACTORY && source->engine == RESONA_ENGINE_NAM;
    if (nam && !allow_second_nam && !live_nams.empty()) return RESONA_ERR_FULL;
    *out = next_handle++;
    if (nam) live_nams[*out] = source->model;
    return RESONA_OK;
}
int destroy_effect(resona_effect_handle h) {
    destroyed.push_back(h);
    live_nams.erase(h);
    running.erase(h);
    return RESONA_OK;
}
int set_param(resona_effect_handle h, uint32_t index, float value) {
    params.push_back({h, index, value});
    values[{h, index}] = value;
    if (index == 4 && value == 1.0f) mute_sequence = ++sequence;
    return RESONA_OK;
}
int enable_effect(resona_effect_handle h, uint32_t on) { running[h] = on != 0; return RESONA_OK; }
int set_graph(const resona_effect_graph *g) {
    routes.assign(g->routes, g->routes + g->route_count);
    commits.push_back(routes);
    commit_values.push_back(values);
    return RESONA_OK;
}
int effect_info(resona_effect_handle, resona_effect_info *out) {
    *out = {};
    out->last_ticks = effect_ticks;
    return RESONA_OK;
}
int param_info(resona_effect_handle, uint32_t, resona_effect_param *) { return RESONA_OK; }
int graph_status(resona_effects_status *out) {
    *out = {};
    out->last_ticks = graph_ticks;
    return RESONA_OK;
}
void *allocate(uint32_t n, uint32_t) { return std::malloc(n); }
void quiet(const char *) {}
void configure_input(uint32_t input, uint32_t flags) {
    input_flags[input] = flags;
    input_configs.emplace_back(input, flags);
}
void meters(uint8_t *in, uint8_t *out, uint8_t *cpu) { *in = 5; *out = 5; *cpu = 10; }
void reboot() { ++reboots; }
int edit_program(const resona_chain_edit *edit) {
    assert(edit->op == RESONA_CHAIN_SET && edit->source == RESONA_CHAIN_RPK);
    assert(edit->entry == ((RESONA_ENTRY_PACK << 8) | 1));
    return 17;
}
int job_program(resona_program_job *out) {
    *out = {};
    out->id = 17;
    out->state = RESONA_PROGRAM_COMPLETE;
    return RESONA_OK;
}
int chain_program(resona_chain_view *out) {
    *out = {};
    out->count = 1;
    out->effects[0].source = RESONA_CHAIN_RPK;
    std::strcpy(out->effects[0].name, "Unused fixture");
    return RESONA_OK;
}
int enable_program(uint32_t on) { enabled = on; return RESONA_OK; }
int enable_program_effect(uint32_t index, uint32_t on) {
    assert(index == 0); effect_enabled = on; return RESONA_OK;
}
int draw_program(uint32_t, uint32_t) { ++draw_calls; return RESONA_OK; }
resona_ui *begin_screen(uint16_t **pixels, uint32_t *stride) {
    *pixels = screen; *stride = 320;
    return nullptr;
}
resona_platform platform() {
    resona_platform p{};
    p.version = RESONA_PLATFORM_VERSION;
    p.size = sizeof(p);
    p.log = quiet;
    p.input_config = configure_input;
    p.reboot = reboot;
    p.app_store_read = read_store;
    p.app_store_write = write_store;
    p.entry_count = entry_count;
    p.entry_info = entry_info;
    p.alloc = allocate;
    p.free = std::free;
    p.effects_begin = begin_graph;
    p.effect_create = create_effect;
    p.effect_destroy = destroy_effect;
    p.effect_param_set = set_param;
    p.effect_enable = enable_effect;
    p.effects_graph_set = set_graph;
    p.effect_info = effect_info;
    p.effect_param_info = param_info;
    p.effects_status = graph_status;
    p.program_edit = edit_program;
    p.program_job = job_program;
    p.program_chain = chain_program;
    p.program_enable = enable_program;
    p.program_effect_enable = enable_program_effect;
    p.program_effect_screen_draw = draw_program;
    p.screen_begin = begin_screen;
    p.meters = meters;
    p.setting_get = mock_setting_get;
    p.setting_set = mock_setting_set;
    p.global_eq_set = mock_geq_set;
    p.global_eq_get = mock_geq_get;
    p.midi_send = mock_midi_send;
    p.rgb_set = mock_rgb_set;
    return p;
}
void send_midi_ev(AppState &s, std::initializer_list<uint8_t> bytes, uint32_t port = RESONA_MIDI_BLE) {
    uint8_t buf[256]{};
    uint32_t n = 0;
    for (uint8_t b : bytes) if (n < sizeof(buf)) buf[n++] = b;
    resona_app_event ev{};
    ev.kind = RESONA_APP_EV_MIDI;
    ev.u.midi.port = port;
    ev.u.midi.data = buf;
    ev.u.midi.len = n;
    event(&s, &ev);
}
void customize(AppState &s, uint32_t kind, int value = 0, uint32_t time_ms = 0u) {
    resona_app_event ev{};
    ev.kind = RESONA_APP_EV_INPUT;
    ev.time_ms = time_ms;
    ev.u.input.input = RESONA_INPUT_CUSTOMIZE;
    ev.u.input.kind = kind;
    ev.u.input.value = value;
    event(&s, &ev);
}
void selector(AppState &s, uint32_t kind, int value = 0) {
    resona_app_event ev{};
    ev.kind = RESONA_APP_EV_INPUT;
    ev.u.input.input = RESONA_INPUT_SELECTOR;
    ev.u.input.kind = kind;
    ev.u.input.value = value;
    event(&s, &ev);
}
void midi_mute(AppState &s) {
    const uint8_t data[] = {0xB0, 81, 127};
    resona_app_event ev{};
    ev.kind = RESONA_APP_EV_MIDI;
    ev.u.midi.len = 3;
    ev.u.midi.data = data;
    event(&s, &ev);
}
bool route_exists(const std::vector<resona_effect_route>& rs, uint32_t from, uint32_t to, int channel = -1) {
    for (const auto &r : rs)
        if (r.source == from && r.destination == to && r.gain == 1.0f &&
            (channel < 0 || (r.source_channel == channel && r.destination_channel == channel))) return true;
    return false;
}
void check_backing(const std::vector<resona_effect_route>& rs) {
    for (uint32_t bus : {RESONA_EFFECT_USB, RESONA_EFFECT_BLUETOOTH})
        for (int ch = 0; ch < 2; ++ch)
            assert(route_exists(rs, bus, RESONA_EFFECT_OUTPUT, ch));
}
void check_post(const std::vector<resona_effect_route>& rs, uint32_t post) {
    for (uint32_t bus : {RESONA_EFFECT_OUTPUT, RESONA_EFFECT_CAPTURE}) {
        for (int ch = 0; ch < 2; ++ch) {
            bool found = false;
            for (const auto &r : rs)
                if (r.source == post && r.destination == bus && r.gain == 1.0f &&
                    r.source_channel == 0 && r.destination_channel == ch) found = true;
            assert(found);
        }
    }
}
bool saw_param(uint32_t h, uint32_t index, float value) {
    for (const auto &p : params) if (p.handle == h && p.index == index && p.value == value) return true;
    return false;
}
bool same_tone(const ChannelParams &a, const ChannelParams &b) {
    return a.amp == b.amp && a.amp_enabled == b.amp_enabled && a.gate_tenths == b.gate_tenths &&
        a.input_tenths == b.input_tenths && a.out_permille == b.out_permille &&
        a.color_pct == b.color_pct && a.delay_pct == b.delay_pct;
}
void clear_trace() { params.clear(); commits.clear(); commit_values.clear(); destroyed.clear(); }
void clear_midi_trace() { sent_midi.clear(); sent_midi_ports.clear(); }
int find_sysex_reply(uint32_t port, uint8_t cmd) {
    for (size_t i = 0; i < sent_midi.size(); ++i) {
        if (sent_midi_ports[i] == port && sent_midi[i].size() >= 6 &&
            sent_midi[i][0] == 0xF0 && sent_midi[i][1] == 0x7D &&
            sent_midi[i][2] == 0x4C && sent_midi[i][3] == 0x41 && sent_midi[i][4] == cmd) {
            return static_cast<int>(i);
        }
    }
    return -1;
}
bool saw_sent_midi(uint32_t port, std::initializer_list<uint8_t> bytes) {
    std::vector<uint8_t> want(bytes);
    for (size_t i = 0; i < sent_midi.size(); ++i) {
        if (sent_midi_ports[i] == port && sent_midi[i] == want) return true;
    }
    return false;
}
void setup(AppState &s, resona_platform &p, bool same, bool two_nams = false, uint32_t ticks = 400) {
    live_nams.clear();
    running.clear();
    allow_second_nam = two_nams;
    graph_ticks = ticks;
    assert(init(&s, &p) == 0 && s.graph_ready);
    s.store.active_ch = 0;
    s.store.ch[0].amp = 0;
    s.store.ch[0].amp_enabled = 1u;
    s.store.ch[1].amp = same ? 0 : 1;
    s.store.ch[1].amp_enabled = 1u;
    s.store.cab_enabled = 1u;
    rebuild_audio_engine(&s, false);
    assert(s.graph_ready);
    clear_trace();
}
void timer_switch(AppState &s) {
    resona_app_event ev{};
    ev.kind = RESONA_APP_EV_TIMER;
    ev.u.timer.id = kTimerChannelSwitch;
    event(&s, &ev);
}
}

int main() {
    resona_platform p = platform();
    {
        AppState s{};
        setup(s, p, true);
        const auto nam = s.h_nam;
        const auto pre = s.h_pre[0], post = s.h_post;
        const auto initial_routes = routes;
        const int initial_next_handle = next_handle;
        const int initial_begins = graph_begins;
        auto check_channel = [&](unsigned ch) {
            const auto &cp = s.store.ch[ch];
            assert(s.h_pre[0] == pre && s.h_nam == nam && s.h_post == post);
            assert(values.at({pre, 0}) == cp.gate_tenths * 0.1f);
            assert(values.at({pre, 1}) == cp.input_tenths * 0.1f);
            assert(values.at({post, 0}) == cp.color_pct);
            assert(values.at({post, 1}) == cp.delay_pct);
            assert(values.at({post, 2}) == output_permille_to_db(cp.out_permille));
            assert(commits.empty() && destroyed.empty() && next_handle == initial_next_handle);
            assert(graph_begins == initial_begins && s.channel_switch == ChannelSwitch::Idle);
            assert(!s.switch_timer_started);
        };
        selector(s, RESONA_EVENT_LONG);
        assert(!s.in_menu && !s.muted);
        customize(s, RESONA_EVENT_LONG);
        assert(s.in_menu && s.menu_row == MENU_PRESETS && !s.muted);
        clear_trace();
        const auto tone_a = s.store.ch[0], tone_b = s.store.ch[1];
        const auto focus = s.focus;
        assert(s.focus == focus);
        assert(same_tone(s.store.ch[0], tone_a) && same_tone(s.store.ch[1], tone_b));
        assert(params.empty());
        selector(s, RESONA_EVENT_TURN, 1);
        assert(s.menu_row == MENU_LATENCY);
        selector(s, RESONA_EVENT_TURN, -1);
        assert(s.menu_row == MENU_PRESETS);
        selector(s, RESONA_EVENT_TURN, -1);
        assert(s.menu_row == MENU_BACK);
        selector(s, RESONA_EVENT_TURN, 1);
        assert(s.menu_row == MENU_PRESETS);
        selector(s, RESONA_EVENT_LONG);
        assert(!s.in_menu);
        customize(s, RESONA_EVENT_LONG);
        assert(s.in_menu && !s.muted);
        customize(s, RESONA_EVENT_LONG);
        assert(!s.in_menu && !s.muted);
        clear_trace();
        midi_mute(s);
        assert(s.muted && saw_param(post, 4, 1.0f) && reboots == 0);
        customize(s, RESONA_EVENT_LONG);
        assert(s.in_menu && s.menu_row == MENU_PRESETS && s.muted);
        assert(same_tone(s.store.ch[0], tone_a) && same_tone(s.store.ch[1], tone_b));
        customize(s, RESONA_EVENT_CLICK);
        selector(s, RESONA_EVENT_TURN, 1);
        assert(s.in_menu && s.menu_row == MENU_LATENCY && s.muted);
        customize(s, RESONA_EVENT_LONG);
        assert(!s.in_menu && s.muted);
        midi_mute(s);
        assert(!s.muted && saw_param(post, 4, 0.0f) && reboots == 0);
        clear_trace();
        customize(s, RESONA_EVENT_CLICK);
        assert(s.store.active_ch == 1 && s.h_nam == nam && destroyed.empty());
        check_channel(1);
        assert(route_exists(initial_routes, pre, nam));
        assert(!route_exists(initial_routes, s.h_pre[1], nam));
        const auto original_a = s.store.ch[0];
        const auto original_b = s.store.ch[1];
        s.focus = FOC_GATE;
        adjust_focused_control(&s, 1, 1000u);
        s.focus = FOC_INPUT;
        adjust_focused_control(&s, 1, 1200u);
        assert(s.store.ch[1].gate_tenths == original_b.gate_tenths + 5);
        assert(s.store.ch[1].input_tenths == original_b.input_tenths + 1);
        check_channel(1);
        customize(s, RESONA_EVENT_CLICK);
        assert(s.store.active_ch == 0);
        check_channel(0);
        assert(s.store.ch[0].gate_tenths == original_a.gate_tenths);
        assert(s.store.ch[0].input_tenths == original_a.input_tenths);
        customize(s, RESONA_EVENT_CLICK);
        check_channel(1);
        frame(&s, kChannelSwitchHoldMs);
        check_channel(1);
        check_backing(routes);
    }
    {
        AppState s{};
        setup(s, p, true, true);
        assert(s.shared_pre && !s.h_standby_nam && live_nams.size() == 1);
        customize(s, RESONA_EVENT_CLICK);
        assert(s.store.active_ch == 1);
        s.focus = FOC_AMP;
        adjust_focused_control(&s, 1);
        assert(!s.shared_pre && route_exists(routes, s.h_pre[1], s.h_nam));
        adjust_focused_control(&s, -1);
        assert(s.shared_pre && route_exists(routes, s.h_pre[0], s.h_nam));
        assert(!route_exists(routes, s.h_pre[1], s.h_nam));
        assert(values.at({s.h_pre[0], 1}) == s.store.ch[1].input_tenths * 0.1f);
        clear_trace();
        const auto nam = s.h_nam;
        customize(s, RESONA_EVENT_CLICK);
        assert(s.store.active_ch == 0 && s.h_nam == nam && commits.empty());
    }
    {
        AppState s{};
        setup(s, p, false);
        const auto nam = s.h_nam, post = s.h_post, cab = s.h_cab;
        const auto pre0 = s.h_pre[0], pre1 = s.h_pre[1];
        assert(route_exists(routes, pre0, nam) && route_exists(routes, pre1, nam));
        s.config_post = true;
        customize(s, RESONA_EVENT_CLICK);
        assert(s.h_nam == nam && destroyed.empty());
        assert(saw_param(pre0, 3, 0.0f) && saw_param(pre1, 3, 0.0f));
        frame(&s, kChannelSwitchHoldMs - 1);
        assert(destroyed.empty());
        timer_switch(s);
        // A delivered timer completes the transition; the first case exercises frame fallback.
        assert(s.h_nam && s.h_nam != nam && s.h_post == post && s.h_cab == cab);
        assert(saw_param(post, kPostMatchChannel, 1.0f));
        assert(destroyed.size() == 1 && destroyed[0] == nam);
        assert(route_exists(routes, pre0, s.h_nam) && route_exists(routes, pre1, s.h_nam));
        for (const auto &rs : commits) {
            check_backing(rs);
            check_post(rs, post);
            assert(route_exists(rs, cab, post));
        }
        check_backing(routes);
        check_post(routes, post);
    }
    {
        AppState s{};
        setup(s, p, false);
        const auto nam = s.h_nam;
        customize(s, RESONA_EVENT_CLICK);
        customize(s, RESONA_EVENT_CLICK);
        frame(&s, kChannelSwitchHoldMs);
        timer_switch(s);
        assert(s.store.active_ch == 0 && s.h_nam == nam && destroyed.empty());
        assert(route_exists(routes, s.h_pre[0], nam));
        check_backing(routes);
    }
    {
        AppState s{};
        setup(s, p, false, true, 400);
        s.block_frames = 64;
        const auto a = s.h_nam, b = s.h_standby_nam;
        const auto f0 = s.h_fader[0], f1 = s.h_fader[1], cab = s.h_cab;
        assert(a && b && a != b && f0 && f1 && f0 != f1 && live_nams.size() == 2);
        assert(route_exists(routes, s.h_pre[0], a) && route_exists(routes, a, f0));
        assert(route_exists(routes, f0, cab) && !route_exists(routes, b, f1));
        assert(running[a] && !running[b]);
        customize(s, RESONA_EVENT_CLICK);
        assert(s.store.active_ch == 1 && s.h_nam == b && s.h_standby_nam == a);
        assert(destroyed.empty());
        bool overlap = false;
        for (size_t i = 0; i < commits.size(); ++i) {
            const auto &rs = commits[i];
            check_backing(rs);
            if (route_exists(rs, s.h_pre[0], a) && route_exists(rs, a, f0) &&
                route_exists(rs, s.h_pre[1], b) && route_exists(rs, b, f1) &&
                route_exists(rs, f0, cab) && route_exists(rs, f1, cab) &&
                commit_values[i].at({f0, kPreActiveParam}) == 1.0f &&
                commit_values[i].at({f1, kPreActiveParam}) == 0.0f) overlap = true;
        }
        assert(overlap && saw_param(f0, kPreActiveParam, 0.0f) && saw_param(f1, kPreActiveParam, 1.0f));
        frame(&s, kChannelSwitchHoldMs);
        assert(destroyed.empty() && live_nams.size() == 2 && running[b] && !running[a]);
        assert(route_exists(routes, s.h_pre[1], b) && route_exists(routes, b, f1));
        assert(route_exists(routes, f1, cab) && !route_exists(routes, a, f0));
        customize(s, RESONA_EVENT_CLICK);
        frame(&s, kChannelSwitchHoldMs);
        assert(s.h_nam == a && s.h_standby_nam == b && destroyed.empty());
        assert(route_exists(routes, a, f0) && route_exists(routes, f0, cab));
    }
    {
        AppState s{};
        setup(s, p, false, true, 4000);
        s.block_frames = 64;
        const auto a = s.h_nam, b = s.h_standby_nam, cab = s.h_cab;
        const auto f0 = s.h_fader[0], f1 = s.h_fader[1];
        assert(a && b && f0 && f1);
        customize(s, RESONA_EVENT_CLICK);
        assert(s.h_nam == a && destroyed.empty());
        assert(saw_param(f0, kPreActiveParam, 0.0f));
        frame(&s, kChannelSwitchHoldMs);
        assert(s.h_nam == b && s.h_standby_nam == a && destroyed.empty());
        assert(route_exists(routes, b, f1) && route_exists(routes, f1, cab));
        for (const auto &rs : commits) {
            check_backing(rs);
            assert(!(route_exists(rs, a, f0) && route_exists(rs, b, f1)));
        }
        assert(live_nams.size() == 2);
    }
    {
        AppState s{};
        setup(s, p, true);
        // The fixture supplies a generic Post handle in place of the versioned pack.
        s.config_post = true;
        const auto post = s.h_post;
        customize(s, RESONA_EVENT_LONG);
        assert(s.in_menu && !s.muted && saw_param(post, 4, 1.0f));
        selector(s, RESONA_EVENT_TURN, MENU_AUDIO);
        selector(s, RESONA_EVENT_CLICK);
        assert(s.store.config.bypass);
        assert(route_exists(routes, RESONA_EFFECT_GUITAR, RESONA_EFFECT_OUTPUT));
        assert(route_exists(routes, RESONA_EFFECT_GUITAR, RESONA_EFFECT_CAPTURE));
        check_backing(routes);
        selector(s, RESONA_EVENT_TURN, MENU_EQ_ENABLE - MENU_AUDIO);
        selector(s, RESONA_EVENT_CLICK);
        assert(saw_param(post, 5, s.store.config.eq_enabled ? 1.0f : 0.0f));
        selector(s, RESONA_EVENT_TURN, MENU_EQ_EDIT - MENU_EQ_ENABLE);
        selector(s, RESONA_EVENT_CLICK);
        assert(s.config_page == ConfigPage::Eq && s.eq_row == 0);
        const int old_hz = s.store.config.eq[0];
        customize(s, RESONA_EVENT_TURN, 1);
        assert(s.store.config.eq[0] > old_hz);
        assert(saw_param(post, 6, (float)s.store.config.eq[0]));
        // Navigate bands in display order while retaining the stored parameter order.
        const int fields[] = {0, 1, 4, 5, 6, 7, 8, 9, 2, 3};
        for (int field : fields) {
            const int before = s.store.config.eq[field];
            customize(s, RESONA_EVENT_TURN, 1);
            assert(s.store.config.eq[field] != before);
            selector(s, RESONA_EVENT_TURN, 1);
        }
        selector(s, RESONA_EVENT_TURN, -1);
        const int last_before = s.store.config.eq[3];
        customize(s, RESONA_EVENT_TURN, 1);
        assert(s.store.config.eq[3] != last_before);
        selector(s, RESONA_EVENT_TURN, 1);
        const int first_before = s.store.config.eq[0];
        customize(s, RESONA_EVENT_TURN, 1);
        assert(s.store.config.eq[0] != first_before);
        selector(s, RESONA_EVENT_TURN, -1);
        selector(s, RESONA_EVENT_LONG);
        assert(s.config_page == ConfigPage::Menu);
        selector(s, RESONA_EVENT_TURN, MENU_GAIN_MATCH - MENU_EQ_EDIT);
        selector(s, RESONA_EVENT_CLICK);
        assert(s.config_page == ConfigPage::Match);
        s.in_level = 5;
        clear_trace();
        // 1. Row 0: MATCH B TO A (ApplyBtoA = 3.0f)
        selector(s, RESONA_EVENT_CLICK);
        for (int i = 0; i < 260 && s.match_phase != MatchPhase::Done; ++i) frame(&s, 32);
        assert(s.match_phase == MatchPhase::Done && s.match_target_ch == 1u);
        assert(s.match_result_view);
        selector(s, RESONA_EVENT_CLICK);
        assert(!s.match_result_view);
        assert(saw_param(post, 16, 0.0f) && saw_param(post, 16, 1.0f));
        assert(saw_param(post, 17, 1.0f) && saw_param(post, 17, 2.0f));
        assert(saw_param(post, 17, 3.0f) && saw_param(post, 17, 5.0f));
        // 2. Row 1: MATCH A TO B (ApplyAtoB = 6.0f)
        selector(s, RESONA_EVENT_TURN, 1);
        assert(s.match_row == 1u);
        clear_trace();
        selector(s, RESONA_EVENT_CLICK);
        for (int i = 0; i < 260 && s.match_phase != MatchPhase::Done; ++i) frame(&s, 32);
        assert(s.match_phase == MatchPhase::Done && s.match_target_ch == 0u);
        assert(s.match_result_view);
        selector(s, RESONA_EVENT_CLICK);
        assert(!s.match_result_view);
        assert(saw_param(post, 17, 6.0f) && !saw_param(post, 17, 3.0f));
        // 3. Row 2: CLEAR (4.0f)
        selector(s, RESONA_EVENT_TURN, 1);
        assert(s.match_row == 2u);
        clear_trace();
        selector(s, RESONA_EVENT_CLICK);
        assert(s.match_phase == MatchPhase::Ready && saw_param(post, 17, 4.0f));
        // Back to Row 0, re-run & cancel with long press
        selector(s, RESONA_EVENT_TURN, -2);
        clear_trace();
        selector(s, RESONA_EVENT_CLICK);
        frame(&s, 32);
        customize(s, RESONA_EVENT_LONG);
        assert(!s.in_menu && saw_param(post, 17, 0.0f));
        assert(!saw_param(post, 17, 3.0f) && saw_param(post, 4, 0.0f));
        assert(!route_exists(routes, RESONA_EFFECT_GUITAR, RESONA_EFFECT_OUTPUT));
        check_backing(routes);
    }
    {
        AppState s{};
        setup(s, p, true);
        s.config_post = true;
        customize(s, RESONA_EVENT_LONG);
        selector(s, RESONA_EVENT_TURN, MENU_EQ_EDIT - s.menu_row);
        input_configs.clear();
        selector(s, RESONA_EVENT_CLICK);
        assert(s.in_menu && s.config_page == ConfigPage::Eq);
        assert(input_flags[RESONA_INPUT_SELECTOR] & RESONA_INPUT_DOUBLE);
        assert(input_flags[RESONA_INPUT_CUSTOMIZE] & RESONA_INPUT_DOUBLE);
        const int fields[] = {0, 1, 4, 5, 6, 7, 8, 9, 2, 3};
        for (int field : fields) {
            for (uint8_t i = 0; i < kEqFieldCount; ++i)
                s.store.config.eq[i] = kEqFields[i].def + 1;
            int16_t before[kEqFieldCount];
            std::memcpy(before, s.store.config.eq, sizeof(before));
            clear_trace();
            const auto row = s.eq_row;
            const bool enabled_before = s.store.config.eq_enabled;
            customize(s, RESONA_EVENT_CLICK);
            assert(s.store.config.eq_enabled != enabled_before);
            assert(params.size() == 1 && saw_param(s.h_post, 5, s.store.config.eq_enabled ? 1.0f : 0.0f));
            clear_trace();
            selector(s, RESONA_EVENT_CLICK);
            assert(s.in_menu && s.config_page == ConfigPage::Eq && params.empty());
            assert(s.eq_row == row);
            assert(std::memcmp(before, s.store.config.eq, sizeof(before)) == 0);
            const bool enabled_after = s.store.config.eq_enabled;
            for (bool second : {false, true}) {
                s.store.config.eq[field] = before[field];
                clear_trace();
                if (second) customize(s, RESONA_EVENT_DOUBLE);
                else selector(s, RESONA_EVENT_DOUBLE);
                assert(s.store.config.eq_enabled == enabled_after);
                assert(s.in_menu && s.config_page == ConfigPage::Eq && s.eq_row == row);
                for (uint8_t i = 0; i < kEqFieldCount; ++i)
                    assert(s.store.config.eq[i] == (i == field ? kEqFields[i].def : before[i]));
                const auto unit = kEqFields[field].unit;
                const float scale = unit == EqField::Hz ? 1.0f : (unit == EqField::Db ? 0.5f : 0.1f);
                assert(params.size() == 1 && saw_param(s.h_post, kPostEqFirst + field, kEqFields[field].def * scale));
            }
            selector(s, RESONA_EVENT_TURN, 1);
        }
        selector(s, RESONA_EVENT_LONG);
        assert(s.in_menu && s.config_page == ConfigPage::Menu);
        assert(!input_configs.empty() && input_configs.back().first == RESONA_INPUT_CUSTOMIZE &&
               input_configs.back().second == 0u);
        assert(!(input_flags[RESONA_INPUT_CUSTOMIZE] & RESONA_INPUT_DOUBLE));
        selector(s, RESONA_EVENT_CLICK);
        assert(s.config_page == ConfigPage::Eq);
        assert(input_flags[RESONA_INPUT_CUSTOMIZE] & RESONA_INPUT_DOUBLE);
        customize(s, RESONA_EVENT_LONG);
        assert(!s.in_menu);
        assert(input_configs.back().first == RESONA_INPUT_CUSTOMIZE && input_configs.back().second == 0u);
        assert(!(input_flags[RESONA_INPUT_CUSTOMIZE] & RESONA_INPUT_DOUBLE));
    }
    {
        PersistentStore v3{};
        set_defaults(v3);
        v3.ch[0].amp = 0;
        v3.ch[0].amp_enabled = 1;
        v3.ch[1].amp = 1;
        v3.ch[1].amp_enabled = 1;
        v3.ch[1].input_tenths = -135;
        v3.ch[1].out_permille = 835u;
        v3.ch_color[1] = ACCENT_GREEN;
        v3.nam_color[0] = 4u;
        v3.active_ch = 1;
        stored_bytes = offsetof(PersistentStore, config);
        std::memcpy(storage, &v3, stored_bytes);
        live_nams.clear();
        AppState s{};
        assert(init(&s, &p) == 0);
        assert(s.store.active_ch == 1 && s.store.ch[1].input_tenths == -135 && s.store.ch[1].out_permille == 835u);
        assert(s.store.ch_color[1] == ACCENT_GREEN && s.store.nam_color[0] == 4u);
        assert(route_exists(routes, s.h_pre[0], s.h_nam) && route_exists(routes, s.h_pre[1], s.h_nam));
        assert(s.store.config.eq[0] == kEqFields[0].def && !s.store.config.bypass);
        s.store.config.eq[0] = 200;
        s.store.config.bypass = 1;
        save_store(&s);
        live_nams.clear();
        AppState restored{};
        assert(init(&restored, &p) == 0);
        assert(restored.store.ch[1].input_tenths == -135 && restored.store.ch[1].out_permille == 835u);
        assert(restored.store.config.eq[0] == 200 && restored.store.config.bypass);

        // 旧マジック 'LA20' の保存データは破棄され安全に v3 デフォルトへリセットされること
        PersistentStore old_la20{};
        set_defaults(old_la20);
        old_la20.magic = 0x4C413230u;
        old_la20.ch[0].input_tenths = -999;
        stored_bytes = sizeof(PersistentStore);
        std::memcpy(storage, &old_la20, stored_bytes);
        live_nams.clear();
        AppState reset_s{};
        assert(init(&reset_s, &p) == 0);
        assert(reset_s.store.magic == kStoreMagic && reset_s.store.ch[0].input_tenths == -80 && reset_s.store.ch[0].out_permille == 830u);
        assert(reset_s.store.ch[0].amp == kDefaultAmpSlot && reset_s.store.ch[0].amp_enabled == 1u);
    }
    {
        // MIDI 全面 CC/PC 制御・チャンネルフィルタ・SysEx v3 状態同期・30スロット直接選択テスト
        use_model_catalog = true;
        mock_settings.clear();
        mock_settings[RESONA_SETTING_VOLUME] = 85;
        mock_settings[RESONA_SETTING_MIDI_CHANNEL] = 0;
        mock_settings[RESONA_SETTING_BLOCK_FRAMES] = 128;
        mock_geq_en = 1u;
        mock_geq_bands[0] = 4; mock_geq_bands[1] = -2; mock_geq_bands[2] = 0;
        mock_geq_bands[3] = 3; mock_geq_bands[4] = -5;
        mock_geq_level = 2;
        sent_midi.clear();
        sent_midi_ports.clear();

        AppState s{};
        setup(s, p, true);
        s.config_post = true;

        // 1. CC で CH A / B・Active CH・Cab・4-Band EQ・Global Setting を操作
        send_midi_ev(s, {0xB0, 30, 10});   // CH A amp slot = 10 (CustomBassAmp)
        send_midi_ev(s, {0xB0, 31, 64});   // CH A gate (~403 tenths)
        send_midi_ev(s, {0xB0, 32, 85});   // CH A input = 0 tenths-dB (0.0 dB)
        send_midi_ev(s, {0xB0, 33, 102});  // CH A output = 800 permille (0.0 dB)
        send_midi_ev(s, {0xB0, 34, 64});   // CH A color = 0%
        send_midi_ev(s, {0xB0, 35, 127});  // CH A delay = 100%
        assert(s.store.ch[0].amp == 10 && s.store.ch[0].amp_enabled == 1u);
        assert(s.store.ch[0].gate_tenths > 390 && s.store.ch[0].gate_tenths < 420);
        assert(s.store.ch[0].input_tenths == 0 && s.store.ch[0].out_permille == 800u);
        assert(s.store.ch[0].color_pct == 0 && s.store.ch[0].delay_pct == 100);

        send_midi_ev(s, {0xB0, 44, 0});    // CH B color = -100%
        assert(s.store.ch[1].color_pct == -100);
        send_midi_ev(s, {0xB0, 10, 127});  // Active CH -> B
        frame(&s, 32);
        assert(s.store.active_ch == 1);
        send_midi_ev(s, {0xB0, 11, 30});   // Shared Cab -> OFF (slot preserved)
        assert(s.store.cab_enabled == 0u && s.store.cab_slot == 28u);

        // 4-Band EQ CC #50..#60
        send_midi_ev(s, {0xB0, 50, 127});  // EQ ON
        send_midi_ev(s, {0xB0, 52, 96});   // Low Gain (+)
        assert(s.store.config.eq_enabled == 1 && s.store.config.eq[1] > 0);

        // Copy Tone B -> A (CC #15 >= 64)
        send_midi_ev(s, {0xB0, 15, 127});
        assert(s.store.ch[0].color_pct == -100);

        // Mute / Save / Global Settings CC
        send_midi_ev(s, {0xB0, 12, 127});
        assert(s.muted);
        send_midi_ev(s, {0xB0, 12, 0});
        assert(!s.muted);
        send_midi_ev(s, {0xB0, 90, 77});   // Master volume = 77
        assert(mock_settings[RESONA_SETTING_VOLUME] == 77);

        // 2. MIDI チャンネルフィルタ（CH 3 に設定）
        send_midi_ev(s, {0xB0, 97, 3});    // MIDI CH = 3
        assert(s.midi_channel == 3);
        const auto prev_delay = s.store.ch[1].delay_pct;
        send_midi_ev(s, {0xB0, 45, 10});   // MIDI ch 1 -> 無視されるべき
        assert(s.store.ch[1].delay_pct == prev_delay);
        send_midi_ev(s, {0xB2, 45, 10});   // MIDI ch 3 (status 0xB2) -> 受理
        assert(s.store.ch[1].delay_pct != prev_delay);
        send_midi_ev(s, {0xB2, 97, 0});    // OMNI に戻す
        assert(s.midi_channel == 0);

        // 3. カスタム SysEx: GET_STATE (0x01) と 7-bit デコード検証 (protocol v3: 91 B)
        clear_midi_trace();
        send_midi_ev(s, {0xF0, 0x7D, 0x4C, 0x41, 0x01, 0xF7}, RESONA_MIDI_BLE);
        assert(sent_midi.size() == 1 && sent_midi_ports[0] == RESONA_MIDI_BLE);
        const auto &rsp = sent_midi[0];
        assert(rsp.size() > 10 && rsp[0] == 0xF0 && rsp[1] == 0x7D && rsp[2] == 0x4C && rsp[3] == 0x41 && rsp[4] == 0x11 && rsp.back() == 0xF7);
        uint8_t dec[112]{};
        const size_t dec_len = unpack7_decode(&rsp[5], rsp.size() - 6, dec, sizeof(dec));
        assert(dec_len == 91);
        assert(dec[0] == 3 && dec[2] == 28u && (dec[3] & 0x04u) == 0u && dec[60] == 77);
        assert(dec[69] == 1 && dec[70] == 34 && dec[75] == 26);
        const uint32_t nam_mask = dec[50] | (dec[51] << 8) | (dec[52] << 16) | (dec[53] << 24);
        const uint32_t ir_mask = dec[54] | (dec[55] << 8) | (dec[56] << 16) | (dec[57] << 24);
        assert(nam_mask == ((1u << 10) | (1u << 28)));
        assert(ir_mask == ((1u << 5) | (1u << 28)));

        // 4. 直接スロット選択で CustomBassAmp(slot 10) & MyVintage412(slot 5) 切替
        send_midi_ev(s, {0xB0, 30, 10});   // CH A -> slot 10 (CustomBassAmp) + ON
        send_midi_ev(s, {0xB0, 11, 5});    // Shared Cab -> slot 5 (MyVintage412) + ON
        assert(s.store.ch[0].amp == 10u && s.store.ch[0].amp_enabled == 1u);
        assert(s.store.cab_slot == 5u && s.store.cab_enabled == 1u);
        push_pre_params(&s, 0u);
        push_post_params(&s);
        // "Bass" 含む NAM で Pre EQ バイパス (param 2 == 1.0f)、"Vintage" 含む Cab で -12dB 補正 (param 3 == 2.0f)
        assert((values[{s.h_pre[0], 2}] == 1.0f));
        assert((values[{s.h_post, 3}] == 2.0f));

        // 5. カスタム SysEx: SET_EXACT_PARAM (0x03) -> ID 2 (CH A input = -135 tenths-dB = -13.5 dB)
        const uint16_t raw_neg135 = static_cast<uint16_t>(static_cast<int16_t>(-135)) & 0x3FFFu;
        send_midi_ev(s, {0xF0, 0x7D, 0x4C, 0x41, 0x03, 2,
                         static_cast<uint8_t>(raw_neg135 & 0x7Fu),
                         static_cast<uint8_t>((raw_neg135 >> 7) & 0x7Fu), 0xF7});
        assert(s.store.ch[0].input_tenths == -135);

        // 6. カスタム SysEx: SET_GLOBAL_EQ (0x04)
        uint8_t geq_raw[8] = {0u, 35u, 25u, 30u, 32u, 28u, 27u, 1u};
        uint8_t geq_p7[16]{};
        const size_t geq_n = pack7_encode(geq_raw, sizeof(geq_raw), geq_p7);
        std::vector<uint8_t> geq_msg = {0xF0, 0x7D, 0x4C, 0x41, 0x04};
        geq_msg.insert(geq_msg.end(), geq_p7, geq_p7 + geq_n);
        geq_msg.push_back(0xF7);
        resona_app_event geq_ev{};
        geq_ev.kind = RESONA_APP_EV_MIDI;
        geq_ev.u.midi.port = RESONA_MIDI_USB;
        geq_ev.u.midi.data = geq_msg.data();
        geq_ev.u.midi.len = static_cast<uint32_t>(geq_msg.size());
        event(&s, &geq_ev);
        assert(mock_geq_en == 0u && mock_geq_bands[0] == 5 && mock_geq_bands[1] == -5 && mock_geq_level == 3);

        // 7. MIDI CC #16 による GainMatch 起動 (A基準=64, B基準=127) と raw[7] 状態反映
        s.in_level = 5;
        send_midi_ev(s, {0xB0, 16, 127});  // MATCH A TO B (target=0)
        assert(s.match_phase == MatchPhase::WaitA && s.match_target_ch == 0u);
        clear_midi_trace();
        send_midi_ev(s, {0xF0, 0x7D, 0x4C, 0x41, 0x01, 0xF7});
        uint8_t dec2[112]{};
        unpack7_decode(&sent_midi[0][5], sent_midi[0].size() - 6, dec2, sizeof(dec2));
        assert((dec2[7] & 0x0Fu) == static_cast<uint8_t>(MatchPhase::WaitA) && ((dec2[7] >> 4) & 1u) == 0u);
        for (int i = 0; i < 260 && s.match_phase != MatchPhase::Done; ++i) frame(&s, 32);
        assert(s.match_phase == MatchPhase::Done && saw_param(s.h_post, 17, 6.0f));

        use_model_catalog = false;
    }
    {
        // v0.9.3: 16-Preset Management (Body Menu, MIDI CC 17/18, SysEx 0x06..0x09/0x12)
        // & 1s Channel Switch Banner + Same-Amp CH B White LED
        std::memset(storage, 0, sizeof(storage));
        stored_bytes = 0u;
        AppState s{};
        setup(s, p, true);
        update_physical_led(&s);

        // setup(..., same=true) sets ch[0].amp == ch[1].amp == 0, starts on CH A
        const AccentColorInfo c0 = kAccentPalette[s.store.nam_color[0] % kAccentCount];
        assert(s.store.active_ch == 0u);
        assert(!is_same_amp_ch_b(&s));
        assert(last_rgb.red == c0.r && last_rgb.green == c0.g && last_rgb.blue == c0.b);
        assert(s.ch_banner_until_ms == 0u);

        // Switch to CH B (same amp -> White LED + 1000ms banner immediately)
        customize(s, RESONA_EVENT_CLICK);
        assert(s.store.active_ch == 1u);
        assert(is_same_amp_ch_b(&s));
        assert(last_rgb.red == 255u && last_rgb.green == 255u && last_rgb.blue == 255u);
        assert(s.ch_banner_until_ms == s.now_ms + kChBannerMs);

        // Stays up before 1000ms, expires at 1000ms
        frame(&s, 950u);
        assert(s.ch_banner_until_ms > s.now_ms);
        frame(&s, 60u);
        assert(s.ch_banner_until_ms == 0u);

        // Switch back to CH A -> slot 0 LED + banner, dismissed immediately on knob turn
        customize(s, RESONA_EVENT_CLICK);
        assert(s.store.active_ch == 0u);
        assert(last_rgb.red == c0.r && last_rgb.green == c0.g && last_rgb.blue == c0.b);
        assert(s.ch_banner_until_ms > s.now_ms);
        selector(s, RESONA_EVENT_TURN, 1);
        assert(s.ch_banner_until_ms == 0u);

        // Different amp on CH A (slot 2) vs CH B (slot 0) -> FadeOut then CH B uses slot 0 color
        send_midi_ev(s, {0xB0, 30, 2});
        customize(s, RESONA_EVENT_CLICK);
        frame(&s, 25u);
        assert(s.store.active_ch == 1u);
        assert(!is_same_amp_ch_b(&s));
        assert(last_rgb.red == c0.r && last_rgb.green == c0.g && last_rgb.blue == c0.b);
        assert(s.ch_banner_until_ms > s.now_ms);
        // Changing inactive CH A amp via MIDI dynamically turns active CH B LED white when matched
        send_midi_ev(s, {0xB0, 30, 0});
        assert(is_same_amp_ch_b(&s));
        assert(last_rgb.red == 255u && last_rgb.green == 255u && last_rgb.blue == 255u);

        // Presets preserve common config (EQ) and nam_color when loading 2ch tone
        s.store.config.eq[0] = 140;
        s.store.nam_color[0] = 3u;
        s.store.ch[0].input_tenths = -6;
        s.store.cab_slot = 22u;
        s.store.cab_enabled = 0u;
        send_midi_ev(s, {0xB0, 18, 1});  // CC 18 Save slot index 1 (P02)
        assert(s.presets.slots[1].valid == 1u && s.presets.active_preset == 1u);

        // Modify live tone & common EQ, then load P01 (slot 0) via body PRESETS menu
        s.store.ch[0].amp = 3u;
        s.store.ch[0].input_tenths = 50;
        s.store.cab_slot = 0u;
        s.store.cab_enabled = 1u;
        s.store.config.eq[0] = 200;
        customize(s, RESONA_EVENT_LONG);
        assert(s.in_menu && s.menu_row == MENU_PRESETS);
        selector(s, RESONA_EVENT_CLICK);  // open PRESETS page
        assert(s.config_page == ConfigPage::Presets && s.preset_cursor == 1u);
        selector(s, RESONA_EVENT_TURN, -1); // move to P01
        selector(s, RESONA_EVENT_CLICK);    // load P01 & exit menu
        assert(!s.in_menu && s.presets.active_preset == 0u);
        assert(s.store.ch[0].amp == kDefaultAmpSlot && s.store.cab_slot == kDefaultCabSlot && s.store.cab_enabled == 1u);
        assert(s.store.config.eq[0] == 200 && s.store.nam_color[0] == 3u);

        // MIDI CC 17 recalls P02 (including cab_slot 22 & cab_enabled 0)
        send_midi_ev(s, {0xB0, 17, 1});
        assert(s.presets.active_preset == 1u && s.store.ch[0].input_tenths == -6);
        assert(s.store.cab_slot == 22u && s.store.cab_enabled == 0u);

        // SysEx 0x07 SAVE_PRESET_NAMED ("LEAD DRIVE" -> slot 3) -> replies 0x11 state & 0x12 preset list
        clear_midi_trace();
        send_midi_ev(s, {0xF0, 0x7D, 0x4C, 0x41, 0x07, 3, 'L','E','A','D',' ','D','R','I','V','E', 0xF7});
        assert(s.presets.slots[3].valid == 1u && s.presets.active_preset == 3u);
        assert(saw_sent_midi(RESONA_MIDI_USB, {0xB0, 18, 3}) && saw_sent_midi(RESONA_MIDI_UART, {0xB0, 18, 3}));
        const int idx_st = find_sysex_reply(RESONA_MIDI_BLE, 0x11);
        const int idx_pl = find_sysex_reply(RESONA_MIDI_BLE, 0x12);
        assert(idx_st >= 0 && idx_pl >= 0);
        uint8_t st_dec[96]{};
        unpack7_decode(&sent_midi[idx_st][5], sent_midi[idx_st].size() - 6, st_dec, sizeof(st_dec));
        assert(st_dec[17] == 3u);
        uint8_t pl_dec[270]{};
        const size_t pl_len = unpack7_decode(&sent_midi[idx_pl][5], sent_midi[idx_pl].size() - 6, pl_dec, sizeof(pl_dec));
        assert(pl_len == 257u && pl_dec[0] == 3u);
        const uint8_t *slot3 = &pl_dec[1u + 3u * 16u];
        assert((slot3[0] & 1u) == 1u && std::memcmp(&slot3[4], "LEAD DRIVE", 10) == 0);

        // Reboot persistence check for presets
        AppState s_reboot{};
        setup(s_reboot, p, false);
        assert(s_reboot.presets.active_preset == 3u && s_reboot.presets.slots[3].valid == 1u);
        assert(std::memcmp(s_reboot.presets.slots[3].name, "LEAD DRIVE", 10) == 0);

        // SysEx 0x09 DELETE_PRESET (slot 3) & verify empty slot 15 cannot be loaded
        send_midi_ev(s, {0xF0, 0x7D, 0x4C, 0x41, 0x09, 3, 0xF7});
        assert(s.presets.slots[3].valid == 0u);
        const uint8_t before_ap = s.presets.active_preset;
        send_midi_ev(s, {0xF0, 0x7D, 0x4C, 0x41, 0x08, 15, 0xF7});
        assert(s.presets.active_preset == before_ap);
    }
    {
        // Gain Match live unmute, out_level recommendation, SysEx fields, and preset-load clear
        std::memset(storage, 0, sizeof(storage));
        stored_bytes = 0u;
        AppState s{};
        setup(s, p, true);
        s.config_post = true;
        s.store.ch[0].out_permille = 800u;  // 0.0 dB
        s.store.ch[1].out_permille = 800u;  // 0.0 dB
        s.store.config.bypass = 1u;
        save_preset(&s, 0u, "CLEAN/LEAD", 10u);

        // Open SETTINGS -> CONFIG AUDIO=BYPASS -> GAIN MATCH
        customize(s, RESONA_EVENT_LONG);
        assert((s.in_menu && values[{s.h_post, 4u}] == 1.0f));
        assert(route_exists(routes, RESONA_EFFECT_GUITAR, RESONA_EFFECT_OUTPUT));
        selector(s, RESONA_EVENT_TURN, MENU_GAIN_MATCH - s.menu_row);
        selector(s, RESONA_EVENT_CLICK);
        assert(s.config_page == ConfigPage::Match);

        // Start MATCH B TO A: unmutes Post and removes dry bypass while measuring
        clear_trace();
        selector(s, RESONA_EVENT_CLICK);
        assert(s.match_phase == MatchPhase::WaitA);
        assert((values[{s.h_post, 4u}] == 0.0f));
        assert(!route_exists(routes, RESONA_EFFECT_GUITAR, RESONA_EFFECT_OUTPUT));

        // Phase A (WaitA -> SampleA with out_level=7)
        s.in_level = 4u;
        s.out_level = 7u;
        for (int i = 0; i < 140 && s.match_phase != MatchPhase::WaitB; ++i) frame(&s, 32);
        assert(s.match_phase == MatchPhase::WaitB);

        // Phase B (WaitB -> SampleB with out_level=4 -> Done)
        s.out_level = 4u;
        for (int i = 0; i < 140 && s.match_phase != MatchPhase::Done; ++i) frame(&s, 32);
        assert(s.match_phase == MatchPhase::Done);
        assert(s.match_result_view);
        assert(s.match_trim_active);
        assert(s.match_rec_valid && s.match_rec_ch == 1u);
        assert(s.match_rec_delta_half == 36);  // (7 - 4) * 6.0 dB = +18.0 dB -> 36 half-dB
        assert(s.match_rec_permille == db_to_output_permille(18.0f));
        assert(s.store.ch[1].out_permille == 800u);  // Box knob itself is not mutated directly
        // Accidental turn does not dismiss dedicated result screen
        selector(s, RESONA_EVENT_TURN, 1);
        assert(s.match_result_view);
        // Menu mute & bypass restored after stop_match
        assert((values[{s.h_post, 4u}] == 1.0f));
        assert(route_exists(routes, RESONA_EFFECT_GUITAR, RESONA_EFFECT_OUTPUT));

        // SysEx STATE_SNAPSHOT v2 reflects trim_active (0x20), rec_valid (0x40), and raw[28..29] = rec_permille
        clear_midi_trace();
        send_midi_ev(s, {0xF0, 0x7D, 0x4C, 0x41, 0x01, 0xF7});
        assert(sent_midi.size() == 1 && sent_midi[0][4] == 0x11);
        uint8_t dec[112]{};
        unpack7_decode(&sent_midi[0][5], sent_midi[0].size() - 6, dec, sizeof(dec));
        assert(dec[0] == 3u);
        assert((dec[7] & 0x0Fu) == static_cast<uint8_t>(MatchPhase::Done));
        assert((dec[7] & 0x20u) != 0u && (dec[7] & 0x40u) != 0u);
        const uint16_t rx_rec = static_cast<uint16_t>(dec[28]) | (static_cast<uint16_t>(dec[29]) << 8);
        assert(rx_rec == s.match_rec_permille);

        // FSW click (SET OUT): clears live trim, exits config, switches to target CH B, focuses OUTPUT with toast
        clear_trace();
        customize(s, RESONA_EVENT_CLICK);
        assert(!s.in_menu && !s.match_result_view);
        assert(saw_param(s.h_post, kPostMatchCommand, 4.0f));
        assert(!s.match_trim_active && !s.match_rec_valid && s.match_phase == MatchPhase::Ready);
        assert(s.store.active_ch == 1u && s.focus == FOC_OUTPUT);
        assert(std::strncmp(s.toast, "SET CH B OUT", 12) == 0);

        // Re-open menu, run & verify preset recall clears live match trim and recommendation
        customize(s, RESONA_EVENT_LONG);
        selector(s, RESONA_EVENT_TURN, MENU_GAIN_MATCH - s.menu_row);
        selector(s, RESONA_EVENT_CLICK);
        selector(s, RESONA_EVENT_CLICK);
        s.out_level = 7u;
        for (int i = 0; i < 140 && s.match_phase != MatchPhase::WaitB; ++i) frame(&s, 32);
        s.out_level = 4u;
        for (int i = 0; i < 140 && s.match_phase != MatchPhase::Done; ++i) frame(&s, 32);
        assert(s.match_trim_active && s.match_rec_valid);
        clear_trace();
        assert(load_preset(&s, 0u));
        assert(saw_param(s.h_post, kPostMatchCommand, 4.0f));
        assert(!s.match_trim_active && !s.match_rec_valid && s.match_phase == MatchPhase::Ready && !s.match_result_view);
    }
    {
        // Enc2 速度連動エンコーダ加速 & 切り返し微調整リセット検証
        AppState s{};
        setup(s, p, true);
        s.config_post = true;
        uint32_t t = 1000u;

        // 1. ゆっくり回転 (200 ms 間隔): Fine ステップ
        s.focus = FOC_INPUT;
        s.store.ch[0].input_tenths = 0;
        customize(s, RESONA_EVENT_TURN, 1, t);
        assert(s.store.ch[0].input_tenths == 1);  // +0.1 dB

        s.focus = FOC_OUTPUT;
        s.store.ch[0].out_permille = 800u;  // 0.0 dB
        customize(s, RESONA_EVENT_TURN, 1, t += 200u);
        assert(s.store.ch[0].out_permille == 801u);  // +帯域: +1 permille (~+0.12 dB)
        customize(s, RESONA_EVENT_TURN, -1, t += 200u);
        assert(s.store.ch[0].out_permille == 800u);  // 方向反転で Fine
        customize(s, RESONA_EVENT_TURN, -1, t += 200u);
        assert(s.store.ch[0].out_permille == 797u);  // -帯域: -3 permille (~-0.12 dB)

        s.focus = FOC_GATE;
        s.store.ch[0].gate_tenths = 0;
        customize(s, RESONA_EVENT_TURN, 1, t += 200u);
        assert(s.store.ch[0].gate_tenths == 5);  // +0.5 dB

        s.focus = FOC_COLOR;
        s.store.ch[0].color_pct = 0;
        customize(s, RESONA_EVENT_TURN, 1, t += 200u);
        assert(s.store.ch[0].color_pct == 1);  // +1%

        s.focus = FOC_DELAY;
        s.store.ch[0].delay_pct = 0u;
        customize(s, RESONA_EVENT_TURN, 1, t += 200u);
        assert(s.store.ch[0].delay_pct == 1u);  // +1%

        // 2. 連続高速回転 (25 ms 間隔) -> 加速、直後の逆転 -> 即 Fine リセット
        s.focus = FOC_INPUT;
        s.store.ch[0].input_tenths = 0;
        customize(s, RESONA_EVENT_TURN, 1, t += 200u);  // +1 -> 1 (Fine)
        customize(s, RESONA_EVENT_TURN, 1, t += 25u);   // +5 -> 6 (Normal)
        customize(s, RESONA_EVENT_TURN, 1, t += 25u);   // +10 -> 16 (Fast)
        customize(s, RESONA_EVENT_TURN, 1, t += 25u);   // +10 -> 26 (Fast, streak 2->3)
        customize(s, RESONA_EVENT_TURN, 1, t += 25u);   // +25 -> 51 (Turbo, streak >=3)
        assert(s.store.ch[0].input_tenths == 51);
        // 高速回転の直後に逆回転 1 クリック -> 即 Fine (-1)
        customize(s, RESONA_EVENT_TURN, -1, t += 25u);
        assert(s.store.ch[0].input_tenths == 50);

        // 3. AMP / CAB は複数デテントや高速回転でも 1 クリック 1 モデル固定
        s.focus = FOC_AMP;
        s.store.ch[0].amp = 0u;
        s.store.ch[0].amp_enabled = 1u;
        customize(s, RESONA_EVENT_TURN, 4, t += 25u);
        assert(s.store.ch[0].amp == 4u && s.store.ch[0].amp_enabled == 1u);
        s.focus = FOC_CAB;
        s.store.cab_slot = 0u;
        s.store.cab_enabled = 1u;
        customize(s, RESONA_EVENT_TURN, 3, t += 25u);
        assert(s.store.cab_slot == 3u && s.store.cab_enabled == 1u);

        // 4. EQ 画面でのゆっくり回転 vs 高速回転
        customize(s, RESONA_EVENT_LONG);
        selector(s, RESONA_EVENT_TURN, MENU_EQ_EDIT - s.menu_row);
        selector(s, RESONA_EVENT_CLICK);
        assert(s.config_page == ConfigPage::Eq);
        s.eq_row = 1u;  // LOW GAIN (0.5 dB 単位)
        s.store.config.eq[1] = 0;
        customize(s, RESONA_EVENT_TURN, 1, t += 200u);  // Fine: +1
        assert(s.store.config.eq[1] == 1);
        customize(s, RESONA_EVENT_TURN, 1, t += 25u);   // Normal: +2 -> 3
        customize(s, RESONA_EVENT_TURN, 1, t += 25u);   // Fast: +4 -> 7
        assert(s.store.config.eq[1] == 7);
    }
    {
        // MIDI 出力 (CC送信)・MIDI Thru (ON/OFF 設定・非ループバック)・複数ポート同時同期検証
        std::memset(storage, 0, sizeof(storage));
        stored_bytes = 0u;
        AppState s{};
        setup(s, p, true);  // CH A & CH B same amp (BuzzHigain)
        s.config_post = true;
        s.midi_channel = 0;

        // 1. 本体ノブ調整・CH切替・CAB・MUTE・EQで USB/BLE/UART 全ポートに CC 出力される
        clear_midi_trace();
        s.focus = FOC_INPUT;
        s.store.ch[0].input_tenths = 0;
        customize(s, RESONA_EVENT_TURN, 1, 1000u);  // -> +1 tenth-dB -> CC 32 val=85
        for (uint32_t port : kMidiPorts) assert(saw_sent_midi(port, {0xB0, 32, 85}));

        clear_midi_trace();
        customize(s, RESONA_EVENT_CLICK);  // Same-amp CH A -> CH B -> CC 10 val=127
        assert(s.store.active_ch == 1u);
        for (uint32_t port : kMidiPorts) assert(saw_sent_midi(port, {0xB0, 10, 127}));

        clear_midi_trace();
        s.focus = FOC_CAB;
        reset_focused_control(&s);  // CAB ON -> OFF -> CC 27 val=0, CC 11 val=30
        assert(s.store.cab_enabled == 0u);
        for (uint32_t port : kMidiPorts) {
            assert(saw_sent_midi(port, {0xB0, 27, 0}));
            assert(saw_sent_midi(port, {0xB0, 11, 30}));
        }
        clear_midi_trace();
        reset_focused_control(&s);  // CAB OFF -> ON (slot preserved) -> CC 27 val=127, CC 11 val=cab_slot
        assert(s.store.cab_enabled == 1u);
        for (uint32_t port : kMidiPorts) {
            assert(saw_sent_midi(port, {0xB0, 27, 127}));
            assert(saw_sent_midi(port, {0xB0, 11, s.store.cab_slot}));
        }

        clear_midi_trace();
        toggle_mute(&s);  // CC 12 val=127
        for (uint32_t port : kMidiPorts) assert(saw_sent_midi(port, {0xB0, 12, 127}));
        toggle_mute(&s);

        clear_midi_trace();
        s.midi_channel = 4;  // CH 4 -> status 0xB3
        push_eq_value(&s, 1u, 12);  // LOW dB +6.0dB -> CC 52 val=95
        for (uint32_t port : kMidiPorts) assert(saw_sent_midi(port, {0xB3, 52, 95}));

        // 2. MIDI Thru: 初期状態は OFF -> 他ポートへ転送されない
        assert(s.store.midi_thru == 0u);
        clear_midi_trace();
        send_midi_ev(s, {0x95, 60, 100}, RESONA_MIDI_USB);  // ch 6 NoteOn
        assert(sent_midi.empty());

        // SETTINGS メニューの MENU_MIDI_THRU で ON にすると CC 19 (127) を送信する
        clear_midi_trace();
        customize(s, RESONA_EVENT_LONG);
        selector(s, RESONA_EVENT_TURN, MENU_MIDI_THRU - s.menu_row);
        selector(s, RESONA_EVENT_CLICK);
        assert(s.store.midi_thru == 1u);
        for (uint32_t port : kMidiPorts) assert(saw_sent_midi(port, {0xB3, 19, 127}));
        customize(s, RESONA_EVENT_LONG);  // Close SETTINGS

        // MIDI Thru ON: USB で受けたメッセージは別チャンネルでも BLE & UART のみへ転送、USB には返らない
        clear_midi_trace();
        send_midi_ev(s, {0x95, 64, 110}, RESONA_MIDI_USB);
        assert(saw_sent_midi(RESONA_MIDI_BLE, {0x95, 64, 110}));
        assert(saw_sent_midi(RESONA_MIDI_UART, {0x95, 64, 110}));
        assert(!saw_sent_midi(RESONA_MIDI_USB, {0x95, 64, 110}));

        // 標準 MIDI CC 受信時、他ポートには生 CC のみ Thru 転送され、合成 CC の二重送信はない
        clear_midi_trace();
        send_midi_ev(s, {0xB3, 42, 85}, RESONA_MIDI_USB);  // CH B INPUT=0.0dB
        assert(sent_midi.size() == 2u);
        assert(saw_sent_midi(RESONA_MIDI_BLE, {0xB3, 42, 85}));
        assert(saw_sent_midi(RESONA_MIDI_UART, {0xB3, 42, 85}));
        assert(s.store.ch[1].input_tenths == 0);

        // MIDI Thru ON でも SysEx (GET_STATE) は送信元ポートへの返信のみで他ポートへは流れない
        clear_midi_trace();
        send_midi_ev(s, {0xF0, 0x7D, 0x4C, 0x41, 0x01, 0xF7}, RESONA_MIDI_USB);
        assert(sent_midi.size() == 1u && sent_midi_ports[0] == RESONA_MIDI_USB);

        // 3. 複数ポート同時同期 (USB + BLE) & raw[1] & 0x80 (midi_thru) & 永続保存確認
        send_midi_ev(s, {0xF0, 0x7D, 0x4C, 0x41, 0x01, 0xF7}, RESONA_MIDI_BLE);
        clear_midi_trace();
        s.focus = FOC_COLOR;
        customize(s, RESONA_EVENT_TURN, 1, 2000u);  // CC 44 出力 + midi_state_dirty
        s.now_ms += 60u;
        resona_app_event poll_ev{};
        poll_ev.kind = RESONA_APP_EV_TIMER;
        poll_ev.u.timer.id = kTimerPoll;
        clear_midi_trace();
        event(&s, &poll_ev);  // 50ms 経過 -> USB と BLE の両方へ STATE_SNAPSHOT を配信
        const int u_st = find_sysex_reply(RESONA_MIDI_USB, 0x11);
        const int b_st = find_sysex_reply(RESONA_MIDI_BLE, 0x11);
        const int r_st = find_sysex_reply(RESONA_MIDI_UART, 0x11);
        assert(u_st >= 0 && b_st >= 0 && r_st < 0);
        uint8_t dec_u[112]{};
        unpack7_decode(&sent_midi[u_st][5], sent_midi[u_st].size() - 6, dec_u, sizeof(dec_u));
        assert((dec_u[1] & 0x80u) != 0u);  // midi_thru = ON

        // CC 19 (0) -> OFF, SysEx id=36 val=1 -> ON, ダブルクリック保存後に再起動復元確認
        send_midi_ev(s, {0xB3, 19, 0}, RESONA_MIDI_USB);
        assert(s.store.midi_thru == 0u);
        send_midi_ev(s, {0xF0, 0x7D, 0x4C, 0x41, 0x03, 36, 1, 0, 0xF7}, RESONA_MIDI_USB);
        assert(s.store.midi_thru == 1u);
        selector(s, RESONA_EVENT_DOUBLE);  // SAVE CH A + B
        AppState s_thru_reboot{};
        setup(s_thru_reboot, p, false);
        assert(s_thru_reboot.store.midi_thru == 1u);
        s.midi_channel = 0;
    }
    {
        // 全30スロット有効モデル巡回選択 + KNOBクリック即時ON/OFF + 5色パレット & CHカラー優先ルール
        std::memset(storage, 0, sizeof(storage));
        stored_bytes = 0u;
        use_model_catalog = true;
        AppState s{};
        setup(s, p, true, true);
        assert(s.nam_avail_count == 2u && s.nam_avail[0] == 10u && s.nam_avail[1] == 28u);
        assert(s.ir_avail_count == 2u && s.ir_avail[0] == 5u && s.ir_avail[1] == 28u);

        // 1. FSW 回転で全有効 NAM / IR スロット（空スロットスキップ）を巡回できる
        s.store.ch[0].amp = 28u;
        s.store.ch[0].amp_enabled = 1u;
        s.focus = FOC_AMP;
        customize(s, RESONA_EVENT_TURN, 1);
        assert(s.store.ch[0].amp == 10u && s.store.ch[0].amp_enabled == 1u);
        customize(s, RESONA_EVENT_TURN, 1);
        assert(s.store.ch[0].amp == 28u);
        s.focus = FOC_CAB;
        s.store.cab_slot = 28u;
        s.store.cab_enabled = 1u;
        customize(s, RESONA_EVENT_TURN, -1);
        assert(s.store.cab_slot == 5u && s.store.cab_enabled == 1u);

        // 2. KNOB クリックで即座に AMP ON -> OFF -> ON（元スロット保持、音声直結・即時復帰）
        const auto kept_nam = s.h_nam;
        s.focus = FOC_AMP;
        selector(s, RESONA_EVENT_CLICK);
        assert(s.store.ch[0].amp_enabled == 0u && s.store.ch[0].amp == 28u);
        assert(s.h_nam == kept_nam && !running[kept_nam]);
        assert(route_exists(routes, s.h_pre[0], s.h_fader[0]) || route_exists(routes, s.h_pre[0], s.h_cab));
        selector(s, RESONA_EVENT_CLICK);
        assert(s.store.ch[0].amp_enabled == 1u && s.store.ch[0].amp == 28u);
        assert(s.h_nam == kept_nam && running[kept_nam]);

        // 3. AMP ON (CH A) <-> AMP OFF (CH B) の切替
        s.store.ch[1].amp_enabled = 0u;
        s.store.ch[1].amp = 28u;
        customize(s, RESONA_EVENT_CLICK);
        frame(&s, kChannelSwitchHoldMs + 5u);
        assert(s.store.active_ch == 1u && !running[s.h_nam]);
        customize(s, RESONA_EVENT_CLICK);
        frame(&s, kChannelSwitchHoldMs + 5u);
        assert(s.store.active_ch == 0u && running[s.h_nam]);

        // 4. 5色アクセント・CH別色設定・スロット色変更 & リセット
        s.store.ch[0].amp = 28u; s.store.ch[0].amp_enabled = 1u;
        s.store.ch[1].amp = 28u; s.store.ch[1].amp_enabled = 1u;
        rebuild_audio_engine(&s, false);
        assert(s.store.ch_color[0] == ACCENT_AUTO && s.store.ch_color[1] == ACCENT_AUTO);
        // AUTO + 同モデル -> CH B は白色
        customize(s, RESONA_EVENT_CLICK);
        assert(s.store.active_ch == 1u && is_same_amp_ch_b(&s));
        assert(last_rgb.red == 255u && last_rgb.green == 255u && last_rgb.blue == 255u);

        // コンフィグメニューから CH B COLOR を明示設定 -> 同モデルでもユーザー色が優先される
        customize(s, RESONA_EVENT_LONG);
        selector(s, RESONA_EVENT_TURN, MENU_CH_B_COLOR - s.menu_row);
        selector(s, RESONA_EVENT_CLICK);  // AUTO -> RED (1)
        selector(s, RESONA_EVENT_CLICK);  // RED -> BLUE (2)
        assert(s.store.ch_color[1] == ACCENT_BLUE);
        assert(!is_same_amp_ch_b(&s));
        assert(last_rgb.red == kAccentPalette[1].r && last_rgb.green == kAccentPalette[1].g && last_rgb.blue == kAccentPalette[1].b);
        customize(s, RESONA_EVENT_LONG);

        // CC 29 = 0 で AUTO に戻すと再び白になる
        send_midi_ev(s, {0xB0, 29, 0});
        assert(s.store.ch_color[1] == ACCENT_AUTO && is_same_amp_ch_b(&s));
        assert(last_rgb.red == 255u && last_rgb.green == 255u && last_rgb.blue == 255u);

        // CH A で SysEx SET_NAM_COLOR (0x0A) によるスロット色変更と 0x7F リセット
        customize(s, RESONA_EVENT_CLICK);
        frame(&s, kChannelSwitchHoldMs + 5u);
        assert(s.store.active_ch == 0u);
        send_midi_ev(s, {0xF0, 0x7D, 0x4C, 0x41, 0x0A, 28, 4, 0xF7}, RESONA_MIDI_USB);  // slot 28 -> PURPLE (4)
        assert(s.store.nam_color[28] == 4u);
        assert(last_rgb.red == kAccentPalette[4].r && last_rgb.green == kAccentPalette[4].g && last_rgb.blue == kAccentPalette[4].b);
        send_midi_ev(s, {0xF0, 0x7D, 0x4C, 0x41, 0x0A, 0x7F, 0xF7}, RESONA_MIDI_USB);  // 全リセット
        assert(s.store.nam_color[28] == kDefaultSlotColors[28]);

        // 5. Key Lock (メイン画面で KNOB 長押し ON/OFF 切替、ロック中の KNOB/FSW 回転・KNOB 単押し遮断)
        s.focus = FOC_INPUT;
        const int16_t locked_in_before = s.store.ch[0].input_tenths;
        const uint8_t locked_amp_en_before = s.store.ch[0].amp_enabled;
        selector(s, RESONA_EVENT_LONG);  // Key Lock ON
        assert(s.key_locked && std::string(s.toast) == "Key Locked" && s.toast_warn);

        // ロック中に KNOB 回転 -> focus 変化せず Key Locked 表示
        s.toast[0] = '\0';
        s.toast_until_ms = 0u;
        selector(s, RESONA_EVENT_TURN, 1);
        assert(s.focus == FOC_INPUT && std::string(s.toast) == "Key Locked" && s.toast_warn);

        // ロック中に KNOB 単押し・ダブルクリック -> 値変化せず Key Locked 表示
        s.toast[0] = '\0';
        selector(s, RESONA_EVENT_CLICK);
        assert(s.store.ch[0].input_tenths == locked_in_before && std::string(s.toast) == "Key Locked");
        s.focus = FOC_AMP;  // internal check only
        s.toast[0] = '\0';
        selector(s, RESONA_EVENT_CLICK);
        assert(s.store.ch[0].amp_enabled == locked_amp_en_before && std::string(s.toast) == "Key Locked");

        // ロック中に FSW 回転 -> モデル/値変化せず Key Locked 表示
        s.focus = FOC_INPUT;
        s.toast[0] = '\0';
        customize(s, RESONA_EVENT_TURN, 2);
        assert(s.store.ch[0].input_tenths == locked_in_before && std::string(s.toast) == "Key Locked");

        // FSW 単押しのチャンネル切替 (CH A <-> CH B) はロック中でも許可
        customize(s, RESONA_EVENT_CLICK);
        frame(&s, kChannelSwitchHoldMs + 5u);
        assert(s.store.active_ch == 1u);
        customize(s, RESONA_EVENT_CLICK);
        frame(&s, kChannelSwitchHoldMs + 5u);
        assert(s.store.active_ch == 0u);

        // KNOB 長押しで解除 -> 操作可能に戻る
        selector(s, RESONA_EVENT_LONG);
        assert(!s.key_locked && std::string(s.toast) == "Key Unlocked" && !s.toast_warn);
        selector(s, RESONA_EVENT_TURN, 1);
        assert(s.focus == FOC_OUTPUT);

        use_model_catalog = false;
    }
    assert(reboots == 0);
}
