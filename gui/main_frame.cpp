// SuperPing main window: host / interval / size / timeout, Start-Stop, live graph, stats, ping log, CSV logging.
#include "main_frame.hpp"

#include <wx/button.h>
#include <wx/clipbrd.h>
#include <wx/config.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/statusbr.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>

#include <algorithm>
#include <cmath>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

#include "advanced_dialog.hpp"
#include "analysis_frame.hpp"
#include "app.hpp"
#include "icmp.hpp"
#include "status_color.hpp"
#include "timeutil.hpp"
#include "version.hpp"

namespace spgui {

namespace {
enum {
    ID_START = wxID_HIGHEST + 100,
    ID_STOP,
    ID_THEME,
    ID_DARK,
    ID_LIGHT,
    ID_ANALYSIS,
    ID_OPEN_LOG,
    ID_CHOOSE_LOG,
    ID_OPEN_CSV,
    ID_ADVANCED,
    ID_COPY_LOG,
    ID_CLEAR,
};
const double kOldIntervals[] = {1.0, 0.5, 0.25, 0.1, 0.05};   // meaning of the saved "/interval_index" before Beta 0.05
constexpr int kIntervalCount = static_cast<int>(sizeof(sp::INTERVAL_CHOICES) / sizeof(sp::INTERVAL_CHOICES[0]));
const int kSizes[] = {32, 56, 64, 128, 256, 512, 1024, 1472};
const int kTimeouts[] = {250, 500, 1000, 2000, 5000};
const size_t kMaxRows = 3000000;
}  // namespace

wxString with_commas(long long v) {
    wxString s = wxString::Format("%lld", v < 0 ? -v : v);
    for (int i = static_cast<int>(s.length()) - 3; i > 0; i -= 3) s.insert(static_cast<size_t>(i), ",");
    return v < 0 ? "-" + s : s;
}

void switch_theme(ThemeKind k) {
    set_theme(k);
    wxConfigBase::Get()->Write("/theme", k == ThemeKind::Dark ? "dark" : "light");
    for (wxWindow* w : wxTopLevelWindows)
        if (auto* t = dynamic_cast<ThemeAware*>(w)) t->SyncTheme();
    apply_theme_all();
}

MainFrame::MainFrame()
    : wxFrame(nullptr, wxID_ANY, "SuperPing", wxDefaultPosition, wxDefaultSize), timer_(this) {
    SetIcon(app_icon(32));
#ifdef __WXMSW__
    SetIcons(wxIconBundle(wxIcon("appicon")));
#endif
    BuildMenu();
    BuildUi();
    LoadSettings();
    CreateStatusBar(6);
    int widths[] = {-2, -2, -2, -4, -2, -4};
    GetStatusBar()->SetStatusWidths(6, widths);
    UpdateControls();
    UpdateStats();
    UpdateStatusBar();
    Bind(wxEVT_TIMER, &MainFrame::OnTimer, this);
    Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& e) {
        timer_.Stop();
        engine_.request_stop();
        SaveSettings();
        if (analysis_) analysis_->Destroy();
        e.Skip();
    });
    timer_.Start(100);
}

MainFrame::~MainFrame() {
    engine_.stop();
    csv_.close();
}

