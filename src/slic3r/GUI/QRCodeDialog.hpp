#ifndef slic3r_GUI_QRCodeDialog_hpp_
#define slic3r_GUI_QRCodeDialog_hpp_

#include "GUI_Utils.hpp"
#include "Widgets/Button.hpp"
#include "Widgets/CheckBox.hpp"
#include "Widgets/ComboBox.hpp"
#include "Widgets/TextInput.hpp"
#include "libslic3r/QRCode.hpp"

namespace Slic3r { namespace GUI {

// Content and look of a QR code
class QRCodeDialog : public DPIDialog
{
public:
    // Size is fixed for an existing code, it is changed in the panel of the gizmo
    QRCodeDialog(wxWindow *parent, const QRCodeParams &params, bool is_edit);

    const QRCodeParams &get_params() const { return m_params; }
    const QRCode &      get_code() const { return *m_code; } // valid after wxID_OK

    void on_dpi_changed(const wxRect &suggested_rect) override;

private:
    void read_controls();
    void update();
    void paint_preview();

    QRCodeParams          m_params;
    std::optional<QRCode> m_code;
    bool                  m_is_edit;
    double                m_nozzle = 0.4;

    wxTextCtrl *  m_text       = nullptr;
    ComboBox *    m_correction = nullptr;
    ComboBox *    m_version    = nullptr;
    ComboBox *    m_shape      = nullptr;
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
