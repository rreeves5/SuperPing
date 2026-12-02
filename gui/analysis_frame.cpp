// Analysis > Outage Analysis: heuristic outage analysis of the current session or a CSV log, in its own window.
#include "analysis_frame.hpp"

#include <wx/button.h>
#include <wx/clipbrd.h>
#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/statusbr.h>
#include <wx/textfile.h>

#include <algorithm>
#include <cmath>

#include "app.hpp"
#include "csvlog.hpp"
#include "theme.hpp"
#include "timeutil.hpp"

namespace spgui {

namespace {
enum { ID_A_OPEN = wxID_HIGHEST + 300, ID_A_SESSION, ID_A_EXPORT, ID_A_COPY, ID_A_RUN, ID_A_DARK, ID_A_LIGHT, ID_A_THEME };

wxColour heat_colour(int v, int maxv) {
    if (v <= 0) return mix(pal().card2, pal().bg, 0.3);
    // olive -> amber -> orange -> red, like the legend
    const wxColour steps[] = {wxColour(0x55, 0x5e, 0x2c), wxColour(0x8a, 0x7a, 0x2a), wxColour(0xc0, 0x80, 0x2a),
                              wxColour(0xd9, 0x5a, 0x2b), wxColour(0xe5, 0x48, 0x4d)};
    double t = maxv <= 1 ? 1.0 : static_cast<double>(v - 1) / (maxv - 1);
    int idx = std::clamp(static_cast<int>(std::lround(t * 4)), 0, 4);
    if (maxv <= 1) idx = 2;
    return steps[idx];
}
}  // namespace

// ------------------------------------------------------------- Timeline
Timeline::Timeline(wxWindow* parent) : wxPanel(parent) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(FromDIP(wxSize(400, 56)));
    Bind(wxEVT_PAINT, &Timeline::OnPaint, this);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Refresh(); e.Skip(); });
}
void Timeline::OnPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC pdc(this);
    pdc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
    pdc.Clear();
    wxGCDC dc(pdc);
    wxSize sz = GetClientSize();
    const int lab = FromDIP(16);
    wxRect bar(0, 0, sz.x - 1, std::max(10, sz.y - lab));
    dc.SetPen(wxPen(pal().border));
    dc.SetBrush(wxBrush(mix(pal().card, pal().bg, 0.5)));
    dc.DrawRectangle(bar);
    if (!a_ || to_ <= from_) return;
    const double span = static_cast<double>(to_ - from_);
    auto xof = [&](std::int64_t t) { return bar.x + static_cast<int>(bar.width * (static_cast<double>(t - from_) / span)); };
    // day separators + labels when the range spans days
    dc.SetFont(ui_font(-2));
    dc.SetTextForeground(pal().muted);
    sp::LocalTime l = sp::to_local(from_);
    std::int64_t day = sp::from_local(l.year, l.month, l.day, 0, 0, 0);
    int days = static_cast<int>(span / 86400000.0) + 2;
    if (days <= 45) {
        for (int k = 0; k <= days; ++k) {
            sp::LocalTime d0 = sp::to_local(day + 43200000LL);   // noon avoids DST edge cases
            std::int64_t d = sp::from_local(d0.year, d0.month, d0.day, 0, 0, 0);
            std::int64_t next = d + 86400000LL + 3600000LL;
            sp::LocalTime n0 = sp::to_local(next);
            next = sp::from_local(n0.year, n0.month, n0.day, 0, 0, 0);
            if (d > from_) {
                dc.SetPen(wxPen(pal().grid));
                dc.DrawLine(xof(d), bar.y + 1, xof(d), bar.GetBottom());
            }
            int x0 = xof(std::max(d, from_)), x1 = xof(std::min(next, to_));
            if (x1 - x0 > FromDIP(40) && d < to_) {
                wxString s = sp::fmt_short_day(d + 43200000LL);
                wxSize ts = dc.GetTextExtent(s);
                dc.DrawText(s, (x0 + x1 - ts.x) / 2, bar.GetBottom() + FromDIP(2));
            }
            day = next;
            if (day >= to_) break;
        }
    } else {
        dc.DrawText(wxString(sp::fmt_datetime(from_)), 0, bar.GetBottom() + FromDIP(2));
        wxString e = sp::fmt_datetime(to_);
        dc.DrawText(e, sz.x - dc.GetTextExtent(e).x, bar.GetBottom() + FromDIP(2));
    }
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(wxBrush(pal().bad));
    for (const auto& o : a_->outages) {
        int x0 = xof(o.start_ms), x1 = xof(o.end_ms);
        int w = std::max(x1 - x0, FromDIP(3));
        dc.DrawRectangle(x0, bar.y + FromDIP(4), w, bar.height - FromDIP(8));
    }
}

