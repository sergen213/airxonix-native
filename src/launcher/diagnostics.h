#pragma once
#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <filesystem>
#include <functional>
#include <vector>

namespace airxonix::launcher {
enum class TestStatus { Pass, Fail, Skipped, Blocked, Unverified };

struct TestResult {
    QString name;
    TestStatus status = TestStatus::Unverified;
    QString reason;
    double duration_ms = -1;
};

struct SelfTestReport {
    bool valid = false;       // a readable report with at least one test
    QString version, backend;
    bool renderer_initialized = false;
    std::vector<TestResult> tests;
    int count(TestStatus) const;
};
// Never upgrades a result: a missing or unknown status is Unverified and says so.
SelfTestReport parse_self_test(const QByteArray& json);

// "Filling an area" for territory_capture; a name this launcher does not know is shown without its underscores.
QString test_title(const QString& name);

// The "key value" lines of --benchmark.
struct BenchmarkReport {
    double fps = 0, slowest_fps = 0;      // average, and of the slowest hundredth of the pictures
    double frame_ms = 0, gpu_ms = 0, cpu_ms = 0;
    QString resolution, device, backend;
    bool valid() const { return fps > 0; }
};
BenchmarkReport parse_benchmark(const QString& output);

struct HardwareFact { QString name, value; };
std::vector<HardwareFact> hardware_facts();

struct ToolResult {
    bool started = false, crashed = false;
    int exit_code = -1;
    QString output; // stdout and stderr, last 64 KiB
};
// Runs a program without blocking; done is called once, in the owner's thread, unless the owner is gone.
QPointer<QProcess> run_tool(QObject* owner, const std::filesystem::path& program, const QStringList& arguments, std::function<void(ToolResult)> done);
QString last_lines(const QString& text, int count);
} // namespace airxonix::launcher
