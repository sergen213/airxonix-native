#include "reference/shadow.h"
#include <algorithm>
#include <cstdio>
#include <format>
#include <unordered_map>
#include "gfx/recorder.h"
#include "guest/guest.h"
#include "reference/engine_access.h"
#include "reference/model_map.h"
#include "reference/watch.h"

namespace airxonix::reference {
using namespace axy;
namespace {
constexpr uint32_t kProgramBegin = 0x401000, kProgramEnd = 0x438230;

struct SoundCatcher final : engine::SoundOutput {
    std::vector<SingleSoundCall> calls;
    void play(const engine::SingleSound& s, const engine::SoundBoard&) override { calls.push_back({same_sound(s.sound), s.volumes.left, s.volumes.right}); }
    void update(const engine::SoundBoard&) override {}
};
std::string text(const SingleSoundCall& s) { return std::format("sound {} left {} right {}", s.sound, s.left, s.right); }

void compare_sounds(std::span<const SingleSoundCall> ours, std::span<const SingleSoundCall> theirs, Differences& out) {
    for (size_t i = 0; i < std::min(ours.size(), theirs.size()); ++i)
        if (ours[i] != theirs[i]) { out.push_back({std::format("single sound {}", i), text(ours[i]), text(theirs[i])}); return; }
    if (ours.size() != theirs.size())
        out.push_back({"single sounds", std::format("{}{}", ours.size(), ours.size() > theirs.size() ? ", then " + text(ours[theirs.size()]) : ""),
                       std::format("{}{}", theirs.size(), theirs.size() > ours.size() ? ", then " + text(theirs[ours.size()]) : "")});
}
uint32_t call_original(uint32_t function, const uint32_t* a) { // more words than the function takes do no harm: the caller removes them
    return guest::call(function, {a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11]});
}
} // namespace

struct Shadows::Workplace {
    game::Game game;
    std::shared_ptr<SoundCatcher> sounds = std::make_shared<SoundCatcher>();
};

Shadows::Shadows() = default;
Shadows::~Shadows() = default;

engine::Model& Call::model(int i) const {
    if (engine::Model* known = model_of(game.models, arguments_[i])) return *known;
    load_model(loose_model_.emplace(), arguments_[i]);
    return *loose_model_;
}
void Call::check_state(std::span<const std::string_view> ignored) { differences_.append_range(reference::differences(game, ignored)); }

void Shadows::add_entry(Entry e) {
    e.package = package_;
    entries_.push_back(std::make_unique<Entry>(std::move(e)));
}
std::vector<std::string> Shadows::names() const {
    std::vector<std::string> v;
    for (const auto& e : entries_) v.push_back(e->name);
    return v;
}
bool Shadows::knows(std::string_view name) const { return std::ranges::any_of(entries_, [&](const auto& e) { return e->name == name || e->package == name; }); }
bool Shadows::is_selected(const Entry& e) const { return selected_.empty() || std::ranges::find(selected_, e.name) != selected_.end() || std::ranges::find(selected_, e.package) != selected_.end(); }

void Shadows::install() {
    running_ = this;
    install_watches();
    for (const auto& e : entries_) {
        if (!is_selected(*e)) continue;
        e->original = hook_original(e->address, e->name.c_str(), on_call);
        if (!e->original) std::printf("%s (%#x) %s\n", e->name.c_str(), e->address, guest_address(e->address) ? "cannot be hooked" : "does not exist in this edition");
    }
}

void Shadows::at_step(uint64_t step, std::string_view screen) {
    step_ = step; screen_ = screen;
    single_sounds().clear();
    original_clock_new_picture();
}

void Shadows::on_call(guest::Call& c) {
    static std::unordered_map<const char*, Entry*> by_name;             // the name's address tells which hook it was
    if (by_name.empty()) for (const auto& e : running_->entries_) by_name.emplace(e->name.c_str(), e.get());
    Entry& e = *by_name.at(c.name);
    if (!on_main_thread()) { c.r.eax = call_original(e.original, c.args); return; }    // the sound thread keeps no state of the game
    running_->compare(e, c);
}

void Shadows::compare(Entry& e, guest::Call& c) {
    if (workplaces_.size() <= depth_) {
        workplaces_.push_back(std::make_unique<Workplace>());
        game::Game& g = workplaces_.back()->game;
        g.data = data_;
        g.canvas = engine::Canvas(shape_);
        if (data_) g.text.set_up(data_->characters, g.canvas.width(), g.canvas.height());
        g.sound.connect(nullptr, music_, workplaces_.back()->sounds);
    }
    Workplace& w = *workplaces_[depth_];
    ++depth_;
    load(w.game);
    load_models(w.game.models);
    Call call(w.game, c.args);
    call.caller = reference_address(c.r.eip);
    run(e, call, c, w);
    --depth_;
    ++e.calls;
    if (call.differences_.empty()) return;
    ++different_;
    if (e.different++ < reports_per_function) print(e, call, c);
}

void Shadows::run(Entry& e, Call& call, guest::Call& c, Workplace& w) {
    gfx::Frame& frame = gfx::recorder().frame();
    const PictureMark before = PictureMark::of(frame);
    const size_t sounds_before = single_sounds().size();
    const auto original = [&] {
        c.r.eax = call_original(e.original, c.args);
        // The recorder saw the harness as the caller of functions that draw by themselves.
        for (size_t i = before.world_draws; i < frame.world_draws.size(); ++i)
            if (uint32_t& caller = frame.world_draws[i].caller; caller < kProgramBegin || caller >= kProgramEnd) caller = call.caller;
        return c.r.eax;
    };
    w.sounds->calls.clear();
    EngineAccess::begin_capture(w.game.canvas);
    if (e.custom) { e.custom(call, original); return; }

    const std::optional<Returned> returned = e.native(call);
    const auto picture = EngineAccess::end_capture(w.game.canvas);
    original();

    Differences& d = call.differences_;
    if (returned) {
        if (returned->truth) call.equal("returned value", returned->value != 0, c.r.eax != 0);
        else call.equal("returned value", int32_t(returned->value), int32_t(c.r.eax));
    }
    if (e.checks.state) d.append_range(reference::differences(w.game, e.checks.ignored));
    if (e.checks.sounds) compare_sounds(w.sounds->calls, std::span(single_sounds()).subspan(sounds_before), d);
    if (e.checks.models) compare_models(w.game.models, d, e.checks.whole_models, d.size() + lines_per_report);
    if (e.checks.picture) compare_pictures(picture ? *picture : gfx::Frame{}, frame, before, w.game.models, d, e.checks.picture_details);
}

void Shadows::print(const Entry& e, const Call& call, guest::Call& c) {
    std::printf("\n%s differs at its call %lu, step %lu (%s), called from %#x with", e.name.c_str(), e.calls, step_, screen_.c_str(), call.caller);
    for (int i = 0; i < 6; ++i) std::printf(" %08x", c.args[i]);
    std::printf("\n    %-52s %-34s %s\n", "", "native", "original");
    for (size_t i = 0; i < call.differences_.size(); ++i) {
        if (i == lines_per_report) { std::printf("    ... %zu more\n", call.differences_.size() - i); break; }
        const Difference& d = call.differences_[i];
        std::printf("    %-52s %-34s %s\n", d.name.c_str(), d.native.c_str(), d.original.c_str());
    }
    std::fflush(stdout);
}

std::vector<Outcome> Shadows::outcomes() const {
    std::vector<Outcome> v;
    for (const auto& e : entries_) if (is_selected(*e)) v.push_back({e->name, e->calls, e->different, e->original != 0});
    return v;
}
} // namespace airxonix::reference
