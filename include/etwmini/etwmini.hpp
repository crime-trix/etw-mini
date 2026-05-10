#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <evntrace.h>
#include <evntcons.h>
#include <evntprov.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace etwmini {

enum class error_code {
    ok,
    start_trace_failed,
    enable_provider_failed,
    open_trace_failed,
    process_trace_failed,
    provider_register_failed,
};

constexpr std::string_view to_string(error_code code) noexcept
{
    switch (code) {
    case error_code::ok: return "ok";
    case error_code::start_trace_failed: return "StartTrace failed";
    case error_code::enable_provider_failed: return "EnableTraceEx2 failed";
    case error_code::open_trace_failed: return "OpenTrace failed";
    case error_code::process_trace_failed: return "ProcessTrace failed";
    case error_code::provider_register_failed: return "EventRegister failed";
    }
    return "unknown error";
}

template <class T>
class expected {
public:
    expected(T value) : ok_(true), value_(std::move(value)) {}
    expected(error_code error) : ok_(false), error_(error) {}

    [[nodiscard]] explicit operator bool() const noexcept { return ok_; }
    [[nodiscard]] error_code error() const noexcept { return error_; }
    [[nodiscard]] const T& operator*() const noexcept { return value_; }
    [[nodiscard]] T& operator*() noexcept { return value_; }
    [[nodiscard]] const T* operator->() const noexcept { return &value_; }
    [[nodiscard]] T* operator->() noexcept { return &value_; }

private:
    bool ok_ = false;
    T value_{};
    error_code error_ = error_code::ok;
};

inline constexpr GUID demo_provider = {0x7d6f21a2, 0xa872, 0x4f3c, {0x93, 0x85, 0xb1, 0x40, 0x36, 0x70, 0xfa, 0x15}};

struct event_summary {
    GUID provider{};
    std::uint16_t id = 0;
    std::uint8_t version = 0;
    std::uint8_t level = 0;
    std::uint8_t opcode = 0;
    std::uint32_t process_id = 0;
    std::uint32_t thread_id = 0;
};

struct event_counter {
    std::atomic<std::uint32_t> total = 0;

    void record(const EVENT_RECORD& record)
    {
        event_summary summary;
        summary.provider = record.EventHeader.ProviderId;
        summary.id = record.EventHeader.EventDescriptor.Id;
        summary.version = record.EventHeader.EventDescriptor.Version;
        summary.level = record.EventHeader.EventDescriptor.Level;
        summary.opcode = record.EventHeader.EventDescriptor.Opcode;
        summary.process_id = record.EventHeader.ProcessId;
        summary.thread_id = record.EventHeader.ThreadId;

        std::lock_guard lock(mutex_);
        if (recent_.size() == max_recent_events) {
            recent_.erase(recent_.begin());
        }
        recent_.push_back(summary);
    }

    [[nodiscard]] std::vector<event_summary> recent() const
    {
        std::lock_guard lock(mutex_);
        return recent_;
    }

private:
    static constexpr std::size_t max_recent_events = 32;
    mutable std::mutex mutex_;
    std::vector<event_summary> recent_;
};

class provider {
public:
    provider() = default;
    ~provider()
    {
        if (handle_) {
            ::EventUnregister(handle_);
        }
    }

    provider(const provider&) = delete;
    provider& operator=(const provider&) = delete;
    provider(provider&& other) noexcept : handle_(other.handle_)
    {
        other.handle_ = 0;
    }

    provider& operator=(provider&& other) noexcept
    {
        if (this != &other) {
            if (handle_) {
                ::EventUnregister(handle_);
            }
            handle_ = other.handle_;
            other.handle_ = 0;
        }
        return *this;
    }

    [[nodiscard]] static expected<provider> open(const GUID& id = demo_provider)
    {
        provider out;
        if (::EventRegister(&id, nullptr, nullptr, &out.handle_) != ERROR_SUCCESS) {
            return error_code::provider_register_failed;
        }
        return out;
    }

    [[nodiscard]] ULONG write(std::uint16_t id, std::uint8_t level = TRACE_LEVEL_INFORMATION) const
    {
        EVENT_DESCRIPTOR descriptor{};
        descriptor.Id = id;
        descriptor.Version = 1;
        descriptor.Level = level;
        descriptor.Opcode = EVENT_TRACE_TYPE_INFO;
        return ::EventWrite(handle_, &descriptor, 0, nullptr);
    }

private:
    REGHANDLE handle_ = 0;
};

class session {
public:
    session() = default;
    ~session() { stop(); }

    session(const session&) = delete;
    session& operator=(const session&) = delete;
    session(session&& other) noexcept :
        handle_(other.handle_),
        name_(std::move(other.name_)),
        storage_(std::move(other.storage_))
    {
        other.handle_ = 0;
    }

