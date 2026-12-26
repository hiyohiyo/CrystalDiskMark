#pragma once

// MFC-free port of DiskBench.cpp. The test sequence, DiskSpd command lines
// and score/latency handling are kept identical to the MFC version so both
// front-ends produce comparable results.

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <optional>
#include <vector>

namespace cdm
{
    constexpr int kBenchSlots = 9;

    enum BenchmarkFlags
    {
        BENCHMARK_READ = 0x1,
        BENCHMARK_WRITE = 0x2,
    };

    enum class BenchError
    {
        DiskSpdNotFound,
        DiskSpdFailed,
        CapacityError,
        CreateFileError,
        AllocError,
    };

    struct BenchConfig
    {
        std::wstring diskSpdPath;
        std::wstring rootPath; // must end with a backslash
        int testCount = 5;
        uint64_t testSizeMiB = 1024;
        std::array<int, kBenchSlots> benchType{};
        std::array<int, kBenchSlots> benchSize{};
        std::array<int, kBenchSlots> benchQueues{};
        std::array<int, kBenchSlots> benchThreads{};
        int benchmark = BENCHMARK_READ | BENCHMARK_WRITE;
        bool mixMode = false;
        int mixRatio = 30;
        bool zeroFill = false;
        int measureTime = 5;
        int intervalTime = 5;
        std::vector<int> slots;
    };

    struct BenchResults
    {
        std::array<double, kBenchSlots> readScore{};
        std::array<double, kBenchSlots> writeScore{};
        std::array<double, kBenchSlots> mixScore{};
        std::array<double, kBenchSlots> readLatency{};
        std::array<double, kBenchSlots> writeLatency{};
        std::array<double, kBenchSlots> mixLatency{};
    };

    // Callbacks are invoked on the benchmark worker thread.
    struct BenchCallbacks
    {
        std::function<void(std::wstring const&)> status;
        std::function<void(BenchResults const&)> score;
        std::function<void(BenchError)> error;
        std::function<void()> finished;
    };

    class BenchmarkEngine
    {
    public:
        BenchmarkEngine() = default;
        BenchmarkEngine(BenchmarkEngine const&) = delete;
        BenchmarkEngine& operator=(BenchmarkEngine const&) = delete;
        ~BenchmarkEngine();

        bool Start(BenchConfig config, BenchResults const& initial, BenchCallbacks callbacks);
        void Stop();

        static std::wstring DefaultDiskSpdPath();

    private:
        enum class Kind { Read, Write, Mix };

        void Run();
        bool Prepare();
        void Cleanup();
        void RunTest(Kind kind, int slot);
        void Interval();
        void RunGroup(Kind kind);
        std::optional<int> ExecAndWait(std::wstring command, double& latency);
        void Status(std::wstring const& text);

        BenchConfig m_config;
        BenchResults m_results;
        BenchCallbacks m_callbacks;
        std::wstring m_testFileDir;
        std::wstring m_testFilePath;

        std::thread m_thread;
        std::atomic<bool> m_running{ false };
        std::mutex m_processMutex;
        std::condition_variable m_stopRequested;
        HANDLE m_process = nullptr;
    };
}
