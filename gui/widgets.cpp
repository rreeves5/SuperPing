#include "widgets.hpp"

#include <wx/dcbuffer.h>
#include <wx/dcgraph.h>
#include <wx/graphics.h>
#include <wx/settings.h>
#include <wx/sizer.h>

#include <algorithm>
#include <cmath>
#include <memory>

#include "theme.hpp"

namespace spgui {

namespace {
// Rounded rectangles look jagged without antialiasing; draw them through wxGCDC when the DC allows it.
void round_rect(wxDC& dc, const wxRect& r, const wxColour& fill, const wxColour& border, double radius) {
    auto draw = [&](wxDC& d) {
        d.SetPen(border.IsOk() ? wxPen(border) : *wxTRANSPARENT_PEN);
        d.SetBrush(wxBrush(fill));
        d.DrawRoundedRectangle(r, radius);
    };
    if (auto* m = dynamic_cast<wxMemoryDC*>(&dc)) {
        wxGCDC g(*m);
        draw(g);
    } else if (auto* w = dynamic_cast<wxWindowDC*>(&dc)) {
        wxGCDC g(*w);
        draw(g);
    } else {
        draw(dc);
    }
}
wxColour tone_colour(int tone) {
    switch (tone) {
        case 1: return pal().good;
        case 2: return pal().warn;
        case 3: return pal().bad;
        default: return pal().text;
    }
}
}  // namespace

// ---------------------------------------------------------------- Card
Card::Card(wxWindow* parent, const wxString& title) : wxPanel(parent, wxID_ANY), title_(title) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    Bind(wxEVT_PAINT, &Card::OnPaint, this);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Refresh(); e.Skip(); });
}
int Card::TitleHeight() const { return title_.empty() ? 8 : FromDIP(30); }
void Card::OnPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC dc(this);
    wxWindow* p = GetParent();
    dc.SetBackground(wxBrush(p ? p->GetBackgroundColour() : pal().bg));
    dc.Clear();
    wxRect r = GetClientRect();
    r.Deflate(0, 0);
    round_rect(dc, wxRect(r.x, r.y, r.width - 1, r.height - 1), pal().card, pal().border, FromDIP(6));
    if (!title_.empty()) {
        dc.SetFont(ui_font(0, true));
        dc.SetTextForeground(pal().text);
        dc.DrawText(title_, FromDIP(10), FromDIP(8));
    }
    if (!right_.empty()) {
        dc.SetFont(ui_font(-1));
        dc.SetTextForeground(pal().muted);
        wxSize ts = dc.GetTextExtent(right_);
        dc.DrawText(right_, r.width - ts.x - FromDIP(10), FromDIP(9));
    }
}

// ---------------------------------------------------------------- FlatButton
FlatButton::FlatButton(wxWindow* parent, wxWindowID id, const wxString& label, Kind kind)
    : wxPanel(parent, id), label_(label), kind_(kind) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    wxClientDC dc(this);
    dc.SetFont(ui_font(0, true));
    wxSize ts = dc.GetTextExtent(label);
    SetMinSize(wxSize(std::max(FromDIP(72), ts.x + FromDIP(28)), FromDIP(28)));
    SetCursor(wxCursor(wxCURSOR_HAND));
    Bind(wxEVT_PAINT, &FlatButton::OnPaint, this);
    Bind(wxEVT_ENTER_WINDOW, [this](wxMouseEvent&) { hover_ = true; Refresh(); });
    Bind(wxEVT_LEAVE_WINDOW, [this](wxMouseEvent&) { hover_ = down_ = false; Refresh(); });
    Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent&) { down_ = true; Refresh(); });
    Bind(wxEVT_LEFT_UP, [this](wxMouseEvent&) {
        bool was = down_;
        down_ = false;
        Refresh();
        if (was && IsEnabled()) {
            wxCommandEvent ev(wxEVT_BUTTON, GetId());
            ev.SetEventObject(this);
            ProcessWindowEvent(ev);
        }
    });
}
bool FlatButton::Enable(bool e) {
    bool r = wxPanel::Enable(e);
    Refresh();
    return r;
}
void FlatButton::OnPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC dc(this);
    dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
    dc.Clear();
    wxColour fill = kind_ == Kind::Accent ? pal().accent : kind_ == Kind::Danger ? pal().bad : pal().card2;
    if (kind_ == Kind::Danger && theme_kind() == ThemeKind::Dark) fill = wxColour(0xb0, 0x23, 0x2a);
    wxColour fg = kind_ == Kind::Plain ? pal().text : *wxWHITE;
    if (!IsEnabled()) {
        fill = pal().card2;
        fg = pal().muted;
    } else if (down_) {
        fill = mix(fill, *wxBLACK, 0.2);
    } else if (hover_) {
        fill = mix(fill, *wxWHITE, 0.12);
    }
    wxRect r = GetClientRect();
    round_rect(dc, wxRect(0, 0, r.width - 1, r.height - 1), fill, IsEnabled() && kind_ != Kind::Plain ? fill : pal().border,
               FromDIP(4));
    dc.SetFont(ui_font(0, true));
    dc.SetTextForeground(fg);
    wxSize ts = dc.GetTextExtent(label_);
    dc.DrawText(label_, (r.width - ts.x) / 2, (r.height - ts.y) / 2);
}

