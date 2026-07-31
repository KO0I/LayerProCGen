// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#include <layerprocgen/save_state/lifecycle.hpp>

#include <algorithm>
#include <cstddef>

namespace runevision::save_state {
namespace {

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

} // namespace

struct LiveState::CallbackControl {
    struct Entry {
        std::uint64_t id;
        Callback save;
        Callback load;
    };

    std::vector<Entry> entries;
    std::uint64_t next_id{1};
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

void LiveState::CallbackToken::reset() noexcept {
    if (id_ == 0) return;
    if (const auto control = control_.lock()) {
        std::erase_if(control->entries, [id = id_](const auto& entry) { return entry.id == id; });
    }
    control_.reset();
    id_ = 0;
}

LiveState::LiveState() : callbacks_(std::make_shared<CallbackControl>()) {}
LiveState::LiveState(SaveState stored)
    : stored_(std::move(stored)), callbacks_(std::make_shared<CallbackControl>()) {}
LiveState::~LiveState() = default;

LiveState::CallbackToken LiveState::register_callbacks(Callback save, Callback load) {
    const auto id = callbacks_->next_id++;
    callbacks_->entries.push_back({id, std::move(save), std::move(load)});
    return CallbackToken{callbacks_, id};
}

void LiveState::restore(std::int32_t key, const StateBindings& bindings) const {
    restore_values(stored_.bool_values(key), bindings.bools);
    restore_values(stored_.int_values(key), bindings.ints);
    restore_values(stored_.point_values(key), bindings.points);
    restore_values(stored_.point3_values(key), bindings.points3);
}

void LiveState::store(std::int32_t key, const StateBindings& bindings) {
    if (!bindings.bools.empty()) stored_.set_bool_values(key, collect_values<bool, SaveState::BoolValues>(bindings.bools));
    if (!bindings.ints.empty()) stored_.set_int_values(key, collect_values<std::int32_t, SaveState::IntValues>(bindings.ints));
    if (!bindings.points.empty()) stored_.set_point_values(key, collect_values<common::Point, SaveState::PointValues>(bindings.points));
    if (!bindings.points3.empty()) stored_.set_point3_values(key, collect_values<common::Point3, SaveState::Point3Values>(bindings.points3));
}

void LiveState::save_live() {
    const auto snapshot = callbacks_->entries;
    for (const auto& entry : snapshot) if (entry.save) entry.save();
}

void LiveState::notify_load() {
    const auto snapshot = callbacks_->entries;
    for (const auto& entry : snapshot) if (entry.load) entry.load();
}

void LiveState::reload(SaveState stored) {
    stored_ = std::move(stored);
    notify_load();
}

void LiveState::reset() {
    stored_.clear();
    notify_load();
}

StateObject::StateObject(LiveState& live, std::int32_t key, StateBindings bindings)
    : live_(&live), key_(key), bindings_(std::move(bindings)) {
    load();
    callbacks_ = live_->register_callbacks([this] { save(); }, [this] { load(); });
}

void StateObject::save() { live_->store(key_, bindings_); }
void StateObject::load() { live_->restore(key_, bindings_); }
void StateObject::unregister() noexcept { callbacks_.reset(); }

void StateObject::recycle() {
    if (!callbacks_) return;
    save();
    unregister();
}

} // namespace runevision::save_state