void MainFrame::BuildMenu() {
    auto* mb = new wxMenuBar;
    auto* file = new wxMenu;
    file->Append(ID_START, "&Start\tF5");
    file->Append(ID_STOP, "S&top\tShift+F5");
    file->AppendSeparator();
    file->Append(ID_OPEN_LOG, "&Open Log for Analysis...\tCtrl+O");
    mi_open_csv_ = file->Append(ID_OPEN_CSV, "Open &CSV\tCtrl+Shift+O");
    file->Append(ID_CHOOSE_LOG, "Choose Log &File...");
    file->AppendSeparator();
    file->Append(ID_ADVANCED, "A&dvanced Options...\tCtrl+,");
    file->AppendSeparator();
    file->Append(wxID_EXIT, "E&xit\tAlt+F4");
    auto* edit = new wxMenu;
    edit->Append(ID_COPY_LOG, "&Copy Ping Log (CSV)\tCtrl+Shift+C");
    edit->Append(ID_CLEAR, "C&lear Session\tCtrl+L");
    auto* view = new wxMenu;
    mi_dark_ = view->AppendRadioItem(ID_DARK, "&Dark Theme");
    mi_light_ = view->AppendRadioItem(ID_LIGHT, "&Light Theme");
    auto* an = new wxMenu;
    an->Append(ID_ANALYSIS, "&Outage Analysis...\tCtrl+Shift+A");
    auto* help = new wxMenu;
    help->Append(wxID_ABOUT, "&About SuperPing");
    mb->Append(file, "&File");
    mb->Append(edit, "&Edit");
    mb->Append(view, "&View");
    mb->Append(an, "&Analysis");
    mb->Append(help, "&Help");
    SetMenuBar(mb);

    Bind(wxEVT_MENU, [this](wxCommandEvent&) { StartPinging(); }, ID_START);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { StopPinging(); }, ID_STOP);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { Close(); }, wxID_EXIT);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { CopyLog(); }, ID_COPY_LOG);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { ClearSession(); }, ID_CLEAR);
    Bind(wxEVT_MENU, [](wxCommandEvent&) { switch_theme(ThemeKind::Dark); }, ID_DARK);
    Bind(wxEVT_MENU, [](wxCommandEvent&) { switch_theme(ThemeKind::Light); }, ID_LIGHT);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { OpenAnalysis(wxString()); }, ID_ANALYSIS);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { show_about(this); }, wxID_ABOUT);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        wxFileDialog d(this, "Open a SuperPing CSV log", wxFileName(log_path_->GetValue()).GetPath(), "",
                       "CSV logs (*.csv)|*.csv|All files|*", wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        if (d.ShowModal() == wxID_OK) OpenAnalysis(d.GetPath());
    }, ID_OPEN_LOG);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        wxFileName fn(log_path_->GetValue());
        wxFileDialog d(this, "Log pings to", fn.GetPath(), fn.GetFullName(), "CSV logs (*.csv)|*.csv",
                       wxFD_SAVE);
        if (d.ShowModal() == wxID_OK) {
            log_path_->SetValue(d.GetPath());
            log_on_->SetValue(true);
            UpdateCsvOpenControl();
            UpdateStatusBar();
        }
    }, ID_CHOOSE_LOG);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { OpenCsv(); }, ID_OPEN_CSV);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { EditAdvanced(); }, ID_ADVANCED);
}

