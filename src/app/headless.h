#pragma once
#include "app/options.h"
#include "app/session.h"

namespace airxonix {
// Without a window: for tests, captures and measurements. Prints "key value" lines that self_test() reads.
int run_headless(const CommandLine&, SessionOptions, std::unique_ptr<Session>& session);
// Autopilot in a real window with every limit off; prints frame time percentiles.
int run_benchmark(const CommandLine&, SessionOptions, std::unique_ptr<Session>& session);
struct Percentiles { double average = 0, p50 = 0, p95 = 0, p99 = 0, low1 = 0, low01 = 0; }; // milliseconds; lows are frames per second
Percentiles percentiles(std::vector<float> milliseconds);
} // namespace airxonix
