#include "theme.hpp"

#include <wx/app.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/settings.h>
#include <wx/stattext.h>
#include <wx/spinctrl.h>
#include <wx/statbox.h>
#include <wx/textctrl.h>
#include <wx/toplevel.h>

#include "widgets.hpp"

namespace spgui {

namespace {
ThemeKind g_kind = ThemeKind::Dark;

Palette dark() {
    Palette p;
    p.bg = wxColour(0x1b, 0x1c, 0x1f);
    p.card = wxColour(0x22, 0x23, 0x27);
    p.card2 = wxColour(0x2a, 0x2c, 0x31);
    p.border = wxColour(0x36, 0x38, 0x3e);
    p.text = wxColour(0xe8, 0xea, 0xed);
    p.muted = wxColour(0x9a, 0xa0, 0xa6);
    p.accent = wxColour(0x1a, 0x7f, 0xd4);
    p.line = wxColour(0x3f, 0xb0, 0xf5);
    p.good = wxColour(0x5f, 0xd0, 0x68);
    p.warn = wxColour(0xe3, 0xb3, 0x41);
    p.bad = wxColour(0xe5, 0x48, 0x4d);
    p.bad_row = wxColour(0x48, 0x22, 0x27);
    p.bad_fill = wxColour(0x5a, 0x22, 0x28);
    p.alt_row = wxColour(0x1e, 0x1f, 0x23);
    p.header = wxColour(0x2b, 0x2d, 0x32);
    p.grid = wxColour(0x30, 0x32, 0x37);
    return p;
}
Palette light() {
    Palette p;
    p.bg = wxColour(0xf1, 0xf3, 0xf5);
    p.card = wxColour(0xff, 0xff, 0xff);
    p.card2 = wxColour(0xf6, 0xf7, 0xf9);
    p.border = wxColour(0xd3, 0xd7, 0xdc);
    p.text = wxColour(0x1d, 0x1f, 0x23);
    p.muted = wxColour(0x5f, 0x66, 0x70);
    p.accent = wxColour(0x0a, 0x6f, 0xd6);
    p.line = wxColour(0x0a, 0x84, 0xe0);
    p.good = wxColour(0x1f, 0x8f, 0x3a);
    p.warn = wxColour(0xa8, 0x6b, 0x00);
    p.bad = wxColour(0xc9, 0x30, 0x2c);
    p.bad_row = wxColour(0xfb, 0xe1, 0xe1);
    p.bad_fill = wxColour(0xf7, 0xcf, 0xcf);
    p.alt_row = wxColour(0xf7, 0xf8, 0xfa);
    p.header = wxColour(0xec, 0xee, 0xf1);
    p.grid = wxColour(0xe3, 0xe6, 0xea);
    return p;
}
Palette g_pal = dark();

void recolour(wxWindow* w, const wxColour& parent_bg) {
    wxColour bg = parent_bg;
    if (auto* c = dynamic_cast<Card*>(w)) {
        bg = pal().card;
        c->SetBackgroundColour(bg);
    } else if (dynamic_cast<wxTextCtrl*>(w) || dynamic_cast<wxSpinCtrl*>(w) || dynamic_cast<wxSpinCtrlDouble*>(w)) {
        w->SetBackgroundColour(pal().card2);
        w->SetForegroundColour(pal().text);
    } else if (dynamic_cast<wxStaticText*>(w) || dynamic_cast<wxCheckBox*>(w)) {
        w->SetBackgroundColour(parent_bg);
        auto* m = dynamic_cast<MutedText*>(w);
        w->SetForegroundColour(m ? pal().muted : pal().text);
    } else if (dynamic_cast<wxChoice*>(w) || dynamic_cast<wxButton*>(w)) {
        // native look; follows wxApp::SetAppearance
    } else if (dynamic_cast<wxTopLevelWindow*>(w)) {
        bg = pal().bg;
        w->SetBackgroundColour(bg);
    } else {
        w->SetBackgroundColour(parent_bg);
        w->SetForegroundColour(pal().text);
    }
    for (wxWindow* ch : w->GetChildren())
        if (!ch->IsTopLevel()) recolour(ch, bg);
}
}  // namespace

ThemeKind theme_kind() { return g_kind; }
const Palette& pal() { return g_pal; }

void set_theme(ThemeKind k) {
    g_kind = k;
    g_pal = k == ThemeKind::Dark ? dark() : light();
#if wxCHECK_VERSION(3, 3, 0)
    if (wxTheApp) wxTheApp->SetAppearance(k == ThemeKind::Dark ? wxApp::Appearance::Dark : wxApp::Appearance::Light);
#endif
}

void apply_theme(wxWindow* top) {
    if (!top) return;
    top->Freeze();
    recolour(top, pal().bg);
    top->Thaw();
    top->Refresh();
    top->Update();
}

void apply_theme_all() {
    for (wxWindow* w : wxTopLevelWindows) apply_theme(w);
}

wxFont ui_font(int delta, bool bold) {
    wxFont f = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
    if (delta) f.SetPointSize(f.GetPointSize() + delta);
    if (bold) f.SetWeight(wxFONTWEIGHT_BOLD);
    return f;
}

wxFont mono_font(int delta, bool bold) {
    wxFont base = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
    wxFont f(wxFontInfo(base.GetPointSize() + delta).Family(wxFONTFAMILY_TELETYPE).Bold(bold));
#ifdef __WXMSW__
    f.SetFaceName("Consolas");
#elif defined(__WXOSX__)
    f.SetFaceName("Menlo");
#endif
    return f;
}

wxColour mix(const wxColour& a, const wxColour& b, double t) {
    auto m = [t](int x, int y) { return static_cast<unsigned char>(x + (y - x) * t + 0.5); };
    return wxColour(m(a.Red(), b.Red()), m(a.Green(), b.Green()), m(a.Blue(), b.Blue()));
}

}  // namespace spgui