void MainFrame::BuildUi() {
    auto* root = new wxPanel(this);
    auto* rs = new wxBoxSizer(wxVERTICAL);
    const int P = FromDIP(8);

    // ---- row 1: host / interval / size / timeout / start / stop / theme
    auto* r1 = new wxBoxSizer(wxHORIZONTAL);
    auto lbl = [&](const wxString& s) {
        auto* t = new MutedText(root, s);
        r1->Add(t, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
    };
    lbl("Host");
    host_ = new wxTextCtrl(root, wxID_ANY, "8.8.8.8", wxDefaultPosition, FromDIP(wxSize(150, -1)), wxTE_PROCESS_ENTER);
    host_->SetFont(mono_font());
    host_->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { StartPinging(); });
    r1->Add(host_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(14));
    lbl("Interval");
    interval_ = new wxChoice(root, wxID_ANY);
    for (int k = 0; k < kIntervalCount; ++k)
        interval_->Append(wxString::Format(k == 0 ? "%g s  (default)" : "%g s", sp::INTERVAL_CHOICES[k]));
    interval_->SetSelection(0);
    interval_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { UpdateRateLabel(); UpdateStatusBar(); });
    r1->Add(interval_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
    rate_ = new MutedText(root, "1 ping/s");
    rate_->SetMinSize(wxSize(FromDIP(125), -1));   // room for "20 pings/s (limited)"
    r1->Add(rate_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
    lbl("Packet size");
    size_ = new wxChoice(root, wxID_ANY);
    for (int s : kSizes) size_->Append(wxString::Format("%d bytes", s));
    size_->SetSelection(0);
    r1->Add(size_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(14));
    lbl("Timeout");
    timeout_ = new wxChoice(root, wxID_ANY);
    for (int t : kTimeouts) timeout_->Append(wxString::Format("%d ms", t));
    timeout_->SetSelection(2);
    r1->Add(timeout_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
    advanced_ = new wxButton(root, ID_ADVANCED, "Advanced...");
    advanced_->SetToolTip("All ping options from the Windows, Linux and macOS CLIs");
    advanced_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { EditAdvanced(); });
    r1->Add(advanced_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(14));
    start_ = new FlatButton(root, ID_START, "Start", FlatButton::Kind::Accent);
    stop_ = new FlatButton(root, ID_STOP, "Stop", FlatButton::Kind::Danger);
    start_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { StartPinging(); });
    stop_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { StopPinging(); });
    r1->Add(start_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
    r1->Add(stop_, 0, wxALIGN_CENTER_VERTICAL);
    r1->AddStretchSpacer();
    lbl("Theme");
    theme_ = new SegToggle(root, ID_THEME, {"Dark", "Light"}, theme_kind() == ThemeKind::Dark ? 0 : 1);
    theme_->Bind(wxEVT_BUTTON, [](wxCommandEvent& e) { switch_theme(e.GetInt() == 0 ? ThemeKind::Dark : ThemeKind::Light); });
    r1->Add(theme_, 0, wxALIGN_CENTER_VERTICAL);
    rs->Add(r1, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(10));

    // ---- row 2: log to file
    auto* r2 = new wxBoxSizer(wxHORIZONTAL);
    log_on_ = new wxCheckBox(root, wxID_ANY, "Log to file");
    r2->Add(log_on_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
    log_path_ = new wxTextCtrl(root, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(330, -1)));
    log_path_->SetFont(mono_font(-1));
    r2->Add(log_path_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
    browse_ = new wxButton(root, ID_CHOOSE_LOG, "Browse...");
    browse_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        wxCommandEvent ev(wxEVT_MENU, ID_CHOOSE_LOG);
        ProcessWindowEvent(ev);
    });
    r2->Add(browse_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
    open_csv_ = new wxButton(root, ID_OPEN_CSV, "Open CSV");
    open_csv_->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OpenCsv(); });
    r2->Add(open_csv_, 0, wxALIGN_CENTER_VERTICAL);
    log_on_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { UpdateStatusBar(); });
    log_path_->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { UpdateCsvOpenControl(); });
    rs->Add(r2, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(8));

    // ---- middle: graph + stats
    auto* mid = new wxBoxSizer(wxHORIZONTAL);
    graph_card_ = new Card(root, "Live latency");
    graph_card_->SetRightText(wxString::FromUTF8("\u2501 Latency    \u25A0 Timeout / outage    \u2013 \u2013 avg"));
    auto* gs = new wxBoxSizer(wxVERTICAL);
    gs->AddSpacer(graph_card_->TitleHeight());
    graph_ = new LatencyGraph(graph_card_);
    gs->Add(graph_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, P);
    graph_card_->SetSizer(gs);
    mid->Add(graph_card_, 3, wxEXPAND | wxRIGHT, P);
    auto* stats_card = new Card(root, "Session stats");
    auto* ss = new wxBoxSizer(wxVERTICAL);
    ss->AddSpacer(stats_card->TitleHeight());
    tiles_ = new StatTiles(stats_card);
    ss->Add(tiles_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, P);
    stats_card->SetSizer(ss);
    stats_card->SetMinSize(FromDIP(wxSize(230, 250)));
    mid->Add(stats_card, 1, wxEXPAND);
    rs->Add(mid, 4, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(10));

    // ---- ping log
    log_card_ = new Card(root, "Ping log");
    auto* ls = new wxBoxSizer(wxVERTICAL);
    ls->AddSpacer(log_card_->TitleHeight());
    std::vector<Column> cols = {{"Time", 9}, {"Seq", 7, true}, {"Host", 14}, {"Status", 12}, {"Bytes", 7, true},
                                {"TTL", 6, true}, {"Latency", 9, true}};
    table_ = new DataTable(
        log_card_, cols, [this] { return rows_.size(); },
        [this](size_t r, int c) -> wxString {
            const Row& x = rows_[r];
            bool ok = x.status == static_cast<std::uint8_t>(sp::Status::Reply);
            switch (c) {
                case 0:
                    if (disp_.timestamps) return wxString::Format("%.3f", static_cast<double>(x.t_ms) / 1000.0);
                    return sp::fmt_time(x.t_ms);
                case 1: return with_commas(x.seq);
                case 2: return wxString::FromUTF8(session_name_.empty() ? session_host_ : session_name_);
                case 3: {
                    wxString s = sp::status_name(static_cast<sp::Status>(x.status));
                    s[0] = wxToupper(s[0]);
                    return s;
                }
                case 4: return ok ? wxString::Format("%u", x.bytes) : wxString::FromUTF8("\u2014");
                case 5: return ok ? wxString::Format("%u", x.ttl) : wxString::FromUTF8("\u2014");
                case 6: return ok ? wxString(sp::fmt_ms(x.rtt_ms)) + " ms" : wxString::FromUTF8("\u2014");
            }
            return wxString();
        },
        [this](size_t r) {
            RowStyle st;
            bool ok = rows_[r].status == static_cast<std::uint8_t>(sp::Status::Reply);
            st.bad = !ok;
            st.colours.assign(7, wxColour());
            // Good pings (replies) are green across the whole row; timeouts/errors keep the red row tint.
            if (sp::is_good_ping(static_cast<sp::Status>(rows_[r].status))) st.colours.assign(7, pal().good);
            else st.colours[3] = pal().bad;
            return st;
        });
    ls->Add(table_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, P);
    log_card_->SetSizer(ls);
    rs->Add(log_card_, 5, wxEXPAND | wxALL, FromDIP(10));
    root->SetSizer(rs);

    auto* fs = new wxBoxSizer(wxVERTICAL);
    fs->Add(root, 1, wxEXPAND);
    SetSizer(fs);
    SetMinSize(FromDIP(wxSize(980, 620)));
    SetSize(FromDIP(wxSize(1180, 760)));
}

