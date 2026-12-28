/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DRIVERTHREAD_H
#define DRIVERTHREAD_H

/**
 * NVIDIA's driver can move the OpenGL work of a program to a thread of its own. The program then
 * waits for that thread in a busy loop, which kept a whole processor core per C-Play process
 * occupied, even with nothing to show. The driver does not use such a thread while messages of
 * OpenGL are requested at the time of the call. No messages are collected: they are all disabled.
 *
 * Call it once for each OpenGL context, with that context current. The driver's extra thread
 * stays when the environment variable CPLAY_DRIVER_THREAD is 1.
 */
void avoidDriverThread();

#endif // DRIVERTHREAD_H
