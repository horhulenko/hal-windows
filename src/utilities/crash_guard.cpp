#include "hal_core/utilities/crash_guard.h"

#ifdef _WIN32

#include <windows.h>

#include <dbghelp.h>
#include <eh.h>
#include <malloc.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <map>
#include <mutex>
#include <sstream>
#include <vector>

namespace hal
{
    namespace crash_guard
    {
        namespace
        {
            /** Exception code MSVC uses for C++ exceptions. */
            constexpr DWORD CPP_EXCEPTION = 0xE06D7363;

            /** Dumps are a few megabytes each, a crash that repeats must not fill the disk. */
            constexpr u32 MAX_DUMPS_PER_SESSION = 25;

            /** Stack kept in reserve on protected threads, enough to report a stack overflow and to unwind from it. */
            constexpr ULONG STACK_GUARANTEE = 256 * 1024;

            std::atomic<bool> g_installed{false};
            DWORD g_main_thread   = 0;
            DWORD g_helper_thread = 0;
            void (*g_rescue)()    = nullptr;
            std::terminate_handler g_previous_terminate      = nullptr;
            LPTOP_LEVEL_EXCEPTION_FILTER g_previous_filter   = nullptr;

            // one crash is captured at a time: the crashed thread fills the request and waits for the helper thread
            CRITICAL_SECTION g_capture_lock;
            HANDLE g_request_event = nullptr;
            HANDLE g_done_event    = nullptr;
            struct Request
            {
                EXCEPTION_POINTERS* pointers = nullptr;
                DWORD thread_id              = 0;
                bool thread_stopped          = false;
                std::string kind;
                std::string message;
                std::shared_ptr<const Report> result;
            } g_request;

            // roles of the threads, the handler and the crashes seen so far
            std::mutex g_state_lock;
            std::map<DWORD, std::string> g_roles;
            std::function<void(const Report&)> g_handler;
            struct Seen
            {
                DWORD code;
                void* address;
                u32 count;
                std::filesystem::path dump;
            };
            std::vector<Seen> g_seen;
            u64 g_next_id      = 1;
            u32 g_dumps_written = 0;

            thread_local bool t_prepared   = false;
            thread_local bool t_overflowed = false;

            bool is_fatal(DWORD code)
            {
                switch (code)
                {
                    case EXCEPTION_ACCESS_VIOLATION:
                    case EXCEPTION_STACK_OVERFLOW:
                    case EXCEPTION_ILLEGAL_INSTRUCTION:
                    case EXCEPTION_PRIV_INSTRUCTION:
                    case EXCEPTION_INT_DIVIDE_BY_ZERO:
                    case EXCEPTION_INT_OVERFLOW:
                    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
                    case EXCEPTION_DATATYPE_MISALIGNMENT:
                    case EXCEPTION_IN_PAGE_ERROR:
                    case EXCEPTION_FLT_DIVIDE_BY_ZERO:
                    case EXCEPTION_FLT_INVALID_OPERATION:
                    case EXCEPTION_FLT_OVERFLOW:
                    case EXCEPTION_FLT_STACK_CHECK:
                    case EXCEPTION_FLT_UNDERFLOW:
                        return true;
                    default:
                        return false;
                }
            }

            const char* kind_of(DWORD code)
            {
                switch (code)
                {
                    case EXCEPTION_ACCESS_VIOLATION:
                        return "Access violation";
                    case EXCEPTION_STACK_OVERFLOW:
                        return "Stack overflow";
                    case EXCEPTION_ILLEGAL_INSTRUCTION:
                        return "Illegal instruction";
                    case EXCEPTION_PRIV_INSTRUCTION:
                        return "Privileged instruction";
                    case EXCEPTION_INT_DIVIDE_BY_ZERO:
                        return "Integer division by zero";
                    case EXCEPTION_INT_OVERFLOW:
                        return "Integer overflow";
                    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED:
                        return "Array bounds exceeded";
                    case EXCEPTION_DATATYPE_MISALIGNMENT:
                        return "Misaligned data access";
                    case EXCEPTION_IN_PAGE_ERROR:
                        return "Page could not be loaded";
                    default:
                        return "Floating point error";
                }
            }

            std::string to_utf8(const std::wstring& text)
            {
                if (text.empty())
                    return std::string();
                const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
                std::string result(size, '\0');
                WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
                return result;
            }

