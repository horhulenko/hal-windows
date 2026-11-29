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

#pragma once

#include "hal_core/utilities/crash_guard.h"

#include <QDialog>
#include <QString>

class QLabel;
class QPlainTextEdit;
class QPushButton;

namespace hal
{
    /**
     * @ingroup gui
     * @brief The window that is shown when HAL survived a crash or an unhandled error.
     *
     * It says what happened, shows the technical details and leads to the minidump and to the log file. There is one
     * window for the session: a new error replaces what the window shows and raises it, so a crash that repeats does
     * not bury the screen under windows.
     */
    class CrashWindow : public QDialog
    {
        Q_OBJECT

    public:
        /**
         * Shows the report in the window of the session. Has to be called on the GUI thread.
         *
         * @param[in] report - What the crash guard found out.
         */
        static void showReport(const crash_guard::Report& report);

        /**
         * Installs the crash handling of the GUI: reports open this window, and the GUI thread gets a rescue event
         * loop for the case that its work cannot be continued. To be called once the application object exists.
         */
        static void install();

    private:
        explicit CrashWindow(QWidget* parent = nullptr);

        void setReport(const crash_guard::Report& report);
        void showInFolder(const QString& path) const;

        QLabel* mHeadline;
        QLabel* mExplanation;
        QLabel* mCounter;
        QPlainTextEdit* mDetails;
        QPushButton* mDumpButton;
        QPushButton* mLogButton;
        QPushButton* mCopyButton;
        QPushButton* mCloseButton;

        QString mDumpPath;
        int mReportCount;
    };
}    // namespace hal
