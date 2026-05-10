#include <etwmini/etwmini.hpp>

#include <chrono>
#include <iostream>
#include <string>
#include <thread>

int wmain()
{
    const std::wstring session_name = L"etwmini-demo-" + std::to_wstring(::GetCurrentProcessId());

    auto session = etwmini::session::start(session_name);
    if (!session) {
        std::wcerr << L"session failed: " << etwmini::to_string(session.error()).data() << L"\n";
        return 1;
    }

    etwmini::event_counter counter;
    auto consumer = etwmini::realtime_consumer::open(session->name(), counter);
    if (!consumer) {
        std::wcerr << L"consumer failed: " << etwmini::to_string(consumer.error()).data() << L"\n";
        return 1;
    }

    std::thread worker([&] {
        (void)consumer->process();
    });

    auto provider = etwmini::provider::open();
    if (!provider) {
        session->stop();
        worker.join();
        return 1;
    }

    for (int i = 0; i < 4; ++i) {
        (void)provider->write(static_cast<std::uint16_t>(100 + i));
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    session->stop();
    worker.join();

    std::cout << "events observed: " << counter.total.load() << '\n';
    for (const auto& event : counter.recent()) {
        std::cout << "event id=" << event.id
                  << " pid=" << event.process_id
                  << " tid=" << event.thread_id << '\n';
    }
    return counter.total.load() ? 0 : 1;
}
