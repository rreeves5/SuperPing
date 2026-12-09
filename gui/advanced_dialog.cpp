#include "advanced_dialog.hpp"

#include <wx/button.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/statbox.h>
#include <wx/stattext.h>

#include "theme.hpp"
#include "widgets.hpp"

namespace spgui {

namespace {

wxString flag_note(const sp::AdvOptionDesc& d) {
    wxString s;
    auto add = [&](const char* os, const char* f) {
        if (!f) return;
        if (!s.empty()) s += "; ";
        s += wxString(os) + " " + f;
    };
    add("Windows", d.win_flag);
    add("Linux", d.linux_flag);
    add("macOS", d.mac_flag);
    return s.empty() ? wxString("No native flag on any SuperPing CLI; the engine still applies it.")
                     : "Native flags: " + s;
}

wxStaticBoxSizer* box(wxWindow* parent, sp::AdvGroup g) {
    auto* sz = new wxStaticBoxSizer(wxVERTICAL, parent, sp::adv_group_name(g));
    return sz;
}

}  // namespace

AdvancedDialog::AdvancedDialog(wxWindow* parent, const sp::AdvancedPingOptions& cur)
    : wxDialog(parent, wxID_ANY, "Advanced Options", wxDefaultPosition, wxDefaultSize,
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER) {
    Build();
    TransferToWindow(cur);
    SyncEnables();
    apply_theme(this);
    SetBackgroundColour(pal().bg);
}

void AdvancedDialog::Explain(wxWindow* w, sp::AdvOptionId id) {
    const sp::AdvOptionDesc& d = sp::describe_option(id);
    const sp::AdvAvailability av = sp::option_availability(id);
    wxString tip = wxString::FromUTF8(d.help);
    tip += "\n\n" + flag_note(d);
    if (!av.enabled && av.reason) {
        tip += "\n\n";
        tip += wxString::FromUTF8(av.reason);
    }
    w->SetToolTip(tip);
    w->Enable(av.enabled);
}

void AdvancedDialog::Build() {
    const int P = FromDIP(8);
    auto* root = new wxBoxSizer(wxVERTICAL);
    auto* cols = new wxBoxSizer(wxHORIZONTAL);

    auto lbl = [&](wxWindow* parent, const wxString& t) {
        auto* s = new MutedText(parent, t);
        return s;
    };

    // ---- left column
    auto* left = new wxBoxSizer(wxVERTICAL);
    {
        auto* g = box(this, sp::AdvGroup::CountTiming);
        until_stopped_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "Until stopped");
        Explain(until_stopped_, sp::AdvOptionId::UntilStopped);
        until_stopped_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { SyncEnables(); });
        g->Add(until_stopped_, 0, wxALL, P);
        auto* row = new wxBoxSizer(wxHORIZONTAL);
        row->Add(lbl(g->GetStaticBox(), "Count"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, P);
        count_ = new wxSpinCtrl(g->GetStaticBox(), wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(90, -1)),
                                wxSP_ARROW_KEYS, 1, 1000000, 4);
        Explain(count_, sp::AdvOptionId::Count);
        row->Add(count_, 0);
        g->Add(row, 0, wxLEFT | wxRIGHT | wxBOTTOM, P);
        auto* row2 = new wxBoxSizer(wxHORIZONTAL);
        row2->Add(lbl(g->GetStaticBox(), "Deadline (seconds, 0 = none)"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, P);
        deadline_ = new wxSpinCtrlDouble(g->GetStaticBox(), wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(90, -1)),
                                         wxSP_ARROW_KEYS, 0, 86400, 0, 0.5);
        Explain(deadline_, sp::AdvOptionId::Deadline);
        row2->Add(deadline_, 0);
        g->Add(row2, 0, wxLEFT | wxRIGHT | wxBOTTOM, P);
        stop_after_reply_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "Stop after first reply");
        Explain(stop_after_reply_, sp::AdvOptionId::StopAfterReply);
        g->Add(stop_after_reply_, 0, wxLEFT | wxRIGHT | wxBOTTOM, P);
        auto* limit = new wxStaticText(g->GetStaticBox(), wxID_ANY,
            "Safety limit: public (internet) targets are never pinged faster than\n"
            "1 ping per second, whatever interval is chosen. Only private, loopback,\n"
            "link-local and CGNAT addresses may go faster.\n"
            "This limit prevents DoS/DDoS attacks on public hosts.");
        limit->Wrap(FromDIP(320));
        g->Add(limit, 0, wxLEFT | wxRIGHT | wxBOTTOM, P);
        left->Add(g, 0, wxEXPAND | wxBOTTOM, P);
    }
    {
        auto* g = box(this, sp::AdvGroup::Packet);
        use_main_size_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "Use the Packet size control on the main window");
        Explain(use_main_size_, sp::AdvOptionId::PayloadOverride);
        use_main_size_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { SyncEnables(); });
        g->Add(use_main_size_, 0, wxALL, P);
        auto* row = new wxBoxSizer(wxHORIZONTAL);
        row->Add(lbl(g->GetStaticBox(), "Custom payload (bytes)"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, P);
        payload_ = new wxSpinCtrl(g->GetStaticBox(), wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(90, -1)),
                                  wxSP_ARROW_KEYS, 0, 65500, 32);
        Explain(payload_, sp::AdvOptionId::PayloadOverride);
        row->Add(payload_, 0);
        g->Add(row, 0, wxLEFT | wxRIGHT | wxBOTTOM, P);
        left->Add(g, 0, wxEXPAND | wxBOTTOM, P);
    }
    {
        auto* g = box(this, sp::AdvGroup::TtlTosDf);
        dont_fragment_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "Don't fragment");
        Explain(dont_fragment_, sp::AdvOptionId::DontFragment);
        g->Add(dont_fragment_, 0, wxALL, P);
        auto* row = new wxBoxSizer(wxHORIZONTAL);
        ttl_default_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "TTL = OS default");
        Explain(ttl_default_, sp::AdvOptionId::Ttl);
        ttl_default_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { SyncEnables(); });
        row->Add(ttl_default_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, P);
        ttl_ = new wxSpinCtrl(g->GetStaticBox(), wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(80, -1)),
                              wxSP_ARROW_KEYS, 1, 255, 128);
        Explain(ttl_, sp::AdvOptionId::Ttl);
        row->Add(ttl_, 0);
        g->Add(row, 0, wxLEFT | wxRIGHT | wxBOTTOM, P);
        auto* row2 = new wxBoxSizer(wxHORIZONTAL);
        tos_unset_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "TOS unset");
        Explain(tos_unset_, sp::AdvOptionId::Tos);
        tos_unset_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { SyncEnables(); });
        row2->Add(tos_unset_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, P);
        tos_ = new wxSpinCtrl(g->GetStaticBox(), wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(80, -1)),
                              wxSP_ARROW_KEYS, 0, 255, 0);
        Explain(tos_, sp::AdvOptionId::Tos);
        row2->Add(tos_, 0);
        g->Add(row2, 0, wxLEFT | wxRIGHT | wxBOTTOM, P);
        left->Add(g, 0, wxEXPAND);
    }
    cols->Add(left, 1, wxEXPAND | wxRIGHT, P);

    // ---- right column
    auto* right = new wxBoxSizer(wxVERTICAL);
    {
        auto* g = box(this, sp::AdvGroup::Addressing);
        resolve_names_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "Resolve addresses to hostnames");
        Explain(resolve_names_, sp::AdvOptionId::ResolveNames);
        resolve_names_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) {
            if (resolve_names_->GetValue()) numeric_->SetValue(false);
        });
        g->Add(resolve_names_, 0, wxALL, P);
        numeric_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "Numeric output only (no reverse DNS)");
        Explain(numeric_, sp::AdvOptionId::Numeric);
        numeric_->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) {
            if (numeric_->GetValue()) resolve_names_->SetValue(false);
        });
        g->Add(numeric_, 0, wxLEFT | wxRIGHT | wxBOTTOM, P);
        auto* row = new wxBoxSizer(wxHORIZONTAL);
        row->Add(lbl(g->GetStaticBox(), "Source address"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, P);
        source_ = new wxTextCtrl(g->GetStaticBox(), wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(160, -1)));
        Explain(source_, sp::AdvOptionId::SourceAddress);
        row->Add(source_, 1, wxEXPAND);
        g->Add(row, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, P);
        auto* row2 = new wxBoxSizer(wxHORIZONTAL);
        row2->Add(lbl(g->GetStaticBox(), "Interface"), 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, P);
        iface_ = new wxTextCtrl(g->GetStaticBox(), wxID_ANY, "", wxDefaultPosition, FromDIP(wxSize(160, -1)));
        Explain(iface_, sp::AdvOptionId::Interface);
        row2->Add(iface_, 1, wxEXPAND);
        g->Add(row2, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, P);
        right->Add(g, 0, wxEXPAND | wxBOTTOM, P);
    }
    {
        auto* g = box(this, sp::AdvGroup::Output);
        timestamps_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "Unix timestamps in the ping log");
        Explain(timestamps_, sp::AdvOptionId::Timestamps);
        g->Add(timestamps_, 0, wxALL, P);
        outstanding_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "Report outstanding echoes");
        Explain(outstanding_, sp::AdvOptionId::Outstanding);
        g->Add(outstanding_, 0, wxLEFT | wxRIGHT | wxBOTTOM, P);
        verbose_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "Verbose");
        Explain(verbose_, sp::AdvOptionId::Verbose);
        g->Add(verbose_, 0, wxLEFT | wxRIGHT | wxBOTTOM, P);
        quiet_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "Quiet");
        Explain(quiet_, sp::AdvOptionId::Quiet);
        g->Add(quiet_, 0, wxLEFT | wxRIGHT | wxBOTTOM, P);
        right->Add(g, 0, wxEXPAND | wxBOTTOM, P);
    }
    {
        auto* g = box(this, sp::AdvGroup::IpVersion);
        ipv4_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "Force IPv4");
        Explain(ipv4_, sp::AdvOptionId::Ipv4);
        g->Add(ipv4_, 0, wxALL, P);
        ipv6_ = new wxCheckBox(g->GetStaticBox(), wxID_ANY, "Force IPv6");
        Explain(ipv6_, sp::AdvOptionId::Ipv6);
        g->Add(ipv6_, 0, wxLEFT | wxRIGHT | wxBOTTOM, P);
        right->Add(g, 0, wxEXPAND);
    }
    cols->Add(right, 1, wxEXPAND);
    root->Add(cols, 1, wxEXPAND | wxALL, FromDIP(12));

    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    auto* reset = new wxButton(this, wxID_ANY, "Reset to defaults");
    reset->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) {
        TransferToWindow(sp::AdvancedPingOptions{});
        SyncEnables();
    });
    buttons->Add(reset, 0, wxRIGHT, P);
    buttons->AddStretchSpacer();
    auto* cancel = new wxButton(this, wxID_CANCEL, "Cancel");
    auto* ok = new wxButton(this, wxID_OK, "OK");
    ok->SetDefault();
    buttons->Add(cancel, 0, wxRIGHT, P);
    buttons->Add(ok, 0);
    root->Add(buttons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(12));
    SetSizerAndFit(root);
    SetMinSize(FromDIP(wxSize(640, 520)));
    CentreOnParent();
}

