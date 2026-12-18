#include "context.hpp"
#include <future>
#include <stdexcept>
#include <thread>
#include <utility>

namespace {
struct Worker {
  std::promise<bool> gate;
  int32_t result = -1;
  std::thread thread;

  Worker(mooncallback::Context ctx, int32_t id, int32_t gen)
      : thread([this, ctx = std::move(ctx), id, gen, ready = gate.get_future()]() mutable noexcept {
          try {
            if (ready.get()) throw std::runtime_error("sample failure");
            char source[] = {'C', '+', '+'};
            result = mooncallback_post(ctx.get(), id, gen, source, sizeof(source));
            // Keep the overwrite observable even in optimized builds.
            for (volatile char &byte : source) byte = 'x';
          } catch (...) {
            result = -2;
          }
        }) {}
};
} // namespace

extern "C" void *mooncallback_cpp_start(mooncallback_context *ctx, int32_t id, int32_t gen) noexcept {
  try {
    return new Worker(mooncallback::retain(ctx), id, gen);
  } catch (...) {
    return nullptr;
  }
}

extern "C" int32_t mooncallback_cpp_finish(void *handle, int32_t fail) noexcept {
  auto *worker = static_cast<Worker *>(handle);
  if (!worker) return -1;
  try {
    worker->gate.set_value(fail != 0);
    worker->thread.join();
    const auto result = worker->result;
    delete worker;
    return result;
  } catch (...) {
    return -1;
  }
}
