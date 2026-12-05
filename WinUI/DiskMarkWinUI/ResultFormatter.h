#pragma once

#include <string>

#include "AppSettings.h"
#include "BenchmarkEngine.h"

namespace cdm
{
    // Ports of CDiskMarkDlg::SetMeter, GetResultString and SaveText.
    double MeterRatio(double score, double latency, int unit);
    std::wstring MeterText(double score, double latency, int blockSizeBytes, int unit, bool demo, std::wstring* latencyUnit = nullptr);
    std::wstring ResultLine(int type, double score, double latency, int sizeKiB, int queues, int threads);

    struct ReportInfo
    {
        std::wstring comment;
        std::wstring driveInfo; // e.g. "C: 42% (100/237GiB)"; empty when a folder is selected
        bool admin = false;
    };

    std::wstring BuildReport(AppSettings const& settings, BenchResults const& results, ReportInfo const& info);
    std::wstring OsName();
    std::wstring ProductEdition();
}