            std::string hex(u64 value)
            {
                char buffer[32];
                std::snprintf(buffer, sizeof(buffer), "0x%llx", static_cast<unsigned long long>(value));
                return buffer;
            }

            /** "module.dll+0x1234" for an address inside a loaded module, the plain address otherwise. */
            std::string module_and_offset(const void* address)
            {
                HMODULE module = nullptr;
                if (address && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(address), &module) && module)
                {
                    wchar_t path[MAX_PATH];
                    const DWORD length = GetModuleFileNameW(module, path, MAX_PATH);
                    std::wstring name(path, length);
                    const size_t slash = name.find_last_of(L"\\/");
                    if (slash != std::wstring::npos)
                        name = name.substr(slash + 1);
                    return to_utf8(name) + "+" + hex(reinterpret_cast<u64>(address) - reinterpret_cast<u64>(module));
                }
                return hex(reinterpret_cast<u64>(address));
            }

            /** Call stack of the crashed thread. Runs on the helper thread, the debug help library is not thread safe. */
            std::vector<std::string> call_stack(DWORD thread_id, const CONTEXT* crash_context)
            {
                std::vector<std::string> frames;
#ifdef _M_X64
                if (!crash_context)
                    return frames;

                static bool symbols_ready = false;
                HANDLE process            = GetCurrentProcess();
                if (!symbols_ready)
                {
                    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
                    symbols_ready = SymInitialize(process, nullptr, TRUE) != FALSE;
                }

                HANDLE thread = OpenThread(THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION | THREAD_SUSPEND_RESUME, FALSE, thread_id);
                if (!thread)
                    return frames;

                CONTEXT context = *crash_context;
                STACKFRAME64 frame{};
                frame.AddrPC.Offset    = context.Rip;
                frame.AddrPC.Mode      = AddrModeFlat;
                frame.AddrFrame.Offset = context.Rbp;
                frame.AddrFrame.Mode   = AddrModeFlat;
                frame.AddrStack.Offset = context.Rsp;
                frame.AddrStack.Mode   = AddrModeFlat;

                alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 256];
                for (int i = 0; i < 32; ++i)
                {
                    if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, &context, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr))
                        break;
                    if (frame.AddrPC.Offset == 0)
                        break;

                    std::string line = module_and_offset(reinterpret_cast<const void*>(frame.AddrPC.Offset));
                    auto* symbol          = reinterpret_cast<SYMBOL_INFO*>(buffer);
                    symbol->SizeOfStruct  = sizeof(SYMBOL_INFO);
                    symbol->MaxNameLen    = 255;
                    DWORD64 displacement  = 0;
                    // without debug information the name is the nearest exported function, good enough to find the area
                    if (symbols_ready && SymFromAddr(process, frame.AddrPC.Offset, &displacement, symbol))
                        line += "  (" + std::string(symbol->Name) + "+" + hex(displacement) + ")";
                    frames.push_back(line);
                }
                CloseHandle(thread);
#else
                (void)thread_id;
                (void)crash_context;
