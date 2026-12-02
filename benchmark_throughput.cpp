#include "benchmark_common.h"

int main() {
    print_comparison("echoes per thread in 5 seconds", []<class Mux> {
        return throughput_run<Mux>();
    });
}
