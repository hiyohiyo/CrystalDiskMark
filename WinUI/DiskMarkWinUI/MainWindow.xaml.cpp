#include "pch.h"
#include "MainWindow.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

#include <microsoft.ui.xaml.window.h>

#include "ResultFormatter.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using namespace Microsoft::UI::Xaml::Media;
using namespace Microsoft::UI::Xaml::Shapes;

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

    std::wstring StripAccel(std::wstring text)
    {
        std::wstring out;
        for (size_t i = 0; i < text.size(); i++)
        {
            if (text[i] == L'&')
            {
                if (i + 1 < text.size() && text[i + 1] == L'&')
                {
                    out += L'&';
                    i++;
                }
                continue;
            }
            out += text[i];
        }
        return out;
    }

    std::wstring BlockLabel(int sizeKiB)
    {
        return sizeKiB >= 1024 ? Format(L"%dM", sizeKiB / 1024) : Format(L"%dK", sizeKiB);
    }

    std::wstring SlotLabel(int type, int sizeKiB, int queues, int threads)
    {
        return Format(L"%s%s\nQ%dT%d", type == cdm::BENCH_RND ? L"RND" : L"SEQ", BlockLabel(sizeKiB).c_str(), queues, threads);
    }

    std::wstring DriveLabel(wchar_t letter)
    {
        std::wstring root = Format(L"%c:\\", letter);
        ULARGE_INTEGER freeToCaller{}, total{}, totalFree{};
        if (!GetDiskFreeSpaceExW(root.c_str(), &freeToCaller, &total, &totalFree) || total.QuadPart == 0)
        {
            return {};
        }
        double used = static_cast<double>(total.QuadPart - totalFree.QuadPart);
        double percent = used / static_cast<double>(total.QuadPart) * 100;
        if (total.QuadPart < 8ULL * 1024 * 1024 * 1024)
        {
            return Format(L"%c: %.0f%% (%.0f/%.0fMiB)", letter, percent, used / 1024 / 1024, total.QuadPart / 1024 / 1024.0);
        }
        return Format(L"%c: %.0f%% (%.0f/%.0fGiB)", letter, percent, used / 1024 / 1024 / 1024, total.QuadPart / 1024 / 1024 / 1024.0);
    }
}

namespace winrt::DiskMarkWinUI::implementation
{
    constexpr wchar_t kSep = 0x5C;
    constexpr wchar_t kSelectedFolder = 1;

    MainWindow::MainWindow()
    {
    }

    MainWindow::~MainWindow()
    {
        m_engine.reset();
    }

    void MainWindow::InitializeComponent()
    {
        MainWindowT::InitializeComponent();

        m_dispatcher = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        m_engine = std::make_unique<cdm::BenchmarkEngine>();
        m_admin = IsUserAnAdmin() != FALSE;
        m_ini = cdm::IniPath();
        m_langDir = cdm::ModuleDir() + kSep + L"CdmResource" + kSep + L"Language";
        m_settings.Load(m_ini);
        m_lang.Load(m_langDir, m_settings.language.empty() ? L"English" : m_settings.language);

        std::wstring title = L"CrystalDiskMark 9.0.3 " + cdm::ProductEdition();
        if (m_admin)
        {
            title += L" [Admin]";
        }
        Title(hstring(title));

        UINT dpi = GetDpiForWindow(WindowHandle());
        AppWindow().Resize({ MulDiv(980, dpi, 96), MulDiv(620, dpi, 96) });

        InitControls();
        LoadDrives();
        InitLanguageMenu();
        ApplyLanguage();
        ApplyTheme();
        SyncMenus();
        BuildMeters();

        Closed([this](auto&&, auto&&)
        {
            m_closed = true;
            StopBenchmark();
            SaveSettings();
        });
        m_initializing = false;
    }

    HWND MainWindow::WindowHandle() const
    {
        HWND hwnd{};
        this->try_as<::IWindowNative>()->get_WindowHandle(&hwnd);
        return hwnd;
    }

    void MainWindow::InitControls()
    {
        for (int i = 1; i <= 9; i++)
        {
            CountCombo().Items().Append(box_value(hstring(std::to_wstring(i))));
        }
        for (auto size : cdm::kTestSizes)
        {
            SizeCombo().Items().Append(box_value(hstring(size)));
        }
        for (int i = 1; i < 10; i++)
        {
            MixCombo().Items().Append(box_value(hstring(Format(L"R%d%%/W%d%%", i * 10, 100 - i * 10))));
        }
        for (auto unit : { L"MB/s", L"GB/s", L"IOPS", L"\u03bcs" })
        {
            UnitCombo().Items().Append(box_value(hstring(unit)));
        }
        CountCombo().SelectedIndex(m_settings.testCountIndex);
        SizeCombo().SelectedIndex(m_settings.testSizeIndex);
        MixCombo().SelectedIndex(m_settings.testMixIndex);
        UnitCombo().SelectedIndex(m_settings.testUnit);
    }

