#include "../../mooncallback.h"
#include <future>
#include <memory>
#include <stdexcept>
#include <thread>
#include <utility>

namespace {
using Context = std::unique_ptr<nn_context, decltype(&nn_release)>;

struct Worker {
  std::promise<bool> gate;
  int32_t result = -1;
  std::thread thread;

  Worker(Context ctx, int32_t id, int32_t gen)
      : thread([this, ctx = std::move(ctx), id, gen, ready = gate.get_future()]() mutable noexcept {
          try {
            if (ready.get()) throw std::runtime_error("sample failure");
            char source[] = {'C', '+', '+'};
            result = nn_post(ctx.get(), id, gen, source, sizeof(source));
            // Keep the overwrite observable even in optimized builds.
            for (volatile char &byte : source) byte = 'x';
          } catch (...) {
            result = -2;
          }
        }) {}
};
} // namespace

extern "C" void *nn_cpp_start(nn_context *ctx, int32_t id, int32_t gen) noexcept {
  try {
    nn_retain(ctx);
    Context owned(ctx, nn_release);
    return new Worker(std::move(owned), id, gen);
  } catch (...) {
    return nullptr;
  }
}

extern "C" int32_t nn_cpp_finish(void *handle, int32_t fail) noexcept {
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