#endif
                return frames;
            }

            std::string time_stamp()
            {
                SYSTEMTIME now;
                GetLocalTime(&now);
                char buffer[64];
                std::snprintf(buffer, sizeof(buffer), "%04d%02d%02d-%02d%02d%02d", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
                return buffer;
            }

            bool write_dump(const std::filesystem::path& path, EXCEPTION_POINTERS* pointers, DWORD thread_id)
            {
                HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (file == INVALID_HANDLE_VALUE)
                    return false;

                MINIDUMP_EXCEPTION_INFORMATION info{};
                info.ThreadId          = thread_id;
                info.ExceptionPointers = pointers;
                info.ClientPointers    = FALSE;
                const auto type        = static_cast<MINIDUMP_TYPE>(MiniDumpNormal | MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
                const BOOL ok          = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, type, pointers ? &info : nullptr, nullptr, nullptr);
                CloseHandle(file);
                if (!ok)
                    DeleteFileW(path.c_str());
                return ok != FALSE;
            }

            void default_handler(const Report& report)
            {
                std::fprintf(stderr, "hal: %s\n", report.summary.c_str());
                if (!report.dump.empty())
                    std::fprintf(stderr, "hal: dump written to %s\n", report.dump.string().c_str());
                std::fflush(stderr);
            }

            /** Builds the report of the pending request. Runs on the helper thread. */
            std::shared_ptr<const Report> process_request(const Request& request)
            {
                auto report            = std::make_shared<Report>();
                report->thread_stopped = request.thread_stopped;

                const EXCEPTION_RECORD* record = request.pointers ? request.pointers->ExceptionRecord : nullptr;
                void* address                  = record ? record->ExceptionAddress : nullptr;
                report->code                   = record ? record->ExceptionCode : 0;
                report->kind                   = !request.kind.empty() ? request.kind : (record ? kind_of(record->ExceptionCode) : "Error");

                std::function<void(const Report&)> handler;
                bool first_occurrence = true;
                {
                    std::lock_guard<std::mutex> lock(g_state_lock);
                    report->id = g_next_id++;
                    if (const auto it = g_roles.find(request.thread_id); it != g_roles.end())
                        report->thread = it->second;
                    else
                        report->thread = (request.thread_id == g_main_thread) ? "main thread" : "worker thread";
                    handler = g_handler;

                    if (record)
                    {
                        for (Seen& seen : g_seen)
                        {
                            if (seen.code == record->ExceptionCode && seen.address == address)
                            {
                                first_occurrence    = false;
                                report->occurrences = ++seen.count;
                                report->dump        = seen.dump;
                                break;
                            }
                        }
                    }
                }

                // one line that says what happened and where
                std::string where = record ? module_and_offset(address) : std::string();
                report->summary   = report->kind;
                if (record)
                {
                    report->summary += " in " + where;
                    if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)
                    {
                        const char* access = record->ExceptionInformation[0] == 0 ? "reading" : (record->ExceptionInformation[0] == 1 ? "writing" : "executing");
                        report->summary += std::string(" while ") + access + " address " + hex(record->ExceptionInformation[1]);
                    }
                }
                if (!request.message.empty())
                    report->summary += ": " + request.message;

                std::ostringstream details;
                details << report->summary << "\n";
                details << "Thread: " << report->thread << " (ID " << request.thread_id << ")";
                if (report->thread_stopped)
                    details << ", stopped because it could not continue";
                details << "\n";
                if (record)
                {
                    details << "Exception code: " << hex(record->ExceptionCode) << "\n";
                    details << "Address: " << hex(reinterpret_cast<u64>(address)) << " (" << where << ")\n";
                    const std::vector<std::string> frames = call_stack(request.thread_id, request.pointers->ContextRecord);
                    if (!frames.empty())
                    {
                        details << "Call stack:\n";
                        for (const std::string& frame : frames)
                            details << "  " << frame << "\n";
                    }
                }

                // the dump, once per distinct crash
                if (record && first_occurrence)
                {
                    bool may_write = false;
                    {
                        std::lock_guard<std::mutex> lock(g_state_lock);
                        may_write = g_dumps_written < MAX_DUMPS_PER_SESSION;
                    }
                    if (may_write)
                    {
                        std::error_code ignored;
                        const std::filesystem::path directory = dump_directory();
                        std::filesystem::create_directories(directory, ignored);
                        const std::string name               = "hal-" + time_stamp() + "-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(report->id);
                        const std::filesystem::path dump     = directory / (name + ".dmp");
                        if (write_dump(dump, request.pointers, request.thread_id))
                        {
                            report->dump = dump;
                            details << "Dump: " << dump.string() << "\n";
                            if (FILE* text = _wfopen((directory / (name + ".txt")).c_str(), L"w"))
                            {
                                std::fputs(details.str().c_str(), text);
                                std::fclose(text);
                            }
                        }
                    }
                    std::lock_guard<std::mutex> lock(g_state_lock);
                    if (!report->dump.empty())
                        ++g_dumps_written;
                    g_seen.push_back({record->ExceptionCode, address, 1, report->dump});
                }
                else if (!report->dump.empty())
                {
                    details << "Dump (of the first occurrence): " << report->dump.string() << "\n";
                }
                if (report->occurrences > 1)
                    details << "This crash has happened " << report->occurrences << " times in this session.\n";

                report->details = details.str();

                if (handler)
                    handler(*report);
                else
                    default_handler(*report);
                return report;
            }

            DWORD WINAPI helper_thread(LPVOID)
            {
                for (;;)
                {
                    WaitForSingleObject(g_request_event, INFINITE);
                    try
                    {
                        g_request.result = process_request(g_request);
                    }
                    catch (...)
                    {
                        g_request.result.reset();
                    }
                    SetEvent(g_done_event);
                }
            }

            /** Hands a crash or an error to the helper thread and waits for the report. */
            std::shared_ptr<const Report> capture(EXCEPTION_POINTERS* pointers, bool thread_stopped, const std::string& kind, const std::string& message)
            {
                if (!g_installed || GetCurrentThreadId() == g_helper_thread)
                    return nullptr;

                EnterCriticalSection(&g_capture_lock);
                g_request.pointers       = pointers;
                g_request.thread_id      = GetCurrentThreadId();
                g_request.thread_stopped = thread_stopped;
                g_request.kind           = kind;
                g_request.message        = message;
                g_request.result.reset();
                ResetEvent(g_done_event);
                SetEvent(g_request_event);
                WaitForSingleObject(g_done_event, 60000);
                std::shared_ptr<const Report> result = g_request.result;
                LeaveCriticalSection(&g_capture_lock);
                return result;
            }

            /**
             * Called when the current thread cannot continue. A worker thread is stopped on its own; the main thread
             * hands over to the rescue function of the GUI. Returns only if neither is possible.
             */
            void keep_process_alive()
            {
                if (GetCurrentThreadId() != g_main_thread)
                    ExitThread(1);

                if (g_rescue)
                {
                    g_rescue();
                    ExitProcess(1);
                }
            }

            void on_terminate();

            /** Per-thread settings that turn a crash into an exception. Cheap, also called while a crash is dispatched. */
            void prepare_thread()
            {
                if (t_prepared)
                    return;
                t_prepared = true;
                _set_se_translator([](unsigned int code, EXCEPTION_POINTERS* pointers) {
                    if (!is_fatal(code))
                        return;    // not a crash, let the regular handling go on
                    if (code == EXCEPTION_STACK_OVERFLOW)
                        t_overflowed = true;
                    throw CrashError(capture(pointers, false, std::string(), std::string()));
                });
                std::set_terminate(on_terminate);
            }

            /** The terminate handler: an exception that nothing caught, or one that hit a noexcept function. */
            void on_terminate()
            {
                static thread_local bool handling = false;
                if (!handling)
                {
                    handling = true;
                    std::string kind    = "Unhandled exception";
                    std::string message = "of unknown type";
                    if (std::exception_ptr current = std::current_exception())
                    {
                        try
                        {
                            std::rethrow_exception(current);
                        }
                        catch (const CrashError& e)
                        {
                            // the crash itself has been reported already
                            kind    = "Thread could not recover";
                            message = e.what();
                        }
                        catch (const std::exception& e)
                        {
                            message = e.what();
                        }
                        catch (...)
                        {
                        }
                    }
                    const bool can_survive = (GetCurrentThreadId() != g_main_thread) || g_rescue != nullptr;
                    capture(nullptr, can_survive, kind, message);
                    keep_process_alive();
                }
                if (g_previous_terminate)
                    g_previous_terminate();
                std::abort();
            }

            /** Sees every exception first. Only makes sure that the thread it happens on is prepared. */
            LONG CALLBACK first_chance(EXCEPTION_POINTERS* pointers)
            {
                const DWORD code = pointers->ExceptionRecord->ExceptionCode;
                if (is_fatal(code) || code == CPP_EXCEPTION)
                    prepare_thread();
                return EXCEPTION_CONTINUE_SEARCH;
            }

            /** The last resort: a crash that no frame on the stack could turn into an exception or catch. */
            LONG WINAPI unhandled(EXCEPTION_POINTERS* pointers)
            {
                const DWORD code = pointers->ExceptionRecord->ExceptionCode;
                if (!is_fatal(code))
                    return g_previous_filter ? g_previous_filter(pointers) : EXCEPTION_CONTINUE_SEARCH;

                const bool main_thread = GetCurrentThreadId() == g_main_thread;
                // after a stack overflow there is no stack left to run an event loop on
                const bool can_survive = !main_thread || (g_rescue != nullptr && code != EXCEPTION_STACK_OVERFLOW);
                capture(pointers, can_survive, std::string(), std::string());
                if (can_survive)
                    keep_process_alive();
                return g_previous_filter ? g_previous_filter(pointers) : EXCEPTION_CONTINUE_SEARCH;
            }
        }    // namespace

        void install()
        {
            bool expected = false;
            if (!g_installed.compare_exchange_strong(expected, true))
                return;

            g_main_thread = GetCurrentThreadId();
            InitializeCriticalSection(&g_capture_lock);
            g_request_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            g_done_event    = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            CreateThread(nullptr, 0, helper_thread, nullptr, 0, &g_helper_thread);

            g_previous_terminate = std::get_terminate();
            AddVectoredExceptionHandler(1, first_chance);
            g_previous_filter = SetUnhandledExceptionFilter(unhandled);

            // errors the C runtime would end the process for
            _set_invalid_parameter_handler([](const wchar_t*, const wchar_t* function, const wchar_t*, unsigned int, uintptr_t) {
                throw std::runtime_error("invalid argument passed to the C runtime function " + (function ? to_utf8(function) : std::string("(unknown)")));
            });
            _set_purecall_handler([]() { throw std::runtime_error("a pure virtual function was called, an object was used after its destruction"); });

            protect_current_thread("main thread");
        }

        void protect_current_thread(const std::string& role)
        {
            prepare_thread();
            ULONG guarantee = STACK_GUARANTEE;
            SetThreadStackGuarantee(&guarantee);
            std::lock_guard<std::mutex> lock(g_state_lock);
            g_roles[GetCurrentThreadId()] = role;
        }

        void recovered()
        {
            if (t_overflowed)
            {
                t_overflowed = false;
                _resetstkoflw();
            }
        }

        void set_report_handler(std::function<void(const Report&)> handler)
        {
            std::lock_guard<std::mutex> lock(g_state_lock);
            g_handler = std::move(handler);
        }

        void set_main_thread_rescue(void (*rescue)())
        {
            g_rescue = rescue;
        }

        void report_error(const std::string& kind, const std::string& message)
        {
            capture(nullptr, false, kind, message);
        }

        void handle_abort()
        {
            const bool can_survive = (GetCurrentThreadId() != g_main_thread) || g_rescue != nullptr;
            capture(nullptr, can_survive, "Abnormal termination", "abort() was called, usually after a failed assertion or a fatal error of a library");
            keep_process_alive();
        }