    winrt::fire_and_forget MainWindow::LoadDrives()
    {
        auto strong = get_strong();
        AllButton().IsEnabled(false);
        DriveCombo().IsEnabled(false);
        auto dispatcher = m_dispatcher;
        co_await winrt::resume_background();
        std::vector<std::pair<wchar_t, std::wstring>> drives;
        DWORD mask = GetLogicalDrives();
        for (wchar_t letter = L'A'; letter <= L'Z'; letter++)
        {
            if (!(mask & (1u << (letter - L'A'))))
            {
                continue;
            }
            std::wstring root{ letter, L':', kSep };
            UINT type = GetDriveTypeW(root.c_str());
            if (type != DRIVE_FIXED && type != DRIVE_REMOTE && type != DRIVE_REMOVABLE && type != DRIVE_RAMDISK)
            {
                continue;
            }
            std::wstring label = DriveLabel(letter);
            if (label.empty())
            {
                continue;
            }
            drives.emplace_back(letter, std::move(label));
        }

        co_await wil::resume_foreground(dispatcher);
        if (m_closed)
        {
            co_return;
        }
        m_drives = std::move(drives);
        m_loadingDrives = false;
        InitDrives();
        DriveCombo().IsEnabled(true);
        AllButton().IsEnabled(true);
        for (auto const& button : m_testButtons)
        {
            button.IsEnabled(true);
        }
    }

    void MainWindow::InitDrives()
    {
        if (m_loadingDrives)
        {
            return;
        }
        bool initializing = m_initializing;
        m_initializing = true;
        DriveCombo().Items().Clear();
        m_driveLetters.clear();

        for (auto const& [letter, label] : m_drives)
        {
            m_driveLetters.push_back(letter);
            DriveCombo().Items().Append(box_value(hstring(label)));
        }

        if (m_settings.driveLetter == cdm::kDriveFolder && !m_settings.targetPath.empty())
        {
            m_driveLetters.push_back(kSelectedFolder);
            DriveCombo().Items().Append(box_value(hstring(m_settings.targetPath)));
        }
        m_driveLetters.push_back(0);
        DriveCombo().Items().Append(box_value(hstring(StripAccel(m_lang.Get(L"Menu", L"SELECT_FOLDER", L"Select Folder")))));

        SelectDriveItem();
        m_initializing = initializing;
    }

    void MainWindow::SelectDriveItem()
    {
        int index = -1;
        for (size_t i = 0; i < m_driveLetters.size(); i++)
        {
            wchar_t letter = m_driveLetters[i];
            if ((letter == kSelectedFolder && m_settings.driveLetter == cdm::kDriveFolder) ||
                (letter >= L'A' && letter - L'A' == m_settings.driveLetter))
            {
                index = static_cast<int>(i);
                break;
            }
        }
        if (index < 0)
        {
            m_settings.driveLetter = cdm::kDriveFolder;
            if (m_driveLetters.front() >= L'A')
            {
                index = 0;
                m_settings.driveLetter = m_driveLetters.front() - L'A';
            }
        }
        m_driveIndex = index;
        DriveCombo().SelectedIndex(index);
    }

    void MainWindow::InitLanguageMenu()
    {
        LanguageMenu().Items().Clear();
        for (auto const& name : cdm::Language::Available(m_langDir))
        {
            RadioMenuFlyoutItem item;
            item.Text(hstring(name));
            item.GroupName(L"Language");
            item.IsChecked(name == m_lang.Name());
            item.Click([this, name](auto&&, auto&&)
            {
                m_settings.language = name;
                m_lang.Load(m_langDir, name);
                ApplyLanguage();
                InitDrives();
                SaveSettings();
            });
            LanguageMenu().Items().Append(item);
        }
    }

    void MainWindow::ApplyLanguage()
    {
        auto get = [this](wchar_t const* section, wchar_t const* key, wchar_t const* fallback)
        {
            return hstring(StripAccel(m_lang.Get(section, key, fallback)));
        };
        FileMenu().Title(get(L"Menu", L"FILE", L"File"));
        SaveTextItem().Text(get(L"Menu", L"SAVE_TEXT", L"Save (text)"));
        CopyItem().Text(get(L"Menu", L"EDIT_COPY", L"Copy"));
        ExitItem().Text(get(L"Menu", L"FILE_EXIT", L"Exit"));
        SettingsMenu().Title(get(L"Menu", L"SETTINGS", L"Settings"));
        TestDataMenu().Text(get(L"Menu", L"TEST_DATA", L"Test Data"));
        TestDataRandomItem().Text(get(L"Menu", L"DEFAULT_RANDOM", L"Default (Random)"));
        TestDataZeroItem().Text(get(L"Menu", L"ALL_ZERO", L"All 0x00 (0 Fill)"));
        SettingsItem().Text(get(L"WindowTitle", L"SETTINGS", L"Settings") + L"...");
        ProfileMenu().Title(get(L"Menu", L"PROFILE", L"Profile"));
        ProfileDefaultItem().Text(get(L"Menu", L"PROFILE_DEFAULT", L"Default"));
        ProfilePeakItem().Text(get(L"Menu", L"PROFILE_PEAK", L"Peak Performance"));
        ProfileRealItem().Text(get(L"Menu", L"PROFILE_REAL", L"Real World Performance"));
        ProfileDemoItem().Text(get(L"Menu", L"PROFILE_DEMO", L"Demo"));
        ThemeMenu().Title(get(L"Menu", L"THEME", L"Theme"));
        HelpMenu().Title(get(L"Menu", L"HELP", L"Help"));
        AboutItem().Text(get(L"Menu", L"HELP_ABOUT", L"About CrystalDiskMark"));
        LanguageMenu().Title(get(L"Menu", L"LANGUAGE", L"Language"));
        CommentBox().PlaceholderText(get(L"WindowTitle", L"COMMENT", L"Comment"));

        ToolTipService::SetToolTip(CountCombo(), box_value(get(L"Title", L"TEST_COUNT", L"Test Count")));
        ToolTipService::SetToolTip(SizeCombo(), box_value(get(L"Title", L"TEST_SIZE", L"Test Size")));
        ToolTipService::SetToolTip(DriveCombo(), box_value(get(L"Title", L"TEST_DRIVE", L"Test Drive")));
        ToolTipService::SetToolTip(MixCombo(), box_value(get(L"Title", L"TEST_MIX", L"Mix Ratio")));
        ToolTipService::SetToolTip(UnitCombo(), box_value(get(L"Title", L"TEST_UNIT", L"Test Unit")));
    }

