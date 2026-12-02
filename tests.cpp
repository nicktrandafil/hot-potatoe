#include "duplex.h"
#include "mux.h"
#include "mux_simple.h"

#include <thread>
#include <numeric>
#include <ranges>

#include <catch2/catch_test_macros.hpp>

using namespace std;

TEST_CASE("Duplex endpoints exchange a request and a reply") {
    auto [client, server] = Duplex::make(1);
    const vector<uint8_t> request{0x00, 0xff};
    const vector<uint8_t> reply{0x42};
    vector<uint8_t> received;

    client.write(request);
    server.read(received);
    REQUIRE(received == request);

    server.write(reply);
    client.read(received);
    REQUIRE(received == reply);
}

TEST_CASE("Duplex echo") {
    auto [client, server] = Duplex::make(1);

    auto const s = 1000u;

    thread t1{
        [&client, s] {
            for (auto const i : views::iota(0u, s)) {
                auto const i2 = bit_cast<array<uint8_t, 4>>(i);
                vector buf(i2.begin(), i2.end());
                client.write(buf);
                vector<uint8_t> buf2;
                client.read(buf2);
                REQUIRE(buf == buf2);
            }
        }
    };

    thread t2{
        [&server, s] {
            for (auto const i : views::iota(0u, s)) {
                vector<uint8_t> buf;
                server.read(buf);
                server.write(buf);
            }
        }
    };

    t1.join();
    t2.join();
}

TEST_CASE("mux") {
    auto [client, server] = Duplex::make(16);
    auto client1 = VirtualStream{std::move(client)};
    auto server1 = VirtualStream{std::move(server)};

    vector buf{uint8_t{9}};
    client1.write(buf);

    // client -> server
    vector<uint8_t> buf2;
    server1.read(buf2);
    REQUIRE(buf == buf2);

    // client <- server
    buf2[0] = 10;
    server1.write(buf2);

    buf.clear();
    client1.read(buf);
    REQUIRE(buf == buf2);
}


TEST_CASE("mux fuzz") {
    auto [client, server] = Duplex::make(16);
    auto client1 = VirtualStream{std::move(client)};
    auto server1 = VirtualStream{std::move(server)};

    auto const s = 10'000u;
    auto const c = 13u;

    vector<thread> threads;
    for (auto const t : views::iota(0u, c)) {
        threads.emplace_back(
            [server = server1.mux(), s, t]() mutable {
                vector<uint8_t> buf;
                for (auto const i : views::iota(t * s, t * s + s)) {
                    server.read(buf);
                    server.write(buf);
                }
                cout << "server " << t << " has terminated\n";
            });

        threads.emplace_back(
            [client = client1.mux(), s, t]() mutable {
                vector<uint8_t> buf;
                for (auto const i : views::iota(t * s, t * s + s)) {
                    auto const i2 = bit_cast<array<uint8_t, 4>>(i);
                    buf.assign(i2.begin(), i2.end());
                    client.write(buf);
                    vector<uint8_t> buf2;
                    client.read(buf2);
                    REQUIRE(buf == buf2);
                }
                cout << "client " << t << " has terminated\n";
            });
    }

    for (auto& t : threads) {
        t.join();
    }
}

TEST_CASE("simple mux fuzz") {
    auto [client, server] = Duplex::make(16);
    auto client1 = SimpleVirtualStream{std::move(client)};
    auto server1 = SimpleVirtualStream{std::move(server)};

    auto const s = 10'000u;
    auto const c = 13u;

    vector<thread> threads;
    for (auto const t : views::iota(0u, c)) {
        threads.emplace_back(
            [server = server1.mux(), s]() mutable {
                vector<uint8_t> buf;
                for (auto const i : views::iota(0u, s)) {
                    server.read(buf);
                    server.write(buf);
                }
            });

        threads.emplace_back(
            [client = client1.mux(), s, t]() mutable {
                vector<uint8_t> buf;
                for (auto const i : views::iota(t * s, t * s + s)) {
                    auto const i2 = bit_cast<array<uint8_t, 4>>(i);
                    buf.assign(i2.begin(), i2.end());
                    client.write(buf);
                    vector<uint8_t> buf2;
                    client.read(buf2);
                    REQUIRE(buf == buf2);
                }
            });
    }

    for (auto& t : threads) {
        t.join();
    }
}