#pragma warning(push)
#pragma warning(disable : 4717)    // recursive on all control paths: that is the point
#pragma optimize("", off)
        static int overflow_the_stack(int depth)
        {
            volatile char padding[512];
            padding[0] = static_cast<char>(depth);
            return overflow_the_stack(depth + 1) + padding[0];
        }

        void trigger_test_crash(const std::string& kind)
        {
            if (kind == "stack_overflow")
            {
                overflow_the_stack(0);
            }
            else if (kind == "division_by_zero")
            {
                volatile int zero = 0;
                volatile int result = 1 / zero;
                (void)result;
            }
            else if (kind == "exception")
            {
                throw std::logic_error("test exception of the crash guard");
            }
            else if (kind == "abort")
            {
                std::abort();
            }
            else
            {
                volatile int* nowhere = nullptr;
                *nowhere = 42;
            }
        }
#pragma optimize("", on)
#pragma warning(pop)

        std::filesystem::path dump_directory()
        {
            const wchar_t* local = _wgetenv(L"LOCALAPPDATA");
            std::filesystem::path base = local ? std::filesystem::path(local) : std::filesystem::temp_directory_path();
            return base / "hal" / "crashes";
        }
    }    // namespace crash_guard
}    // namespace hal

#else    // not Windows: the operating system's own handling stays in place

namespace hal
{
    namespace crash_guard
    {
        void install()
        {
        }

        void protect_current_thread(const std::string&)
        {
        }

        void recovered()
        {
        }

        void set_report_handler(std::function<void(const Report&)>)
        {
        }

        void set_main_thread_rescue(void (*)())
        {
        }

        void report_error(const std::string&, const std::string&)
        {
        }

        void handle_abort()
        {
        }

        std::filesystem::path dump_directory()
        {
            return std::filesystem::temp_directory_path();
        }

        void trigger_test_crash(const std::string&)
        {
        }
    }    // namespace crash_guard
}    // namespace hal

#endif