wxString MainFrame::DefaultLogDir() {
    wxFileName d(wxStandardPaths::Get().GetDocumentsDir(), wxEmptyString);
    d.AppendDir("superping");
    return d.GetPath();
}

void MainFrame::LoadSettings() {
    wxConfigBase* c = wxConfigBase::Get();
    host_->SetValue(c->Read("/host", "8.8.8.8"));
    {
        // Beta 0.05 saves the interval itself ("/interval_s"); older versions saved a list position.
        double want = kOldIntervals[std::clamp(static_cast<int>(c->ReadLong("/interval_index", 0)), 0, 4)];
        c->Read("/interval_s", &want);
        int sel = 0;
        for (int k = 0; k < kIntervalCount; ++k)
            if (std::fabs(sp::INTERVAL_CHOICES[k] - want) < 1e-9) sel = k;
        interval_->SetSelection(sel);
    }
    size_->SetSelection(std::clamp(static_cast<int>(c->ReadLong("/size_index", 0)), 0, 7));
    timeout_->SetSelection(std::clamp(static_cast<int>(c->ReadLong("/timeout_index", 2)), 0, 4));
    log_path_->SetValue(c->Read("/log_path", DefaultLogDir()));
    log_on_->SetValue(c->ReadBool("/log_on", false));
    adv_ = sp::AdvancedPingOptions{};
    for (const auto& kv : sp::serialize_advanced(adv_)) {
        wxString v;
        if (c->Read(wxString("/advanced/") + wxString::FromUTF8(kv.first), &v)) sp::parse_advanced_field(adv_, kv.first, v.ToStdString(wxConvUTF8));
    }
    disp_ = sp::display_options(adv_);
    UpdateRateLabel();
    UpdateCsvOpenControl();
}