// ------------------------------------------------------------- Heatmap
Heatmap::Heatmap(wxWindow* parent) : wxPanel(parent) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(FromDIP(wxSize(420, 190)));
    Bind(wxEVT_PAINT, &Heatmap::OnPaint, this);
    Bind(wxEVT_MOTION, &Heatmap::OnMotion, this);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Refresh(); e.Skip(); });
}
static wxRect heat_grid(wxWindow* w) {
    wxSize sz = w->GetClientSize();
    const int L = w->FromDIP(36), T = w->FromDIP(16), B = w->FromDIP(22);
    return wxRect(L, T, std::max(24, sz.x - L - w->FromDIP(4)), std::max(7, sz.y - T - B));
}
void Heatmap::OnMotion(wxMouseEvent& e) {
    wxRect g = heat_grid(this);
    if (!a_ || !g.Contains(e.GetPosition())) {
        UnsetToolTip();
        return;
    }
    int h = (e.GetX() - g.x) * 24 / g.width, d = (e.GetY() - g.y) * 7 / g.height;
    h = std::clamp(h, 0, 23);
    d = std::clamp(d, 0, 6);
    int v = a_->heat[static_cast<size_t>(d)][static_cast<size_t>(h)];
    SetToolTip(wxString::Format(L"%s %02d:00\u2013%02d:59: %d outage%s", sp::weekday_name(d), h, h, v, v == 1 ? "" : "s"));
}
void Heatmap::OnPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC dc(this);
    dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
    dc.Clear();
    wxRect g = heat_grid(this);
    int maxv = 0;
    if (a_)
        for (auto& row : a_->heat)
            for (int v : row) maxv = std::max(maxv, v);
    const double cw = g.width / 24.0, ch = g.height / 7.0;
    dc.SetFont(ui_font(-2));
    dc.SetTextForeground(pal().muted);
    for (int h = 0; h < 24; h += 2) {
        wxString s = wxString::Format("%02d", h);
        dc.DrawText(s, g.x + static_cast<int>(h * cw + (cw - dc.GetTextExtent(s).x) / 2), 0);
    }
    dc.SetPen(*wxTRANSPARENT_PEN);
    for (int d = 0; d < 7; ++d) {
        wxString s = sp::weekday_name(d);
        wxSize ts = dc.GetTextExtent(s);
        dc.DrawText(s, g.x - ts.x - FromDIP(6), g.y + static_cast<int>(d * ch + (ch - ts.y) / 2));
        for (int h = 0; h < 24; ++h) {
            int v = a_ ? a_->heat[static_cast<size_t>(d)][static_cast<size_t>(h)] : 0;
            dc.SetBrush(wxBrush(heat_colour(v, maxv)));
            int x0 = g.x + static_cast<int>(h * cw), y0 = g.y + static_cast<int>(d * ch);
            int x1 = g.x + static_cast<int>((h + 1) * cw), y1 = g.y + static_cast<int>((d + 1) * ch);
            dc.DrawRectangle(x0 + 1, y0 + 1, x1 - x0 - 2, y1 - y0 - 2);
            if (v > 1 && ch > FromDIP(14)) {
                wxString n = wxString::Format("%d", v);
                wxSize ns = dc.GetTextExtent(n);
                dc.SetTextForeground(*wxWHITE);
                dc.DrawText(n, (x0 + x1 - ns.x) / 2, (y0 + y1 - ns.y) / 2);
                dc.SetTextForeground(pal().muted);
            }
        }
    }
    // legend
    int y = g.GetBottom() + FromDIP(6);
    wxString l0 = "Fewer outages", l1 = "More outages";
    dc.DrawText(l0, g.x, y);
    int x = g.x + dc.GetTextExtent(l0).x + FromDIP(8);
    for (int k = 1; k <= 5; ++k) {
        dc.SetBrush(wxBrush(heat_colour(k, 5)));
        dc.DrawRectangle(x, y + FromDIP(2), FromDIP(11), FromDIP(9));
        x += FromDIP(13);
    }
    dc.DrawText(l1, x + FromDIP(6), y);
}

