#ifndef slic3r_GUI_QRCodeDialog_hpp_
#define slic3r_GUI_QRCodeDialog_hpp_

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "GUI_Utils.hpp"
#include "Widgets/Button.hpp"
#include "Widgets/CheckBox.hpp"
#include "Widgets/ComboBox.hpp"
#include "Widgets/TextInput.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/QRCode.hpp"

namespace Slic3r { namespace GUI {

// Where a new code is going to be placed
struct QRCodeTarget
{
    ModelVolumeType type      = ModelVolumeType::MODEL_PART; // preselected style
    bool            has_model = false;
    int             filament  = 0; // filament of the model, from 1
};

// Content and look of a QR code
class QRCodeDialog : public DPIDialog
{
public:
    // New code when target is set, otherwise edit of an existing one.
    // Size and filament of an existing code are changed in the panel of the gizmo and in the object list.
    QRCodeDialog(wxWindow *parent, const QRCodeParams &params, const std::optional<QRCodeTarget> &target = {});

    const QRCodeParams &get_params() const { return m_params; }
    const QRCode &      get_code() const { return *m_code; } // valid after wxID_OK
    ModelVolumeType     get_volume_type() const;
    // From 1, zero means to add a new filament of get_new_color()
    int                 get_filament() const { return m_color.filament; }
    const std::string & get_new_color() const { return m_color.new_color; }

    void on_dpi_changed(const wxRect &suggested_rect) override;

private:
    void read_controls();
    void update();
    void paint_preview();
    void add_color_controls(const std::function<void(const wxString &, wxWindow *)> &add_row, const wxSize &size);
    // Resolve selected filament, returns a warning
    wxString update_color();

    QRCodeParams          m_params;
    std::optional<QRCode> m_code;
    bool                  m_is_edit;
    QRCodeTarget          m_target;
    QRColorChoice         m_color;
    std::vector<std::string> m_colors; // of filaments in the project
    std::vector<bool>        m_is_mixed;
    double                m_nozzle = 0.4;

    wxTextCtrl *  m_text       = nullptr;
    ComboBox *    m_correction = nullptr;
    ComboBox *    m_version    = nullptr;
    ComboBox *    m_shape      = nullptr;
    ComboBox *    m_style      = nullptr;
    ComboBox *    m_filament   = nullptr;
    TextInput *   m_width      = nullptr;
    CheckBox *    m_inverted   = nullptr;
    wxPanel *     m_preview    = nullptr;
    wxStaticText *m_info       = nullptr;
    wxStaticText *m_warning    = nullptr;
    Button *      m_ok         = nullptr;
    Button *      m_cancel     = nullptr;
};

}} // namespace Slic3r::GUI

#endif // slic3r_GUI_QRCodeDialog_hpp_
