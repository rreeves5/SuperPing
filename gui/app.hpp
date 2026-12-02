#pragma once
#include <wx/app.h>
#include <wx/config.h>

namespace spgui {

class MainFrame;

class SuperPingApp : public wxApp {
public:
    bool OnInit() override;
    int OnExit() override;
    void OnInitCmdLine(wxCmdLineParser& p) override;
    bool OnCmdLineParsed(wxCmdLineParser& p) override;
    MainFrame* main() const { return main_; }
private:
    MainFrame* main_ = nullptr;
    wxString open_;          // --open analysis|about  (screenshots / quick access)
    wxString theme_;         // --theme dark|light
    wxString analyze_;       // --analyze file.csv
    wxString host_;
    bool autostart_ = false;
    bool version_ = false;
};

wxDECLARE_APP(SuperPingApp);

void show_about(wxWindow* parent);
wxIcon app_icon(int size = 32);
wxBitmap app_bitmap(int size);

}  // namespace spgui
