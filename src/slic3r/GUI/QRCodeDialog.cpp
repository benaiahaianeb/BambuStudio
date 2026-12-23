#include "QRCodeDialog.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include <wx/dcbuffer.h>
#include <wx/dcmemory.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

#include "GUI.hpp"
#include "GUI_App.hpp"
#include "I18N.hpp"
#include "MainFrame.hpp"
#include "Plater.hpp"
#include "Widgets/Label.hpp"
#include "Widgets/StateColor.hpp"
#include "format.hpp"
#include "libslic3r/PresetBundle.hpp"

namespace Slic3r { namespace GUI {

namespace {
constexpr std::array<double, 3> ROUNDINGS{0., 0.5, 1.};
constexpr double                MIN_WIDTH = 5., MAX_WIDTH = 1000.; // [mm]

double smallest_nozzle()
{
    double result = 0.4;
    if (const PresetBundle *bundle = wxGetApp().preset_bundle; bundle != nullptr) {
        const auto *opt = dynamic_cast<const ConfigOptionVector<double> *>(bundle->printers.get_edited_preset().config.option("nozzle_diameter"));
        if (opt != nullptr && !opt->values.empty()) result = *std::min_element(opt->values.begin(), opt->values.end());
    }
    return result > 0. ? result : 0.4;
}

const std::array<ModelVolumeType, 3> STYLES{ModelVolumeType::MODEL_PART, ModelVolumeType::PARAMETER_MODIFIER, ModelVolumeType::NEGATIVE_VOLUME};

wxBitmap color_swatch(const std::string &color, int size)
{
    wxBitmap   bitmap(size, size);
    wxMemoryDC dc(bitmap);
    dc.SetPen(wxPen(wxColour(172, 172, 172)));
    dc.SetBrush(wxBrush(wxColour(from_u8(color.substr(0, 7)))));
    dc.DrawRectangle(0, 0, size, size);
    dc.SelectObject(wxNullBitmap);
    return bitmap;
}
} // namespace

QRCodeDialog::QRCodeDialog(wxWindow *parent, const QRCodeParams &params, const std::optional<QRCodeTarget> &target)
    : DPIDialog(parent ? parent : static_cast<wxWindow *>(wxGetApp().mainframe),
                wxID_ANY,
                !target.has_value() ? _L("Edit QR code") : _L("Add QR code"),
                wxDefaultPosition,
                wxDefaultSize,
                wxCAPTION | wxCLOSE_BOX)
    , m_params(params)
    , m_is_edit(!target.has_value())
    , m_target(target.value_or(QRCodeTarget{}))
    , m_nozzle(smallest_nozzle())
{
    SetBackgroundColour(*wxWHITE);
    const int    gap         = FromDIP(10);
    const int    field_width = FromDIP(210);
    const wxSize field_size(field_width, FromDIP(28));

    auto *main    = new wxBoxSizer(wxVERTICAL);
    auto *columns = new wxBoxSizer(wxHORIZONTAL);
    auto *fields  = new wxFlexGridSizer(2, gap, gap);

    auto add_row = [this, fields](const wxString &label, wxWindow *control) {
        auto *text = new wxStaticText(this, wxID_ANY, label);
        text->SetFont(Label::Body_13);
        fields->Add(text, 0, wxALIGN_CENTER_VERTICAL);
        fields->Add(control, 0, wxALIGN_CENTER_VERTICAL);
    };

    m_text = new wxTextCtrl(this, wxID_ANY, from_u8(m_params.text), wxDefaultPosition, wxSize(field_width, FromDIP(64)), wxTE_MULTILINE);
    m_text->SetFont(Label::Body_13);
    add_row(_L("Link or text"), m_text);

    m_correction = new ComboBox(this, wxID_ANY, "", wxDefaultPosition, field_size, 0, nullptr, wxCB_READONLY);
    m_correction->Append(_L("Low (7%)"));
    m_correction->Append(_L("Medium (15%)"));
    m_correction->Append(_L("High (25%)"));
    m_correction->Append(_L("Maximum (30%)"));
    m_correction->SetSelection(std::clamp(int(m_params.error_correction), 0, 3));
    m_correction->SetToolTip(_L("How much of the code can be damaged and still scan. A higher level can need more squares."));
    add_row(_L("Error correction"), m_correction);

    m_version = new ComboBox(this, wxID_ANY, "", wxDefaultPosition, field_size, 0, nullptr, wxCB_READONLY);
    m_version->Append(_L("Automatic (smallest)"));
    for (int version = 2; version <= QRCode::MAX_VERSION; ++version) {
        const int size = 17 + 4 * version;
        m_version->Append(format_wxstr(_L("At least %1% × %1%"), size));
    }
    m_version->SetSelection(std::clamp(m_params.min_version, QRCode::MIN_VERSION, QRCode::MAX_VERSION) - 1);
    add_row(_L("Grid"), m_version);

    m_shape = new ComboBox(this, wxID_ANY, "", wxDefaultPosition, field_size, 0, nullptr, wxCB_READONLY);
    m_shape->Append(_L("Square"));
    m_shape->Append(_L("Slightly rounded"));
    m_shape->Append(_L("Round"));
    m_shape->SetSelection(m_params.rounding < .25 ? 0 : m_params.rounding < .75 ? 1 : 2);
    add_row(_L("Shape"), m_shape);

    if (!m_is_edit) {
        m_width = new TextInput(this, wxString::Format("%g", m_params.width), _L("mm"), "", wxDefaultPosition, field_size, wxTE_PROCESS_ENTER);
        add_row(_L("Width"), m_width);
        m_width->GetTextCtrl()->Bind(wxEVT_TEXT, [this](wxCommandEvent &e) { update(); e.Skip(); });
    }

    if (!m_is_edit) add_color_controls(add_row, field_size);

    m_inverted = new CheckBox(this);
    m_inverted->SetValue(m_params.inverted);
    m_inverted->SetToolTip(_L("Print the background instead of the squares. Use it to put a light code on a dark model."));
    add_row(_L("Invert"), m_inverted);

    m_preview = new wxPanel(this, wxID_ANY, wxDefaultPosition, wxSize(FromDIP(220), FromDIP(220)));
    m_preview->SetMinSize(wxSize(FromDIP(220), FromDIP(220)));
    m_preview->SetBackgroundStyle(wxBG_STYLE_PAINT);
    m_preview->Bind(wxEVT_PAINT, [this](wxPaintEvent &) { paint_preview(); });

    columns->Add(fields, 0, wxALL, gap);
    columns->Add(m_preview, 0, wxTOP | wxRIGHT | wxBOTTOM, gap);
    main->Add(columns, 0, wxALL, gap / 2);

    m_info = new wxStaticText(this, wxID_ANY, "");
    m_info->SetFont(Label::Body_13);
    m_info->SetMinSize(wxSize(-1, m_info->GetCharHeight() * 2 + FromDIP(4)));
    main->Add(m_info, 0, wxEXPAND | wxLEFT | wxRIGHT, gap + gap / 2);
    m_warning = new wxStaticText(this, wxID_ANY, "");
    m_warning->SetFont(Label::Body_13);
    m_warning->SetForegroundColour(wxColour(208, 93, 0));
    // Space for three lines to not resize the dialog while typing
    m_warning->SetMinSize(wxSize(-1, m_warning->GetCharHeight() * 3 + FromDIP(4)));
    main->Add(m_warning, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, gap + gap / 2);

    const StateColor green_bg(std::pair<wxColour, int>(wxColour(206, 206, 206), StateColor::Disabled),
                              std::pair<wxColour, int>(wxColour(27, 136, 68), StateColor::Pressed),
                              std::pair<wxColour, int>(wxColour(61, 203, 115), StateColor::Hovered),
                              std::pair<wxColour, int>(wxColour(0, 174, 66), StateColor::Normal));
    const StateColor white_bg(std::pair<wxColour, int>(wxColour(206, 206, 206), StateColor::Pressed),
                              std::pair<wxColour, int>(wxColour(238, 238, 238), StateColor::Hovered),
                              std::pair<wxColour, int>(*wxWHITE, StateColor::Normal));
    auto *buttons    = new wxBoxSizer(wxHORIZONTAL);
    auto  add_button = [this, buttons, gap](const wxString &label, const StateColor &background) {
        auto *button = new Button(this, label);
        button->SetBackgroundColor(background);
        button->SetFont(Label::Body_12);
        button->SetMinSize(wxSize(FromDIP(64), FromDIP(26)));
        button->SetCornerRadius(FromDIP(12));
        buttons->Add(button, 0, wxLEFT, gap);
        return button;
    };
    m_ok = add_button(m_is_edit ? _L("OK") : _L("Add"), green_bg);
    m_ok->SetBorderColor(*wxWHITE);
    m_ok->SetTextColor(wxColour(0xFFFFFE));
    m_cancel = add_button(_L("Cancel"), white_bg);
    m_cancel->SetBorderColor(wxColour(38, 46, 48));
    main->Add(buttons, 0, wxALIGN_RIGHT | wxALL, gap + gap / 2);

    m_ok->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) {
        update();
        if (m_code.has_value()) EndModal(wxID_OK);
    });
    m_cancel->Bind(wxEVT_BUTTON, [this](wxCommandEvent &) { EndModal(wxID_CANCEL); });
    m_text->Bind(wxEVT_TEXT, [this](wxCommandEvent &) { update(); });
    for (ComboBox *box : {m_correction, m_version, m_shape})
        box->Bind(wxEVT_COMBOBOX, [this](wxCommandEvent &e) { update(); e.Skip(); });
    m_inverted->Bind(wxEVT_TOGGLEBUTTON, [this](wxCommandEvent &e) { update(); e.Skip(); });

