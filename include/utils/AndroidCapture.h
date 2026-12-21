#pragma once
#ifdef __ANDROID__
#include <atomic>
class FlatBuffersServer;
namespace AndroidCapture {
  // The server thread applies the configured RGB LUT before distributing the image.
  void bind(FlatBuffersServer* input);
  inline std::atomic<unsigned> processed{0}, previewed{0}, transmitted{0};
  // Published to authenticated clients. See SignalState.java for the wire values.
  inline std::atomic<int> status{0};
  inline constexpr int PRIORITY = 150;
}
#endif
