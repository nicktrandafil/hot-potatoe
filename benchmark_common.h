#pragma once

#include "duplex.h"
#include "mux.h"
#include "mux_simple.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <thread>
#include <vector>

using namespace std;

inline constexpr unsigned benchmark_threads = 13;
inline constexpr auto benchmark_window = chrono::seconds{5};
inline constexpr unsigned benchmark_messages = 10'000;

template <class Mux>
vector<uint64_t> throughput_run() {
    auto [client_io, server_io] = Duplex::make(64);
    auto client_root = Mux{std::move(client_io)};
    auto server_root = Mux{std::move(server_io)};
    vector<uint64_t> echoes(benchmark_threads);
    vector<thread> threads;
    atomic<unsigned> ready{};
    atomic<bool> go{};

    for (unsigned t = 0; t != benchmark_threads; ++t) {
        auto server = server_root.mux();
        threads.emplace_back([server = std::move(server)]() mutable {
            vector<uint8_t> buffer;
            while (true) {
                server.read(buffer);
                if (buffer.size() == 4 && buffer[0] == 0xff && buffer[1] == 0xff &&
                    buffer[2] == 0xff && buffer[3] == 0xff) {
                    return;
                }
                server.write(buffer);
            }
        });

        auto client = client_root.mux();
        threads.emplace_back([client = std::move(client), &echoes, &ready, &go, t]() mutable {
            vector<uint8_t> buffer(4);
            vector<uint8_t> reply;
            ready.fetch_add(1, memory_order_release);
            while (!go.load(memory_order_acquire)) {
                this_thread::yield();
            }
            auto const end = chrono::steady_clock::now() + benchmark_window;
            while (chrono::steady_clock::now() < end) {
                client.write(buffer);
                client.read(reply);
                ++echoes[t];
            }
            buffer.assign(4, 0xff);
            client.write(buffer);
        });
    }

    while (ready.load(memory_order_acquire) != benchmark_threads) {
        this_thread::yield();
    }
    go.store(true, memory_order_release);
    for (auto& thread : threads) {
        thread.join();
    }
    return echoes;
}

template <class Mux>
vector<double> latency_run() {
    auto [client_io, server_io] = Duplex::make(64);
    auto client_root = Mux{std::move(client_io)};
    auto server_root = Mux{std::move(server_io)};
    vector<double> averages(benchmark_threads);
    vector<thread> threads;

    for (unsigned t = 0; t != benchmark_threads; ++t) {
        auto server = server_root.mux();
        threads.emplace_back([server = std::move(server)]() mutable {
            vector<uint8_t> buffer;
            for (unsigned i = 0; i != benchmark_messages; ++i) {
                server.read(buffer);
                server.write(buffer);
            }
        });

        auto client = client_root.mux();
        threads.emplace_back([client = std::move(client), &averages, t]() mutable {
            vector<uint8_t> buffer(4);
            vector<uint8_t> reply;
            chrono::nanoseconds total{};
            for (unsigned i = 0; i != benchmark_messages; ++i) {
                auto const begin = chrono::steady_clock::now();
                client.write(buffer);
                client.read(reply);
                total += chrono::steady_clock::now() - begin;
            }
            averages[t] = static_cast<double>(total.count()) / benchmark_messages;
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }
    return averages;
}

template <class Run>
void print_comparison(char const* title, Run&& run) {
    auto const first = run.template operator()<VirtualStream<Duplex>>();
    auto const second = run.template operator()<SimpleVirtualStream<Duplex>>();
    cout << title << "\n"
         << "thread\tmux\tmux_simple\n";
    double first_total = 0;
    double second_total = 0;
    for (unsigned i = 0; i != first.size(); ++i) {
        cout << i << '\t' << first[i] << '\t' << second[i] << '\n';
        first_total += first[i];
        second_total += second[i];
    }
    cout << "global average\t" << first_total / first.size() << '\t'
         << second_total / second.size() << '\n';
}