// ------------------------------------------------------------- Findings
FindingsView::FindingsView(wxWindow* parent) : wxScrolledWindow(parent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetScrollRate(0, FromDIP(10));
    SetMinSize(FromDIP(wxSize(260, 190)));
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Layout2(); e.Skip(); });
    Bind(wxEVT_PAINT, [this](wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        DoPrepareDC(dc);
        OnDraw(dc);
    });
}
static std::vector<wxString> wrap(wxDC& dc, const wxString& text, int width) {
    std::vector<wxString> lines;
    wxString cur;
    wxString word;
    auto push_word = [&]() {
        if (word.empty()) return;
        wxString cand = cur.empty() ? word : cur + " " + word;
        if (dc.GetTextExtent(cand).x > width && !cur.empty()) {
            lines.push_back(cur);
            cur = word;
        } else {
            cur = cand;
        }
        word.clear();
    };
    for (wxUniChar c : text) {
        if (c == ' ') push_word();
        else word += c;
    }
    push_word();
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}
void FindingsView::Layout2() {
    items_.clear();
    if (!f_) {
        Refresh();
        return;
    }
    wxClientDC dc(this);
    int w = GetClientSize().x - FromDIP(22);
    if (w < 50) w = 50;
    int y = FromDIP(2);
    for (const auto& f : *f_) {
        Item it;
        dc.SetFont(ui_font(0, true));
        it.title = wrap(dc, wxString::FromUTF8(f.title), w);
        int th = dc.GetCharHeight() * static_cast<int>(it.title.size());
        dc.SetFont(ui_font(-1));
        it.detail = wrap(dc, wxString::FromUTF8(f.detail), w);
        int dh = dc.GetCharHeight() * static_cast<int>(it.detail.size());
        it.y = y;
        it.h = th + dh + FromDIP(10);
        y += it.h + FromDIP(8);
        items_.push_back(std::move(it));
    }
    SetVirtualSize(-1, y);
    Refresh();
}
void FindingsView::OnDraw(wxDC& dc) {
    dc.SetBackground(wxBrush(pal().card));
    dc.Clear();
    if (!f_) return;
    for (size_t i = 0; i < items_.size() && i < f_->size(); ++i) {
        const Item& it = items_[i];
        const sp::Finding& f = (*f_)[i];
        wxColour bar = f.severity == sp::Severity::Warning ? pal().bad : f.severity == sp::Severity::Notice ? pal().warn : pal().line;
        dc.SetPen(*wxTRANSPARENT_PEN);
        dc.SetBrush(wxBrush(bar));
        dc.DrawRectangle(0, it.y, FromDIP(3), it.h);
        int x = FromDIP(12), y = it.y + FromDIP(3);
        dc.SetFont(ui_font(0, true));
        dc.SetTextForeground(pal().text);
        for (auto& l : it.title) {
            dc.DrawText(l, x, y);
            y += dc.GetCharHeight();
        }
        dc.SetFont(ui_font(-1));
        dc.SetTextForeground(pal().muted);
        y += FromDIP(2);
        for (auto& l : it.detail) {
            dc.DrawText(l, x, y);
            y += dc.GetCharHeight();
        }
        if (i + 1 < items_.size()) {
            dc.SetPen(wxPen(pal().border));
            int sy = it.y + it.h + FromDIP(4);
            dc.DrawLine(FromDIP(8), sy, GetClientSize().x, sy);
        }
    }
}

