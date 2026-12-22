/*
 * SPDX-FileCopyrightText: 2026 Erik Sunden <eriksunden85@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "../data/windows/file-associations.h"
#include "utils/documenttypes.h"
#include "utils/windowsfileassociations.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <qt_windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlwapi.h>

namespace {

constexpr auto Title = L"C-Play File Associations";
enum Group { Documents, Videos };

// What Explorer uses for this file type now: the name or the path of the app.
QString currentApp(const QString &suffix, ASSOCSTR what) {
    const std::wstring extension = L"." + suffix.toStdWString();
    wchar_t text[1024];
    DWORD size = ARRAYSIZE(text);
    return AssocQueryStringW(ASSOCF_INIT_IGNOREUNKNOWN, what, extension.c_str(), L"open", text, &size) == S_OK
        ? QString::fromWCharArray(text) : QString();
}

class FileTypeDialog {
public:
    explicit FileTypeDialog(const QString &player) : m_player(player) {}

    bool show() {
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES};
        InitCommonControlsEx(&controls);
        return DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_FILE_TYPES), nullptr,
                               dialogProc, reinterpret_cast<LPARAM>(this)) > 0;
    }

private:
    static INT_PTR CALLBACK dialogProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_INITDIALOG) {
            SetWindowLongPtrW(window, DWLP_USER, lParam);
            reinterpret_cast<FileTypeDialog *>(lParam)->initialize(window);
            return TRUE;
        }
        const auto self = reinterpret_cast<FileTypeDialog *>(GetWindowLongPtrW(window, DWLP_USER));
        if (!self || message != WM_COMMAND)
            return FALSE;
        switch (LOWORD(wParam)) {
        case IDC_ALL_VIDEOS:
            self->toggleVideos();
            return TRUE;
        case IDOK:
            if (self->apply())
                EndDialog(window, IDOK);
            return TRUE;
        case IDCANCEL:
            EndDialog(window, IDCANCEL);
            return TRUE;
        }
        return FALSE;
    }

    void initialize(HWND window) {
        m_window = window;
        m_list = GetDlgItem(window, IDC_FILE_TYPES);
        SetDlgItemTextW(window, IDC_PLAYER, m_player.toStdWString().c_str());
        const auto icon = [](int metric) {
            return reinterpret_cast<LPARAM>(LoadImageW(GetModuleHandleW(nullptr), L"IDI_ICON1", IMAGE_ICON,
                GetSystemMetrics(metric), GetSystemMetrics(metric), LR_SHARED));
        };
        SendMessageW(window, WM_SETICON, ICON_BIG, icon(SM_CXICON));
        SendMessageW(window, WM_SETICON, ICON_SMALL, icon(SM_CXSMICON));

        ListView_SetExtendedListViewStyle(m_list, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        RECT area;
        GetClientRect(m_list, &area);
        const int width = area.right - GetSystemMetrics(SM_CXVSCROLL);
        addColumn(0, L"Extension", width * 26 / 100);
        addColumn(1, L"File type", width * 40 / 100);
        addColumn(2, L"Opens with", width * 34 / 100);
        ListView_EnableGroupView(m_list, TRUE);
        addGroup(Documents, L"C-Play");
        addGroup(Videos, L"Video");

        // The first time, suggest C-Play's own files and leave the videos to the user.
        QStringList checked = WindowsFileOpen::registeredSuffixes();
        if (checked.isEmpty())
            checked = WindowsFileOpen::documentSuffixes();
        for (const auto &entry : DocumentTypes::Extensions)
            addType(entry.suffix, entry.type.description, Documents, checked);
        for (const auto &format : DocumentTypes::VideoFormats)
            addType(format.suffix, format.description, Videos, checked);
        ListView_SetItemState(m_list, 0, LVIS_FOCUSED, LVIS_FOCUSED);
    }

    void addColumn(int index, const wchar_t *text, int width) {
        LVCOLUMNW column{};
        column.mask = LVCF_TEXT | LVCF_WIDTH;
        column.pszText = const_cast<wchar_t *>(text);
        column.cx = width;
        SendMessageW(m_list, LVM_INSERTCOLUMNW, index, reinterpret_cast<LPARAM>(&column));
    }

    void addGroup(Group id, const wchar_t *text) {
        LVGROUP group{};
        group.cbSize = sizeof(group);
        group.mask = LVGF_HEADER | LVGF_GROUPID;
        group.pszHeader = const_cast<wchar_t *>(text);
        group.iGroupId = id;
        ListView_InsertGroup(m_list, -1, &group);
    }

    void addType(const char *suffix, const char *description, Group group, const QStringList &checked) {
        const QString name = QString::fromLatin1(suffix);
        std::wstring text = L"." + name.toStdWString();
        LVITEMW item{};
        item.mask = LVIF_TEXT | LVIF_GROUPID;
        item.iItem = static_cast<int>(m_types.size());
        item.iGroupId = group;
        item.pszText = text.data();
        const int row = static_cast<int>(SendMessageW(m_list, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&item)));
        m_types.append({name, group});
        setText(row, 1, QString::fromLatin1(description));
        setText(row, 2, currentApp(name, ASSOCSTR_FRIENDLYAPPNAME));
        ListView_SetCheckState(m_list, row, checked.contains(name));
    }

    void setText(int row, int column, const QString &value) {
        std::wstring text = value.toStdWString();
        LVITEMW item{};
        item.iSubItem = column;
        item.pszText = text.data();
        SendMessageW(m_list, LVM_SETITEMTEXTW, row, reinterpret_cast<LPARAM>(&item));
    }

    // Checks every video format, or clears them when all are checked already.
    void toggleVideos() {
        bool all = true;
        for (int row = 0; row < m_types.size(); ++row)
            all = all && (m_types[row].group != Videos || ListView_GetCheckState(m_list, row));
        for (int row = 0; row < m_types.size(); ++row) {
            if (m_types[row].group == Videos)
                ListView_SetCheckState(m_list, row, !all);
        }
    }

    bool apply() {
        QStringList selected;
        for (int row = 0; row < m_types.size(); ++row) {
            if (ListView_GetCheckState(m_list, row))
                selected.append(m_types[row].suffix);
        }
        if (!WindowsFileOpen::selectFileAssociations(m_player, selected)) {
            MessageBoxW(m_window, L"Could not register the file types for this Windows user.", Title, MB_ICONERROR);
            return false;
        }

        // Windows lets only the user replace an app that already opens a file type.
        QStringList others;
        for (const QString &suffix : std::as_const(selected)) {
            if (currentApp(suffix, ASSOCSTR_EXECUTABLE).compare(m_player, Qt::CaseInsensitive) != 0)
                others.append(QStringLiteral(".") + suffix);
        }
        if (others.isEmpty()) {
            MessageBoxW(m_window, selected.isEmpty() ? L"C-Play is no longer registered for any file types."
                                                     : L"The selected files now open with C-Play.",
                        Title, MB_ICONINFORMATION);
            return true;
        }
        const QString message = QStringLiteral(
            "The selected file types are registered, and C-Play is listed under Open with in Explorer.\n\n"
            "These still open with another app: %1\n\n"
            "To open them with a double-click, choose C-Play in Windows Default apps. Open Default apps now?")
            .arg(others.join(QStringLiteral(", ")));
        if (MessageBoxW(m_window, message.toStdWString().c_str(), Title, MB_ICONINFORMATION | MB_YESNO) == IDYES) {
            const auto result = ShellExecuteW(m_window, L"open", L"ms-settings:defaultapps?registeredAppUser=C-Play",
                                              nullptr, nullptr, SW_SHOWNORMAL);
            if (reinterpret_cast<INT_PTR>(result) <= 32)
                MessageBoxW(m_window, L"Choose C-Play in Windows Settings > Apps > Default apps.", Title, MB_OK);
        }
        return true;
    }

    struct Row {
        QString suffix;
        Group group;
    };
    const QString m_player;
    QList<Row> m_types;
    HWND m_window = nullptr;
    HWND m_list = nullptr;
};

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    // Explorer, shortcuts and NSIS may all start us with a different working directory.
    const QString player = QDir::toNativeSeparators(app.applicationDirPath() + QStringLiteral("/C-Play.exe"));
    QStringList args = app.arguments().mid(1);
    if (args.isEmpty()) {
        if (!QFileInfo(player).isFile()) {
            MessageBoxW(nullptr, L"Run this tool from the same folder as C-Play.exe.", Title, MB_ICONERROR);
            return 1;
        }
        return FileTypeDialog(player).show() ? 0 : 1;
    }

    const QString option = args.takeFirst();
    const bool remove = option == QStringLiteral("--unregister-file-types");
    if ((!remove && option != QStringLiteral("--register-file-types")) || (remove && !args.isEmpty()))
        return 2;
    // Video formats to add, as in "--register-file-types mp4 .mkv".
    for (QString &suffix : args) {
        suffix = suffix.toLower();
        if (suffix.startsWith(QLatin1Char('.')))
            suffix.remove(0, 1);
        if (!DocumentTypes::isVideoSuffix(suffix))
            return 2;
    }
    return WindowsFileOpen::setFileAssociations(!remove, player, args) ? 0 : 1;
}
