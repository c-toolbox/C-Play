/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "textencoding.h"

#include <QStringDecoder>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace TextEncoding {

namespace {

// Windows-1252 differs from Latin-1 only in 0x80-0x9F. The five bytes it leaves undefined
// map to the C1 control character of the same value, as Windows does.
constexpr char16_t kWindows1252C1[32] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
};

QString fromWindows1252(const QByteArray &bytes) {
    QString text(bytes.size(), Qt::Uninitialized);
    QChar *out = text.data();
    for (const char byte : bytes) {
        const auto c = static_cast<unsigned char>(byte);
        *out++ = QChar(c >= 0x80 && c < 0xA0 ? kWindows1252C1[c - 0x80] : char16_t(c));
    }
    return text;
}

bool isUtf8WithoutBom(const QByteArray &bytes) {
    if (QStringConverter::encodingForData(bytes).has_value())
        return false;
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    [[maybe_unused]] const QString text = decoder(bytes);
    return !decoder.hasError();
}

} // namespace

QString fromAnsi(const QByteArray &bytes) {
    if (bytes.isEmpty())
        return QString();
#ifdef Q_OS_WIN
    // GetACP() would give UTF-8 here: the C-Play manifest sets UTF-8 as the process code page.
    UINT codePage = 0;
    if (GetLocaleInfoEx(LOCALE_NAME_SYSTEM_DEFAULT, LOCALE_IDEFAULTANSICODEPAGE | LOCALE_RETURN_NUMBER,
                        reinterpret_cast<LPWSTR>(&codePage), sizeof(codePage) / sizeof(WCHAR)) > 0
        && codePage != 0 && codePage != CP_UTF8) {
        const int length = MultiByteToWideChar(codePage, 0, bytes.constData(), int(bytes.size()), nullptr, 0);
        if (length > 0) {
            QString text(length, Qt::Uninitialized);
            MultiByteToWideChar(codePage, 0, bytes.constData(), int(bytes.size()),
                                reinterpret_cast<wchar_t *>(text.data()), length);
            return text;
        }
    }
#endif
    return fromWindows1252(bytes);
}

QString decode(const QByteArray &bytes) {
    if (const auto encoding = QStringConverter::encodingForData(bytes)) {
        // The default flags drop the byte order mark.
        QStringDecoder decoder(*encoding);
        return decoder(bytes);
    }
    QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString text = utf8(bytes);
    return utf8.hasError() ? fromAnsi(bytes) : text;
}

QByteArray toUtf8(const QByteArray &bytes) {
    return isUtf8WithoutBom(bytes) ? bytes : decode(bytes).toUtf8();
}

} // namespace TextEncoding
