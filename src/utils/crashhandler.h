/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CRASHHANDLER_H
#define CRASHHANDLER_H

/**
 * Leaves a report when C-Play crashes: on Windows data/log/crash_<date>_<time>_<process>.dmp
 * (for a debugger) and a .txt with the version, the error and where it happened, next to the
 * executable, or in the folder for temporary files when that folder cannot be written. The
 * reports of the last crashes are kept. Windows still handles the crash as before afterwards.
 */
namespace CrashHandler {

/// Call first in main(). Also ends an uncaught exception with a report.
void install();

/// Sends the warnings and errors of Qt and QML to sgct::Log, and with it to the log files.
void logQtMessages();

} // namespace CrashHandler

#endif // CRASHHANDLER_H
