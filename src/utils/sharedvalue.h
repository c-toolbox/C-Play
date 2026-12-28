// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <sgct/shareddata.h>
#include <cstddef>
#include <mutex>
#include <utility>
#include <vector>

// A value that one thread changes while others read it, for types that std::atomic does not
// take, such as std::string. Readers get a copy.
template <typename T>
class SharedValue {
public:
    SharedValue() = default;
    explicit SharedValue(T value) : m_value(std::move(value)) {}

    T get() const {
        const std::lock_guard<std::mutex> lock(m_mutex);
        return m_value;
    }
    operator T() const { return get(); }

    SharedValue& operator=(T value) {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_value = std::move(value);
        return *this;
    }

    // Returns false when it had this value already.
    bool change(T value) {
        const std::lock_guard<std::mutex> lock(m_mutex);
        if (m_value == value)
            return false;
        m_value = std::move(value);
        return true;
    }

    bool empty() const {
        const std::lock_guard<std::mutex> lock(m_mutex);
        return m_value.empty();
    }

private:
    mutable std::mutex m_mutex;
    T m_value{};
};

template <typename T>
void deserializeShared(const std::vector<std::byte>& data, unsigned int& pos, SharedValue<T>& value) {
    T received{};
    sgct::deserializeObject(data, pos, received);
    value = std::move(received);
}
