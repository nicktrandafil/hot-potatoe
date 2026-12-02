#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

class Duplex {
public:
    static std::pair<Duplex, Duplex> make(std::uint16_t limit) {
        auto shared_read_state = std::make_shared<SharedState>();
        auto shared_write_state = std::make_shared<SharedState>();
        return {
            Duplex{limit, shared_read_state, shared_write_state},
            Duplex{limit, std::move(shared_write_state), std::move(shared_read_state)},
        };
    }

    // One thread at a time can call this.
    void read(std::vector<std::uint8_t>& out) {
        auto lock = std::unique_lock{shared_read_state->mutex};

        while (!shared_read_state->closed) {
            if (!shared_read_state->queue.empty()) {
                out = std::move(shared_read_state->queue.front());
                shared_read_state->queue.pop_front();
                lock.unlock();
                shared_read_state->cv.notify_one();
                return;
            }

            shared_read_state->cv.wait(lock);
        }

        throw std::runtime_error{"closed"};
    }

    // One thread at a time can call this.
    void write(std::vector<std::uint8_t> const& in) {
        auto lock = std::unique_lock{shared_write_state->mutex};

        while (true) {
            if (shared_write_state->queue.size() < limit) {
                shared_write_state->queue.push_back(in);
                lock.unlock();
                shared_write_state->cv.notify_one();
                return;
            }

            shared_write_state->cv.wait(lock);
        }
    }

    void close_read() {
        auto lock = std::unique_lock{shared_read_state->mutex};
        shared_read_state->closed = true;
        lock.unlock();
        shared_read_state->cv.notify_one();
    }

private:
    struct SharedState {
        std::deque<std::vector<std::uint8_t>> queue;
        std::mutex mutex;
        std::condition_variable cv;
        bool closed{false};
    };

    explicit Duplex(uint16_t limit, std::shared_ptr<SharedState> shared_read_state, std::shared_ptr<SharedState> shared_write_state) : limit{limit}, shared_read_state{std::move(shared_read_state)}, shared_write_state{std::move(shared_write_state)} {}

    std::uint16_t const limit;
    std::shared_ptr<SharedState> shared_read_state;
    std::shared_ptr<SharedState> shared_write_state;
};