    SetSizer(main);
    main->SetSizeHints(this);
    wxGetApp().UpdateDlgDarkUI(this);
    update();
    CentreOnParent();
    m_text->SetFocus();
    m_text->SetInsertionPointEnd();
}

void QRCodeDialog::add_color_controls(const std::function<void(const wxString &, wxWindow *)> &add_row, const wxSize &size)
{
    if (m_target.has_model) {
        m_style = new ComboBox(this, wxID_ANY, "", wxDefaultPosition, size, 0, nullptr, wxCB_READONLY);
        m_style->Append(_L("Raised"));
        m_style->Append(_L("Flush (color only)"));
        m_style->Append(_L("Engraved"));
        const auto it = std::find(STYLES.begin(), STYLES.end(), m_target.type);
        m_style->SetSelection(it == STYLES.end() ? 0 : int(it - STYLES.begin()));
        m_style->SetToolTip(_L("Flush prints the code into the surface with another filament, the shape of the model is not changed."));
        add_row(_L("Style"), m_style);
        m_style->Bind(wxEVT_COMBOBOX, [this](wxCommandEvent &e) { update(); e.Skip(); });
    }

    m_colors = wxGetApp().plater()->get_extruder_colors_from_plater_config();
    for (size_t i = 0; i < m_colors.size(); ++i) m_is_mixed.push_back(wxGetApp().preset_bundle->is_mixed_filament(i));

    const int swatch = FromDIP(14);
    m_filament       = new ComboBox(this, wxID_ANY, "", wxDefaultPosition, size, 0, nullptr, wxCB_READONLY);
    m_filament->Append(_L("Automatic"));
    for (size_t i = 0; i < m_colors.size(); ++i)
        m_filament->Append(format_wxstr(int(i) + 1 == m_target.filament ? _L("Filament %1% (model)") : _L("Filament %1%"), i + 1), color_swatch(m_colors[i], swatch));
    m_filament->Append(_L("Add black filament"), color_swatch("#000000", swatch));
    m_filament->Append(_L("Add white filament"), color_swatch("#FFFFFF", swatch));
    m_filament->SetSelection(0);
    m_filament->SetToolTip(_L("Automatic uses the filament with the best contrast to the model. When there is none, a black or white one is added."));
    add_row(_L("Filament"), m_filament);
    m_filament->Bind(wxEVT_COMBOBOX, [this](wxCommandEvent &e) { update(); e.Skip(); });
}

