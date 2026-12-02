// Dark (default) and Light palettes for the SuperPing windows. Custom-drawn widgets read the current palette on
// every paint; native controls are re-coloured by apply_theme() and, with wxWidgets 3.3+, follow
// wxApp::SetAppearance() as well.
#pragma once
#include <wx/colour.h>
#include <wx/font.h>
#include <wx/window.h>

namespace spgui {

enum class ThemeKind { Dark, Light };

struct Palette {
    wxColour bg;          // window background
    wxColour card;        // section background
    wxColour card2;       // stat tile / input background
    wxColour border;
    wxColour text;
    wxColour muted;
    wxColour accent;      // buttons, selected segment
    wxColour line;        // latency line
    wxColour good, warn, bad;
    wxColour bad_row;     // timeout row tint
    wxColour bad_fill;    // timeout column in the graph
    wxColour alt_row;
    wxColour header;
    wxColour grid;
};

ThemeKind theme_kind();
const Palette& pal();
void set_theme(ThemeKind k);              // updates the palette and the wx appearance; call apply_theme after
void apply_theme(wxWindow* top);          // recolours a window tree and refreshes it
void apply_theme_all();                   // every top-level window

wxFont ui_font(int delta_pt = 0, bool bold = false);
wxFont mono_font(int delta_pt = 0, bool bold = false);
wxColour mix(const wxColour& a, const wxColour& b, double t);   // t=0 -> a, t=1 -> b

}  // namespace spgui
