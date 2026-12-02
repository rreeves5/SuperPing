#pragma once
#include <wx/choice.h>
#include <wx/frame.h>
#include <wx/scrolwin.h>
#include <wx/textctrl.h>

#include <functional>
#include <vector>

#include "analysis.hpp"
#include "main_frame.hpp"
#include "widgets.hpp"

namespace spgui {

class Timeline : public wxPanel {
public:
    explicit Timeline(wxWindow* parent);
    void Set(const sp::Analysis* a, std::int64_t from, std::int64_t to) { a_ = a; from_ = from; to_ = to; Refresh(); }
private:
    void OnPaint(wxPaintEvent&);
    const sp::Analysis* a_ = nullptr;
    std::int64_t from_ = 0, to_ = 0;
};

class Heatmap : public wxPanel {
public:
    explicit Heatmap(wxWindow* parent);
    void Set(const sp::Analysis* a) { a_ = a; Refresh(); }
private:
    void OnPaint(wxPaintEvent&);
    void OnMotion(wxMouseEvent&);
    const sp::Analysis* a_ = nullptr;
};

class FindingsView : public wxScrolledWindow {
public:
    explicit FindingsView(wxWindow* parent);
    void Set(const std::vector<sp::Finding>* f) { f_ = f; Layout2(); }
private:
    void Layout2();
    void OnDraw(wxDC& dc) override;
    const std::vector<sp::Finding>* f_ = nullptr;
    struct Item { std::vector<wxString> title, detail; int y, h; };
    std::vector<Item> items_;
};

class AnalysisFrame : public wxFrame, public ThemeAware {
public:
    using SessionFn = std::function<std::vector<sp::Sample>()>;
    AnalysisFrame(wxWindow* parent, SessionFn session, const wxString& default_log);
    void LoadFile(const wxString& path);
    void UseSession();
    void AnalyzeDefault();      // session if it has data, else the log file if it exists
    void Reanalyze();
    void SyncTheme() override;
private:
    void Run();
    wxString ReportText() const;

    SessionFn session_;
    wxString default_log_;
    std::vector<sp::Sample> samples_;
    bool from_session_ = true;
    wxString source_name_;
    sp::Analysis a_;
    wxTextCtrl* path_ = nullptr;
    wxChoice* range_ = nullptr;
    wxChoice* minrun_ = nullptr;
    wxStaticText* chip_ = nullptr;
    Card* timeline_card_ = nullptr;
    SegToggle* theme_ = nullptr;
    Timeline* timeline_ = nullptr;
    Heatmap* heat_ = nullptr;
    FindingsView* findings_ = nullptr;
    DataTable* table_ = nullptr;
    Card* outages_card_ = nullptr;
    wxMenuItem* mi_dark_ = nullptr;
    wxMenuItem* mi_light_ = nullptr;
};

}  // namespace spgui
