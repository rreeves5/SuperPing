#pragma once
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/frame.h>
#include <wx/textctrl.h>
#include <wx/timer.h>
#include <wx/weakref.h>

#include <mutex>
#include <vector>

#include "csvlog.hpp"
#include "engine.hpp"
#include "ping_options.hpp"
#include "stats.hpp"
#include "theme.hpp"
#include "widgets.hpp"

namespace spgui {

class AnalysisFrame;

// Windows that keep a theme switch / menu check in sync implement this.
class ThemeAware {
public:
    virtual ~ThemeAware() = default;
    virtual void SyncTheme() = 0;
};
void switch_theme(ThemeKind k);   // sets, saves and applies the theme everywhere

// Compact per-ping record kept for the whole session (24 bytes; ~3 M rows max).
struct Row {
    std::int64_t t_ms;
    long seq;
    float rtt_ms;
    std::uint16_t bytes;
    std::uint8_t ttl;
    std::uint8_t status;
};

class MainFrame : public wxFrame, public ThemeAware {
public:
    MainFrame();
    ~MainFrame() override;
    void SetHost(const wxString& h) { host_->SetValue(h); }
    void StartPinging();
    void StopPinging();
    void OpenAnalysis(const wxString& csv_path);
    wxString CsvToOpen() const;      // run_log_path_, or an explicit file in the box
    std::vector<sp::Sample> SessionSamples() const;
    wxString LogPath() const { return log_path_->GetValue(); }
    void SyncTheme() override;

private:
    void BuildMenu();
    void BuildUi();
    void LoadSettings();
    void SaveSettings();
    void OnTimer(wxTimerEvent&);
    void DrainPending();
    void OnEngineDone(const std::string& err);
    void UpdateControls();
    void UpdateStats();
    void UpdateStatusBar();
    void ClearSession();
    void CopyLog();
    void OpenCsv();
    void EditAdvanced();
    void UpdateCsvOpenControl();
    double IntervalSeconds() const;
    void UpdateRateLabel();

    // controls
    wxTextCtrl* host_ = nullptr;
    wxChoice* interval_ = nullptr;
    wxStaticText* rate_ = nullptr;
    wxChoice* size_ = nullptr;
    wxChoice* timeout_ = nullptr;
    FlatButton* start_ = nullptr;
    FlatButton* stop_ = nullptr;
    SegToggle* theme_ = nullptr;
    wxCheckBox* log_on_ = nullptr;
    wxTextCtrl* log_path_ = nullptr;
    wxString rate_notice_;           // safety rate limit notice for the status bar
    wxString run_log_path_;          // CSV file written by the current/last run (what Open CSV opens)
    static wxString DefaultLogDir();  // Documents/superping
    wxButton* browse_ = nullptr;
    wxButton* open_csv_ = nullptr;
    wxButton* advanced_ = nullptr;
    wxMenuItem* mi_open_csv_ = nullptr;
    Card* graph_card_ = nullptr;
    Card* log_card_ = nullptr;
    LatencyGraph* graph_ = nullptr;
    StatTiles* tiles_ = nullptr;
    DataTable* table_ = nullptr;
    wxMenuItem* mi_dark_ = nullptr;
    wxMenuItem* mi_light_ = nullptr;

    sp::AdvancedPingOptions adv_;
    sp::DisplayOptions disp_;

    // session
    sp::PingEngine engine_;
    sp::CsvWriter csv_;
    sp::Stats stats_;
    std::vector<Row> rows_;
    std::string session_host_, session_ip_, session_name_;
    std::int64_t run_started_ = 0;      // wall ms when the current run started (0 = stopped)
    std::int64_t elapsed_prev_ms_ = 0;  // earlier runs in this session
    std::mutex pending_mu_;
    std::vector<sp::Sample> pending_;
    wxTimer timer_;
    std::string last_error_;
    wxWeakRef<AnalysisFrame> analysis_;
};

wxString with_commas(long long v);

}  // namespace spgui