// ---------------------------------------------------------------- SegToggle
SegToggle::SegToggle(wxWindow* parent, wxWindowID id, std::vector<wxString> labels, int selected)
    : wxPanel(parent, id), labels_(std::move(labels)), sel_(selected) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(wxSize(FromDIP(54) * static_cast<int>(labels_.size()), FromDIP(26)));
    SetCursor(wxCursor(wxCURSOR_HAND));
    Bind(wxEVT_PAINT, &SegToggle::OnPaint, this);
    Bind(wxEVT_LEFT_UP, [this](wxMouseEvent& e) {
        int w = GetClientSize().x / std::max<int>(1, static_cast<int>(labels_.size()));
        int i = std::min(static_cast<int>(labels_.size()) - 1, e.GetX() / std::max(1, w));
        if (i != sel_) {
            sel_ = i;
            Refresh();
            wxCommandEvent ev(wxEVT_BUTTON, GetId());
            ev.SetInt(i);
            ev.SetEventObject(this);
            ProcessWindowEvent(ev);
        }
    });
}
void SegToggle::OnPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC dc(this);
    dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
    dc.Clear();
    wxSize sz = GetClientSize();
    round_rect(dc, wxRect(0, 0, sz.x - 1, sz.y - 1), pal().card2, pal().border, FromDIP(4));
    int n = static_cast<int>(labels_.size());
    int w = sz.x / std::max(1, n);
    dc.SetFont(ui_font(-1, true));
    for (int i = 0; i < n; ++i) {
        wxRect r(i * w + 2, 2, (i == n - 1 ? sz.x - i * w : w) - 4, sz.y - 4);
        if (i == sel_) round_rect(dc, r, pal().accent, pal().accent, FromDIP(3));
        dc.SetTextForeground(i == sel_ ? *wxWHITE : pal().muted);
        wxSize ts = dc.GetTextExtent(labels_[static_cast<size_t>(i)]);
        dc.DrawText(labels_[static_cast<size_t>(i)], r.x + (r.width - ts.x) / 2, r.y + (r.height - ts.y) / 2);
    }
}

// ---------------------------------------------------------------- DataTable
class DataTable::Body : public wxVScrolledWindow {
public:
    Body(DataTable* t) : wxVScrolledWindow(t, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxVSCROLL | wxWANTS_CHARS), t_(t) {
        SetBackgroundStyle(wxBG_STYLE_PAINT);
        Bind(wxEVT_PAINT, &Body::OnPaint, this);
        Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Refresh(); e.Skip(); });
        wxClientDC dc(this);
        dc.SetFont(mono_font());
        row_h_ = dc.GetCharHeight() + FromDIP(5);
        SetRowCount(0);
    }
    int row_h_ = 18;
    DataTable* t_;
    wxCoord OnGetRowHeight(size_t) const override { return row_h_; }
    void OnPaint(wxPaintEvent&) {
        wxAutoBufferedPaintDC dc(this);
        dc.SetBackground(wxBrush(pal().card));
        dc.Clear();
        dc.SetFont(mono_font());
        const int w = GetClientSize().x;
        auto xs = t_->ColumnX(w);
        size_t first = GetVisibleRowsBegin(), last = GetVisibleRowsEnd();
        size_t n = t_->count_();
        int y = 0;
        dc.SetPen(*wxTRANSPARENT_PEN);
        for (size_t r = first; r < last && r < n; ++r, y += row_h_) {
            RowStyle st = t_->style_ ? t_->style_(r) : RowStyle{};
            wxColour bg = st.bad ? pal().bad_row : (r % 2 ? pal().alt_row : pal().card);
            dc.SetBrush(wxBrush(bg));
            dc.DrawRectangle(0, y, w, row_h_);
            for (size_t c = 0; c < t_->cols_.size(); ++c) {
                wxString s = t_->cell_(r, static_cast<int>(c));
                wxColour fg = c < st.colours.size() && st.colours[c].IsOk() ? st.colours[c] : (st.bad ? mix(pal().bad, pal().text, 0.35) : pal().text);
                dc.SetTextForeground(fg);
                int x0 = xs[c] + FromDIP(8), x1 = xs[c + 1] - FromDIP(8);
                wxSize ts = dc.GetTextExtent(s);
                int tx = t_->cols_[c].right ? x1 - ts.x : x0;
                dc.SetClippingRegion(xs[c], y, xs[c + 1] - xs[c], row_h_);
                dc.DrawText(s, tx, y + (row_h_ - ts.y) / 2);
                dc.DestroyClippingRegion();
            }
        }
    }
};