void MainFrame::SaveSettings() {
    wxConfigBase* c = wxConfigBase::Get();
    c->Write("/host", host_->GetValue());
    c->Write("/interval_s", IntervalSeconds());
    c->Write("/size_index", size_->GetSelection());
    c->Write("/timeout_index", timeout_->GetSelection());
    c->Write("/log_path", log_path_->GetValue());
    c->Write("/log_on", log_on_->GetValue());
    for (const auto& kv : sp::serialize_advanced(adv_)) c->Write(wxString("/advanced/") + wxString::FromUTF8(kv.first), wxString::FromUTF8(kv.second));
    c->Flush();
}

double MainFrame::IntervalSeconds() const {
    int i = interval_->GetSelection();
    return sp::INTERVAL_CHOICES[i < 0 || i >= kIntervalCount ? 0 : i];
}

void MainFrame::UpdateRateLabel() {
    double per = 1.0 / IntervalSeconds();
    rate_->SetLabel(wxString::Format("%g ping%s/s", per, per == 1 ? "" : "s"));
}

void MainFrame::SyncTheme() {
    theme_->SetSelection(theme_kind() == ThemeKind::Dark ? 0 : 1);
    mi_dark_->Check(theme_kind() == ThemeKind::Dark);
    mi_light_->Check(theme_kind() == ThemeKind::Light);
}

void MainFrame::StartPinging() {
    if (engine_.running()) return;
    sp::PingConfig cfg;
    cfg.host = host_->GetValue().Trim().Trim(false).ToStdString(wxConvUTF8);
    cfg.interval_s = IntervalSeconds();
    cfg.size = kSizes[std::max(0, size_->GetSelection())];
    cfg.timeout_ms = kTimeouts[std::max(0, timeout_->GetSelection())];
    std::string err;
    if (!sp::apply_advanced(adv_, cfg, err)) {
        wxMessageBox(wxString::FromUTF8(err), "SuperPing", wxOK | wxICON_ERROR, this);
        return;
    }
    if (cfg.host != session_host_ && !rows_.empty()) ClearSession();   // new host = new session
    cfg.first_seq = rows_.empty() ? 1 : rows_.back().seq + 1;
    run_log_path_.clear();
    if (log_on_->GetValue()) {
        const std::string box = log_path_->GetValue().ToStdString(wxConvUTF8);
        std::string target;
        if (sp::gui_log_is_auto(box)) {
            // Auto: a new timestamped file per run, superping-gui-YYYYMMDD-HHMMSS.csv, in the log folder.
            const std::string folder = sp::gui_log_folder(box, DefaultLogDir().ToStdString(wxConvUTF8));
            target = sp::resolve_log_path(std::string(), sp::LogSource::Gui, folder, sp::now_ms());
        } else {
            target = box;   // explicit file, used as given
        }
        const wxString dir = wxFileName(wxString::FromUTF8(target)).GetPath();
        if (!dir.empty() && !wxFileName::DirExists(dir)) wxFileName::Mkdir(dir, wxS_DIR_DEFAULT, wxPATH_MKDIR_FULL);
        if (!csv_.open(target, err)) {
            wxMessageBox(wxString::FromUTF8(err), "SuperPing", wxOK | wxICON_ERROR, this);
            return;
        }
        run_log_path_ = wxString::FromUTF8(target);
        if (sp::gui_log_is_auto(box)) log_path_->SetValue(run_log_path_);   // show this run's file
    }
    last_error_.clear();
    bool ok = engine_.start(
        cfg,
        [this](const sp::Sample& s) {
            std::lock_guard<std::mutex> lk(pending_mu_);
            pending_.push_back(s);
        },
        [this](const std::string& e) { CallAfter([this, e] { OnEngineDone(e); }); }, err);
    if (!ok) {
        csv_.close();
        wxMessageBox(wxString::FromUTF8(err), "SuperPing", wxOK | wxICON_ERROR, this);
        return;
    }
    session_host_ = cfg.host;
    session_ip_ = engine_.target().ip;
    session_name_.clear();
    disp_ = sp::display_options(adv_);
    if (disp_.resolve_names && !disp_.numeric) {
        std::string rn = sp::reverse_dns_ipv4(session_ip_);
        if (!rn.empty()) session_name_ = rn;
    }
    run_started_ = sp::now_ms();
    // Same wording as the CLI: the shared core builds the notice.
    rate_notice_ = engine_.rate_clamped()
                 ? wxString::FromUTF8(sp::rate_limit_notice(engine_.target().ip, engine_.requested_interval_s()))
                 : wxString();
    if (engine_.floor_clamped()) rate_notice_ = wxString::FromUTF8(sp::interval_floor_notice(engine_.requested_interval_s()));
    // The rate label shows what is really being sent (a public target runs at 1/s whatever the dropdown says).
    if (engine_.effective_interval_s() != IntervalSeconds()) {
        double per = 1.0 / engine_.effective_interval_s();
        rate_->SetLabel(wxString::Format("%g ping%s/s (limited)", per, per == 1 ? "" : "s"));
    } else {
        UpdateRateLabel();
    }
    UpdateControls();
    UpdateStatusBar();
}

