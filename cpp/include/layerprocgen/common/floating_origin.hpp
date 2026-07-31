// Copyright (c) 2026 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <algorithm>
#include <functional>
#include <memory>
#include <vector>
#include <layerprocgen/common/point.hpp>

namespace runevision::common {
class FloatingOrigin {
    struct State { struct Handler { std::size_t id; std::function<void(Point3, Point3)> callback; }; Point3 origin{}; std::size_t nextId{}; std::vector<Handler> handlers; };
public:
    class Registration {
    public:
        Registration() = default;
        Registration(const Registration&) = delete;
        Registration& operator=(const Registration&) = delete;
        Registration(Registration&& other) noexcept : state_(std::move(other.state_)), id_(other.id_) { other.id_ = 0; }
        Registration& operator=(Registration&& other) noexcept { if (this != &other) { reset(); state_ = std::move(other.state_); id_ = other.id_; other.id_ = 0; } return *this; }
        ~Registration() { reset(); }
        void reset() { if (const auto state = state_.lock()) std::erase_if(state->handlers, [id = id_](const State::Handler& handler) { return handler.id == id; }); state_.reset(); id_ = 0; }
    private:
        friend class FloatingOrigin;
        Registration(std::weak_ptr<State> state, std::size_t id) : state_(std::move(state)), id_(id) {}
        std::weak_ptr<State> state_; std::size_t id_{};
    };
    FloatingOrigin() : state_(std::make_shared<State>()) {}
    [[nodiscard]] Registration registerHandler(std::function<void(Point3, Point3)> callback) { const auto id = ++state_->nextId; state_->handlers.push_back({id, std::move(callback)}); return Registration{state_, id}; }
    [[nodiscard]] Point3 current() const noexcept { return state_->origin; }
    void setInitial(Point3 origin) { state_->origin = origin; invoke(origin, origin); }
    void set(Point3 origin) { if (origin == state_->origin) return; const auto old = state_->origin; state_->origin = origin; invoke(old, origin); }
private:
    void invoke(Point3 oldOrigin, Point3 newOrigin) { const auto handlers = state_->handlers; for (auto it = handlers.rbegin(); it != handlers.rend(); ++it) if (std::any_of(state_->handlers.begin(), state_->handlers.end(), [id = it->id](const State::Handler& active) { return active.id == id; })) it->callback(oldOrigin, newOrigin); }
    std::shared_ptr<State> state_;
};
}