DataTable::DataTable(wxWindow* parent, std::vector<Column> cols, CountFn count, CellFn cell, StyleFn style)
    : wxPanel(parent, wxID_ANY), cols_(std::move(cols)), count_(std::move(count)), cell_(std::move(cell)), style_(std::move(style)) {
    header_ = new wxPanel(this, wxID_ANY);
    header_->SetBackgroundStyle(wxBG_STYLE_PAINT);
    wxClientDC dc(header_);
    dc.SetFont(ui_font(-1, true));
    header_->SetMinSize(wxSize(-1, dc.GetCharHeight() + FromDIP(10)));
    header_->Bind(wxEVT_PAINT, &DataTable::OnPaintHeader, this);
    body_ = new Body(this);
    auto* s = new wxBoxSizer(wxVERTICAL);
    s->Add(header_, 0, wxEXPAND);
    s->Add(body_, 1, wxEXPAND);
    SetSizer(s);
    header_->Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { header_->Refresh(); e.Skip(); });
}
std::vector<int> DataTable::ColumnX(int width) const {
    int total = 0;
    for (auto& c : cols_) total += c.weight;
    std::vector<int> xs{0};
    int acc = 0;
    for (auto& c : cols_) {
        acc += c.weight;
        xs.push_back(static_cast<int>(static_cast<long long>(width) * acc / std::max(1, total)));
    }
    return xs;
}
void DataTable::OnPaintHeader(wxPaintEvent&) {
    wxAutoBufferedPaintDC dc(header_);
    dc.SetBackground(wxBrush(pal().header));
    dc.Clear();
    dc.SetFont(ui_font(-1, true));
    dc.SetTextForeground(pal().muted);
    // align with the body (which may have a scrollbar)
    int w = body_->GetClientSize().x;
    auto xs = ColumnX(w);
    int h = header_->GetClientSize().y;
    for (size_t c = 0; c < cols_.size(); ++c) {
        wxString s = cols_[c].title.Upper();
        wxSize ts = dc.GetTextExtent(s);
        int x = cols_[c].right ? xs[c + 1] - FromDIP(8) - ts.x : xs[c] + FromDIP(8);
        dc.DrawText(s, x, (h - ts.y) / 2);
    }
    dc.SetPen(wxPen(pal().border));
    dc.DrawLine(0, h - 1, header_->GetClientSize().x, h - 1);
}
bool DataTable::AtBottom() const {
    size_t n = body_->GetRowCount();
    return n == 0 || body_->GetVisibleRowsEnd() >= n;
}
void DataTable::RowsChanged() {
    bool bottom = AtBottom();
    size_t n = count_();
    body_->SetRowCount(n);
    if (follow_ && bottom && n) body_->ScrollToRow(n);   // clamps to the last page
    body_->Refresh();
    header_->Refresh();
}

