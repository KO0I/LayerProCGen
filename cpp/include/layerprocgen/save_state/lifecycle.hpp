// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <layerprocgen/save_state/save_state.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <type_traits>
#include <utility>
#include <vector>

namespace runevision::save_state {

class StateObject;

template <typename T>
class StateValue {
public:
    explicit StateValue(T default_value = {})
        : value_(default_value), default_(std::move(default_value)) {}

    StateValue(const StateValue& other)
        : value_(other.value_), default_(other.default_) {}
    StateValue(StateValue&& other) noexcept(std::is_nothrow_move_constructible_v<T>)
        : value_(std::move(other.value_)), default_(std::move(other.default_)) {}
    StateValue& operator=(const StateValue& other) {
        value_ = other.value_;
        default_ = other.default_;
        return *this;
    }
    StateValue& operator=(StateValue&& other) noexcept(std::is_nothrow_move_assignable_v<T>) {
        value_ = std::move(other.value_);
        default_ = std::move(other.default_);
        return *this;
    }

    StateValue& operator=(T value) {
        value_ = std::move(value);
        return *this;
    }

    [[nodiscard]] const T& value() const noexcept { return value_; }
    [[nodiscard]] T& value() noexcept { return value_; }
    [[nodiscard]] const T& default_value() const noexcept { return default_; }
    void restore_default() { value_ = default_; }

private:
    friend class StateObject;
    [[nodiscard]] std::weak_ptr<void> lifetime() const noexcept { return lifetime_; }

    T value_;
    T default_;
    std::shared_ptr<void> lifetime_{std::make_shared<char>()};
};

struct StateBindings {
    std::vector<StateValue<bool>*> bools;
    std::vector<StateValue<std::int32_t>*> ints;
    std::vector<StateValue<common::Point>*> points;
    std::vector<StateValue<common::Point3>*> points3;
};

class LiveState {
private:
    struct CallbackControl;

public:
    class CallbackToken {
    public:
        CallbackToken() noexcept = default;
        ~CallbackToken();
        CallbackToken(const CallbackToken&) = delete;
        CallbackToken& operator=(const CallbackToken&) = delete;
        CallbackToken(CallbackToken&& other) noexcept;
        CallbackToken& operator=(CallbackToken&& other) noexcept;

        void reset() noexcept;
        [[nodiscard]] explicit operator bool() const noexcept;

    private:
        friend class LiveState;
        CallbackToken(std::weak_ptr<CallbackControl> control, std::uint64_t id) noexcept
            : control_(std::move(control)), id_(id) {}

        std::weak_ptr<CallbackControl> control_;
        std::uint64_t id_{};
    };

    using Callback = std::function<void()>;

    LiveState();
    explicit LiveState(SaveState stored);
    ~LiveState();
    LiveState(const LiveState&) = delete;
    LiveState& operator=(const LiveState&) = delete;
    LiveState(LiveState&&) = delete;
    LiveState& operator=(LiveState&&) = delete;

    [[nodiscard]] CallbackToken register_callbacks(Callback save, Callback load);

    void restore(std::int32_t key, const StateBindings& bindings) const;
    void store(std::int32_t key, const StateBindings& bindings);

    template <typename T>
    [[nodiscard]] T get_global(std::int32_t key) const {
        StateValue<T> value;
        restore(key, bindings_for(value));
        return value.value();
    }

    template <typename T>
    void set_global(std::int32_t key, T value) {
        StateValue<T> state_value{std::move(value)};
        store(key, bindings_for(state_value));
    }

    void save_live();
    void reload(SaveState stored);
    void reset();

    [[nodiscard]] const SaveState& stored() const noexcept;

private:
    friend class StateObject;

    template <typename T>
    static StateBindings bindings_for(StateValue<T>& value) {
        StateBindings bindings;
        if constexpr (std::is_same_v<T, bool>) bindings.bools.push_back(&value);
        else if constexpr (std::is_same_v<T, std::int32_t>) bindings.ints.push_back(&value);
        else if constexpr (std::is_same_v<T, common::Point>) bindings.points.push_back(&value);
        else if constexpr (std::is_same_v<T, common::Point3>) bindings.points3.push_back(&value);
        else static_assert(!sizeof(T), "unsupported save-state global type");
        return bindings;
    }

    static void notify_load(const std::shared_ptr<CallbackControl>& control);

    std::shared_ptr<CallbackControl> callbacks_;
};

class StateObject {
private:
    struct Control;

public:
    StateObject(LiveState& live, std::int32_t key, StateBindings bindings);
    ~StateObject() = default;
    StateObject(const StateObject&) = delete;
    StateObject& operator=(const StateObject&) = delete;
    StateObject(StateObject&&) = delete;
    StateObject& operator=(StateObject&&) = delete;

    void save();
    void load();
    void unregister() noexcept;
    void recycle();
    [[nodiscard]] bool registered() const noexcept { return static_cast<bool>(callbacks_); }

private:
    std::shared_ptr<Control> control_;
    LiveState::CallbackToken callbacks_;
};

} // namespace runevision::save_state