void AdvancedDialog::TransferToWindow(const sp::AdvancedPingOptions& a) {
    until_stopped_->SetValue(a.until_stopped);
    count_->SetValue(static_cast<int>(a.count < 1 ? 4 : a.count));
    deadline_->SetValue(a.deadline_s);
    stop_after_reply_->SetValue(a.stop_after_reply);
    use_main_size_->SetValue(a.payload_override < 0);
    payload_->SetValue(a.payload_override >= 0 ? a.payload_override : 32);
    dont_fragment_->SetValue(a.dont_fragment);
    ttl_default_->SetValue(a.ttl <= 0);
    ttl_->SetValue(a.ttl > 0 ? a.ttl : 128);
    tos_unset_->SetValue(a.tos < 0);
    tos_->SetValue(a.tos >= 0 ? a.tos : 0);
    resolve_names_->SetValue(a.resolve_names && !a.numeric);
    numeric_->SetValue(a.numeric);
    source_->SetValue(wxString::FromUTF8(a.source_address));
    iface_->SetValue(wxString::FromUTF8(a.interface_name));
    timestamps_->SetValue(a.timestamps);
    outstanding_->SetValue(a.outstanding);
    verbose_->SetValue(a.verbose);
    quiet_->SetValue(a.quiet);
    ipv4_->SetValue(true);
    ipv6_->SetValue(false);
}