// ---------------------------------------------------------------- LatencyGraph
LatencyGraph::LatencyGraph(wxWindow* parent) : wxPanel(parent, wxID_ANY) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(FromDIP(wxSize(300, 150)));
    Bind(wxEVT_PAINT, &LatencyGraph::OnPaint, this);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Refresh(); e.Skip(); });
}
void LatencyGraph::Add(std::int64_t t, double rtt, bool lost) {
    pts_.push_back({t, rtt, lost});
    const std::int64_t keep = static_cast<std::int64_t>(window_s_ * 1000) + 5000;
    while (!pts_.empty() && pts_.back().t - pts_.front().t > keep) pts_.pop_front();
}
void LatencyGraph::Clear() {
    pts_.clear();
    avg_ = 0;
    Refresh();
}
void LatencyGraph::OnPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC pdc(this);
    pdc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
    pdc.Clear();
    wxGCDC dc(pdc);
    const wxSize sz = GetClientSize();
    const int L = FromDIP(34), R = FromDIP(8), T = FromDIP(8), B = FromDIP(20);
    wxRect plot(L, T, std::max(10, sz.x - L - R), std::max(10, sz.y - T - B));
    dc.SetPen(wxPen(pal().border));
    dc.SetBrush(wxBrush(mix(pal().card, pal().bg, 0.5)));
    dc.DrawRectangle(plot);

    // y scale: a "nice" ceiling over the visible max
    double vmax = 0;
    for (auto& p : pts_)
        if (!p.lost) vmax = std::max(vmax, p.rtt);
    const double nice[] = {1, 2, 5, 10, 25, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 60000};
    double ymax = 100;
    for (double n : nice)
        if (vmax > 0 && vmax * 1.1 <= n) {
            ymax = n;
            break;
        }
    dc.SetFont(ui_font(-2));
    dc.SetTextForeground(pal().muted);
    for (int k = 0; k <= 4; ++k) {
        double v = ymax * k / 4;
        int y = plot.GetBottom() - static_cast<int>(plot.height * k / 4.0);
        dc.SetPen(wxPen(pal().grid, 1, k == 0 ? wxPENSTYLE_SOLID : wxPENSTYLE_DOT));
        if (k) dc.DrawLine(plot.x + 1, y, plot.GetRight(), y);
        wxString s = v != std::floor(v) ? wxString::Format("%.1f", v) : wxString::Format("%.0f", v);
        wxSize ts = dc.GetTextExtent(s);
        dc.DrawText(s, plot.x - ts.x - FromDIP(4), y - ts.y / 2);
    }
    {
        wxString ms = "ms";
        wxSize ts = dc.GetTextExtent(ms);
        dc.DrawRotatedText(ms, FromDIP(2), plot.y + plot.height / 2 + ts.x / 2, 90);
    }
    // x axis: seconds before now
    const std::int64_t now = pts_.empty() ? 0 : pts_.back().t;
    const double win = window_s_;
    auto xof = [&](std::int64_t t) {
        double age = static_cast<double>(now - t) / 1000.0;
        return plot.GetRight() - static_cast<int>(plot.width * age / win);
    };
    for (int k = 0; k <= 3; ++k) {
        double age = win * (3 - k) / 3;
        int x = plot.GetRight() - static_cast<int>(plot.width * age / win);
        wxString s = k == 3 ? wxString("now") : wxString::Format(L"\u2212%.0f s", age);
        wxSize ts = dc.GetTextExtent(s);
        int tx = k == 0 ? x : k == 3 ? x - ts.x : x - ts.x / 2;
        dc.DrawText(s, tx, plot.GetBottom() + FromDIP(4));
        if (k > 0 && k < 3) {
            dc.SetPen(wxPen(pal().grid, 1, wxPENSTYLE_DOT));
            dc.DrawLine(x, plot.y + 1, x, plot.GetBottom());
        }
    }
    if (pts_.empty()) {
        dc.SetFont(ui_font(0));
        wxString s = "Press Start to begin pinging";
        wxSize ts = dc.GetTextExtent(s);
        dc.DrawText(s, plot.x + (plot.width - ts.x) / 2, plot.y + (plot.height - ts.y) / 2);
        return;
    }
    dc.SetClippingRegion(plot.x + 1, plot.y + 1, plot.width - 2, plot.height - 2);
    // timeout runs: red columns
    double step_px = 0;
    if (pts_.size() > 1)
        step_px = plot.width * (static_cast<double>(pts_.back().t - pts_.front().t) / 1000.0 / static_cast<double>(pts_.size() - 1)) / win;
    for (size_t i = 0; i < pts_.size(); ++i) {
        if (!pts_[i].lost) continue;
        size_t j = i;
        while (j + 1 < pts_.size() && pts_[j + 1].lost) ++j;
        int x0 = xof(pts_[i].t) - static_cast<int>(step_px / 2);
        int x1 = (j + 1 < pts_.size() ? xof(pts_[j + 1].t) : xof(pts_[j].t) + static_cast<int>(step_px)) - static_cast<int>(step_px / 2);
        x1 = std::max(x1, x0 + 3);
        dc.SetPen(wxPen(pal().bad));
        dc.SetBrush(wxBrush(wxColour(pal().bad.Red(), pal().bad.Green(), pal().bad.Blue(), 70)));
        dc.DrawRectangle(x0, plot.y + 1, x1 - x0, plot.height - 2);
        i = j;
    }
    // latency line + fill, broken at timeouts
    auto yof = [&](double v) { return plot.GetBottom() - static_cast<int>(plot.height * std::min(v, ymax) / ymax); };
    std::vector<wxPoint> seg;
    auto flush = [&]() {
        if (seg.size() >= 2) {
            std::vector<wxPoint> poly(seg);
            poly.push_back(wxPoint(seg.back().x, plot.GetBottom()));
            poly.push_back(wxPoint(seg.front().x, plot.GetBottom()));
            dc.SetPen(*wxTRANSPARENT_PEN);
            dc.SetBrush(wxBrush(wxColour(pal().line.Red(), pal().line.Green(), pal().line.Blue(), 40)));
            dc.DrawPolygon(static_cast<int>(poly.size()), poly.data());
            dc.SetPen(wxPen(pal().line, FromDIP(2) > 1 ? 2 : 1));
            dc.DrawLines(static_cast<int>(seg.size()), seg.data());
        } else if (seg.size() == 1) {
            dc.SetPen(wxPen(pal().line, 2));
            dc.DrawCircle(seg[0], 2);
        }
        seg.clear();
    };
    for (auto& p : pts_) {
        if (p.lost) {
            flush();
            continue;
        }
        seg.push_back(wxPoint(xof(p.t), yof(p.rtt)));
    }
    flush();
    if (avg_ > 0) {
        int y = yof(avg_);
        dc.SetPen(wxPen(pal().good, 1, wxPENSTYLE_SHORT_DASH));
        dc.DrawLine(plot.x, y, plot.GetRight(), y);
    }
    dc.DestroyClippingRegion();
}