void MainFrame::StopPinging() {
    if (!engine_.running() && !run_started_) return;
    engine_.request_stop();
}

void MainFrame::OnEngineDone(const std::string& err) {
    engine_.stop();
    DrainPending();   // the last results
    csv_.close();
    if (run_started_) elapsed_prev_ms_ += sp::now_ms() - run_started_;
    run_started_ = 0;
    UpdateControls();
    UpdateStats();
    UpdateStatusBar();
    if (!err.empty()) {
        last_error_ = err;
        UpdateStatusBar();
        wxMessageBox(wxString::FromUTF8(err), "SuperPing - no ICMP access", wxOK | wxICON_WARNING, this);
    }
}

void MainFrame::OnTimer(wxTimerEvent&) { DrainPending(); }

void MainFrame::DrainPending() {
    std::vector<sp::Sample> got;
    {
        std::lock_guard<std::mutex> lk(pending_mu_);
        got.swap(pending_);
    }
    if (!got.empty()) {
        for (const auto& s : got) {
            stats_.add(s);
            if (csv_.is_open()) csv_.write(s);
            graph_->Add(s.t_ms, s.rtt_ms, s.status != sp::Status::Reply);
            rows_.push_back(Row{s.t_ms, s.seq, static_cast<float>(s.rtt_ms), static_cast<std::uint16_t>(std::min(s.bytes, 65535)),
                                static_cast<std::uint8_t>(std::clamp(s.ttl, 0, 255)), static_cast<std::uint8_t>(s.status)});
        }
        if (rows_.size() > kMaxRows) rows_.erase(rows_.begin(), rows_.begin() + static_cast<long>(kMaxRows / 10));
        graph_->SetAverage(stats_.avg_ms());
        graph_->Refresh();
        table_->RowsChanged();
        UpdateCsvOpenControl();
        UpdateStatusBar();
    }
    UpdateStats();   // elapsed ticks even without new samples
}

void MainFrame::UpdateControls() {
    bool run = engine_.running() || run_started_;
    start_->Enable(!run);
    stop_->Enable(run);
    host_->Enable(!run);
    interval_->Enable(!run);
    size_->Enable(!run);
    timeout_->Enable(!run);
    log_on_->Enable(!run);
    log_path_->Enable(!run);
    browse_->Enable(!run);
    if (advanced_) advanced_->Enable(!run);
    if (GetMenuBar()) {
        GetMenuBar()->Enable(ID_START, !run);
        GetMenuBar()->Enable(ID_STOP, run);
        GetMenuBar()->Enable(ID_ADVANCED, !run);
    }
    UpdateCsvOpenControl();
}