// ------------------------------------------------------------- AnalysisFrame
AnalysisFrame::AnalysisFrame(wxWindow* parent, SessionFn session, const wxString& default_log)
    : wxFrame(parent, wxID_ANY, wxString::FromUTF8("Outage Analysis \u2014 SuperPing"), wxDefaultPosition, wxDefaultSize,
              wxDEFAULT_FRAME_STYLE),
      session_(std::move(session)), default_log_(default_log) {
    SetIcon(app_icon(32));
    // menus
    auto* mb = new wxMenuBar;
    auto* file = new wxMenu;
    file->Append(ID_A_OPEN, "&Open Log...\tCtrl+O");
    file->Append(ID_A_SESSION, "Use &Current Session");
    file->Append(ID_A_EXPORT, "&Export Report...\tCtrl+S");
    file->AppendSeparator();
    file->Append(wxID_CLOSE, "&Close\tCtrl+W");
    auto* edit = new wxMenu;
    edit->Append(ID_A_COPY, "&Copy Report\tCtrl+Shift+C");
    auto* view = new wxMenu;
    mi_dark_ = view->AppendRadioItem(ID_A_DARK, "&Dark Theme");
    mi_light_ = view->AppendRadioItem(ID_A_LIGHT, "&Light Theme");
    auto* an = new wxMenu;
    an->Append(ID_A_RUN, "&Re-analyze\tF5");
    auto* help = new wxMenu;
    help->Append(wxID_ABOUT, "&About SuperPing");
    mb->Append(file, "&File");
    mb->Append(edit, "&Edit");
    mb->Append(view, "&View");
    mb->Append(an, "&Analysis");
    mb->Append(help, "&Help");
    SetMenuBar(mb);

    auto* root = new wxPanel(this);
    auto* rs = new wxBoxSizer(wxVERTICAL);
    const int P = FromDIP(8);
    // top bar
    auto* top = new wxBoxSizer(wxHORIZONTAL);
    top->Add(new MutedText(root, "Log"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
    path_ = new wxTextCtrl(root, wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(250, -1)), wxTE_PROCESS_ENTER);
    path_->SetFont(mono_font(-1));
    path_->SetHint("current session");
    path_->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) {
        if (path_->GetValue().empty()) UseSession();
        else LoadFile(path_->GetValue());
    });
    top->Add(path_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
    auto* browse = new wxButton(root, ID_A_OPEN, "Browse...");
    top->Add(browse, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(4));
    auto* sess = new wxButton(root, ID_A_SESSION, "Session");
    sess->SetToolTip("Analyze the pings from the main window's current session");
    top->Add(sess, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(12));
    top->Add(new MutedText(root, "Range"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
    range_ = new wxChoice(root, wxID_ANY);
    range_->Append("All data");
    range_->Append("Last 24 h");
    range_->Append("Last 7 days");
    range_->Append("Last 30 days");
    range_->SetSelection(0);
    range_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { Run(); });
    top->Add(range_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(12));
    top->Add(new MutedText(root, "Outage ="), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
    minrun_ = new wxChoice(root, wxID_ANY);
    for (int k = 1; k <= 10; ++k) minrun_->Append(wxString::Format("%d+ lost", k));
    minrun_->SetSelection(1);
    minrun_->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { Run(); });
    top->Add(minrun_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
    auto* re = new FlatButton(root, ID_A_RUN, "Re-analyze", FlatButton::Kind::Plain);
    re->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Reanalyze(); });
    top->Add(re, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(10));
    chip_ = new wxStaticText(root, wxID_ANY, "CURRENT SESSION");
    chip_->SetFont(ui_font(-2, true));
    top->Add(chip_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(10));
    top->AddStretchSpacer();
    top->Add(new MutedText(root, "Theme"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(6));
    theme_ = new SegToggle(root, ID_A_THEME, {"Dark", "Light"}, theme_kind() == ThemeKind::Dark ? 0 : 1);
    theme_->Bind(wxEVT_BUTTON, [](wxCommandEvent& e) { switch_theme(e.GetInt() == 0 ? ThemeKind::Dark : ThemeKind::Light); });
    top->Add(theme_, 0, wxALIGN_CENTER_VERTICAL);
    rs->Add(top, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(10));

    // timeline
    auto* tc = new Card(root, "Outage timeline");
    timeline_card_ = tc;
    auto* ts = new wxBoxSizer(wxVERTICAL);
    ts->AddSpacer(tc->TitleHeight());
    timeline_ = new Timeline(tc);
    ts->Add(timeline_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, P);
    tc->SetSizer(ts);
    rs->Add(tc, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(10));

    // heatmap + findings
    auto* mid = new wxBoxSizer(wxHORIZONTAL);
    auto* hc = new Card(root, wxString::FromUTF8("Hour of day \u00D7 day of week"));
    auto* hs = new wxBoxSizer(wxVERTICAL);
    hs->AddSpacer(hc->TitleHeight());
    heat_ = new Heatmap(hc);
    hs->Add(heat_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, P);
    hc->SetSizer(hs);
    mid->Add(hc, 3, wxEXPAND | wxRIGHT, P);
    auto* fc = new Card(root, "Findings");
    auto* fs = new wxBoxSizer(wxVERTICAL);
    fs->AddSpacer(fc->TitleHeight());
    findings_ = new FindingsView(fc);
    fs->Add(findings_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, P);
    fc->SetSizer(fs);
    mid->Add(fc, 2, wxEXPAND);
    rs->Add(mid, 4, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(10));

    // outage list
    outages_card_ = new Card(root, "Detected outages");
    auto* os = new wxBoxSizer(wxVERTICAL);
    os->AddSpacer(outages_card_->TitleHeight());
    table_ = new DataTable(
        outages_card_, {{"Start", 10}, {"Duration", 7, true}, {"Packets lost", 8, true}, {"Notes", 22}},
        [this] { return a_.outages.size(); },
        [this](size_t r, int c) -> wxString {
            const auto& o = a_.outages[r];
            switch (c) {
                case 0: return wxString::FromUTF8(sp::fmt_short_day(o.start_ms) + " " + sp::fmt_time(o.start_ms));
                case 1: return wxString::FromUTF8(sp::fmt_duration(o.duration_s));
                case 2: return with_commas(o.packets_lost);
                case 3: return wxString::FromUTF8(o.note);
            }
            return wxString();
        },
        [this](size_t r) {
            RowStyle st;
            st.bad = a_.outages[r].ongoing;
            return st;
        });
    table_->SetFollow(false);
    os->Add(table_, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, P);
    outages_card_->SetSizer(os);
    rs->Add(outages_card_, 4, wxEXPAND | wxALL, FromDIP(10));
    root->SetSizer(rs);
    auto* frs = new wxBoxSizer(wxVERTICAL);
    frs->Add(root, 1, wxEXPAND);
    SetSizer(frs);

    CreateStatusBar(4);
    int widths[] = {-3, -2, -2, -4};
    GetStatusBar()->SetStatusWidths(4, widths);
    SetMinSize(FromDIP(wxSize(960, 640)));
    SetSize(FromDIP(wxSize(1180, 800)));
    SyncTheme();

    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        wxString dir = path_->GetValue().empty() ? wxFileName(default_log_).GetPath() : wxFileName(path_->GetValue()).GetPath();
        wxFileDialog d(this, "Open a SuperPing CSV log", dir, "", "CSV logs (*.csv)|*.csv|All files|*", wxFD_OPEN | wxFD_FILE_MUST_EXIST);
        if (d.ShowModal() == wxID_OK) LoadFile(d.GetPath());
    }, ID_A_OPEN);
    browse->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        wxCommandEvent ev(wxEVT_MENU, ID_A_OPEN);
        ProcessWindowEvent(ev);
    });
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { UseSession(); }, ID_A_SESSION);
    sess->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { UseSession(); });
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { Reanalyze(); }, ID_A_RUN);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { Close(); }, wxID_CLOSE);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) { show_about(this); }, wxID_ABOUT);
    Bind(wxEVT_MENU, [](wxCommandEvent&) { switch_theme(ThemeKind::Dark); }, ID_A_DARK);
    Bind(wxEVT_MENU, [](wxCommandEvent&) { switch_theme(ThemeKind::Light); }, ID_A_LIGHT);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        if (wxTheClipboard->Open()) {
            wxTheClipboard->SetData(new wxTextDataObject(ReportText()));
            wxTheClipboard->Close();
            SetStatusText("Report copied", 0);
        }
    }, ID_A_COPY);
    Bind(wxEVT_MENU, [this](wxCommandEvent&) {
        wxFileDialog d(this, "Export report", "", "superping-outages.txt", "Text files (*.txt)|*.txt", wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
        if (d.ShowModal() != wxID_OK) return;
        std::FILE* f = sp::open_utf8(d.GetPath().ToStdString(wxConvUTF8), "wb");
        if (!f) {
            wxMessageBox("Cannot write " + d.GetPath(), "SuperPing", wxOK | wxICON_ERROR, this);
            return;
        }
        auto s = ReportText().ToStdString(wxConvUTF8);
        std::fwrite(s.data(), 1, s.size(), f);
        std::fclose(f);
        SetStatusText("Report saved", 0);
    }, ID_A_EXPORT);
}

