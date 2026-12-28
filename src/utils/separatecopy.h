/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SEPARATECOPY_H
#define SEPARATECOPY_H

#include <QList>

/**
 * A copy of a list that several threads use. A plain copy of a QList shares its storage, and then
 * the next access through the original, even list[i] or a loop that only reads, moves the original
 * to new storage: under a loop that is running over it, in the thread that owns the list.
 */
template <typename T>
QList<T> separateCopy(const QList<T> &list) {
    return QList<T>(list.cbegin(), list.cend());
}

#endif // SEPARATECOPY_H
