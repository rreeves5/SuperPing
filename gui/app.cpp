// SuperPing desktop app entry point, About dialog and icon helpers.
#include "app.hpp"

#include <wx/cmdline.h>
#include <cstdio>
#include <cstdlib>
#include <wx/dialog.h>
#include <wx/hyperlink.h>
#include <wx/image.h>
#include <wx/mstream.h>
#include <wx/sizer.h>
#include <wx/statbmp.h>

#include "analysis_frame.hpp"
#include "app_icon_png.h"
#include "main_frame.hpp"
#include "theme.hpp"
#include "version.hpp"
#include "widgets.hpp"

wxIMPLEMENT_APP(spgui::SuperPingApp);

namespace spgui {

wxBitmap app_bitmap(int size) {
    static wxImage img;
    if (!img.IsOk()) {
        wxImage::AddHandler(new wxPNGHandler);
        wxMemoryInputStream in(superping_icon_png, sizeof superping_icon_png);
        img.LoadFile(in, wxBITMAP_TYPE_PNG);
    }
    if (!img.IsOk()) return wxBitmap(size, size);
    return wxBitmap(img.Scale(size, size, wxIMAGE_QUALITY_HIGH));
}

wxIcon app_icon(int size) {
    wxIcon ic;
    ic.CopyFromBitmap(app_bitmap(size));
    return ic;
}

void SuperPingApp::OnInitCmdLine(wxCmdLineParser& p) {
    wxApp::OnInitCmdLine(p);
    p.AddOption("", "theme", "dark or light", wxCMD_LINE_VAL_STRING);
    p.AddOption("", "open", "open a window at start: analysis or about", wxCMD_LINE_VAL_STRING);
    p.AddOption("", "analyze", "open the outage analysis for this CSV log", wxCMD_LINE_VAL_STRING);
    p.AddSwitch("", "start", "start pinging immediately");
    p.AddSwitch("V", "version", "print the version and exit");
    p.AddParam("host", wxCMD_LINE_VAL_STRING, wxCMD_LINE_PARAM_OPTIONAL);
}

bool SuperPingApp::OnCmdLineParsed(wxCmdLineParser& p) {
    p.Found("theme", &theme_);
    p.Found("open", &open_);
    p.Found("analyze", &analyze_);
    autostart_ = p.Found("start");
    version_ = p.Found("version");
    if (p.GetParamCount()) host_ = p.GetParam(0);
    return wxApp::OnCmdLineParsed(p);
}

bool SuperPingApp::OnInit() {
    SetAppName("SuperPing");
    SetVendorName("Richard Reeves");
    if (!wxApp::OnInit()) return false;
    if (version_) {
        std::printf("SuperPing %s (GUI)\n%s\n", sp::VERSION_LABEL, sp::COPYRIGHT);
        std::fflush(stdout);
        std::exit(0);
    }
    wxInitAllImageHandlers();
    wxConfigBase* cfg = wxConfigBase::Get();
    wxString saved = cfg->Read("/theme", "dark");
    if (!theme_.empty()) saved = theme_.Lower();
    set_theme(saved == "light" ? ThemeKind::Light : ThemeKind::Dark);   // dark is the default

    main_ = new MainFrame();
    if (!host_.empty()) main_->SetHost(host_);
    apply_theme(main_);
    main_->Show();
    if (autostart_) main_->StartPinging();
    if (!analyze_.empty()) {
        main_->OpenAnalysis(analyze_);
    } else if (open_ == "analysis") {
        main_->OpenAnalysis(wxString());
    }
    if (open_ == "about") CallAfter([this] { show_about(main_); });
    return true;
}

int SuperPingApp::OnExit() {
    delete wxConfigBase::Set(nullptr);
    return wxApp::OnExit();
}

// ------------------------------------------------------------- About
void show_about(wxWindow* parent) {
    wxDialog dlg(parent, wxID_ANY, "About SuperPing", wxDefaultPosition, wxDefaultSize, wxDEFAULT_DIALOG_STYLE);
    dlg.SetBackgroundColour(pal().card);
    auto* top = new wxBoxSizer(wxVERTICAL);
    auto* row = new wxBoxSizer(wxHORIZONTAL);
    row->Add(new wxStaticBitmap(&dlg, wxID_ANY, app_bitmap(dlg.FromDIP(64))), 0, wxALL, dlg.FromDIP(16));
    auto* col = new wxBoxSizer(wxVERTICAL);
    auto* name = new wxStaticText(&dlg, wxID_ANY, sp::APP_NAME);
    name->SetFont(ui_font(7, true));
    auto* ver = new wxStaticText(&dlg, wxID_ANY, wxString("Version ") + sp::VERSION_LABEL);
    ver->SetFont(ui_font(0, true));
    auto* by = new wxStaticText(&dlg, wxID_ANY, wxString("by ") + sp::AUTHOR);
    by->SetFont(ui_font(0, true));
    auto* tag = new wxStaticText(&dlg, wxID_ANY, sp::TAGLINE);
    tag->Wrap(dlg.FromDIP(300));
    auto* copy = new MutedText(&dlg, wxString::FromUTF8(sp::COPYRIGHT));
    copy->SetFont(ui_font(-1));
    col->Add(name, 0, wxTOP, dlg.FromDIP(14));
    col->Add(ver, 0, wxTOP, dlg.FromDIP(2));
    col->Add(by, 0, wxTOP, dlg.FromDIP(12));
    col->Add(tag, 0, wxTOP, dlg.FromDIP(8));
    col->Add(copy, 0, wxTOP | wxBOTTOM, dlg.FromDIP(12));
    // Support appeal + donation links (shared core text; same wording as CLI --help).
    auto* appeal = new wxStaticText(&dlg, wxID_ANY, wxString::FromUTF8(sp::SUPPORT_APPEAL));
    appeal->Wrap(dlg.FromDIP(320));
    col->Add(appeal, 0, wxTOP, dlg.FromDIP(4));
    auto* support = new wxStaticText(&dlg, wxID_ANY, wxString::FromUTF8(sp::SUPPORT_LABEL));
    support->SetFont(ui_font(0, true));
    col->Add(support, 0, wxTOP, dlg.FromDIP(8));
    auto* links = new wxFlexGridSizer(2, dlg.FromDIP(4), dlg.FromDIP(10));
    auto* cash_name = new wxStaticText(&dlg, wxID_ANY, wxString::FromUTF8(sp::DONATION_CASHAPP_NAME) + ":");
    auto* cash = new wxHyperlinkCtrl(&dlg, wxID_ANY, sp::DONATION_CASHAPP_URL, sp::DONATION_CASHAPP_URL);
    auto* x_name = new wxStaticText(&dlg, wxID_ANY, wxString::FromUTF8(sp::DONATION_X_NAME) + ":");
    auto* x_link = new wxHyperlinkCtrl(&dlg, wxID_ANY, sp::DONATION_X_URL, sp::DONATION_X_URL);
    links->Add(cash_name, 0, wxALIGN_CENTER_VERTICAL);
    links->Add(cash, 0, wxALIGN_CENTER_VERTICAL);
    links->Add(x_name, 0, wxALIGN_CENTER_VERTICAL);
    links->Add(x_link, 0, wxALIGN_CENTER_VERTICAL);
    col->Add(links, 0, wxTOP | wxBOTTOM, dlg.FromDIP(4));
    row->Add(col, 1, wxRIGHT, dlg.FromDIP(20));
    top->Add(row, 1, wxEXPAND);
    auto* ok = new FlatButton(&dlg, wxID_OK, "OK", FlatButton::Kind::Accent);
    ok->SetMinSize(dlg.FromDIP(wxSize(90, 30)));
    ok->Bind(wxEVT_BUTTON, [&dlg](wxCommandEvent&) { dlg.EndModal(wxID_OK); });
    top->Add(ok, 0, wxALIGN_RIGHT | wxRIGHT | wxBOTTOM, dlg.FromDIP(14));
    dlg.SetSizerAndFit(top);
    apply_theme(&dlg);
    dlg.SetBackgroundColour(pal().card);
    for (wxWindow* w : dlg.GetChildren()) {
        if (!dynamic_cast<FlatButton*>(w)) w->SetBackgroundColour(pal().card);
    }
    ver->SetForegroundColour(pal().line);
    dlg.SetEscapeId(wxID_OK);
    dlg.CentreOnParent();
    dlg.ShowModal();
}

}  // namespace spgui
