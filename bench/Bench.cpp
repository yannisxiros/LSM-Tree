// Very simple single-threaded benchmark: runs one workload against a KV, times
// every operation, and prints throughput and latency percentiles.
//
// usage: lsm-bench [workload] [num_ops] [value_size]
//   workload    fillseq | fillrandom | readrandom | readmissing  (default fillrandom)
//   num_ops     default 1000000
//   value_size  bytes, default 100
//
// The read workloads first load num_ops keys sequentially (untimed).
// Timings include building the 16-byte key.

#include <Engine/ReferenceKV.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

// Fixed 16-byte keys, zero-padded so byte order matches numeric order.
std::string Key(uint64_t i)
{
    std::string digits = std::to_string(i);
    return std::string(16 - digits.size(), '0') + digits;
}

struct Result {
    std::vector<uint64_t> latencies_ns;  // one per op
    double seconds = 0;
    uint64_t hits = 0;  // ops that returned true (successful put, or found key)
};

// Calls op(i) for i in [0, n), timing each call.
template <typename Op>
Result Run(uint64_t n, Op op)
{
    Result r;
    r.latencies_ns.reserve(n);
    const auto start = Clock::now();
    for (uint64_t i = 0; i < n; ++i) {
        const auto t0 = Clock::now();
        const bool hit = op(i);
        const auto t1 = Clock::now();
        r.latencies_ns.push_back(static_cast<uint64_t>(std::chrono::nanoseconds(t1 - t0).count()));
        r.hits += hit ? 1 : 0;
    }
    r.seconds = std::chrono::duration<double>(Clock::now() - start).count();
    return r;
}

uint64_t Percentile(const std::vector<uint64_t>& sorted, double p)
{
    return sorted[static_cast<size_t>(p * static_cast<double>(sorted.size() - 1))];
}

void Report(std::string_view workload, Result r)
{
    std::sort(r.latencies_ns.begin(), r.latencies_ns.end());
    const auto n = r.latencies_ns.size();
    std::cout << "workload    " << workload << "\n"
              << "ops         " << n << " (" << r.hits << " hits)\n"
              << "throughput  " << static_cast<uint64_t>(static_cast<double>(n) / r.seconds) << " ops/s\n"
              << "latency ns  p50 " << Percentile(r.latencies_ns, 0.50)
              << "  p99 " << Percentile(r.latencies_ns, 0.99)
              << "  p99.9 " << Percentile(r.latencies_ns, 0.999)
              << "  max " << r.latencies_ns.back() << "\n";
}

}

int main(int argc, char** argv)
{
    const std::string_view workload = argc > 1 ? argv[1] : "fillrandom";
    const uint64_t n = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 1'000'000;
    const size_t value_size = argc > 3 ? std::strtoull(argv[3], nullptr, 10) : 100;
    if (n == 0) {
        std::cerr << "num_ops must be > 0\n";
        return 1;
    }

    lsm::refLSM kv;
    const std::string value(value_size, 'v');
    std::mt19937_64 rng(42);  // fixed seed: same key sequence every run
    std::uniform_int_distribution<uint64_t> any_key(0, n - 1);

    auto put = [&](uint64_t k) { return kv.Put(Key(k), value).code == lsm::Status::Code::OK; };
    auto get = [&](uint64_t k) {
        std::optional<std::string> v;
        kv.Get(Key(k), &v);
        return v.has_value();
    };
    auto load = [&] {
        for (uint64_t i = 0; i < n; ++i)
            put(i);
    };

    if (workload == "fillseq") {
        Report(workload, Run(n, put));
    } else if (workload == "fillrandom") {
        Report(workload, Run(n, [&](uint64_t) { return put(any_key(rng)); }));
    } else if (workload == "readrandom") {
        load();
        Report(workload, Run(n, [&](uint64_t) { return get(any_key(rng)); }));
    } else if (workload == "readmissing") {
        load();
        Report(workload, Run(n, [&](uint64_t) { return get(n + any_key(rng)); }));  // keys >= n were never put
    } else {
        std::cerr << "unknown workload '" << workload << "' (fillseq | fillrandom | readrandom | readmissing)\n";
        return 1;
    }
    return 0;
}
