#include "gui/crash/crash_window.h"

#include "hal_core/utilities/log.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include <cstdlib>

namespace hal
{
    namespace
    {
        CrashWindow* sWindow = nullptr;

        /**
         * Takes over the GUI thread when the work it was doing cannot be continued: a new event loop on top of the
         * abandoned call stack keeps the windows alive, so the user can save. When the application quits there is
         * nothing sane to return to, the process ends here.
         */
        void rescueEventLoop()
        {
            QEventLoop loop;
            QObject::connect(qApp, &QCoreApplication::aboutToQuit, &loop, &QEventLoop::quit);
            loop.exec();
            std::_Exit(0);
        }
    }    // namespace

    void CrashWindow::install()
    {
        crash_guard::set_report_handler([](const crash_guard::Report& report) {
            // called from the helper thread of the crash guard: only hand the report over to the GUI thread
            log_error("gui", "{}", report.details);
            if (!qApp)
                return;
            QMetaObject::invokeMethod(qApp, [report]() { CrashWindow::showReport(report); }, Qt::QueuedConnection);
        });
        crash_guard::set_main_thread_rescue(rescueEventLoop);
    }

    void CrashWindow::showReport(const crash_guard::Report& report)
    {
        if (!sWindow)
            sWindow = new CrashWindow(QApplication::activeWindow());
        sWindow->setReport(report);
        log_info("gui", "error window shown for: {}", report.summary);
        sWindow->show();
        sWindow->raise();
        sWindow->activateWindow();
    }

    CrashWindow::CrashWindow(QWidget* parent) : QDialog(parent), mReportCount(0)
    {
        setObjectName("crash-window");
        setWindowTitle("HAL recovered from an error");
        setModal(false);
        // the window belongs to the session, closing it must not delete it
        setAttribute(Qt::WA_DeleteOnClose, false);
        resize(720, 520);

        mHeadline = new QLabel(this);
        mHeadline->setObjectName("crash-headline");
        mHeadline->setWordWrap(true);
        mHeadline->setTextInteractionFlags(Qt::TextSelectableByMouse);
        QFont headlineFont = mHeadline->font();
        headlineFont.setPixelSize(16);
        headlineFont.setWeight(QFont::DemiBold);
        mHeadline->setFont(headlineFont);

        mExplanation = new QLabel(this);
        mExplanation->setWordWrap(true);

        mCounter = new QLabel(this);
        mCounter->setObjectName("crash-counter");

        mDetails = new QPlainTextEdit(this);
        mDetails->setReadOnly(true);
        mDetails->setLineWrapMode(QPlainTextEdit::NoWrap);
        mDetails->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

        mDumpButton  = new QPushButton("Show dump", this);
        mLogButton   = new QPushButton("Show log", this);
        mCopyButton  = new QPushButton("Copy details", this);
        mCloseButton = new QPushButton("Continue", this);
        mCloseButton->setProperty("primary", true);
        mCloseButton->setDefault(true);
        mDumpButton->setToolTip("Opens the folder of the minidump, which can be loaded into a debugger");
        mLogButton->setToolTip("Opens the folder of the log file of this session");

        connect(mDumpButton, &QPushButton::clicked, this, [this]() { showInFolder(mDumpPath); });
        connect(mLogButton, &QPushButton::clicked, this, [this]() {
            showInFolder(QString::fromStdWString(LogManager::get_instance()->get_file_name().wstring()));
        });
        connect(mCopyButton, &QPushButton::clicked, this, [this]() { QApplication::clipboard()->setText(mHeadline->text() + "\n\n" + mDetails->toPlainText()); });
        connect(mCloseButton, &QPushButton::clicked, this, &QDialog::hide);

        auto* buttons = new QHBoxLayout;
        buttons->setSpacing(8);
        buttons->addWidget(mDumpButton);
        buttons->addWidget(mLogButton);
        buttons->addWidget(mCopyButton);
        buttons->addStretch();
        buttons->addWidget(mCloseButton);

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(24, 20, 24, 20);
        layout->setSpacing(12);
        layout->addWidget(mHeadline);
        layout->addWidget(mExplanation);
        layout->addWidget(mDetails, 1);
        layout->addWidget(mCounter);
        layout->addLayout(buttons);
    }

    void CrashWindow::setReport(const crash_guard::Report& report)
    {
        ++mReportCount;
        mHeadline->setText(QString::fromStdString(report.summary));

        QString explanation;
        if (report.thread_stopped)
            explanation = QString("The %1 could not continue and was stopped. HAL keeps running, but what that thread was doing is lost. ").arg(QString::fromStdString(report.thread));
        else
            explanation = "The operation was cancelled and HAL keeps running. ";
        explanation += "An error like this can leave data half finished: save your work under a new name and restart HAL when it suits you.";
        mExplanation->setText(explanation);

        mDetails->setPlainText(QString::fromStdString(report.details));

        mDumpPath = QString::fromStdWString(report.dump.wstring());
        mDumpButton->setEnabled(!mDumpPath.isEmpty());

        QStringList counter;
        if (report.occurrences > 1)
            counter << QString("This error has happened %1 times.").arg(report.occurrences);
        if (mReportCount > 1)
            counter << QString("%1 errors in this session, this is the latest.").arg(mReportCount);
        mCounter->setText(counter.join("  "));
        mCounter->setVisible(!counter.isEmpty());
    }

    void CrashWindow::showInFolder(const QString& path) const
    {
        if (path.isEmpty())
            return;
        const QFileInfo info(path);
#ifdef _WIN32
        // opens the folder with the file selected
        if (info.exists() && QProcess::startDetached("explorer.exe", {"/select,", QDir::toNativeSeparators(info.absoluteFilePath())}))
            return;
#endif
        QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
    }
}    // namespace hal