ModelVolumeType QRCodeDialog::get_volume_type() const
{
    if (m_style == nullptr) return ModelVolumeType::MODEL_PART;
    return STYLES[size_t(std::clamp(m_style->GetSelection(), 0, int(STYLES.size()) - 1))];
}

wxString QRCodeDialog::update_color()
{
    if (m_filament == nullptr) return {};
    const bool is_colored = get_volume_type() != ModelVolumeType::NEGATIVE_VOLUME;
    m_filament->Enable(is_colored);

    const int  selected     = std::max(0, m_filament->GetSelection());
    const int  count        = int(m_colors.size());
    const bool is_automatic = selected == 0;
    const bool has_base     = m_target.has_model && m_target.filament > 0 && m_target.filament <= count;
    m_color = {};
    if (is_automatic)
        m_color = choose_qr_color(m_colors, has_base ? m_target.filament : 0, m_is_mixed);
    else if (selected <= count)
        m_color.filament = selected;
    else
        m_color.new_color = selected == count + 1 ? "#000000" : "#FFFFFF";

    // Automatic color decides also about inversion
    const bool drives_inversion = is_colored && is_automatic && has_base;
    if (drives_inversion && m_inverted->GetValue() != m_color.inverted) m_inverted->SetValue(m_color.inverted);
    if (m_inverted->IsEnabled() == drives_inversion) m_inverted->Enable(!drives_inversion);
    m_params.inverted = m_inverted->GetValue();

    if (!is_colored || is_automatic || !has_base) return {};
    const std::string &base     = m_colors[m_target.filament - 1];
    const std::string &color    = m_color.filament > 0 ? m_colors[m_color.filament - 1] : m_color.new_color;
    const auto         contrast = color_contrast(color, base);
    if (contrast.has_value() && *contrast < QRColorChoice::MIN_CONTRAST) return _L("Low contrast to the model, the code may not scan.");
    if (is_darker(base, color) && !m_params.inverted) return _L("The code is lighter than the model. Turn on Invert.");
    if (is_darker(color, base) && m_params.inverted) return _L("The code is darker than the model. Turn off Invert.");
    return {};
}

