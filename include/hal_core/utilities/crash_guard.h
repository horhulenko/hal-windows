// MIT License
//
// Copyright (c) 2019 Ruhr University Bochum, Chair for Embedded Security. All Rights reserved.
// Copyright (c) 2019 Marc Fyrbiak, Sebastian Wallat, Max Hoffmann ("ORIGINAL AUTHORS"). All rights reserved.
// Copyright (c) 2021 Max Planck Institute for Security and Privacy. All Rights reserved.
// Copyright (c) 2021 Jörn Langheinrich, Julian Speith, Nils Albartus, René Walendy, Simon Klix ("ORIGINAL AUTHORS"). All Rights reserved.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

/**
 * @file crash_guard.h
 * @brief Keeps HAL running when its code, a plugin or a library crashes.
 *
 * A crash (access violation, stack overflow, division by zero, ...) normally ends the process at once. The crash guard
 * turns it into a C++ exception instead, hal::crash_guard::CrashError, that unwinds the stack to the next place that
 * can deal with it: the event loop of the GUI or the call of a plugin function from a Python script. Before that it
 * writes a minidump for later analysis and reports what happened through a handler, which the GUI uses to show an
 * error window. Where nothing can catch the exception the guard still keeps the process alive: a crashed worker thread
 * is stopped on its own, and the GUI thread falls back to a fresh event loop.
 *
 * A recovered crash leaves the program in a state nobody planned for (data half written, locks or memory not released).
 * The guard is about not losing the session, not about making the crash harmless.
 *
 * The implementation is specific to Windows, the functions do nothing on other platforms.
 */

#pragma once

#include "hal_core/defines.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>

namespace hal
{
    namespace crash_guard
    {
        /**
         * What is known about one crash or one unhandled error.
         */
        struct Report
        {
            u64 id = 0;                    ///< running number within the session
            u32 code = 0;                  ///< exception code of the operating system, 0 for a C++ exception
            u32 occurrences = 1;           ///< how often the same crash (same code at the same address) has happened
            std::string kind;              ///< e.g. "Access violation"
            std::string summary;           ///< one line: what happened and where
            std::string details;           ///< several lines: thread, address, module, call stack
            std::string thread;            ///< role of the thread, e.g. "GUI thread"
            std::filesystem::path dump;    ///< the minidump, empty if none was written
            bool thread_stopped = false;   ///< the thread could not continue and was stopped
        };

        /**
         * The exception a crash is turned into. It is a std::runtime_error, so code that reports unknown exceptions
         * (e.g. the Python bindings, which raise a RuntimeError) shows the summary of the crash.
         */
        class CrashError : public std::runtime_error
        {
        public:
            explicit CrashError(std::shared_ptr<const Report> report) : std::runtime_error(report ? report->summary : std::string("HAL crashed")), m_report(std::move(report))
            {
            }

            /**
             * @returns The report of the crash, never a nullptr.
             */
            const Report& report() const
            {
                static const Report empty;
                return m_report ? *m_report : empty;
            }

        private:
            std::shared_ptr<const Report> m_report;
        };

        /**
         * Installs the crash guard for the whole process. Call it once, early in main().
         */
        CORE_API void install();

        /**
         * Prepares the calling thread: crashes on it become CrashError exceptions and it keeps enough stack in reserve
         * to survive a stack overflow. Threads that never call this are prepared when their first crash happens, which
         * works for everything but a stack overflow.
         *
         * @param[in] role - What the thread does, shown in reports ("GUI thread", "Python script thread").
         */
        CORE_API void protect_current_thread(const std::string& role);

        /**
         * Has to be called after a CrashError was caught, on the thread that caught it. Restores what the crash used
         * up (the guard page of the stack after a stack overflow), so that the thread survives the next one as well.
         */
        CORE_API void recovered();

        /**
         * Sets the function that is told about every crash. It is called from a helper thread while the crashed thread
         * waits, so it must neither block for long nor touch objects that belong to another thread.
         *
         * @param[in] handler - The function, an empty one restores the default (a message on stderr).
         */
        CORE_API void set_report_handler(std::function<void(const Report&)> handler);

        /**
         * Sets the function that takes over the main thread when its work cannot be continued (a crash that nothing
         * can catch). The GUI passes a function that runs an event loop, so that the windows keep working. The function
         * should not return, the process ends if it does.
         *
         * @param[in] rescue - The function, a nullptr removes it.
         */
        CORE_API void set_main_thread_rescue(void (*rescue)());

        /**
         * Reports an error that is not a crash, e.g. an exception that reached the event loop, in the same way as a
         * crash: the handler is called, no dump is written.
         *
         * @param[in] kind - What kind of error it is, e.g. "Unhandled exception".
         * @param[in] message - The message of the error.
         */
        CORE_API void report_error(const std::string& kind, const std::string& message);

        /**
         * To be called from a handler of the abort signal: reports the abort and keeps the process alive like after a
         * crash that nothing can catch. Returns only if nothing can be done.
         */
        CORE_API void handle_abort();

        /**
         * @returns The directory the minidumps and their text reports are written to.
         */
        CORE_API std::filesystem::path dump_directory();

        /**
         * Crashes on purpose, to try out the crash handling (error window, dump, recovery).
         *
         * @param[in] kind - "access_violation", "stack_overflow", "division_by_zero", "exception" or "abort".
         */
        CORE_API void trigger_test_crash(const std::string& kind);
    }    // namespace crash_guard
}    // namespace hal
