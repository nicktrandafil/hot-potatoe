#pragma once

#include "stream.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

inline auto const gen_init = 1u;

// A mux implementation with one reader/dispatcher. The dispatcher owns the
// read side of Io and puts each frame into the queue belonging to its id.
template <class Io>
    requires (ReadStreamC<Io> && WriteStreamC<Io>)
class SimpleVirtualStream {
    struct SharedState;

public:
    explicit SimpleVirtualStream(Io&& io)
        : shared_state{std::make_shared<SharedState>(std::move(io))}, id{gen_init} {
    }

    SimpleVirtualStream(SimpleVirtualStream const&) = delete;

    SimpleVirtualStream& operator=(SimpleVirtualStream const&) = delete;

    SimpleVirtualStream(SimpleVirtualStream&&) = default;

    SimpleVirtualStream& operator=(SimpleVirtualStream&&) = default;

    ~SimpleVirtualStream() {
        if (shared_state) {
            std::lock_guard lock{shared_state->read_mutex};
            shared_state->queues.erase(id);
        }
    }

    SimpleVirtualStream mux() {
        assert(shared_state);
        auto const lock = std::lock_guard{shared_state->read_mutex};
        auto const id = ++shared_state->id_generator;
        shared_state->queues.try_emplace(id);
        return SimpleVirtualStream{shared_state, id};
    }

    void read(std::vector<uint8_t>& buffer) {
        shared_state->read(buffer, id);
    }

    void write(std::vector<uint8_t>& buffer) {
        shared_state->write(buffer, id);
    }

    uint32_t const id;

private:
    std::shared_ptr<SharedState> shared_state;

    SimpleVirtualStream(std::shared_ptr<SharedState> state, uint32_t stream_id)
        : shared_state{std::move(state)}, id{stream_id} {}
};

template <class Io>
    requires (ReadStreamC<Io> && WriteStreamC<Io>)
struct SimpleVirtualStream<Io>::SharedState {
    using Bytes = std::vector<uint8_t>;
    using Queue = std::deque<Bytes>;

    explicit SharedState(Io&& io)
        : io{std::move(io)}
        , id_generator{gen_init}
        , read_closed{false}
        , queues{{gen_init, {}}}
        , actor{std::thread{[this] { try { dispatch(); } catch (...) {} }}} {
    }

    ~SharedState() {
        std::unique_lock lock{read_mutex};
        read_closed = true;
        lock.unlock();
        io.close_read();
        actor.join();
    }

    void read(Bytes& buffer, uint32_t id) {
        std::unique_lock lock{read_mutex};
        auto const it = queues.find(id);
        assert(it != queues.end());
        auto &queue = it->second;
        not_empty.wait(lock, [&] { return read_closed || !queue.empty(); });
        if (read_closed) {
            throw std::runtime_error("closed");
        }
        buffer = std::move(queue.front());
        queue.pop_front();
    }

    void write(Bytes& buffer, uint32_t id) {
        auto id_bytes = std::bit_cast<std::array<uint8_t, 4>>(std::byteswap(id));
        buffer.resize(buffer.size() + id_bytes.size());
        std::copy(id_bytes.begin(), id_bytes.end(), buffer.end() - id_bytes.size());
        std::rotate(buffer.begin(), buffer.end() - id_bytes.size(), buffer.end());
        {
            std::lock_guard lock{write_mutex};
            io.write(buffer);
        }
        buffer.erase(buffer.begin(), buffer.begin() + id_bytes.size());
    }

    void dispatch() {
        Bytes buffer;
        while (true) {
            io.read(buffer);

            std::array<uint8_t, 4> id_bytes;
            std::copy_n(buffer.data(), id_bytes.size(), id_bytes.begin());
            auto const id = std::byteswap(std::bit_cast<uint32_t>(id_bytes));
            buffer.erase(buffer.begin(), buffer.begin() + id_bytes.size());

            {
                std::lock_guard lock{read_mutex};
                auto const it = queues.find(id);
                if (it != queues.end()) {
                    it->second.push_back(std::move(buffer));
                }
            }
            not_empty.notify_all();
            buffer.clear();
        }
    }

    Io io;
    std::mutex write_mutex;
    std::mutex read_mutex;
    std::condition_variable not_empty;
    std::unordered_map<uint32_t, Queue> queues;
    uint32_t id_generator;
    bool read_closed;
    std::thread actor;
};
