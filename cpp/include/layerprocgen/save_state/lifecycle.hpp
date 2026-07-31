// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <layerprocgen/save_state/save_state.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace runevision::save_state {

template <typename T>
class StateValue {
public:
    explicit StateValue(T default_value = {})
        : value_(default_value), default_(std::move(default_value)) {}

    StateValue& operator=(T value) {
        value_ = std::move(value);
        return *this;
    }

    [[nodiscard]] const T& value() const noexcept { return value_; }
    [[nodiscard]] T& value() noexcept { return value_; }
    [[nodiscard]] const T& default_value() const noexcept { return default_; }
    void restore_default() { value_ = default_; }

private:
    T value_;
    T default_;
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
        [[nodiscard]] explicit operator bool() const noexcept { return id_ != 0; }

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
    void save_live();
    void reload(SaveState stored);
    void reset();

    [[nodiscard]] const SaveState& stored() const noexcept { return stored_; }

private:
    void notify_load();

    SaveState stored_;
    std::shared_ptr<CallbackControl> callbacks_;
};

class StateObject {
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
    LiveState* live_;
    std::int32_t key_;
    StateBindings bindings_;
    LiveState::CallbackToken callbacks_;
};

} // namespace runevision::save_state
