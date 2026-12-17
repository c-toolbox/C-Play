/*
 * SPDX-FileCopyrightText:
 * 2021-2026 Erik Sundén <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BUILDINFO_H
#define BUILDINFO_H

// Filled in at build time by cmake/CPlayBuildInfo.cmake (buildinfo.cpp in the build tree).
namespace BuildInfo {
const char* buildDate(); // yyyy-MM-dd, local time of the build
const char* gitBranch(); // empty if not built from a git checkout
const char* gitSha();    // short commit hash, empty if not built from a git checkout
}

#endif // BUILDINFO_H
