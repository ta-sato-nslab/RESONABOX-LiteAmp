#include <cassert>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <map>
#include "../src/app.cpp"

namespace {
unsigned char storage[512];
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
uint32_t graph_ticks = 400, effect_ticks = 100;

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
int entry_count() { return 1; }
int entry_info(uint32_t i, resona_entry_info *out) {
    assert(i == 0);
    *out = {};
    out->kind = RESONA_ENTRY_PACK;
    out->id = (RESONA_ENTRY_PACK << 8) | 1;
    std::strcpy(out->name, "Unused fixture");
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
    return p;
}
void customize(AppState &s, uint32_t kind, int value = 0) {
    resona_app_event ev{};
    ev.kind = RESONA_APP_EV_INPUT;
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
    return a.amp == b.amp && a.gate_tenths == b.gate_tenths &&
        a.input_half == b.input_half && a.out_norm == b.out_norm &&
        a.color_pct == b.color_pct && a.delay_pct == b.delay_pct;
}
void clear_trace() { params.clear(); commits.clear(); commit_values.clear(); destroyed.clear(); }
void setup(AppState &s, resona_platform &p, bool same, bool two_nams = false, uint32_t ticks = 400) {
    live_nams.clear();
    running.clear();
    allow_second_nam = two_nams;
    graph_ticks = ticks;
    assert(init(&s, &p) == 0 && s.graph_ready);
    s.store.active_ch = 0;
    s.store.ch[0].amp = 0;
    s.store.ch[1].amp = same ? 0 : 1;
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
            assert(values.at({pre, 1}) == cp.input_half * 0.5f);
            assert(values.at({post, 0}) == cp.color_pct);
            assert(values.at({post, 1}) == cp.delay_pct);
            assert(values.at({post, 2}) == output_norm_to_db(cp.out_norm));
            assert(commits.empty() && destroyed.empty() && next_handle == initial_next_handle);
            assert(graph_begins == initial_begins && s.channel_switch == ChannelSwitch::Idle);
            assert(!s.switch_timer_started);
        };
        selector(s, RESONA_EVENT_LONG);
        assert(!s.in_menu && !s.muted);
        customize(s, RESONA_EVENT_LONG);
        assert(s.in_menu && s.menu_row == MENU_LATENCY && !s.muted);
        clear_trace();
        const auto tone_a = s.store.ch[0], tone_b = s.store.ch[1];
        const auto focus = s.focus;
        assert(s.focus == focus);
        assert(same_tone(s.store.ch[0], tone_a) && same_tone(s.store.ch[1], tone_b));
        assert(params.empty());
        selector(s, RESONA_EVENT_TURN, 1);
        assert(s.menu_row == MENU_AUDIO);
        selector(s, RESONA_EVENT_TURN, -1);
        assert(s.menu_row == MENU_LATENCY);
        selector(s, RESONA_EVENT_TURN, -1);
        assert(s.menu_row == MENU_BACK);
        selector(s, RESONA_EVENT_TURN, 1);
        assert(s.menu_row == MENU_LATENCY);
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
        assert(s.in_menu && s.menu_row == MENU_LATENCY && s.muted);
        assert(same_tone(s.store.ch[0], tone_a) && same_tone(s.store.ch[1], tone_b));
        customize(s, RESONA_EVENT_CLICK);
        selector(s, RESONA_EVENT_TURN, 1);
        assert(s.in_menu && s.menu_row == MENU_AUDIO && s.muted);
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
        adjust_focused_control(&s, 2);
        s.focus = FOC_INPUT;
        adjust_focused_control(&s, 3);
        assert(s.store.ch[1].gate_tenths == original_b.gate_tenths + 40);
        assert(s.store.ch[1].input_half == original_b.input_half + 3);
        check_channel(1);
        customize(s, RESONA_EVENT_CLICK);
        assert(s.store.active_ch == 0);
        check_channel(0);
        assert(s.store.ch[0].gate_tenths == original_a.gate_tenths);
        assert(s.store.ch[0].input_half == original_a.input_half);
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
        assert(values.at({s.h_pre[0], 1}) == s.store.ch[1].input_half * 0.5f);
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
        selector(s, RESONA_EVENT_CLICK);
        for (int i = 0; i < 260 && s.match_phase != MatchPhase::Done; ++i) frame(&s, 32);
        assert(s.match_phase == MatchPhase::Done);
        assert(saw_param(post, 16, 0.0f) && saw_param(post, 16, 1.0f));
        assert(saw_param(post, 17, 1.0f) && saw_param(post, 17, 2.0f));
        assert(saw_param(post, 17, 3.0f) && saw_param(post, 17, 5.0f));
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
        PersistentStore old{};
        set_defaults(old);
        old.legacy_dual_mode = 1;
        old.ch[0].amp = 0;
        old.ch[1].amp = 1;
        old.ch[1].input_half = -27;
        old.active_ch = 1;
        stored_bytes = offsetof(PersistentStore, config);
        std::memcpy(storage, &old, stored_bytes);
        live_nams.clear();
        AppState s{};
        assert(init(&s, &p) == 0);
        assert(s.store.active_ch == 1 && s.store.ch[1].input_half == -27);
        assert(route_exists(routes, s.h_pre[0], s.h_nam) && route_exists(routes, s.h_pre[1], s.h_nam));
        assert(s.store.config.eq[0] == kEqFields[0].def && !s.store.config.bypass);
        s.store.config.eq[0] = 200;
        s.store.config.bypass = 1;
        save_store(&s);
        live_nams.clear();
        AppState restored{};
        assert(init(&restored, &p) == 0);
        assert(restored.store.ch[1].input_half == -27 && restored.store.config.eq[0] == 200);
        assert(restored.store.config.bypass);
    }
    assert(reboots == 0);
}