void MainFrame::UpdateStats() {
    std::int64_t el = elapsed_prev_ms_ + (run_started_ ? sp::now_ms() - run_started_ : 0);
    long secs = static_cast<long>(el / 1000);
    wxString elapsed = secs >= 3600 ? wxString::Format("%ld:%02ld:%02ld", secs / 3600, secs / 60 % 60, secs % 60)
                                    : wxString::Format("%ld:%02ld", secs / 60, secs % 60);
    auto ms = [](double v) { return wxString(sp::fmt_ms(v)); };
    bool any = stats_.received > 0;
    double loss = stats_.loss_pct();
    std::vector<StatTiles::Tile> t = {
        {"Sent", with_commas(stats_.sent), "", 0},
        {"Received", with_commas(stats_.received), "", stats_.received ? 1 : 0},
        {"Loss", wxString::Format(loss >= 10 || loss == 0 ? "%.1f" : "%.2f", loss), "%", loss >= 5 ? 3 : loss > 0 ? 2 : 0},
        {"Min", any ? ms(stats_.min_ms) : wxString::FromUTF8("\u2014"), "ms", 0},
        {"Avg", any ? ms(stats_.avg_ms()) : wxString::FromUTF8("\u2014"), "ms", 0},
        {"Max", any ? ms(stats_.max_ms) : wxString::FromUTF8("\u2014"), "ms", 0},
        {"Jitter", any ? ms(stats_.jitter_ms) : wxString::FromUTF8("\u2014"), "ms", 0},
        {"Elapsed", elapsed, "", 0},
    };
    tiles_->SetTiles(std::move(t));
    log_card_->SetRightText(rows_.empty() ? wxString() : wxString::Format(L"%s lines \u00B7 scroll up to review", with_commas(static_cast<long long>(rows_.size()))));
}

void MainFrame::UpdateStatusBar() {
    if (!GetStatusBar()) return;
    bool run = engine_.running() || run_started_;
    SetStatusText(run ? wxString::FromUTF8("\u25CF Running") : wxString::FromUTF8("\u25CB Stopped"), 0);
    {
        std::string shown = session_name_.empty() ? (session_host_.empty() ? host_->GetValue().ToStdString(wxConvUTF8)
                                                                          : session_host_)
                                                 : session_name_;
        SetStatusText(wxString::FromUTF8(shown) +
                          (session_ip_.empty() || session_ip_ == shown ? wxString() : " [" + wxString(session_ip_) + "]"),
                      1);
    }
    SetStatusText(rate_->GetLabel(), 2);
    if (!last_error_.empty())
        SetStatusText(wxString::FromUTF8(last_error_), 3);
    else
        SetStatusText(log_on_->GetValue() ? "Logging to " + wxFileName(log_path_->GetValue()).GetFullName() : wxString("Not logging"), 3);
    SetStatusText(wxString::Format("%.2f%% loss", stats_.loss_pct()), 4);
    if (!rate_notice_.empty() && GetStatusBar()->GetFieldsCount() > 5) SetStatusText(rate_notice_, 5);
}

void MainFrame::ClearSession() {
    if (engine_.running()) return;
    rows_.clear();
    rows_.shrink_to_fit();
    stats_.reset();
    graph_->Clear();
    elapsed_prev_ms_ = 0;
    session_host_.clear();
    session_ip_.clear();
    session_name_.clear();
    table_->RowsChanged();
    UpdateStats();
    UpdateStatusBar();
}