    void MainWindow::ApplyTheme()
    {
        ElementTheme theme = ElementTheme::Default;
        if (m_settings.theme == 1)
        {
            theme = ElementTheme::Light;
        }
        else if (m_settings.theme == 2)
        {
            theme = ElementTheme::Dark;
        }
        RootGrid().RequestedTheme(theme);
    }

    void MainWindow::SyncMenus()
    {
        TestDataRandomItem().IsChecked(m_settings.testData == cdm::TEST_DATA_RANDOM);
        TestDataZeroItem().IsChecked(m_settings.testData == cdm::TEST_DATA_ALL0X00);

        BenchReadWriteItem().IsChecked(m_settings.benchmark == (cdm::BENCHMARK_READ | cdm::BENCHMARK_WRITE));
        BenchReadItem().IsChecked(m_settings.benchmark == cdm::BENCHMARK_READ);
        BenchWriteItem().IsChecked(m_settings.benchmark == cdm::BENCHMARK_WRITE);

        int base = m_settings.BaseProfile();
        ProfileDefaultItem().IsChecked(base == cdm::PROFILE_DEFAULT);
        ProfilePeakItem().IsChecked(base == cdm::PROFILE_PEAK);
        ProfileRealItem().IsChecked(base == cdm::PROFILE_REAL);
        ProfileDemoItem().IsChecked(base == cdm::PROFILE_DEMO);
        MixModeItem().IsChecked(m_settings.MixMode());
        MixModeItem().IsEnabled(base != cdm::PROFILE_DEMO);

        ThemeSystemItem().IsChecked(m_settings.theme == 0);
        ThemeLightItem().IsChecked(m_settings.theme == 1);
        ThemeDarkItem().IsChecked(m_settings.theme == 2);

        MixCombo().Visibility(m_settings.MixMode() ? Visibility::Visible : Visibility::Collapsed);
    }

    void MainWindow::ResetResults()
    {
        m_results = {};
    }

    MainWindow::Meter MainWindow::MakeMeter()
    {
        auto resources = RootGrid().Resources();
        Meter meter;
        meter.root = Grid();
        meter.root.MinHeight(56);
        meter.root.CornerRadius(CornerRadiusHelper::FromUniformRadius(4));
        meter.root.BorderThickness(ThicknessHelper::FromUniformLength(1));
        meter.root.Style(resources.Lookup(box_value(L"MeterCardStyle")).as<Style>());

        meter.bar = Shapes::Rectangle();
        meter.bar.Style(resources.Lookup(box_value(L"MeterBarStyle")).as<Style>());
        meter.bar.Opacity(0.35);
        meter.bar.RenderTransformOrigin({ 0, 0.5 });
        meter.scale = ScaleTransform();
        meter.scale.ScaleX(0);
        meter.bar.RenderTransform(meter.scale);

        meter.value = TextBlock();
        meter.value.HorizontalAlignment(HorizontalAlignment::Right);
        meter.value.VerticalAlignment(VerticalAlignment::Center);
        meter.value.Margin(ThicknessHelper::FromLengths(8, 0, 12, 0));
        meter.value.FontSize(m_settings.BaseProfile() == cdm::PROFILE_DEMO ? 48 : 28);
        meter.value.FontFamily(FontFamily(L"Segoe UI Variable Display, Segoe UI"));
        meter.value.FontWeight(Microsoft::UI::Text::FontWeights::SemiBold());

        meter.root.Children().Append(meter.bar);
        meter.root.Children().Append(meter.value);
        return meter;
    }

