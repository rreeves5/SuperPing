#pragma once
#include <wx/checkbox.h>
#include <wx/dialog.h>
#include <wx/spinctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include "ping_options.hpp"

namespace spgui {

// Modal Advanced Options dialog: the union of Windows, Linux and macOS SuperPing CLI ping options.
// Follows the current theme (dark by default). Greyed controls keep a tooltip that says why.
class AdvancedDialog : public wxDialog {
public:
    AdvancedDialog(wxWindow* parent, const sp::AdvancedPingOptions& cur);
    sp::AdvancedPingOptions GetOptions() const;

private:
    void Build();
    void TransferToWindow(const sp::AdvancedPingOptions& a);
    void SyncEnables();
    void Explain(wxWindow* w, sp::AdvOptionId id);

    wxCheckBox* until_stopped_ = nullptr;
    wxSpinCtrl* count_ = nullptr;
    wxSpinCtrlDouble* deadline_ = nullptr;
    wxCheckBox* stop_after_reply_ = nullptr;
    wxCheckBox* use_main_size_ = nullptr;
    wxSpinCtrl* payload_ = nullptr;
    wxCheckBox* dont_fragment_ = nullptr;
    wxCheckBox* ttl_default_ = nullptr;
    wxSpinCtrl* ttl_ = nullptr;
    wxCheckBox* tos_unset_ = nullptr;
    wxSpinCtrl* tos_ = nullptr;
    wxCheckBox* resolve_names_ = nullptr;
    wxCheckBox* numeric_ = nullptr;
    wxTextCtrl* source_ = nullptr;
    wxTextCtrl* iface_ = nullptr;
    wxCheckBox* timestamps_ = nullptr;
    wxCheckBox* outstanding_ = nullptr;
    wxCheckBox* verbose_ = nullptr;
    wxCheckBox* quiet_ = nullptr;
    wxCheckBox* ipv4_ = nullptr;
    wxCheckBox* ipv6_ = nullptr;
};

bool show_advanced_options(wxWindow* parent, sp::AdvancedPingOptions& io);

}  // namespace spgui
