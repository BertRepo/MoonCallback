#pragma once

#include "../../mooncallback.h"
#include <memory>

namespace mooncallback {
using Context = std::unique_ptr<nn_context, decltype(&nn_release)>;

// The caller must keep its reference alive until retain returns.
inline Context retain(nn_context *borrowed) noexcept {
  nn_retain(borrowed);
  return Context(borrowed, nn_release);
}
} // namespace mooncallback
