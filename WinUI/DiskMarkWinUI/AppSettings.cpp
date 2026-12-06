#include "pch.h"
#include "AppSettings.h"

namespace
{
    constexpr wchar_t const* kSection = L"Setting";

    int ReadInt(std::wstring const& ini, wchar_t const* key, int fallback, int min, int max)
    {
        int value = static_cast<int>(GetPrivateProfileIntW(kSection, key, fallback, ini.c_str()));
        return (value < min || value > max) ? fallback : value;
    }

    std::wstring ReadString(std::wstring const& ini, wchar_t const* key)
    {
        wchar_t buffer[MAX_PATH * 2]{};
        GetPrivateProfileStringW(kSection, key, L"", buffer, _countof(buffer), ini.c_str());
        return buffer;
    }

    void WriteInt(std::wstring const& ini, wchar_t const* key, int value)
    {
        WritePrivateProfileStringW(kSection, key, std::to_wstring(value).c_str(), ini.c_str());
    }

    std::wstring SlotKey(wchar_t const* prefix, int slot)
    {
        return prefix + std::to_wstring(slot);
    }
}

namespace cdm
{
    wchar_t const* const kTestSizes[13] = { L"16MiB", L"32MiB", L"64MiB", L"128MiB", L"256MiB", L"512MiB",
        L"1GiB", L"2GiB", L"4GiB", L"8GiB", L"16GiB", L"32GiB", L"64GiB" };
    int const kMeasureTimes[13] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 20, 30, 60 };
    int const kIntervalTimes[10] = { 0, 1, 3, 5, 10, 30, 60, 180, 300, 600 };
    int const kBlockSizes[12] = { 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096, 8192 };
    int const kQueues[10] = { 1, 2, 4, 8, 16, 32, 64, 128, 256, 512 };

    void AppSettings::ResetBenchSlots()
    {
        benchType = { 0, 0, 1, 1, 0, 1, 0, 1, 0 };
        benchSize = { 1024, 1024, 4, 4, 1024, 4, 1024, 4, 1024 };
        benchQueues = { 8, 1, 32, 1, 8, 32, 1, 1, 8 };
        benchThreads = { 1, 1, 1, 1, 1, 1, 1, 1, 1 };
    }

    void AppSettings::Load(std::wstring const& ini)
    {
        AppSettings defaults;
        testCountIndex = ReadInt(ini, L"TestCount", defaults.testCountIndex, 0, 8);
        testSizeIndex = ReadInt(ini, L"TestSize", defaults.testSizeIndex, 0, 12);
        testUnit = ReadInt(ini, L"TestUnit", defaults.testUnit, SCORE_MBS, SCORE_US);
        testMixIndex = ReadInt(ini, L"TestMix", defaults.testMixIndex, 0, 8);
        profile = ReadInt(ini, L"Profile", defaults.profile, PROFILE_DEFAULT, PROFILE_REAL_MIX);
        benchmark = ReadInt(ini, L"Benchmark", defaults.benchmark, BENCHMARK_READ, BENCHMARK_READ | BENCHMARK_WRITE);
        testData = ReadInt(ini, L"TestData", defaults.testData, TEST_DATA_RANDOM, TEST_DATA_ALL0X00);
        measureTime = ReadInt(ini, L"MeasureTime", defaults.measureTime, 1, 60);
        intervalTime = ReadInt(ini, L"IntervalTime", defaults.intervalTime, 0, 600);
        for (int i = 0; i < kBenchSlots; i++)
        {
            benchType[i] = ReadInt(ini, SlotKey(L"BenchType", i).c_str(), defaults.benchType[i], 0, 1);
            benchSize[i] = ReadInt(ini, SlotKey(L"BenchSize", i).c_str(), defaults.benchSize[i], 1, 8192);
            benchQueues[i] = ReadInt(ini, SlotKey(L"BenchQueues", i).c_str(), defaults.benchQueues[i], 1, kMaxQueues);
            benchThreads[i] = ReadInt(ini, SlotKey(L"BenchThreads", i).c_str(), defaults.benchThreads[i], 1, kMaxThreads);
        }
        driveLetter = ReadInt(ini, L"DriveLetter", defaults.driveLetter, 0, kDriveFolder);
        targetPath = ReadString(ini, L"TargetPath");
        language = ReadString(ini, L"Language");
        theme = ReadInt(ini, L"Theme", defaults.theme, 0, 2);
    }

    void AppSettings::Save(std::wstring const& ini) const
    {
        if (GetFileAttributesW(ini.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            // A UTF-16 BOM makes the profile APIs store Unicode values (e.g. TargetPath).
            HANDLE file = CreateFileW(ini.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file != INVALID_HANDLE_VALUE)
            {
                DWORD written = 0;
                WriteFile(file, "\xFF\xFE", 2, &written, nullptr);
                CloseHandle(file);
            }
        }
        WriteInt(ini, L"TestCount", testCountIndex);
        WriteInt(ini, L"TestSize", testSizeIndex);
        WriteInt(ini, L"TestUnit", testUnit);
        WriteInt(ini, L"TestMix", testMixIndex);
        WriteInt(ini, L"Profile", profile);
        WriteInt(ini, L"Benchmark", benchmark);
        WriteInt(ini, L"TestData", testData);
        WriteInt(ini, L"MeasureTime", measureTime);
        WriteInt(ini, L"IntervalTime", intervalTime);
        for (int i = 0; i < kBenchSlots; i++)
        {
            WriteInt(ini, SlotKey(L"BenchType", i).c_str(), benchType[i]);
            WriteInt(ini, SlotKey(L"BenchSize", i).c_str(), benchSize[i]);
            WriteInt(ini, SlotKey(L"BenchQueues", i).c_str(), benchQueues[i]);
            WriteInt(ini, SlotKey(L"BenchThreads", i).c_str(), benchThreads[i]);
        }
        WriteInt(ini, L"DriveLetter", driveLetter);
        WritePrivateProfileStringW(kSection, L"TargetPath", targetPath.c_str(), ini.c_str());
        WritePrivateProfileStringW(kSection, L"Language", language.c_str(), ini.c_str());
        WriteInt(ini, L"Theme", theme);
    }

    uint64_t AppSettings::TestSizeMiB() const
    {
        std::wstring size = kTestSizes[testSizeIndex];
        uint64_t value = _wtoi(size.c_str());
        return size.find(L'M') == std::wstring::npos ? value * 1024 : value;
    }

    std::vector<int> AppSettings::ProfileSlots() const
    {
        switch (BaseProfile())
        {
        case PROFILE_PEAK: return { 4, 5 };
        case PROFILE_REAL: return { 6, 7 };
        case PROFILE_DEMO: return { 8 };
        default: return { 0, 1, 2, 3 };
        }
    }

    void Language::Load(std::wstring const& langDir, std::wstring const& name)
    {
        m_name = name;
        m_path = langDir + L"\\" + name + L".lang";
        m_fallbackPath = langDir + L"\\English.lang";
    }

    std::wstring Language::Get(wchar_t const* section, wchar_t const* key, wchar_t const* fallback) const
    {
        wchar_t buffer[1024]{};
        GetPrivateProfileStringW(section, key, L"", buffer, _countof(buffer), m_path.c_str());
        if (buffer[0] == L'\0')
        {
            GetPrivateProfileStringW(section, key, fallback, buffer, _countof(buffer), m_fallbackPath.c_str());
        }
        return buffer;
    }

    std::vector<std::wstring> Language::Available(std::wstring const& langDir)
    {
        std::vector<std::wstring> names;
        WIN32_FIND_DATAW data{};
        HANDLE find = FindFirstFileW((langDir + L"\\*.lang").c_str(), &data);
        if (find == INVALID_HANDLE_VALUE)
        {
            return names;
        }
        do
        {
            std::wstring file = data.cFileName;
            names.push_back(file.substr(0, file.size() - 5));
        } while (FindNextFileW(find, &data));
        FindClose(find);
        return names;
    }

    std::wstring ModuleDir()
    {
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        if (wchar_t* end = wcsrchr(path, L'\\'))
        {
            *end = L'\0';
        }
        return path;
    }

    std::wstring IniPath()
    {
        return ModuleDir() + L"\\DiskMarkWinUI.ini";
    }
}
