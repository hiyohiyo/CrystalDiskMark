#include "pch.h"
#include "ResultFormatter.h"

namespace
{
    std::wstring Format(wchar_t const* format, ...)
    {
        wchar_t buffer[1024];
        va_list args;
        va_start(args, format);
        _vsnwprintf_s(buffer, _countof(buffer), _TRUNCATE, format, args);
        va_end(args);
        return buffer;
    }

    void Replace(std::wstring& text, std::wstring const& from, std::wstring const& to)
    {
        for (size_t pos = text.find(from); pos != std::wstring::npos; pos = text.find(from, pos + to.size()))
        {
            text.replace(pos, from.size(), to);
        }
    }

    std::wstring RegString(wchar_t const* name)
    {
        wchar_t buffer[256]{};
        DWORD size = sizeof(buffer);
        RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", name, RRF_RT_REG_SZ, nullptr, buffer, &size);
        return buffer;
    }

    constexpr wchar_t const* kHeader =
        L"------------------------------------------------------------------------------\r\n"
        L"%PRODUCT% %VERSION% %EDITION% (C) %COPY_YEAR% hiyohiyo\r\n"
        L"                                  Crystal Dew World: https://crystalmark.info/\r\n"
        L"------------------------------------------------------------------------------\r\n"
        L"* MB/s = 1,000,000 bytes/s [SATA/600 = 600,000,000 bytes/s]\r\n"
        L"* KB = 1000 bytes, KiB = 1024 bytes\r\n"
        L"\r\n";

    constexpr wchar_t const* kFooter =
        L"   Test: %TestSize% (x%TestCount%)%Capacity%\r\n"
        L"   Mode:%TestMode%\r\n"
        L"   Time: Measure %MeasureTime% / Interval %IntervalTime% \r\n"
        L"   Date: %Date%\r\n"
        L"     OS: %OS%\r\n"
        L"%Comment%";
}

namespace cdm
{
    double MeterRatio(double score, double latency, int unit)
    {
        double ratio = 0.0;
        if (unit == SCORE_US)
        {
            ratio = latency > 0.0000000001 ? 1 - 0.16666666666666 * log10(latency) : 0;
        }
        else
        {
            ratio = score > 0.1 ? 0.16666666666666 * log10(score * 10) : 0;
        }
        return ratio > 1.0 ? 1.0 : (ratio < 0.0 ? 0.0 : ratio);
    }

    std::wstring MeterText(double score, double latency, int blockSizeBytes, int unit, bool demo, std::wstring* latencyUnit)
    {
        if (latencyUnit)
        {
            *latencyUnit = L"\u03bcs";
        }

        if (unit == SCORE_IOPS)
        {
            double iops = score * 1000 * 1000 / blockSizeBytes;
            if (demo)
            {
                return iops >= 100000.0 ? Format(L"%dk", static_cast<int>(iops) / 1000) : Format(L"%d", static_cast<int>(iops));
            }
            return iops >= 1000000.0 ? Format(L"%d", static_cast<int>(iops)) : Format(L"%.2f", iops);
        }
        if (unit == SCORE_US)
        {
            if (demo)
            {
                if (score <= 0.0) { return Format(L"%.1f", 0.0); }
                if (latency >= 1000000.0)
                {
                    if (latencyUnit) { *latencyUnit = L"ms"; }
                    return Format(L"%d", static_cast<int>(latency) / 1000);
                }
                if (latency >= 1000.0) { return Format(L"%d", static_cast<int>(latency)); }
                return Format(L"%.1f", latency);
            }
            if (score <= 0.0) { return Format(L"%.2f", 0.0); }
            if (latency >= 1000000.0) { return Format(L"%d", static_cast<int>(latency)); }
            return Format(L"%.2f", latency);
        }
        if (unit == SCORE_GBS)
        {
            return demo ? Format(L"%.1f", score / 1000.0) : Format(L"%.3f", score / 1000.0);
        }
        if (demo)
        {
            return score >= 1000.0 ? Format(L"%d", static_cast<int>(score)) : Format(L"%.1f", score);
        }
        return score >= 1000000.0 ? Format(L"%d", static_cast<int>(score)) : Format(L"%.2f", score);
    }

    std::wstring ResultLine(int type, double score, double latency, int size, int queues, int threads)
    {
        double iops = score * 1000 * 1000 / (static_cast<double>(size) * 1024);
        if (latency < 0.0)
        {
            latency = 0.0;
        }
        wchar_t const* kind = type == BENCH_RND ? L"RND" : L"SEQ";
        if (size >= 1024)
        {
            return Format(L"  %s %4dMiB (Q=%3d, T=%2d): %9.3f MB/s [%9.1f IOPS] <%9.2f us>", kind, size / 1024, queues, threads, score, iops, latency);
        }
        return Format(L"  %s %4dKiB (Q=%3d, T=%2d): %9.3f MB/s [%9.1f IOPS] <%9.2f us>", kind, size, queues, threads, score, iops, latency);
    }

    std::wstring ProductEdition()
    {
#if defined(_M_ARM64)
        return L"WinUI ARM64";
#elif defined(_M_X64)
        return L"WinUI x64";
#else
        return L"WinUI x86";
#endif
    }

