#include "pch.h"
#include "BenchmarkEngine.h"

#include <winioctl.h>

namespace
{
    std::wstring Format(wchar_t const* format, ...)
    {
        wchar_t buffer[2048];
        va_list args;
        va_start(args, format);
        _vsnwprintf_s(buffer, _countof(buffer), _TRUNCATE, format, args);
        va_end(args);
        return buffer;
    }

    std::wstring ModuleDirectory()
    {
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        if (wchar_t* end = wcsrchr(path, L'\\'))
        {
            *end = L'\0';
        }
        return path;
    }
}

namespace cdm
{
    BenchmarkEngine::~BenchmarkEngine()
    {
        Stop();
        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    std::wstring BenchmarkEngine::DefaultDiskSpdPath()
    {
#if defined(_M_ARM64)
        constexpr wchar_t const* exe = L"CdmResource\\diskspd\\diskspdA64.exe";
#elif defined(_M_X64)
        constexpr wchar_t const* exe = L"CdmResource\\diskspd\\diskspd64.exe";
#else
        constexpr wchar_t const* exe = L"CdmResource\\diskspd\\diskspd32.exe";
#endif
        return ModuleDirectory() + L"\\" + exe;
    }

    bool BenchmarkEngine::Start(BenchConfig config, BenchResults const& initial, BenchCallbacks callbacks)
    {
        if (m_running)
        {
            return false;
        }
        if (m_thread.joinable())
        {
            m_thread.join();
        }

        m_config = std::move(config);
        m_results = initial;
        m_callbacks = std::move(callbacks);
        m_running = true;
        m_thread = std::thread([this] { Run(); });
        return true;
    }

    void BenchmarkEngine::Stop()
    {
        if (m_running.exchange(false))
        {
            std::lock_guard lock(m_processMutex);
            m_stopRequested.notify_all();
            if (m_process)
            {
                TerminateProcess(m_process, 0);
            }
        }
    }

    void BenchmarkEngine::Status(std::wstring const& text)
    {
        if (m_callbacks.status)
        {
            m_callbacks.status(text);
        }
    }

    void BenchmarkEngine::Run()
    {
        if (Prepare())
        {
            auto const& c = m_config;
            if (c.benchmark & BENCHMARK_READ)
            {
                RunGroup(Kind::Read);
            }
            if ((c.benchmark & BENCHMARK_READ) && (c.benchmark & BENCHMARK_WRITE))
            {
                Interval();
            }
            if (c.benchmark & BENCHMARK_WRITE)
            {
                RunGroup(Kind::Write);
            }
            if (c.mixMode)
            {
                Interval();
                RunGroup(Kind::Mix);
            }
        }

        Cleanup();
        m_running = false;
        if (m_callbacks.finished)
        {
            m_callbacks.finished();
        }
    }

    void BenchmarkEngine::RunGroup(Kind kind)
    {
        auto const& slots = m_config.slots;
        for (size_t i = 0; i < slots.size(); i++)
        {
            RunTest(kind, slots[i]);
            if (i + 1 < slots.size())
            {
                Interval();
            }
        }
    }

    void BenchmarkEngine::Interval()
    {
        int intervalTime = m_config.intervalTime;
        for (int i = 0; i < intervalTime; i++)
        {
            if (!m_running)
            {
                return;
            }
            Status(Format(L"Interval Time %d/%d sec", i, intervalTime));
            std::unique_lock lock(m_processMutex);
            if (m_stopRequested.wait_for(lock, std::chrono::seconds(1), [this] { return !m_running; }))
            {
                return;
            }
        }
    }

    bool BenchmarkEngine::Prepare()
    {
        auto fail = [this](BenchError error)
        {
            if (m_callbacks.error)
            {
                m_callbacks.error(error);
            }
            m_running = false;
            return false;
        };

        if (GetFileAttributesW(m_config.diskSpdPath.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            return fail(BenchError::DiskSpdNotFound);
        }
        // GetBinaryType can classify a malformed .exe as a DOS binary.
        DWORD binaryType = 0;
        if (!GetBinaryTypeW(m_config.diskSpdPath.c_str(), &binaryType) ||
            (binaryType != SCS_32BIT_BINARY && binaryType != SCS_64BIT_BINARY))
        {
            return fail(BenchError::DiskSpdFailed);
        }

        std::wstring const& root = m_config.rootPath;
        ULARGE_INTEGER freeToCaller{};
        if (!GetDiskFreeSpaceExW(root.c_str(), &freeToCaller, nullptr, nullptr))
        {
            return fail(BenchError::CreateFileError);
        }
        if (m_config.testSizeMiB > freeToCaller.QuadPart / 1024 / 1024)
        {
            return fail(BenchError::CapacityError);
        }

        auto directory = Format(L"%sCrystalDiskMark%08X", root.c_str(), timeGetTime());
        if (!CreateDirectoryW(directory.c_str(), nullptr))
        {
            return fail(BenchError::CreateFileError);
        }
        m_testFileDir = std::move(directory);
        auto path = Format(L"%s\\CrystalDiskMark%08X.tmp", m_testFileDir.c_str(), timeGetTime());
        Status(L"Preparing... Create Test File");

        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_NO_BUFFERING | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            return fail(BenchError::CreateFileError);
        }
        m_testFilePath = std::move(path);

        // Set End Of File to prevent fragmentation of test file
        LARGE_INTEGER fileSize{};
        fileSize.QuadPart = static_cast<LONGLONG>(m_config.testSizeMiB) * 1024 * 1024;
        LARGE_INTEGER start{};
        if (!SetFilePointerEx(file, fileSize, nullptr, FILE_BEGIN) || !SetEndOfFile(file))
        {
            CloseHandle(file);
            return fail(BenchError::CreateFileError);
        }
        SetFilePointerEx(file, start, nullptr, FILE_BEGIN);

        USHORT compression = COMPRESSION_FORMAT_NONE;
        DWORD bytesReturned = 0;
        DeviceIoControl(file, FSCTL_SET_COMPRESSION, &compression, sizeof(compression), nullptr, 0, &bytesReturned, nullptr);

        constexpr DWORD bufferSize = 1024 * 1024;
        auto buffer = static_cast<char*>(VirtualAlloc(nullptr, bufferSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        if (!buffer)
        {
            CloseHandle(file);
            return fail(BenchError::AllocError);
        }

        if (!m_config.zeroFill)
        {
            // Compatible with DiskSpd
            for (DWORD i = 0; i < bufferSize; i++)
            {
                buffer[i] = static_cast<char>(rand() % 256);
            }
        }

        for (uint64_t i = 0; i < m_config.testSizeMiB; i++)
        {
            if (!m_running)
            {
                break;
            }
            DWORD written = 0;
            if (!WriteFile(file, buffer, bufferSize, &written, nullptr) || written != bufferSize)
            {
                VirtualFree(buffer, 0, MEM_RELEASE);
                CloseHandle(file);
                return fail(BenchError::CreateFileError);
            }
        }
        VirtualFree(buffer, 0, MEM_RELEASE);
        CloseHandle(file);

        return m_running;
    }

    void BenchmarkEngine::Cleanup()
    {
        if (!m_testFilePath.empty())
        {
            DeleteFileW(m_testFilePath.c_str());
            m_testFilePath.clear();
        }
        if (!m_testFileDir.empty())
        {
            RemoveDirectoryW(m_testFileDir.c_str());
            m_testFileDir.clear();
        }
    }

    std::optional<int> BenchmarkEngine::ExecAndWait(std::wstring command, double& latency)
    {
        DWORD code = 0;
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;

        // DiskSpd (CrystalDiskMark build) writes the average latency in ms to this mapping.
        std::wstring name = Format(L"CrystalDiskMark%08X", GetCurrentProcessId());
        constexpr DWORD size = 8;
        HANDLE sharedMemory = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, name.c_str());
        if (!sharedMemory)
        {
            return std::nullopt;
        }
        if (GetLastError() == ERROR_ALREADY_EXISTS)
        {
            CloseHandle(sharedMemory);
            return std::nullopt;
        }
        auto memory = static_cast<double*>(MapViewOfFile(sharedMemory, FILE_MAP_ALL_ACCESS, 0, 0, size));
        if (!memory)
        {
            CloseHandle(sharedMemory);
            return std::nullopt;
        }

        PROCESS_INFORMATION pi{};
        {
            std::lock_guard lock(m_processMutex);
            if (!m_running || !CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
            {
                UnmapViewOfFile(memory);
                CloseHandle(sharedMemory);
                return std::nullopt;
            }
            m_process = pi.hProcess;
        }

        bool completed = WaitForSingleObject(pi.hProcess, INFINITE) == WAIT_OBJECT_0 &&
            GetExitCodeProcess(pi.hProcess, &code);

        {
            std::lock_guard lock(m_processMutex);
            m_process = nullptr;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);

        latency = *memory * 1000; // milli sec to micro sec

        UnmapViewOfFile(memory);
        CloseHandle(sharedMemory);
        if (!completed || static_cast<int>(code) <= 0)
        {
            return std::nullopt;
        }
        return static_cast<int>(code);
    }

    void BenchmarkEngine::RunTest(Kind kind, int index)
    {
        if (!m_running)
        {
            return;
        }

        auto const& c = m_config;
        bool const random = c.benchType[index] != 0;

        std::wstring title;
        std::wstring option;
        double* maxScore = nullptr;
        double* minLatency = nullptr;
        switch (kind)
        {
        case Kind::Read:
            title = random ? L"Random Read" : L"Sequential Read";
            option = Format(L"-b%dK -o%d -t%d -W0 -S -w0", c.benchSize[index], c.benchQueues[index], c.benchThreads[index]);
            maxScore = &m_results.readScore[index];
            minLatency = &m_results.readLatency[index];
            break;
        case Kind::Write:
            title = random ? L"Random Write" : L"Sequential Write";
            option = Format(L"-b%dK -o%d -t%d -W0 -S -w100", c.benchSize[index], c.benchQueues[index], c.benchThreads[index]);
            maxScore = &m_results.writeScore[index];
            minLatency = &m_results.writeLatency[index];
            break;
        case Kind::Mix:
            title = random ? L"Random Mix" : L"Sequential Mix";
            option = Format(L"-b%dK -o%d -t%d -W0 -S -w%d", c.benchSize[index], c.benchQueues[index], c.benchThreads[index], c.mixRatio);
            maxScore = &m_results.mixScore[index];
            minLatency = &m_results.mixLatency[index];
            break;
        }
        if (random)
        {
            option += L" -r";
        }
        if (kind != Kind::Read)
        {
            option += c.zeroFill ? std::wstring(L" -Z") : Format(L" -Z%dK", c.benchSize[index]);
        }
        option += L" -ag";
        if (!random && c.benchThreads[index] > 1)
        {
            option += L" -si";
        }

        *maxScore = 0.0;
        *minLatency = -1.0;

        // CreateProcessW needs a writable copy for each invocation.
        auto const command = Format(L"\"%s\" %s -d%d -A%d -L \"%s\"", c.diskSpdPath.c_str(), option.c_str(),
            c.measureTime, GetCurrentProcessId(), m_testFilePath.c_str());
        for (int j = 0; j <= c.testCount; j++)
        {
            if (j == 0)
            {
                Status(L"Preparing... " + title);
            }
            else
            {
                Status(Format(L"%s (%d/%d)", title.c_str(), j, c.testCount));
            }

            double latency = 0.0;
            auto code = ExecAndWait(command, latency);
            if (!m_running)
            {
                return;
            }
            if (!code)
            {
                m_running = false;
                if (m_callbacks.error)
                {
                    m_callbacks.error(BenchError::DiskSpdFailed);
                }
                return;
            }
            double score = *code / 10 / 1000.0;

            bool changed = false;
            if (j > 0 && score > *maxScore)
            {
                *maxScore = score;
                changed = true;
            }
            if (j > 0 && score > 0.0 && (latency < *minLatency || *minLatency < 0))
            {
                *minLatency = latency;
                changed = true;
            }
            if (changed && m_callbacks.score)
            {
                m_callbacks.score(m_results);
            }
        }
    }
}
