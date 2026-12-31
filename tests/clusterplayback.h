// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>
#include <vector>

class BaseLayer;

namespace PlaybackTest {
extern bool active;
void initialize();
void recordSeek();
void recordSpeed(double position, double rate);
void startMaster();
void sampleMaster(unsigned int texture);
void sampleNode(BaseLayer &mainVideo, BaseLayer *outgoing, BaseLayer *foreground,
                const std::vector<std::shared_ptr<BaseLayer>> &slides,
                const std::vector<std::shared_ptr<BaseLayer>> &shown);
} // namespace PlaybackTest
