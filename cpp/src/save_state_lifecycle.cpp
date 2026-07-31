// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#include <layerprocgen/save_state/lifecycle.hpp>

#include <algorithm>
#include <cstddef>
#include <stdexcept>

namespace runevision::save_state {
namespace {

template <typename T>
void validate_values(const std::vector<StateValue<T>*>& bindings) {
    if (std::ranges::find(bindings, nullptr) != bindings.end()) {
        throw std::invalid_argument("save-state bindings must not contain null");
    }
}

void validate_bindings(const StateBindings& bindings) {
    validate_values(bindings.bools);
    validate_values(bindings.ints);
    validate_values(bindings.points);
    validate_values(bindings.points3);
}

template <typename T, typename Values>
void restore_values(const Values* stored, const std::vector<StateValue<T>*>& bindings) {
    if (stored == nullptr) {
        for (auto* binding : bindings) binding->restore_default();
        return;
    }
    const auto count = std::min(stored->size(), bindings.size());
    for (std::size_t index = 0; index < count; ++index) *bindings[index] = (*stored)[index];
}

template <typename T, typename Values>
Values collect_values(const std::vector<StateValue<T>*>& bindings) {
    Values values;
    values.reserve(bindings.size());
    for (const auto* binding : bindings) values.push_back(binding->value());
    return values;
}

void restore_bindings(const SaveState& stored, std::int32_t key, const StateBindings& bindings) {
    restore_values(stored.bool_values(key), bindings.bools);
    restore_values(stored.int_values(key), bindings.ints);
    restore_values(stored.point_values(key), bindings.points);
    restore_values(stored.point3_values(key), bindings.points3);
}

void store_bindings(SaveState& stored, std::int32_t key, const StateBindings& bindings) {
    if (!bindings.bools.empty()) stored.set_bool_values(key, collect_values<bool, SaveState::BoolValues>(bindings.bools));
    if (!bindings.ints.empty()) stored.set_int_values(key, collect_values<std::int32_t, SaveState::IntValues>(bindings.ints));
    if (!bindings.points.empty()) stored.set_point_values(key, collect_values<common::Point, SaveState::PointValues>(bindings.points));
    if (!bindings.points3.empty()) stored.set_point3_values(key, collect_values<common::Point3, SaveState::Point3Values>(bindings.points3));
}

} // namespace

struct LiveState::CallbackControl {
    struct Entry {
        std::uint64_t id;
        bool active{true};
        Callback save;
        Callback load;
    };

    SaveState stored;
    std::vector<std::shared_ptr<Entry>> entries;
    std::uint64_t next_id{1};
    bool ready_to_save{false};
};

struct StateObject::Control {
    std::weak_ptr<LiveState::CallbackControl> live;
    std::int32_t key;
    StateBindings bindings;
    std::vector<std::weak_ptr<void>> binding_lifetimes;

    [[nodiscard]] bool bindings_alive() const noexcept {
        return std::ranges::none_of(binding_lifetimes, [](const auto& lifetime) {
            return lifetime.expired();
        });
    }

    void save() {
        const auto target = live.lock();
        if (target && bindings_alive()) store_bindings(target->stored, key, bindings);
    }

    void load() {
        const auto target = live.lock();
        if (target && bindings_alive()) restore_bindings(target->stored, key, bindings);
    }
};

LiveState::CallbackToken::~CallbackToken() { reset(); }

LiveState::CallbackToken::CallbackToken(CallbackToken&& other) noexcept
    : control_(std::move(other.control_)), id_(std::exchange(other.id_, 0)) {}

LiveState::CallbackToken& LiveState::CallbackToken::operator=(CallbackToken&& other) noexcept {
    if (this != &other) {
        reset();
        control_ = std::move(other.control_);
        id_ = std::exchange(other.id_, 0);
    }
    return *this;
}

LiveState::CallbackToken::operator bool() const noexcept {
    return id_ != 0 && !control_.expired();
}

void LiveState::CallbackToken::reset() noexcept {
    if (id_ == 0) return;
    if (const auto control = control_.lock()) {
        const auto found = std::ranges::find(control->entries, id_, [](const auto& entry) {
            return entry->id;
        });
        if (found != control->entries.end()) {
            (*found)->active = false;
            (*found)->save = {};
            (*found)->load = {};
        }
        std::erase_if(control->entries, [](const auto& entry) { return !entry->active; });
    }
    control_.reset();
    id_ = 0;
}

LiveState::LiveState() : callbacks_(std::make_shared<CallbackControl>()) {}
LiveState::LiveState(SaveState stored) : LiveState() { callbacks_->stored = std::move(stored); }
LiveState::~LiveState() = default;

LiveState::CallbackToken LiveState::register_callbacks(Callback save, Callback load) {
    const auto id = callbacks_->next_id++;
    callbacks_->entries.push_back(
        std::make_shared<CallbackControl::Entry>(CallbackControl::Entry{id, true, std::move(save), std::move(load)}));
    return CallbackToken{callbacks_, id};
}

void LiveState::restore(std::int32_t key, const StateBindings& bindings) const {
    validate_bindings(bindings);
    restore_bindings(callbacks_->stored, key, bindings);
}

void LiveState::store(std::int32_t key, const StateBindings& bindings) {
    validate_bindings(bindings);
    store_bindings(callbacks_->stored, key, bindings);
}

void LiveState::save_live() {
    if (!callbacks_->ready_to_save) return;
    const auto snapshot = callbacks_->entries;
    for (const auto& entry : snapshot) {
        if (!entry->active || !entry->save) continue;
        auto callback = entry->save;
        callback();
    }
}

void LiveState::notify_load(const std::shared_ptr<CallbackControl>& control) {
    const auto snapshot = control->entries;
    for (const auto& entry : snapshot) {
        if (!entry->active || !entry->load) continue;
        auto callback = entry->load;
        callback();
    }
}

void LiveState::reload(SaveState stored) {
    const auto control = callbacks_;
    control->stored = std::move(stored);
    notify_load(control);
    control->ready_to_save = true;
}

void LiveState::reset() {
    const auto control = callbacks_;
    control->stored.clear();
    notify_load(control);
    control->ready_to_save = true;
}

const SaveState& LiveState::stored() const noexcept { return callbacks_->stored; }

StateObject::StateObject(LiveState& live, std::int32_t key, StateBindings bindings) {
    validate_bindings(bindings);
    control_ = std::make_shared<Control>(Control{live.callbacks_, key, std::move(bindings), {}});
    const auto add_lifetimes = [this](const auto& values) {
        for (const auto* value : values) control_->binding_lifetimes.push_back(value->lifetime());
    };
    add_lifetimes(control_->bindings.bools);
    add_lifetimes(control_->bindings.ints);
    add_lifetimes(control_->bindings.points);
    add_lifetimes(control_->bindings.points3);

    load();
    const std::weak_ptr<Control> weak = control_;
    callbacks_ = live.register_callbacks(
        [weak] { if (const auto control = weak.lock()) control->save(); },
        [weak] { if (const auto control = weak.lock()) control->load(); });
}

void StateObject::save() { control_->save(); }
void StateObject::load() { control_->load(); }
void StateObject::unregister() noexcept { callbacks_.reset(); }

void StateObject::recycle() {
    if (!callbacks_) return;
    save();
    unregister();
}

} // namespace runevision::save_state
