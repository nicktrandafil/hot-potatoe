#pragma once

#include <utility>
#include <iostream>
#include <type_traits>
#include <exception>

template <class Fn>
struct ScopeExit : Fn {
    ~ScopeExit() {
        if (!call) {
            return;
        }
        try {
            (*this)();
        } catch (...) {
            cerr << "exception durring scope exit";
        }
    }

    explicit ScopeExit(Fn&& x) noexcept(std::is_nothrow_move_assignable_v<Fn>)
    : Fn{std::move(x)} {}

    ScopeExit(ScopeExit const&) = delete;
    ScopeExit& operator=(ScopeExit const&) = delete;

    ScopeExit(ScopeExit&& rhs) noexcept(std::is_nothrow_copy_constructible_v<Fn>)
    : Fn{static_cast<Fn&&>(rhs)} {
        rhs.call = false;
    }

    ScopeExit& operator=(ScopeExit&& rhs) noexcept(std::is_nothrow_move_assignable_v<Fn>) {
        static_cast<Fn&>(*this) = static_cast<Fn&&>(rhs);
        rhs.call = false;
        return *this;
    }

private:
    bool call = true;
};

struct MakeScopeExit {
    template <class Fn>
    auto operator->*(Fn&& fn) const {
        return ScopeExit<Fn>{std::forward<Fn>(fn)};
    }
};

template <class Fn>
struct ScopeFail : Fn {
    ~ScopeFail() {
        if (std::current_exception()) {
            try {
                (*this)();
            } catch (...) {
                cerr << "exception during scope fail";
            }
        }
    }
};

struct MakeScopeFail {
    template <class Fn>
    auto operator->*(Fn&& fn) const {
        return ScopeFail<Fn>{std::forward<Fn>(fn)};
    }
};

#define LOCALLY_CONCATENATE_IMPL(s1, s2) s1##s2

#define LOCALLY_CONCATENATE(s1, s2) LOCALLY_CONCATENATE_IMPL(s1, s2)

#define LOCALLY_UNIQUE_IDENTIFIER LOCALLY_CONCATENATE(UNIQUE_IDENTIFIER_, __LINE__)

#define LOCALLY_SCOPE_EXIT auto const LOCALLY_UNIQUE_IDENTIFIER = MakeScopeExit{}->*[&]
