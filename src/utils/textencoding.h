/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TEXTENCODING_H
#define TEXTENCODING_H

#include <QByteArray>
#include <QString>

// C-Play writes its own files as UTF-8, but text from other programs is not always UTF-8:
// Uniview, older playlist tools and Notepad on Windows write UTF-16 or the ANSI code page
// (Windows-1252 for Swedish and other Western European languages). Read such text through
// these functions so that characters such as å, ä and ö survive.
namespace TextEncoding {

// The text of bytes read from a file or another program: UTF-8, UTF-16 or UTF-32 when the
// bytes start with a byte order mark (which is dropped), otherwise UTF-8 when the bytes are
// valid UTF-8, otherwise the system's ANSI code page (Windows-1252 outside Windows).
QString decode(const QByteArray &bytes);

// decode() as UTF-8 without a byte order mark, for JSON parsers, which accept only UTF-8.
// Returns bytes unchanged when they already are UTF-8 without a byte order mark.
QByteArray toUtf8(const QByteArray &bytes);

// Bytes in the system's ANSI code page (Windows-1252 outside Windows) as text. On Windows the
// code page is the system's, also when C-Play itself runs with UTF-8 as its code page.
QString fromAnsi(const QByteArray &bytes);

} // namespace TextEncoding

#endif // TEXTENCODING_H