void QRCodeDialog::read_controls()
{
    wxString text = m_text->GetValue();
    m_params.text             = into_u8(text.Trim(true).Trim(false));
    m_params.error_correction = QRErrorCorrection(std::max(0, m_correction->GetSelection()));
    m_params.min_version      = std::max(0, m_version->GetSelection()) + 1;
    m_params.rounding         = ROUNDINGS[size_t(std::clamp(m_shape->GetSelection(), 0, int(ROUNDINGS.size()) - 1))];
    m_params.inverted         = m_inverted->GetValue();
    if (m_width != nullptr) {
        wxString str = m_width->GetTextCtrl()->GetValue();
        str.Replace(",", ".");
        double value = 0.;
        m_params.width = str.ToCDouble(&value) && std::isfinite(value) ? value : 0.;
    }
}

void QRCodeDialog::update()
{
    read_controls();
    const wxString color_warning = update_color();
    m_code.reset();

    wxString info, warning;
    const bool is_width_valid = m_params.width >= MIN_WIDTH && m_params.width <= MAX_WIDTH;
    if (m_params.text.empty())
        warning = _L("Enter a link or text.");
    else if (m_width != nullptr && !is_width_valid)
        warning = format_wxstr(_L("Width must be between %1% and %2% mm."), int(MIN_WIDTH), int(MAX_WIDTH));
    else if (m_code = QRCode::create(m_params); !m_code.has_value())
        warning = _L("The text is too long for a QR code.");
    else if (m_is_edit) // real size depends on scale of the volume
        info = format_wxstr(_L("%1% × %1% squares"), m_code->size());
    else {
        const double module = m_code->module_size();
        info = format_wxstr(_L("%1% × %1% squares, %2% mm each"), m_code->size(), wxString::Format("%.2f", module));
        if (module < 2. * m_nozzle)
            warning = format_wxstr(_L("Squares are narrower than two lines of a %1% mm nozzle.\nUse a width of at least %2% mm."),
                                   wxString::Format("%g", m_nozzle), int(std::ceil(2. * m_nozzle * m_params.width / module - 1e-6)));
    }
    if (m_code.has_value() && m_filament != nullptr && m_filament->GetSelection() == 0 && get_volume_type() != ModelVolumeType::NEGATIVE_VOLUME)
        info += "\n" + (m_color.filament > 0          ? format_wxstr(_L("Printed with filament %1%."), m_color.filament) :
                        m_color.new_color == "#000000" ? _L("A black filament will be added to the project.") :
                                                         _L("A white filament will be added to the project."));
    if (!color_warning.empty()) warning = warning.empty() ? color_warning : warning + "\n" + color_warning;
    m_info->SetLabel(info);
    m_warning->SetLabel(warning);
    m_ok->Enable(m_code.has_value());
    m_preview->Refresh();
}

void QRCodeDialog::paint_preview()
{
    wxAutoBufferedPaintDC dc(m_preview);
    // Colors are not themed, it has to be scannable from the screen
    dc.SetBackground(*wxWHITE_BRUSH);
    dc.Clear();
    if (!m_code.has_value()) return;

    const wxSize size  = m_preview->GetClientSize();
    const int    count = m_code->size() + 2 * QRCode::MARGIN;
    const double step  = double(std::min(size.x, size.y)) / count;
    auto         px    = [step](int i) { return int(std::lround((i + QRCode::MARGIN) * step)); };
    dc.SetPen(*wxTRANSPARENT_PEN);
    dc.SetBrush(*wxBLACK_BRUSH);
    for (int y = 0; y < m_code->size(); ++y)
        for (int x = 0; x < m_code->size(); ++x)
            if (m_code->is_dark(x, y)) dc.DrawRectangle(px(x), px(y), px(x + 1) - px(x), px(y + 1) - px(y));
}

void QRCodeDialog::on_dpi_changed(const wxRect &)
{
    m_ok->Rescale();
    m_cancel->Rescale();
    for (ComboBox *box : {m_correction, m_version, m_shape}) box->Rescale();
    if (m_style != nullptr) m_style->Rescale();
    if (m_filament != nullptr) m_filament->Rescale();
    if (m_width != nullptr) m_width->Rescale();
    m_inverted->Rescale();
    Fit();
    Refresh();
}

}} // namespace Slic3r::GUI
