#pragma once

#include <array>
#include <string>
#include <vector>

#include "BenchmarkEngine.h"

namespace cdm
{
    enum Profile
    {
        PROFILE_DEFAULT = 0,
        PROFILE_PEAK,
        PROFILE_REAL,
        PROFILE_DEMO,
        PROFILE_DEFAULT_MIX,
        PROFILE_PEAK_MIX,
        PROFILE_REAL_MIX,
    };

    enum ScoreUnit
    {
        SCORE_MBS = 0,
        SCORE_GBS,
        SCORE_IOPS,
        SCORE_US,
    };

    enum BenchType
    {
        BENCH_SEQ = 0,
        BENCH_RND,
    };

    enum TestData
    {
        TEST_DATA_RANDOM = 0,
        TEST_DATA_ALL0X00,
    };

    constexpr int kDriveFolder = 99;
    constexpr int kMaxQueues = 512;
    constexpr int kMaxThreads = 64;

    extern wchar_t const* const kTestSizes[13];
    extern int const kMeasureTimes[13];
    extern int const kIntervalTimes[10];
    extern int const kBlockSizes[12];
    extern int const kQueues[10];

    // Same keys and defaults as the [Setting] section used by the MFC build.
    struct AppSettings
    {
        int testCountIndex = 2;
        int testSizeIndex = 6;
        int testUnit = SCORE_MBS;
        int testMixIndex = 6;
        int profile = PROFILE_DEFAULT;
        int benchmark = BENCHMARK_READ | BENCHMARK_WRITE;
        int testData = TEST_DATA_RANDOM;
        int measureTime = 5;
        int intervalTime = 5;
        std::array<int, kBenchSlots> benchType{};
        std::array<int, kBenchSlots> benchSize{};
        std::array<int, kBenchSlots> benchQueues{};
        std::array<int, kBenchSlots> benchThreads{};
        int driveLetter = 2;
        std::wstring targetPath;
        std::wstring language;
        int theme = 0;

        AppSettings() { ResetBenchSlots(); }

        void ResetBenchSlots();
        void Load(std::wstring const& ini);
        void Save(std::wstring const& ini) const;

        bool MixMode() const { return profile >= PROFILE_DEFAULT_MIX; }
        int BaseProfile() const { return MixMode() ? profile - PROFILE_DEFAULT_MIX : profile; }
        int MixRatio() const { return (9 - testMixIndex) * 10; }
        int TestCount() const { return testCountIndex + 1; }
        uint64_t TestSizeMiB() const;
        std::vector<int> ProfileSlots() const;
    };

    // Reads strings from CdmResource\Language\*.lang (UTF-16 INI files shared with the MFC build).
    class Language
    {
    public:
        void Load(std::wstring const& langDir, std::wstring const& name);
        std::wstring Get(wchar_t const* section, wchar_t const* key, wchar_t const* fallback = L"") const;
        std::wstring const& Name() const { return m_name; }
        static std::vector<std::wstring> Available(std::wstring const& langDir);

    private:
        std::wstring m_path;
        std::wstring m_fallbackPath;
        std::wstring m_name;
    };

    std::wstring ModuleDir();
    std::wstring IniPath();
}