void AdvancedDialog::SyncEnables() {
    const bool count_ok = sp::option_availability(sp::AdvOptionId::Count).enabled;
    count_->Enable(count_ok && !until_stopped_->GetValue());
    const bool pay_ok = sp::option_availability(sp::AdvOptionId::PayloadOverride).enabled;
    payload_->Enable(pay_ok && !use_main_size_->GetValue());
    const bool ttl_ok = sp::option_availability(sp::AdvOptionId::Ttl).enabled;
    ttl_->Enable(ttl_ok && !ttl_default_->GetValue());
    const bool tos_ok = sp::option_availability(sp::AdvOptionId::Tos).enabled;
    tos_->Enable(tos_ok && !tos_unset_->GetValue());
}

sp::AdvancedPingOptions AdvancedDialog::GetOptions() const {
    sp::AdvancedPingOptions a;
    a.until_stopped = until_stopped_->GetValue();
    a.count = count_->GetValue();
    a.deadline_s = deadline_->GetValue();
    a.stop_after_reply = stop_after_reply_->GetValue();
    a.payload_override = use_main_size_->GetValue() ? -1 : payload_->GetValue();
    a.dont_fragment = dont_fragment_->GetValue();
    a.ttl = ttl_default_->GetValue() ? 0 : ttl_->GetValue();
    a.tos = tos_unset_->GetValue() ? -1 : tos_->GetValue();
    a.resolve_names = resolve_names_->GetValue();
    a.numeric = numeric_->GetValue();
    a.source_address = source_->GetValue().ToStdString(wxConvUTF8);
    a.interface_name = iface_->GetValue().ToStdString(wxConvUTF8);
    a.timestamps = timestamps_->GetValue();
    a.outstanding = outstanding_->GetValue();
    a.verbose = verbose_->GetValue();
    a.quiet = quiet_->GetValue();
    a.force_ipv4 = true;
    a.force_ipv6 = false;
    return a;
}

bool show_advanced_options(wxWindow* parent, sp::AdvancedPingOptions& io) {
    AdvancedDialog dlg(parent, io);
    if (dlg.ShowModal() != wxID_OK) return false;
    sp::AdvancedPingOptions next = dlg.GetOptions();
    sp::PingConfig probe;
    probe.host = "8.8.8.8";
    std::string err;
    if (!sp::apply_advanced(next, probe, err)) {
        wxMessageBox(wxString::FromUTF8(err), "Advanced Options", wxOK | wxICON_ERROR, parent);
        return false;
    }
    io = next;
    return true;
}

}  // namespace spgui