    session& operator=(session&& other) noexcept
    {
        if (this != &other) {
            stop();
            handle_ = other.handle_;
            name_ = std::move(other.name_);
            storage_ = std::move(other.storage_);
            other.handle_ = 0;
        }
        return *this;
    }

    [[nodiscard]] static expected<session> start(const std::wstring& name, const GUID& provider_id = demo_provider)
    {
        session out;
        out.name_ = name;
        out.storage_.resize(sizeof(EVENT_TRACE_PROPERTIES) + ((name.size() + 1) * sizeof(wchar_t)));

        auto* props = reinterpret_cast<EVENT_TRACE_PROPERTIES*>(out.storage_.data());
        props->Wnode.BufferSize = static_cast<ULONG>(out.storage_.size());
        props->Wnode.Flags = WNODE_FLAG_TRACED_GUID;
        props->Wnode.ClientContext = 1;
        props->LogFileMode = EVENT_TRACE_REAL_TIME_MODE;
        props->LoggerNameOffset = sizeof(EVENT_TRACE_PROPERTIES);

        const auto start_status = ::StartTraceW(&out.handle_, name.c_str(), props);
        if (start_status != ERROR_SUCCESS) {
            return error_code::start_trace_failed;
        }

        const auto enable_status = ::EnableTraceEx2(
            out.handle_,
            &provider_id,
            EVENT_CONTROL_CODE_ENABLE_PROVIDER,
            TRACE_LEVEL_VERBOSE,
            0,
            0,
            0,
            nullptr);

        if (enable_status != ERROR_SUCCESS) {
            out.stop();
            return error_code::enable_provider_failed;
        }

        return out;
    }

    void stop() noexcept
    {
        if (handle_) {
            ::ControlTraceW(handle_, name_.c_str(), reinterpret_cast<EVENT_TRACE_PROPERTIES*>(storage_.data()), EVENT_TRACE_CONTROL_STOP);
            handle_ = 0;
        }
    }

    [[nodiscard]] TRACEHANDLE handle() const noexcept { return handle_; }
    [[nodiscard]] const std::wstring& name() const noexcept { return name_; }

private:
    TRACEHANDLE handle_ = 0;
    std::wstring name_;
    std::vector<std::byte> storage_;
};

class realtime_consumer {
public:
    realtime_consumer() = default;

    [[nodiscard]] static expected<realtime_consumer> open(const std::wstring& session_name, event_counter& counter)
    {
        realtime_consumer out;
        out.counter_ = &counter;
        out.logfile_.LoggerName = const_cast<LPWSTR>(session_name.c_str());
        out.logfile_.ProcessTraceMode = PROCESS_TRACE_MODE_REAL_TIME | PROCESS_TRACE_MODE_EVENT_RECORD;
        out.logfile_.EventRecordCallback = &realtime_consumer::on_event;
        out.logfile_.Context = &counter;

        out.handle_ = ::OpenTraceW(&out.logfile_);
        if (out.handle_ == INVALID_PROCESSTRACE_HANDLE) {
            return error_code::open_trace_failed;
        }

        return out;
    }

    ~realtime_consumer()
    {
        if (handle_ != 0 && handle_ != INVALID_PROCESSTRACE_HANDLE) {
            ::CloseTrace(handle_);
        }
    }

    realtime_consumer(const realtime_consumer&) = delete;
    realtime_consumer& operator=(const realtime_consumer&) = delete;
    realtime_consumer(realtime_consumer&& other) noexcept :
        logfile_(other.logfile_),
        handle_(other.handle_),
        counter_(other.counter_)
    {
        other.handle_ = 0;
    }

    realtime_consumer& operator=(realtime_consumer&& other) noexcept
    {
        if (this != &other) {
            if (handle_ != 0 && handle_ != INVALID_PROCESSTRACE_HANDLE) {
                ::CloseTrace(handle_);
            }
            logfile_ = other.logfile_;
            handle_ = other.handle_;
            counter_ = other.counter_;
            other.handle_ = 0;
        }
        return *this;
    }

    [[nodiscard]] error_code process()
    {
        const auto status = ::ProcessTrace(&handle_, 1, nullptr, nullptr);
        return status == ERROR_SUCCESS ? error_code::ok : error_code::process_trace_failed;
    }

private:
    static void WINAPI on_event(EVENT_RECORD* record)
    {
        if (!record || !record->UserContext) {
            return;
        }

        auto* counter = static_cast<event_counter*>(record->UserContext);
        ++counter->total;
        counter->record(*record);
    }

    EVENT_TRACE_LOGFILEW logfile_{};
    TRACEHANDLE handle_ = 0;
    event_counter* counter_ = nullptr;
};

} // namespace etwmini