// ---------------------------------------------------------------- StatTiles
StatTiles::StatTiles(wxWindow* parent) : wxPanel(parent, wxID_ANY) {
    SetBackgroundStyle(wxBG_STYLE_PAINT);
    SetMinSize(FromDIP(wxSize(170, 210)));
    Bind(wxEVT_PAINT, &StatTiles::OnPaint, this);
    Bind(wxEVT_SIZE, [this](wxSizeEvent& e) { Refresh(); e.Skip(); });
}
void StatTiles::OnPaint(wxPaintEvent&) {
    wxAutoBufferedPaintDC dc(this);
    dc.SetBackground(wxBrush(GetParent()->GetBackgroundColour()));
    dc.Clear();
    wxSize sz = GetClientSize();
    const int cols = 2, rows = static_cast<int>((tiles_.size() + 1) / 2);
    if (!rows) return;
    const int gap = FromDIP(6);
    int tw = (sz.x - gap) / cols, th = (sz.y - gap * (rows - 1)) / rows;
    for (size_t i = 0; i < tiles_.size(); ++i) {
        int c = static_cast<int>(i % 2), r = static_cast<int>(i / 2);
        wxRect rc(c * (tw + gap), r * (th + gap), tw - 1, th - 1);
        round_rect(dc, rc, pal().card2, pal().border, FromDIP(4));
        const Tile& t = tiles_[i];
        dc.SetFont(ui_font(-2, true));
        dc.SetTextForeground(pal().muted);
        dc.DrawText(t.label.Upper(), rc.x + FromDIP(8), rc.y + FromDIP(5));
        int lh = dc.GetCharHeight();
        dc.SetFont(ui_font(5, true));
        dc.SetTextForeground(tone_colour(t.tone));
        wxSize vs = dc.GetTextExtent(t.value);
        int vy = rc.y + FromDIP(5) + lh + std::max(0, (rc.height - FromDIP(5) - lh - vs.y) / 2 - FromDIP(2));
        dc.DrawText(t.value, rc.x + FromDIP(8), vy);
        if (!t.unit.empty()) {
            dc.SetFont(ui_font(-1));
            dc.SetTextForeground(pal().muted);
            wxSize us = dc.GetTextExtent(t.unit);
            dc.DrawText(t.unit, rc.x + FromDIP(8) + vs.x + FromDIP(3), vy + vs.y - us.y - FromDIP(2));
        }
    }
}

}  // namespace spgui
