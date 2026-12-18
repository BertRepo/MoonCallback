#pragma once

#include "../../mooncallback.h"
#include <memory>

namespace mooncallback {
using Context = std::unique_ptr<mooncallback_context, decltype(&mooncallback_release)>;

// The caller must keep its reference alive until retain returns.
inline Context retain(mooncallback_context *borrowed) noexcept {
  mooncallback_retain(borrowed);
  return Context(borrowed, mooncallback_release);
}
} // namespace mooncallback
