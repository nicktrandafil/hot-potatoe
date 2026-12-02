#pragma once

#include "stream.h"
#include "scope_exit.h"

#include <mutex>
#include <unordered_map>
#include <memory>
#include <atomic>
#include <vector>
#include <array>
#include <bit>
#include <deque>
#include <cassert>

template <class Io>
    requires (ReadStreamC<Io> && WriteStreamC<Io>)
class VirtualStream {
public:
    explicit VirtualStream(Io&& io) : shared_state{std::make_shared<SharedState>(std::move(io))}, id{1} {
        shared_state->stash.emplace(id, typename SharedState::Queue{});
    }

    VirtualStream(VirtualStream const&) = delete;

    VirtualStream& operator=(VirtualStream const&) = delete;

    VirtualStream(VirtualStream&&) = default;

    VirtualStream& operator=(VirtualStream&&) = default;

    ~VirtualStream() {
        if (shared_state) {
            std::lock_guard const lock{shared_state->m};
            shared_state->stash.erase(id);
        }
    }

    VirtualStream mux();

    void read(std::vector<uint8_t>& buffer) {
        shared_state->read(buffer, id);
    }

    void write(std::vector<uint8_t>& buffer) {
        shared_state->write(buffer, id);
    }

    uint32_t const id;

private:
    struct SharedState;
    std::shared_ptr<SharedState> shared_state;

    VirtualStream(std::shared_ptr<SharedState>&& shared_state, uint32_t id) : shared_state{std::move(shared_state)}, id{id} {}
};

template <class Io>
    requires (ReadStreamC<Io> && WriteStreamC<Io>)
struct VirtualStream<Io>::SharedState {
    explicit SharedState(Io&& io) : io{std::move(io)}, turn{false}, hop{0}, id_gen{1} {}

    using Bytes = std::vector<uint8_t>;
    using BytesQueue = std::deque<Bytes>;
    struct Queue {
        uint32_t size{};
        BytesQueue queue;
    };
    using Stash = unordered_map<uint32_t, Queue>;

    Io io;

    mutex m;     // critical sections: reads and writes on stash, reads and writes on id_gen
    Stash stash;

    atomic<bool> turn;
    atomic<uint32_t> hop;

    uint32_t id_gen;

    mutex m2;

    // A thread should see all the writes to hop since the last read of the `queue`.
    // A thread should observe each increment of `it->size`.

    void read(std::vector<uint8_t>& buf, uint32_t id) {
        // We need to see a `hop` value older than a `queue` value.
        uint32_t hop2 = hop.load(memory_order::relaxed); // can't be reordered after unlock (1)

        // We find and remember our queue. It can't change across the call to `read`.
        Queue* my_bytes_queue = nullptr;

        while (true) {
            {
                auto const lock = std::lock_guard{m}; // lock (1)

                if (!my_bytes_queue) {
                    auto const it = stash.find(id);

                    // we can't read without subscribing; subscribing creates the entry;
                    // we can't read past unsubscribing; unsubscribing removes the entry;
                    assert(it != stash.end());

                    my_bytes_queue = &it->second;
                }

                if (!my_bytes_queue->queue.empty()) {
                    buf = my_bytes_queue->queue.front();
                    my_bytes_queue->queue.pop_front();
                    --my_bytes_queue->size;

                    // Since the thread that relinquishes the turn notifies only one thread, we need to pass this notification downstream when we are not going
                    // to use our turn.
                    hop.notify_one();

                    return;
                }

                // unlock (1) synchronizes-with (2)
            }

            auto const my_turn = !turn.exchange(true, memory_order::acquire); // (4)
            LOCALLY_SCOPE_EXIT {
                if (my_turn) {
                    turn.store(false, memory_order::release);
                    hop.fetch_add(1, memory_order::release); // synchronizes-with (3) and (4)
                    hop.notify_one();
                }
            };

            if (my_turn) {
                // Other thread may have put a message for us after the check (1).
                // We use queues only when they are locked. We can read the emptiness here without locking though, because since we have the `turn`, there is nobody to modify it concurrently.
                // Note, this is not a concurrent access to `stash`, it is a concurrent access to a value within it, and values in an `unordered_map` are never invalidated, unless they are removed.
                // We see the queue modification thanks to (4).
                if (!my_bytes_queue->queue.empty()) {
                    continue;
                }

                while (true) {
                    io.read(buf);
                    std::array<uint8_t, 4> id_bytes;
                    std::copy_n(buf.data(), 4, id_bytes.begin());
                    auto const id2 = byteswap(bit_cast<uint32_t>(id_bytes));
                    buf.erase(buf.begin(), buf.begin() + 4);

                    // We got our value, exit.
                    if (id2 == id) {
                        return;
                    }

                    auto lock = unique_lock{m}; // (2)
                    auto const it = stash.find(id2);
                    if (it != stash.end()) { // The stream might have unsubscribed.
                        it->second.queue.push_back(Bytes(buf.begin(), buf.end()));
                        atomic_ref(it->second.size).fetch_add(1, memory_order::relaxed); // (4)
                        lock.unlock(); // synchronizes with lock (1)
                        hop.fetch_add(1, memory_order::release); // synchronizes-with (3)
                        hop.notify_all();
                    }
                    buf.clear();
                }
            } else {
                while (true) {
                    hop.wait(hop2, memory_order::acquire); // (3)
                    ++hop2;

                    if (!turn.load(memory_order::relaxed))
                        break;

                    if (atomic_ref(my_bytes_queue->size).load(memory_order::relaxed) > 0) // happens-before
                        break;
                }
            }
        }
    }

    void write(std::vector<uint8_t>& bytes, uint32_t id) {
        auto const id2 = bit_cast<std::array<uint8_t, 4>>(std::byteswap(id));
        bytes.resize(bytes.size() + 4);
        std::copy_n(id2.begin(), 4, bytes.end() - 4);
        std::rotate(bytes.begin(), bytes.end() - 4, bytes.end());
        lock_guard const lock{m2};
        io.write(bytes);
        bytes.erase(bytes.begin(), bytes.begin() + 4);
    }
};

template <class Io>
    requires (ReadStreamC<Io> && WriteStreamC<Io>)
inline VirtualStream<Io> VirtualStream<Io>::mux() {
    assert(shared_state);

    std::lock_guard const lock{shared_state->m};
    auto const id = ++shared_state->id_gen;
    shared_state->stash.emplace(id, typename SharedState::Queue{});

    return VirtualStream{auto(shared_state), id};
}
