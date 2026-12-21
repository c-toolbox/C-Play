/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "utils/windowsfileassociations.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <qt_windows.h>
#include <shellapi.h>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    const bool interactive = args.size() == 1;
    const QString option = args.value(1);
    const bool remove = option == QStringLiteral("--unregister-file-types");
    if (args.size() > 2 || (!interactive && !remove && option != QStringLiteral("--register-file-types")))
        return 2;

    // Explorer, shortcuts and NSIS may all start us with a different working directory.
    const QString player = QDir::toNativeSeparators(app.applicationDirPath() + QStringLiteral("/C-Play.exe"));
    constexpr auto title = L"C-Play File Associations";
    if (!WindowsFileOpen::setFileAssociations(!remove, player)) {
        if (interactive) {
            MessageBoxW(nullptr, QFileInfo(player).isFile()
                ? L"Could not register C-Play file types for this Windows user."
                : L"Run this tool from the same folder as C-Play.exe.", title, MB_ICONERROR);
        }
        return 1;
    }

    if (interactive) {
        const QString message = QStringLiteral(
            "Registered C-Play files, playlists, presentations and multi-video compositions for this Windows user.\n\n"
            "%1\n\nIf another app already opens these files, choose C-Play in Default apps.\n\n"
            "Open Default apps now?").arg(player);
        if (MessageBoxW(nullptr, message.toStdWString().c_str(), title,
                        MB_ICONINFORMATION | MB_YESNO | MB_DEFBUTTON2) == IDYES) {
            const auto result = ShellExecuteW(nullptr, L"open", L"ms-settings:defaultapps?registeredAppUser=C-Play",
                                              nullptr, nullptr, SW_SHOWNORMAL);
            if (reinterpret_cast<INT_PTR>(result) <= 32)
                MessageBoxW(nullptr, L"Choose C-Play in Windows Settings > Apps > Default apps.", title, MB_OK);
        }
    }
    return 0;
}
