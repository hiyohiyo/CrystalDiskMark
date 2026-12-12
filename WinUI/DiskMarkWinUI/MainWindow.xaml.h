#pragma once

#include "MainWindow.g.h"

#include "AppSettings.h"
#include "BenchmarkEngine.h"

namespace winrt::DiskMarkWinUI::implementation
{
    struct MainWindow : MainWindowT<MainWindow>
    {
        MainWindow();
        ~MainWindow();

        void InitializeComponent();

        void OnSaveText(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnCopy(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnExit(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnTestDataChanged(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnBenchmarkChanged(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSettings(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnProfileChanged(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnThemeChanged(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAbout(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAll(IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnTopComboChanged(IInspectable const&, Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnDriveChanged(IInspectable const&, Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnUnitChanged(IInspectable const&, Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);

    private:
        struct Meter
        {
            Microsoft::UI::Xaml::Controls::Grid root{ nullptr };
            Microsoft::UI::Xaml::Shapes::Rectangle bar{ nullptr };
            Microsoft::UI::Xaml::Controls::TextBlock value{ nullptr };
            Microsoft::UI::Xaml::Media::ScaleTransform scale{ nullptr };
        };

        void InitControls();
        winrt::fire_and_forget LoadDrives();
        void InitDrives();
        void InitLanguageMenu();
        void ApplyLanguage();
        void ApplyTheme();
        void SyncMenus();
        void BuildMeters();
        void UpdateScores(cdm::BenchResults const* previous = nullptr);
        void SetBusy(bool busy);
        void StartBenchmark(std::vector<int> slots, bool all = false);
        void StopBenchmark();
        void SaveSettings();
        winrt::fire_and_forget ExportReport(std::wstring path);
        std::wstring RootPath() const;
        winrt::fire_and_forget ShowMessage(std::wstring text);
        void PickFolder();
        void SaveTextFile();
        void ResetResults();
        void SelectDriveItem();
        winrt::fire_and_forget ShowSettingsAsync();
        Meter MakeMeter();
        HWND WindowHandle() const;

        cdm::AppSettings m_settings;
        cdm::Language m_lang;
        cdm::BenchResults m_results;
        std::unique_ptr<cdm::BenchmarkEngine> m_engine;
        Microsoft::UI::Dispatching::DispatcherQueue m_dispatcher{ nullptr };
        std::wstring m_ini;
        std::wstring m_langDir;
        std::vector<std::pair<wchar_t, std::wstring>> m_drives;
        std::vector<wchar_t> m_driveLetters;
        bool m_loadingDrives = true;
        bool m_closed = false;
        std::vector<int> m_slots;
        std::vector<Meter> m_readMeters;
        std::vector<Meter> m_writeMeters;
        std::vector<Meter> m_mixMeters;
        std::vector<Microsoft::UI::Xaml::Controls::Button> m_testButtons;
        Microsoft::UI::Xaml::Controls::TextBlock m_readHeader{ nullptr };
        Microsoft::UI::Xaml::Controls::TextBlock m_writeHeader{ nullptr };
        Microsoft::UI::Xaml::Controls::TextBlock m_mixHeader{ nullptr };
        int m_driveIndex = 0;
        bool m_initializing = true;
        bool m_admin = false;
        bool m_busy = false;
    };
}

namespace winrt::DiskMarkWinUI::factory_implementation
{
    struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow>
    {
    };
}
