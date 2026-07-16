#pragma once

#if defined(__wasm__) && defined(__wasi__)
  #define SCL_CAP_FILESYSTEM
#elif defined(__wasm__)
  // freestanding WASM — no capabilities
#elif defined(__APPLE__) && (TARGET_OS_IOS || TARGET_OS_TV)
  #define SCL_CAP_FILESYSTEM
  #define SCL_CAP_NETWORK
#elif defined(__ANDROID__)
  #define SCL_CAP_FILESYSTEM
  #define SCL_CAP_NETWORK
#else
  #define SCL_CAP_TERMINAL
  #define SCL_CAP_FILESYSTEM
  #define SCL_CAP_PROCESS
  #define SCL_CAP_NETWORK
  #define SCL_CAP_HOTRELOAD
#endif
