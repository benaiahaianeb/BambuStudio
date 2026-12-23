#ifndef slic3r_QRCode_hpp_
#define slic3r_QRCode_hpp_

#include <optional>
#include <string>
#include <vector>

// QR codes as emboss shapes.
//
// A code is generated as an SVG document, so everything that already works for an embossed SVG
// (surface projection, dragging, part / negative / modifier, undo, .3mf storage) works for it too.
// The parameters are kept as attributes of the document's root element. That makes a code
// editable after the project is saved and reopened, while builds without this feature
// still open the project and see an ordinary SVG.
namespace Slic3r {

enum class QRErrorCorrection : int { Low = 0, Medium, Quartile, High }; // ~7, 15, 25, 30 %

struct QRCodeParams
{
    std::string       text; // UTF-8
    QRErrorCorrection error_correction = QRErrorCorrection::Medium;
    int               min_version      = 1;     // 1..40, raises the count of modules
    double            width            = 30.;   // [mm] of the printed shape
    double            rounding         = 0.;    // 0 .. 1, corner radius relative to half of a module
    bool              inverted         = false; // print the light modules and the margin instead of the dark ones

    bool operator==(const QRCodeParams &o) const
    {
        return text == o.text && error_correction == o.error_correction && min_version == o.min_version && width == o.width &&
               rounding == o.rounding && inverted == o.inverted;
    }
};

class QRCode
{
public:
    static constexpr int MIN_VERSION = 1;
    static constexpr int MAX_VERSION = 40;
    // Light border which the standard asks for, in modules
    static constexpr int MARGIN      = 4;

    // Empty when the text is empty or does not fit into the largest code
    static std::optional<QRCode> create(const QRCodeParams &params);

    // Count of modules on a side, without margin
    int  size() const { return m_size; }
    int  version() const { return (m_size - 17) / 4; }
    // x to the right, y down. Light outside of the code.
    bool is_dark(int x, int y) const { return x >= 0 && y >= 0 && x < m_size && y < m_size && m_dark[size_t(y) * m_size + x]; }
    // [mm]
    double module_size() const { return m_params.width / (m_size + (m_params.inverted ? 2 * MARGIN : 0)); }

    std::string to_svg() const;

    // Parameters of a document made by to_svg(), empty for any other SVG
    static std::optional<QRCodeParams> params_from_svg(const std::string &svg);

private:
    QRCode() = default;
    QRCodeParams      m_params;
    int               m_size = 0;
    std::vector<bool> m_dark;
};

// Contrast ratio of two "#RRGGBB" colors, 1 .. 21 (WCAG). Empty when a color is not valid.
std::optional<double> color_contrast(const std::string &a, const std::string &b);
// Is the first color darker? False when a color is not valid.
bool is_darker(const std::string &a, const std::string &b);

struct QRColorChoice
{
    int         filament = 0;     // from 1, zero means to add a new filament of new_color
    std::string new_color;        // "#000000" or "#FFFFFF"
    bool        inverted = false; // Scanners expect dark modules on a light background
    static constexpr double MIN_CONTRAST = 3.;
};
// Filament for a code placed on a surface printed by base_filament (from 1, zero for a code without a model).
// Filaments of the project are preferred, a new one is suggested only when none of them has enough contrast.
QRColorChoice choose_qr_color(const std::vector<std::string> &colors, int base_filament, const std::vector<bool> &is_mixed = {});

} // namespace Slic3r
#endif // slic3r_QRCode_hpp_