void AnalysisFrame::SyncTheme() {
    theme_->SetSelection(theme_kind() == ThemeKind::Dark ? 0 : 1);
    mi_dark_->Check(theme_kind() == ThemeKind::Dark);
    mi_light_->Check(theme_kind() == ThemeKind::Light);
    if (chip_) {
        chip_->SetForegroundColour(from_session_ ? pal().line : pal().warn);
    }
}

void AnalysisFrame::AnalyzeDefault() {
    auto s = session_ ? session_() : std::vector<sp::Sample>{};
    if (!s.empty() || default_log_.empty() || !wxFileName::FileExists(default_log_)) {
        UseSession();
    } else {
        LoadFile(default_log_);
    }
}

void AnalysisFrame::UseSession() {
    samples_ = session_ ? session_() : std::vector<sp::Sample>{};
    from_session_ = true;
    source_name_ = "current session";
    path_->SetValue("");
    Run();
}

void AnalysisFrame::LoadFile(const wxString& path) {
    wxBusyCursor busy;
    auto r = sp::read_csv_file(path.ToStdString(wxConvUTF8));
    if (!r.error.empty()) {
        wxMessageBox(wxString::FromUTF8(r.error), "SuperPing", wxOK | wxICON_ERROR, this);
        return;
    }
    samples_ = std::move(r.samples);
    from_session_ = false;
    source_name_ = wxFileName(path).GetFullName();
    path_->SetValue(path);
    Run();
}

