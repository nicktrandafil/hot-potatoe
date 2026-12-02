#include "benchmark_common.h"

int main() {
    print_comparison("average roundtrip latency (nanoseconds)", []<class Mux> {
        return latency_run<Mux>();
    });
}