    std::wstring OsName()
    {
        std::wstring product = RegString(L"ProductName");
        std::wstring display = RegString(L"DisplayVersion");
        std::wstring build = RegString(L"CurrentBuildNumber");
        if (_wtoi(build.c_str()) >= 22000 && product.rfind(L"Windows 10", 0) == 0)
        {
            product.replace(0, 10, L"Windows 11");
        }
        std::wstring name = product;
        if (!display.empty())
        {
            name += L" " + display;
        }
        name += L" [10.0 Build " + build + L"]";
        SYSTEM_INFO si{};
        GetNativeSystemInfo(&si);
        switch (si.wProcessorArchitecture)
        {
        case PROCESSOR_ARCHITECTURE_AMD64: name += L" (x64)"; break;
        case PROCESSOR_ARCHITECTURE_ARM64: name += L" (ARM64)"; break;
        default: name += L" (x86)"; break;
        }
        return name;
    }

    std::wstring BuildReport(AppSettings const& s, BenchResults const& r, ReportInfo const& info)
    {
        int const base = s.BaseProfile();
        bool const mix = s.MixMode() && base != PROFILE_DEMO;
        auto line = [&](int type, double const* score, double const* latency, int slot)
        {
            return ResultLine(type, score[slot], latency[slot], s.benchSize[slot], s.benchQueues[slot], s.benchThreads[slot]);
        };

        std::wstring text = kHeader;
        std::wstring read, write, mixed;
        std::wstring profileName;
        switch (base)
        {
        case PROFILE_DEMO:
            read = line(s.benchType[8], r.readScore.data(), r.readLatency.data(), 8) + L"\r\n";
            write = line(s.benchType[8], r.writeScore.data(), r.writeLatency.data(), 8) + L"\r\n";
            profileName = L"Demo";
            break;
        case PROFILE_PEAK:
            read = line(s.benchType[4], r.readScore.data(), r.readLatency.data(), 4) + L"\r\n" + line(s.benchType[5], r.readScore.data(), r.readLatency.data(), 5) + L"\r\n";
            write = line(s.benchType[4], r.writeScore.data(), r.writeLatency.data(), 4) + L"\r\n" + line(s.benchType[5], r.writeScore.data(), r.writeLatency.data(), 5) + L"\r\n";
            mixed = line(s.benchType[4], r.mixScore.data(), r.mixLatency.data(), 4) + L"\r\n" + line(s.benchType[5], r.mixScore.data(), r.mixLatency.data(), 5) + L"\r\n";
            profileName = L"Peak";
            break;
        case PROFILE_REAL:
            read = ResultLine(BENCH_SEQ, r.readScore[6], r.readLatency[6], 1024, 1, 1) + L"\r\n" + ResultLine(BENCH_RND, r.readScore[7], r.readLatency[7], 4, 1, 1) + L"\r\n";
            write = ResultLine(BENCH_SEQ, r.writeScore[6], r.writeLatency[6], 1024, 1, 1) + L"\r\n" + ResultLine(BENCH_RND, r.writeScore[7], r.writeLatency[7], 4, 1, 1) + L"\r\n";
            mixed = ResultLine(BENCH_SEQ, r.mixScore[6], r.mixLatency[6], 1024, 1, 1) + L"\r\n" + ResultLine(BENCH_RND, r.mixScore[7], r.mixLatency[7], 4, 1, 1) + L"\r\n";
            profileName = L"Real";
            break;
        default:
            for (int i = 0; i < 4; i++)
            {
                read += line(s.benchType[i], r.readScore.data(), r.readLatency.data(), i) + L"\r\n";
                write += line(s.benchType[i], r.writeScore.data(), r.writeLatency.data(), i) + L"\r\n";
                mixed += line(s.benchType[i], r.mixScore.data(), r.mixLatency.data(), i) + L"\r\n";
            }
            profileName = L"Default";
            break;
        }

        text += L"[Read]\r\n" + read + L"\r\n[Write]\r\n" + write + L"\r\n";
        if (mix)
        {
            text += Format(L"[Mix] Read %d%%/Write %d%%\r\n", 100 - s.MixRatio(), s.MixRatio()) + mixed + L"\r\n";
        }
        text += L"Profile: " + profileName + L"\r\n";
        text += kFooter;

        Replace(text, L"%PRODUCT%", L"CrystalDiskMark");
        Replace(text, L"%VERSION%", L"9.0.3");
        Replace(text, L"%EDITION%", ProductEdition());
        Replace(text, L"%COPY_YEAR%", L"2007-2026");

        std::wstring size = kTestSizes[s.testSizeIndex];
        Replace(text, L"%TestSize%", Format(L"%d %s", _wtoi(size.c_str()), size.find(L"MiB") == std::wstring::npos ? L"GiB" : L"MiB"));
        Replace(text, L"%TestCount%", std::to_wstring(s.TestCount()));

        std::wstring mode;
        if (info.admin) { mode += L" [Admin]"; }
        if (s.testData == TEST_DATA_ALL0X00) { mode += L" <0Fill>"; }
        Replace(text, L"%TestMode%", mode);
        Replace(text, L"%Comment%", info.comment.empty() ? L"" : L"Comment: " + info.comment + L"\r\n");
        Replace(text, L"%IntervalTime%", Format(L"%d sec", s.intervalTime));
        Replace(text, L"%MeasureTime%", Format(L"%d sec", s.measureTime));
        Replace(text, L"%OS%", OsName());

        SYSTEMTIME st{};
        GetLocalTime(&st);
        Replace(text, L"%Date%", Format(L"%04d/%02d/%02d %d:%02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond));
        Replace(text, L"%Capacity%", info.driveInfo.empty() ? L"" : L" [" + info.driveInfo + L"]");
        return text;
    }
}