    void MainWindow::BuildMeters()
    {
        auto grid = MeterGrid();
        grid.Children().Clear();
        grid.RowDefinitions().Clear();
        grid.ColumnDefinitions().Clear();
        m_readMeters.clear();
        m_writeMeters.clear();
        m_mixMeters.clear();
        m_testButtons.clear();

        m_slots = m_settings.ProfileSlots();
        bool const mix = m_settings.MixMode() && m_settings.BaseProfile() != cdm::PROFILE_DEMO;

        ColumnDefinition buttons;
        buttons.Width(GridLengthHelper::FromPixels(120));
        grid.ColumnDefinitions().Append(buttons);
        for (int i = 0; i < (mix ? 3 : 2); i++)
        {
            ColumnDefinition column;
            column.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
            grid.ColumnDefinitions().Append(column);
        }

        RowDefinition header;
        header.Height(GridLengthHelper::Auto());
        grid.RowDefinitions().Append(header);

        auto makeHeader = [&](int column)
        {
            TextBlock text;
            text.HorizontalAlignment(HorizontalAlignment::Center);
            text.Style(Application::Current().Resources().Lookup(box_value(L"SubtitleTextBlockStyle")).as<Style>());
            Grid::SetColumn(text, column);
            grid.Children().Append(text);
            return text;
        };
        m_readHeader = makeHeader(1);
        m_writeHeader = makeHeader(2);
        m_mixHeader = mix ? makeHeader(3) : TextBlock{ nullptr };

        for (size_t r = 0; r < m_slots.size(); r++)
        {
            int const slot = m_slots[r];
            RowDefinition row;
            row.Height(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
            grid.RowDefinitions().Append(row);
            int const gridRow = static_cast<int>(r) + 1;

            Button button;
            button.HorizontalAlignment(HorizontalAlignment::Stretch);
            button.VerticalAlignment(VerticalAlignment::Stretch);
            button.Content(box_value(hstring(SlotLabel(m_settings.benchType[slot], m_settings.benchSize[slot],
                m_settings.benchQueues[slot], m_settings.benchThreads[slot]))));
            button.IsEnabled(!m_loadingDrives);
            button.Click([this, slot](auto&&, auto&&) { StartBenchmark({ slot }); });
            Grid::SetRow(button, gridRow);
            grid.Children().Append(button);
            m_testButtons.push_back(button);

            auto add = [&](std::vector<Meter>& meters, int column)
            {
                Meter meter = MakeMeter();
                Grid::SetRow(meter.root, gridRow);
                Grid::SetColumn(meter.root, column);
                grid.Children().Append(meter.root);
                meters.push_back(meter);
            };
            add(m_readMeters, 1);
            add(m_writeMeters, 2);
            if (mix)
            {
                add(m_mixMeters, 3);
            }
        }
        UpdateScores();
    }

    void MainWindow::UpdateScores(cdm::BenchResults const* previous)
    {
        int const unit = m_settings.testUnit;
        bool const demo = m_settings.BaseProfile() == cdm::PROFILE_DEMO;
        if (!previous)
        {
            std::wstring unitName = unit == cdm::SCORE_GBS ? L"GB/s" : unit == cdm::SCORE_IOPS ? L"IOPS" : unit == cdm::SCORE_US ? L"\u03bcs" : L"MB/s";

            m_readHeader.Text(hstring(L"Read (" + unitName + L")"));
            m_writeHeader.Text(hstring(L"Write (" + unitName + L")"));
            if (m_mixHeader)
            {
                m_mixHeader.Text(hstring(L"Mix (" + unitName + L")"));
            }
        }

        auto set = [&](Meter& meter, double score, double latency, int slot, TextBlock const& header, wchar_t const* label)
        {
            std::wstring latencyUnit;
            meter.scale.ScaleX(cdm::MeterRatio(score, latency, unit));
            meter.value.Text(hstring(cdm::MeterText(score, latency, m_settings.benchSize[slot] * 1024, unit, demo, &latencyUnit)));
            if (demo && unit == cdm::SCORE_US)
            {
                header.Text(hstring(std::wstring(label) + L" (" + latencyUnit + L")"));
            }
        };
        for (size_t r = 0; r < m_slots.size(); r++)
        {
            int const slot = m_slots[r];
            if (!previous || previous->readScore[slot] != m_results.readScore[slot] || previous->readLatency[slot] != m_results.readLatency[slot])
            {
                set(m_readMeters[r], m_results.readScore[slot], m_results.readLatency[slot], slot, m_readHeader, L"Read");
            }
            if (!previous || previous->writeScore[slot] != m_results.writeScore[slot] || previous->writeLatency[slot] != m_results.writeLatency[slot])
            {
                set(m_writeMeters[r], m_results.writeScore[slot], m_results.writeLatency[slot], slot, m_writeHeader, L"Write");
            }
            if (r < m_mixMeters.size() &&
                (!previous || previous->mixScore[slot] != m_results.mixScore[slot] || previous->mixLatency[slot] != m_results.mixLatency[slot]))
            {
                set(m_mixMeters[r], m_results.mixScore[slot], m_results.mixLatency[slot], slot, m_mixHeader, L"Mix");
            }
        }
    }

    void MainWindow::SetBusy(bool busy)
    {
        m_busy = busy;
        AllButton().Content(box_value(busy ? L"Stop" : L"All"));
        CountCombo().IsEnabled(!busy);
        SizeCombo().IsEnabled(!busy);
        DriveCombo().IsEnabled(!busy);
        MixCombo().IsEnabled(!busy);
        UnitCombo().IsEnabled(true);
        SettingsMenu().IsEnabled(!busy);
        ProfileMenu().IsEnabled(!busy);
        LanguageMenu().IsEnabled(!busy);
        if (!busy)
        {
            StatusText().Text(L"");
        }
    }

    std::wstring MainWindow::RootPath() const
    {
        if (m_settings.driveLetter == cdm::kDriveFolder)
        {
            if (m_driveIndex < 0)
            {
                return {};
            }
            std::wstring path = m_settings.targetPath;
            if (!path.empty() && path.back() != kSep)
            {
                path += kSep;
            }
            return path;
        }
        return { static_cast<wchar_t>(L'A' + m_settings.driveLetter), L':', kSep };
    }

    void MainWindow::SaveSettings()
    {
        m_settings.Save(m_ini);
    }

    void MainWindow::StopBenchmark()
    {
        if (m_engine)
        {
            m_engine->Stop();
        }
    }

    void MainWindow::StartBenchmark(std::vector<int> slots, bool all)
    {
        if (m_loadingDrives)
        {
            return;
        }
        // Stop requests cancellation. The UI stays busy until the worker finishes cleanup.
        if (m_busy)
        {
            StopBenchmark();
            return;
        }

        std::wstring root = RootPath();
        if (root.empty())
        {
            PickFolder();
            return;
        }

        cdm::BenchConfig config;
        config.diskSpdPath = cdm::BenchmarkEngine::DefaultDiskSpdPath();
        config.rootPath = root;
        config.testCount = m_settings.TestCount();
        config.testSizeMiB = m_settings.TestSizeMiB();
        config.benchType = m_settings.benchType;
        config.benchSize = m_settings.benchSize;
        config.benchQueues = m_settings.benchQueues;
        config.benchThreads = m_settings.benchThreads;
        // Real World Performance slots are fixed.
        config.benchType[6] = cdm::BENCH_SEQ;
        config.benchSize[6] = 1024;
        config.benchType[7] = cdm::BENCH_RND;
        config.benchSize[7] = 4;
        config.benchQueues[6] = config.benchQueues[7] = 1;
        config.benchThreads[6] = config.benchThreads[7] = 1;
        config.benchmark = m_settings.benchmark;
        config.mixMode = m_settings.MixMode() && m_settings.BaseProfile() != cdm::PROFILE_DEMO;
        config.mixRatio = m_settings.MixRatio();
        config.zeroFill = m_settings.testData == cdm::TEST_DATA_ALL0X00;
        config.measureTime = m_settings.measureTime;
        config.intervalTime = m_settings.intervalTime;
        config.slots = std::move(slots);

        if (all || config.slots.size() > 1)
        {
            ResetResults();
        }
        else if (!config.slots.empty())
        {
            int const slot = config.slots.front();
            m_results.readScore[slot] = 0.0;
            m_results.readLatency[slot] = 0.0;
            m_results.writeScore[slot] = 0.0;
            m_results.writeLatency[slot] = 0.0;
            m_results.mixScore[slot] = 0.0;
            m_results.mixLatency[slot] = 0.0;
        }
        UpdateScores();
        SetBusy(true);

        auto weak = get_weak();
        auto dispatcher = m_dispatcher;
        cdm::BenchCallbacks callbacks;
        callbacks.status = [weak, dispatcher](std::wstring const& text)
        {
            dispatcher.TryEnqueue([weak, text]
            {
                if (auto self = weak.get())
                {
                    self->StatusText().Text(hstring(text));
                }
            });
        };
        callbacks.score = [weak, dispatcher](cdm::BenchResults const& results)
        {
            dispatcher.TryEnqueue([weak, results]
            {
                if (auto self = weak.get())
                {
                    auto const previous = self->m_results;
                    self->m_results = results;
                    self->UpdateScores(&previous);
                }
            });
        };
        callbacks.error = [weak, dispatcher](cdm::BenchError error)
        {
            dispatcher.TryEnqueue([weak, error]
            {
                if (auto self = weak.get())
                {
                    wchar_t const* key = L"DISK_CREATE_FILE_ERROR";
                    wchar_t const* fallback = L"Failed Create File.";
                    switch (error)
                    {
                    case cdm::BenchError::DiskSpdNotFound:
                        key = L"DISK_SPD_NOT_FOUND";
                        fallback = L"DiskSpd is not found. Please re-install CrystalDiskMark.";
                        break;
                    case cdm::BenchError::DiskSpdFailed:
                        key = nullptr;
                        fallback = L"DiskSpd could not complete the benchmark.";
                        break;
                    case cdm::BenchError::CapacityError:
                        key = L"DISK_CAPACITY_ERROR";
                        fallback = L"Disk capacity is insufficient.";
                        break;
                    case cdm::BenchError::AllocError:
                        key = L"DISK_WRITE_ERROR";
                        fallback = L"Write Error.";
                        break;
                    default:
                        break;
                    }
                    self->ShowMessage(key ? self->m_lang.Get(L"Message", key, fallback) : fallback);
                }
            });
        };
        callbacks.finished = [weak, dispatcher]
        {
            dispatcher.TryEnqueue([weak]
            {
                if (auto self = weak.get())
                {
                    self->SetBusy(false);
                }
            });
        };

        m_engine->Start(std::move(config), m_results, std::move(callbacks));
    }

    winrt::fire_and_forget MainWindow::ShowMessage(std::wstring text)
    {
        auto strong = get_strong();
        ContentDialog dialog;
        dialog.XamlRoot(Content().XamlRoot());
        dialog.RequestedTheme(RootGrid().ActualTheme());
        dialog.Title(box_value(L"CrystalDiskMark"));
        TextBlock body;
        body.Text(hstring(text));
        body.TextWrapping(TextWrapping::Wrap);
        body.IsTextSelectionEnabled(true);
        dialog.Content(body);
        dialog.CloseButtonText(L"OK");
        dialog.DefaultButton(ContentDialogButton::Close);
        try
        {
            co_await dialog.ShowAsync();
        }
        catch (hresult_error const&)
        {
            // Another dialog is already open.
        }
    }

    // Win32 shell dialogs are used because the WinRT pickers do not work in elevated processes.
    void MainWindow::PickFolder()
    {
        bool picked = false;
        com_ptr<IFileOpenDialog> dialog;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.put()))))
        {
            FILEOPENDIALOGOPTIONS options{};
            dialog->GetOptions(&options);
            dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
            com_ptr<IShellItem> item;
            if (SUCCEEDED(dialog->Show(WindowHandle())) && SUCCEEDED(dialog->GetResult(item.put())))
            {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
                {
                    m_settings.targetPath = path;
                    m_settings.driveLetter = cdm::kDriveFolder;
                    CoTaskMemFree(path);
                    picked = true;
                }
            }
        }

        if (picked)
        {
            SaveSettings();
            InitDrives();
        }
        else
        {
            bool initializing = m_initializing;
            m_initializing = true;
            DriveCombo().SelectedIndex(m_driveIndex);
            m_initializing = initializing;
        }
    }

    void MainWindow::SaveTextFile()
    {
        com_ptr<IFileSaveDialog> dialog;
        if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(dialog.put()))))
        {
            return;
        }
        COMDLG_FILTERSPEC filter[] = { { L"Text (*.txt)", L"*.txt" } };
        dialog->SetFileTypes(1, filter);
        dialog->SetDefaultExtension(L"txt");
        SYSTEMTIME st{};
        GetLocalTime(&st);
        dialog->SetFileName(Format(L"CrystalDiskMark_%04d%02d%02d%02d%02d%02d.txt", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond).c_str());

        com_ptr<IShellItem> item;
        if (FAILED(dialog->Show(WindowHandle())) || FAILED(dialog->GetResult(item.put())))
        {
            return;
        }
        PWSTR path = nullptr;
        if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        {
            return;
        }

        std::wstring destination(path);
        CoTaskMemFree(path);
        ExportReport(std::move(destination));
    }

    void MainWindow::OnSaveText(IInspectable const&, RoutedEventArgs const&)
    {
        SaveTextFile();
    }

    void MainWindow::OnCopy(IInspectable const&, RoutedEventArgs const&)
    {
        ExportReport({});
    }

    winrt::fire_and_forget MainWindow::ExportReport(std::wstring path)
    {
        auto strong = get_strong();
        auto dispatcher = m_dispatcher;
        auto settings = m_settings;
        auto results = m_results;
        cdm::ReportInfo info{ CommentBox().Text().c_str(), {}, m_admin };
        co_await winrt::resume_background();
        if (settings.driveLetter != cdm::kDriveFolder)
        {
            info.driveInfo = DriveLabel(static_cast<wchar_t>(L'A' + settings.driveLetter));
        }
        auto text = cdm::BuildReport(settings, results, info);
        if (!path.empty())
        {
            int length = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
            std::string utf8(length, '\0');
            WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), utf8.data(), length, nullptr, nullptr);

            HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file != INVALID_HANDLE_VALUE)
            {
                DWORD written = 0;
                WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
                CloseHandle(file);
            }
        }

        co_await wil::resume_foreground(dispatcher);
        if (m_closed || !path.empty())
        {
            co_return;
        }
        Windows::ApplicationModel::DataTransfer::DataPackage package;
        package.SetText(hstring(text));
        Windows::ApplicationModel::DataTransfer::Clipboard::SetContent(package);
        try
        {
            Windows::ApplicationModel::DataTransfer::Clipboard::Flush();
        }
        catch (hresult_error const&)
        {
        }
    }

    void MainWindow::OnExit(IInspectable const&, RoutedEventArgs const&)
    {
        Close();
    }

    void MainWindow::OnTestDataChanged(IInspectable const&, RoutedEventArgs const&)
    {
        m_settings.testData = TestDataZeroItem().IsChecked() ? cdm::TEST_DATA_ALL0X00 : cdm::TEST_DATA_RANDOM;
        SaveSettings();
    }

    void MainWindow::OnBenchmarkChanged(IInspectable const&, RoutedEventArgs const&)
    {
        if (BenchReadItem().IsChecked())
        {
            m_settings.benchmark = cdm::BENCHMARK_READ;
        }
        else if (BenchWriteItem().IsChecked())
        {
            m_settings.benchmark = cdm::BENCHMARK_WRITE;
        }
        else
        {
            m_settings.benchmark = cdm::BENCHMARK_READ | cdm::BENCHMARK_WRITE;
        }
        SaveSettings();
    }

    void MainWindow::OnProfileChanged(IInspectable const&, RoutedEventArgs const&)
    {
        int base = cdm::PROFILE_DEFAULT;
        if (ProfilePeakItem().IsChecked())
        {
            base = cdm::PROFILE_PEAK;
        }
        else if (ProfileRealItem().IsChecked())
        {
            base = cdm::PROFILE_REAL;
        }
        else if (ProfileDemoItem().IsChecked())
        {
            base = cdm::PROFILE_DEMO;
        }
        bool mix = MixModeItem().IsChecked() && base != cdm::PROFILE_DEMO;
        m_settings.profile = mix ? base + cdm::PROFILE_DEFAULT_MIX : base;
        ResetResults();
        SyncMenus();
        BuildMeters();
        SaveSettings();
    }

    void MainWindow::OnThemeChanged(IInspectable const&, RoutedEventArgs const&)
    {
        m_settings.theme = ThemeLightItem().IsChecked() ? 1 : ThemeDarkItem().IsChecked() ? 2 : 0;
        ApplyTheme();
        SaveSettings();
    }

    void MainWindow::OnAbout(IInspectable const&, RoutedEventArgs const&)
    {
        ShowMessage(L"CrystalDiskMark 9.0.3 " + cdm::ProductEdition() +
            L"\n(C) 2007-2026 hiyohiyo\nhttps://crystalmark.info/\n\nWinUI 3 front-end (Windows App SDK 2.7)\nDiskSpd: https://github.com/microsoft/diskspd");
    }

    void MainWindow::OnAll(IInspectable const&, RoutedEventArgs const&)
    {
        StartBenchmark(m_slots, true);
    }

    void MainWindow::OnTopComboChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (m_initializing)
        {
            return;
        }
        m_settings.testCountIndex = (std::max)(0, CountCombo().SelectedIndex());
        m_settings.testSizeIndex = (std::max)(0, SizeCombo().SelectedIndex());
        m_settings.testMixIndex = (std::max)(0, MixCombo().SelectedIndex());
        SaveSettings();
    }

    void MainWindow::OnUnitChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (m_initializing)
        {
            return;
        }
        m_settings.testUnit = (std::max)(0, UnitCombo().SelectedIndex());
        UpdateScores();
        SaveSettings();
    }

    void MainWindow::OnDriveChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        int index = DriveCombo().SelectedIndex();
        if (m_initializing || index < 0 || index >= static_cast<int>(m_driveLetters.size()))
        {
            return;
        }
        wchar_t letter = m_driveLetters[index];
        if (letter == 0)
        {
            // Defer so the shell dialog is not shown from inside the selection change.
            m_dispatcher.TryEnqueue([weak = get_weak()]
            {
                if (auto self = weak.get(); self && !self->m_busy &&
                    self->DriveCombo().SelectedIndex() == static_cast<int>(self->m_driveLetters.size()) - 1)
                {
                    self->PickFolder();
                }
            });
            return;
        }
        m_driveIndex = index;
        m_settings.driveLetter = letter == kSelectedFolder ? cdm::kDriveFolder : letter - L'A';
        SaveSettings();
    }

    void MainWindow::OnSettings(IInspectable const&, RoutedEventArgs const&)
    {
        ShowSettingsAsync();
    }

    winrt::fire_and_forget MainWindow::ShowSettingsAsync()
    {
        auto strong = get_strong();
        struct SlotControls
        {
            int slot;
            ComboBox type, size, queues, threads;
        };

        auto makeCombo = [](std::vector<std::wstring> const& items, int selected)
        {
            ComboBox combo;
            combo.MinWidth(96);
            for (auto const& item : items)
            {
                combo.Items().Append(box_value(hstring(item)));
            }
            combo.SelectedIndex((std::max)(0, selected));
            return combo;
        };
        auto indexOf = [](int const* values, int count, int value)
        {
            for (int i = 0; i < count; i++)
            {
                if (values[i] == value)
                {
                    return i;
                }
            }
            return 0;
        };

        std::vector<std::wstring> blockItems, queueItems, threadItems, measureItems, intervalItems;
        for (int value : cdm::kBlockSizes)
        {
            blockItems.push_back(value >= 1024 ? Format(L"%dMiB", value / 1024) : Format(L"%dKiB", value));
        }
        for (int value : cdm::kQueues)
        {
            queueItems.push_back(std::to_wstring(value));
        }
        for (int value = 1; value <= cdm::kMaxThreads; value++)
        {
            threadItems.push_back(std::to_wstring(value));
        }
        for (int value : cdm::kMeasureTimes)
        {
            measureItems.push_back(std::to_wstring(value));
        }
        for (int value : cdm::kIntervalTimes)
        {
            intervalItems.push_back(std::to_wstring(value));
        }

        Grid grid;
        grid.ColumnSpacing(8);
        grid.RowSpacing(6);
        for (int i = 0; i < 5; i++)
        {
            ColumnDefinition column;
            column.Width(GridLengthHelper::Auto());
            grid.ColumnDefinitions().Append(column);
        }
        auto addRow = [&grid]()
        {
            RowDefinition row;
            row.Height(GridLengthHelper::Auto());
            grid.RowDefinitions().Append(row);
            return static_cast<int>(grid.RowDefinitions().Size()) - 1;
        };
        auto place = [&grid](FrameworkElement const& element, int row, int column)
        {
            element.VerticalAlignment(VerticalAlignment::Center);
            Grid::SetRow(element, row);
            Grid::SetColumn(element, column);
            grid.Children().Append(element);
        };
        auto label = [this](wchar_t const* section, wchar_t const* key, wchar_t const* fallback)
        {
            TextBlock text;
            text.Text(hstring(StripAccel(m_lang.Get(section, key, fallback))));
            return text;
        };

        int headerRow = addRow();
        place(label(L"Dialog", L"TYPE", L"Type"), headerRow, 1);
        place(label(L"Dialog", L"BLOCK_SIZE", L"Block Size"), headerRow, 2);
        place(label(L"Dialog", L"QUEUES", L"Queues"), headerRow, 3);
        place(label(L"Dialog", L"THREADS", L"Threads"), headerRow, 4);

        std::vector<SlotControls> slots;
        struct SlotName { int slot; wchar_t const* text; };
        SlotName const names[] = { { 0, L"Default 1" }, { 1, L"Default 2" }, { 2, L"Default 3" }, { 3, L"Default 4" },
            { 4, L"Peak 1" }, { 5, L"Peak 2" }, { 8, L"Demo" } };
        for (auto const& name : names)
        {
            int const s = name.slot;
            int row = addRow();
            TextBlock text;
            text.Text(name.text);
            place(text, row, 0);
            SlotControls controls{ s,
                makeCombo({ L"SEQ", L"RND" }, m_settings.benchType[s]),
                makeCombo(blockItems, indexOf(cdm::kBlockSizes, 12, m_settings.benchSize[s])),
                makeCombo(queueItems, indexOf(cdm::kQueues, 10, m_settings.benchQueues[s])),
                makeCombo(threadItems, m_settings.benchThreads[s] - 1) };
            place(controls.type, row, 1);
            place(controls.size, row, 2);
            place(controls.queues, row, 3);
            place(controls.threads, row, 4);
            slots.push_back(controls);
        }

        int measureRow = addRow();
        place(label(L"Dialog", L"MEASURE_TIME", L"Measure Time (sec)"), measureRow, 0);
        auto measure = makeCombo(measureItems, indexOf(cdm::kMeasureTimes, 13, m_settings.measureTime));
        place(measure, measureRow, 1);
        int intervalRow = addRow();
        place(label(L"Dialog", L"INTERVAL_TIME", L"Interval Time (sec)"), intervalRow, 0);
        auto interval = makeCombo(intervalItems, indexOf(cdm::kIntervalTimes, 10, m_settings.intervalTime));
        place(interval, intervalRow, 1);

        ContentDialog dialog;
        dialog.XamlRoot(Content().XamlRoot());
        dialog.RequestedTheme(RootGrid().ActualTheme());
        dialog.Title(box_value(hstring(StripAccel(m_lang.Get(L"WindowTitle", L"SETTINGS", L"Settings")))));
        dialog.Content(grid);
        dialog.PrimaryButtonText(L"OK");
        dialog.SecondaryButtonText(hstring(StripAccel(m_lang.Get(L"Dialog", L"DEFAULT", L"Default"))));
        dialog.CloseButtonText(L"Cancel");
        dialog.DefaultButton(ContentDialogButton::Primary);

        ContentDialogResult result = ContentDialogResult::None;
        try
        {
            result = co_await dialog.ShowAsync();
        }
        catch (hresult_error const&)
        {
            co_return;
        }

        if (result == ContentDialogResult::Primary)
        {
            for (auto const& c : slots)
            {
                m_settings.benchType[c.slot] = (std::max)(0, c.type.SelectedIndex());
                m_settings.benchSize[c.slot] = cdm::kBlockSizes[(std::max)(0, c.size.SelectedIndex())];
                m_settings.benchQueues[c.slot] = cdm::kQueues[(std::max)(0, c.queues.SelectedIndex())];
                m_settings.benchThreads[c.slot] = (std::max)(0, c.threads.SelectedIndex()) + 1;
            }
            m_settings.measureTime = cdm::kMeasureTimes[(std::max)(0, measure.SelectedIndex())];
            m_settings.intervalTime = cdm::kIntervalTimes[(std::max)(0, interval.SelectedIndex())];
        }
        else if (result == ContentDialogResult::Secondary)
        {
            m_settings.ResetBenchSlots();
            m_settings.measureTime = 5;
            m_settings.intervalTime = 5;
        }
        else
        {
            co_return;
        }
        ResetResults();
        BuildMeters();
        SaveSettings();
    }
}
