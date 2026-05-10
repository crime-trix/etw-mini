# etw-mini

`etw-mini` is a compact C++20 wrapper for a real-time ETW session, a tiny provider, and an event-record consumer. The consumer keeps a small ring of recent event descriptors so examples can show actual event ids, process ids, and thread ids.

[![ci](https://github.com/crime-trix/etw-mini/actions/workflows/ci.yml/badge.svg)](https://github.com/crime-trix/etw-mini/actions/workflows/ci.yml)

The example is self-contained: it starts a private trace session, registers a provider, writes a few events, consumes them in real time, and stops the session.

```cpp
auto session = etwmini::session::start(L"my-session");
auto provider = etwmini::provider::open();
provider->write(100);
```

## Build

```sh
cmake -S . -B build -DETWMINI_BUILD_EXAMPLES=ON
cmake --build build --config Release
```
