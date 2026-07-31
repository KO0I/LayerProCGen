// Copyright (c) 2024 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>

namespace runevision::layerprocgen {
template<class LayerT>
class LayerReference {
public:
    LayerReference() = default;
    LayerReference(const std::shared_ptr<LayerT>& layer) : layer_(layer) {}
    LayerReference& operator=(const std::shared_ptr<LayerT>& layer) { layer_ = layer; return *this; }
    [[nodiscard]] std::shared_ptr<LayerT> lock() const noexcept { return layer_.lock(); }
private:
    std::weak_ptr<LayerT> layer_;
};
}