void AnalysisFrame::Reanalyze() {
    if (from_session_) UseSession();
    else LoadFile(path_->GetValue());
}

void AnalysisFrame::Run() {
    sp::AnalysisOptions o;
    o.min_consecutive = minrun_->GetSelection() + 1;
    std::int64_t last = samples_.empty() ? 0 : samples_.back().t_ms;
    const std::int64_t day = 86400000LL;
    switch (range_->GetSelection()) {
        case 1: o.from_ms = last - day; break;
        case 2: o.from_ms = last - 7 * day; break;
        case 3: o.from_ms = last - 30 * day; break;
        default: break;
    }
    a_ = sp::analyze(samples_, o);
    std::int64_t from = a_.first_ms, to = a_.last_ms + static_cast<std::int64_t>(a_.interval_s * 1000);
    timeline_->Set(&a_, from, to);
    heat_->Set(&a_);
    findings_->Set(&a_.findings);
    table_->RowsChanged();
    chip_->SetLabel(from_session_ ? "CURRENT SESSION" : "LOG FILE");
    chip_->SetForegroundColour(from_session_ ? pal().line : pal().warn);
    int n = static_cast<int>(a_.outages.size());
    if (a_.samples)
        timeline_card_->SetRightText(wxString::FromUTF8(std::to_string(n) + " outage" + (n == 1 ? "" : "s") + " \u00B7 " +
                                              sp::fmt_short_day(a_.first_ms) + " \u2013 " + sp::fmt_short_day(a_.last_ms) +
                                              " \u00B7 total downtime " + sp::fmt_duration(a_.total_down_s)));
    else
        timeline_card_->SetRightText("no samples yet");
    outages_card_->SetRightText(wxString::Format(L"%s samples \u00B7 interval %g s", with_commas(a_.samples), a_.interval_s));
    SetStatusText("Heuristic analysis complete", 0);
    SetStatusText(wxString::Format("%d outages", n), 1);
    SetStatusText(n ? wxString::FromUTF8("Median " + sp::fmt_duration(a_.median_s)) : wxString(), 2);
    SetStatusText("Source: " + source_name_, 3);
    GetChildren()[0]->Layout();
    Layout();
}

wxString AnalysisFrame::ReportText() const {
    return wxString::FromUTF8("SuperPing outage analysis \u2014 source: ") + source_name_ + "\n\n" +
           wxString::FromUTF8(sp::format_report(a_, false));
}

}  // namespace spgui
