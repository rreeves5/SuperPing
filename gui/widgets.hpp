// Custom-drawn widgets shared by the main and analysis windows, so both themes look the same on every OS.
#pragma once
#include <wx/panel.h>
#include <wx/stattext.h>
#include <wx/vscroll.h>

#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace spgui {

// A rounded "section" with an optional title in the top-left corner; put children in GetBody()'s sizer.
class Card : public wxPanel {
public:
    Card(wxWindow* parent, const wxString& title);
    void SetTitle(const wxString& t) { title_ = t; Refresh(); }
    void SetRightText(const wxString& t) { right_ = t; Refresh(); }
    int TitleHeight() const;
private:
    void OnPaint(wxPaintEvent&);
    wxString title_, right_;
};

// wxStaticText drawn in the palette's muted colour.
class MutedText : public wxStaticText {
public:
    MutedText(wxWindow* parent, const wxString& label) : wxStaticText(parent, wxID_ANY, label) {}
};

// Flat filled button (Start = accent, Stop = red). Emits wxEVT_BUTTON.
class FlatButton : public wxPanel {
public:
    enum class Kind { Accent, Danger, Plain };
    FlatButton(wxWindow* parent, wxWindowID id, const wxString& label, Kind kind);
    bool Enable(bool enable = true) override;
    void SetLabelText(const wxString& l) { label_ = l; Refresh(); }
private:
    void OnPaint(wxPaintEvent&);
    wxString label_;
    Kind kind_;
    bool hover_ = false, down_ = false;
};

// Two-segment switch: "Dark | Light". Emits wxEVT_BUTTON with GetInt() = selected index.
class SegToggle : public wxPanel {
public:
    SegToggle(wxWindow* parent, wxWindowID id, std::vector<wxString> labels, int selected);
    void SetSelection(int i) { sel_ = i; Refresh(); }
    int GetSelection() const { return sel_; }
private:
    void OnPaint(wxPaintEvent&);
    std::vector<wxString> labels_;
    int sel_;
};

// Virtual table with a fixed header; rows come from callbacks. Follows the bottom while scrolled to the end.
struct Column {
    wxString title;
    int weight;           // share of the width
    bool right = false;   // right-aligned
};
struct RowStyle {
    bool bad = false;                // tinted (timeouts / outages)
    std::vector<wxColour> colours;   // per-column text colour (empty = default)
};
class DataTable : public wxPanel {
public:
    using CountFn = std::function<size_t()>;
    using CellFn = std::function<wxString(size_t row, int col)>;
    using StyleFn = std::function<RowStyle(size_t row)>;
    DataTable(wxWindow* parent, std::vector<Column> cols, CountFn count, CellFn cell, StyleFn style);
    void RowsChanged();                 // call after rows were appended / cleared
    bool AtBottom() const;
    void SetFollow(bool f) { follow_ = f; }
private:
    class Body;
    void OnPaintHeader(wxPaintEvent&);
    std::vector<Column> cols_;
    CountFn count_;
    CellFn cell_;
    StyleFn style_;
    wxPanel* header_;
    Body* body_;
    bool follow_ = true;
    friend class Body;
public:
    std::vector<int> ColumnX(int width) const;
};

// Live latency graph: the last `window_s` seconds, timeouts shaded red, dashed average line.
class LatencyGraph : public wxPanel {
public:
    explicit LatencyGraph(wxWindow* parent);
    void Add(std::int64_t t_ms, double rtt_ms, bool lost);
    void Clear();
    void SetAverage(double avg) { avg_ = avg; }
    void SetWindow(double s) { window_s_ = s; Refresh(); }
private:
    void OnPaint(wxPaintEvent&);
    struct Pt { std::int64_t t; double rtt; bool lost; };
    std::deque<Pt> pts_;
    double avg_ = 0;
    double window_s_ = 90;
};

// The 2 x 4 "Session stats" tiles.
class StatTiles : public wxPanel {
public:
    explicit StatTiles(wxWindow* parent);
    struct Tile { wxString label, value, unit; int tone = 0; };   // tone: 0 normal, 1 good, 2 warn, 3 bad
    void SetTiles(std::vector<Tile> t) { tiles_ = std::move(t); Refresh(); }
private:
    void OnPaint(wxPaintEvent&);
    std::vector<Tile> tiles_;
};

}  // namespace spgui
