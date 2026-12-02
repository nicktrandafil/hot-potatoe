#pragma once

#include <vector>

using namespace std;

template <class S>
concept ReadStreamC = requires(S s, vector<uint8_t> buffer) {
    s.read(buffer);
    s.close_read();
};

template <class S>
concept WriteStreamC = requires(S s, vector<uint8_t> buffer) {
    s.write(buffer);
};