wxString MainFrame::CsvToOpen() const {
    if (!run_log_path_.empty()) return run_log_path_;   // the current/last run's file
    if (!log_path_) return wxString();
    const wxString box = log_path_->GetValue();
    // Before any run: an explicit file in the box can be opened; a folder (auto-named logs) cannot.
    if (sp::gui_log_is_auto(box.ToStdString(wxConvUTF8)) && !wxFileName::FileExists(box)) return wxString();
    return box;
}

void MainFrame::UpdateCsvOpenControl() {
    const std::string path = CsvToOpen().ToStdString(wxConvUTF8);
    const bool exists = !path.empty() && wxFileName::FileExists(wxString::FromUTF8(path));
    const bool ready = sp::csv_ready_to_open(path, exists);
    const char* why = sp::csv_not_ready_reason(path, exists);
    const wxString tip = ready ? wxString("Open the CSV log in the system's default program")
                               : wxString::FromUTF8(why);
    if (open_csv_) {
        open_csv_->Enable(ready);
        open_csv_->SetToolTip(tip);
    }
    if (mi_open_csv_) {
        mi_open_csv_->Enable(ready);
        mi_open_csv_->SetHelp(tip);
    }
}

void MainFrame::OpenCsv() {
    const wxString path = CsvToOpen();
    if (!sp::csv_ready_to_open(path.ToStdString(wxConvUTF8), wxFileName::FileExists(path))) {
        UpdateCsvOpenControl();
        return;
    }
    if (wxLaunchDefaultApplication(path)) return;
#ifdef _WIN32
    HINSTANCE rc = ShellExecuteW(nullptr, L"open", path.wc_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<intptr_t>(rc) > 32) return;
#else
    // wx 3.3 has no wxExecute(wxArrayString, flags) — that overload captures stdout.
    // The argv form is const char* const* (or wchar_t* const*).
    const wxScopedCharBuffer utf8 = path.ToUTF8();
#ifdef __APPLE__
    const char* argv[] = {"open", utf8.data(), nullptr};
#else
    const char* argv[] = {"xdg-open", utf8.data(), nullptr};
#endif
    if (wxExecute(argv, wxEXEC_ASYNC) != 0) return;
#endif
    wxMessageBox("Couldn't open the CSV log in the default program.", "SuperPing", wxOK | wxICON_ERROR, this);
}

void MainFrame::EditAdvanced() {
    if (engine_.running() || run_started_) return;
    if (!show_advanced_options(this, adv_)) return;
    disp_ = sp::display_options(adv_);
    SaveSettings();
    if (table_) table_->Refresh();
    UpdateStatusBar();
}

void MainFrame::CopyLog() {
    std::string out = sp::csv_header() + "\n";
    for (const auto& s : SessionSamples()) out += sp::csv_row(s) + "\n";
    if (wxTheClipboard->Open()) {
        wxTheClipboard->SetData(new wxTextDataObject(wxString::FromUTF8(out)));
        wxTheClipboard->Close();
        SetStatusText(wxString::Format("Copied %s lines", with_commas(static_cast<long long>(rows_.size()))), 3);
    }
}

std::vector<sp::Sample> MainFrame::SessionSamples() const {
    std::vector<sp::Sample> v;
    v.reserve(rows_.size());
    for (const Row& r : rows_) {
        sp::Sample s;
        s.t_ms = r.t_ms;
        s.seq = r.seq;
        s.host = session_host_;
        s.ip = session_ip_;
        s.status = static_cast<sp::Status>(r.status);
        s.rtt_ms = r.rtt_ms;
        s.bytes = r.bytes;
        s.ttl = r.ttl;
        v.push_back(std::move(s));
    }
    return v;
}

void MainFrame::OpenAnalysis(const wxString& csv_path) {
    if (!analysis_) {
        analysis_ = new AnalysisFrame(this, [this] { return SessionSamples(); }, CsvToOpen());
        apply_theme(analysis_);
    }
    analysis_->Show();
    analysis_->Raise();
    if (!csv_path.empty())
        analysis_->LoadFile(csv_path);
    else
        analysis_->AnalyzeDefault();
}

}  // namespace spgui
