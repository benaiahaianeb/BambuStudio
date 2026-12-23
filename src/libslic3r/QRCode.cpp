#include "QRCode.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <locale>
#include <sstream>

#include "qrcodegen/qrcodegen.hpp"

namespace Slic3r {
namespace {

const char *const MARK_ATTR     = "data-qr-code";
const char *const TEXT_ATTR     = "data-qr-text";
const char *const ECC_ATTR      = "data-qr-ecc";
const char *const VERSION_ATTR  = "data-qr-min-version";
const char *const WIDTH_ATTR    = "data-qr-width";
const char *const ROUNDING_ATTR = "data-qr-rounding";
const char *const INVERTED_ATTR = "data-qr-inverted";

// Modules which touch only by a corner would share a vertical edge after extrusion and the mesh
// would not be manifold. Such corners are always cut by this radius (in modules).
constexpr double MIN_SPLIT = 0.05;
// Below 0.5 to not create zero length edges between neighbour arcs
constexpr double MAX_RADIUS = 0.48;

// Text is stored as hex, no escaping rules of XML are involved
std::string to_hex(const std::string &data)
{
    static const char digits[] = "0123456789abcdef";
    std::string       result;
    result.reserve(data.size() * 2);
    for (unsigned char c : data) {
        result += digits[c >> 4];
        result += digits[c & 15];
    }
    return result;
}

std::optional<std::string> from_hex(const std::string &hex)
{
    auto value = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
    if (hex.empty() || hex.size() % 2 != 0) return {};
    std::string result;
    result.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        int hi = value(hex[i]), lo = value(hex[i + 1]);
        if (hi < 0 || lo < 0) return {};
        result += char(hi * 16 + lo);
    }
    return result;
}

std::optional<std::string> attribute(const std::string &tag, const char *name)
{
    const std::string key   = std::string(" ") + name + "=\"";
    size_t            begin = tag.find(key);
    if (begin == std::string::npos) return {};
    begin += key.size();
    size_t end = tag.find('"', begin);
    if (end == std::string::npos) return {};
    return tag.substr(begin, end - begin);
}

// Do not depend on the locale set by GUI
std::optional<double> number(const std::optional<std::string> &str)
{
    if (!str.has_value()) return {};
    std::istringstream stream(*str);
    stream.imbue(std::locale::classic());
    double value;
    if (!(stream >> value) || !std::isfinite(value)) return {};
    return value;
}

// Relative luminance of "#RRGGBB" (alpha is ignored)
std::optional<double> luminance(const std::string &color)
{
    if (color.size() < 7 || color[0] != '#') return {};
    std::array<double, 3> c;
    for (size_t i = 0; i < 3; ++i) {
        int value = 0;
        for (size_t j = 1 + 2 * i; j < 3 + 2 * i; ++j) {
            const char h     = color[j];
            const int  digit = h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1;
            if (digit < 0) return {};
            value = value * 16 + digit;
        }
        const double v = value / 255.;
        c[i]           = v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    }
    return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
}

} // namespace

std::optional<double> color_contrast(const std::string &a, const std::string &b)
{
    const std::optional<double> la = luminance(a), lb = luminance(b);
    if (!la || !lb) return {};
    return (std::max(*la, *lb) + 0.05) / (std::min(*la, *lb) + 0.05);
}

bool is_darker(const std::string &a, const std::string &b)
{
    const std::optional<double> la = luminance(a), lb = luminance(b);
    return la && lb && *la < *lb;
}

QRColorChoice choose_qr_color(const std::vector<std::string> &colors, int base_filament, const std::vector<bool> &is_mixed)
{
    QRColorChoice result;
    if (base_filament < 1 || size_t(base_filament) > colors.size() || !luminance(colors[base_filament - 1])) {
        result.filament = 1;
        return result;
    }
    const std::string &base = colors[base_filament - 1];

    // Filament with the best contrast from one side
    auto find = [&](bool dark_code, double min_contrast) {
        int best = 0;
        for (size_t i = 0; i < colors.size(); ++i) {
            if (int(i) + 1 == base_filament || (i < is_mixed.size() && is_mixed[i])) continue;
            if (dark_code ? !is_darker(colors[i], base) : !is_darker(base, colors[i])) continue;
            if (const double contrast = *color_contrast(colors[i], base); contrast >= min_contrast) {
                min_contrast = contrast + 1e-9; // the first one of equal filaments wins
                best         = int(i) + 1;
            }
        }
        return best;
    };

    const bool dark_code = *color_contrast("#000000", base) >= *color_contrast("#FFFFFF", base);
    result.inverted      = !dark_code;
    result.filament      = find(dark_code, QRColorChoice::MIN_CONTRAST);
    if (result.filament == 0) {
        // The other side is worse in general, but better than one more filament
        if (int other = find(!dark_code, QRColorChoice::MIN_CONTRAST + 1.); other != 0) {
            result.filament = other;
            result.inverted = dark_code;
        } else
            result.new_color = dark_code ? "#000000" : "#FFFFFF";
    }
    return result;
}

std::optional<QRCode> QRCode::create(const QRCodeParams &params)
{
    if (params.text.empty()) return {};
    static constexpr std::array<qrcodegen::QrCode::Ecc, 4> levels{qrcodegen::QrCode::Ecc::LOW, qrcodegen::QrCode::Ecc::MEDIUM,
                                                                  qrcodegen::QrCode::Ecc::QUARTILE, qrcodegen::QrCode::Ecc::HIGH};
    try {
        const size_t level = size_t(std::clamp(int(params.error_correction), 0, 3));
        // The last parameter lifts the error correction when it is for free (the code does not grow)
        const auto code = qrcodegen::QrCode::encodeSegments(qrcodegen::QrSegment::makeSegments(params.text.c_str()), levels[level],
                                                            std::clamp(params.min_version, MIN_VERSION, MAX_VERSION), MAX_VERSION, -1, true);
        QRCode result;
        result.m_params          = params;
        result.m_params.rounding = std::clamp(params.rounding, 0., 1.);
        result.m_size            = code.getSize();
        result.m_dark.reserve(size_t(result.m_size) * result.m_size);
        for (int y = 0; y < result.m_size; ++y)
            for (int x = 0; x < result.m_size; ++x) result.m_dark.push_back(code.getModule(x, y));
        return result;
    } catch (const qrcodegen::data_too_long &) {
        return {};
    }
}

std::string QRCode::to_svg() const
{
    // Outline of dark modules is traced to one path. Dark area is always on the right hand side in
    // direction of a loop (y is down), so holes have opposite orientation.
    static constexpr std::array<std::array<int, 2>, 4> dir{{{1, 0}, {0, 1}, {-1, 0}, {0, -1}}};
    // module on the right / on the left of an edge which starts in a lattice point
    static constexpr std::array<std::array<int, 2>, 4> right{{{0, 0}, {-1, 0}, {-1, -1}, {0, -1}}};
    static constexpr std::array<std::array<int, 2>, 4> left{{{0, -1}, {0, 0}, {-1, 0}, {-1, -1}}};

    auto is_edge = [this](int x, int y, int d) { return is_dark(x + right[d][0], y + right[d][1]) && !is_dark(x + left[d][0], y + left[d][1]); };

    const double radius = m_params.rounding * MAX_RADIUS;
    const int    offset = m_params.inverted ? MARGIN : 0;
    const int    total  = m_size + 2 * offset;
    const int    row    = m_size + 1;

    std::ostringstream path;
    path.imbue(std::locale::classic());
    if (m_params.inverted) path << "M0 0H" << total << 'V' << total << "H0Z";

    std::vector<bool> used(size_t(row) * row * 4, false);
    auto              index = [row](int x, int y, int d) { return (size_t(y) * row + x) * 4 + d; };
    for (int y0 = 0; y0 <= m_size; ++y0)
        for (int x0 = 0; x0 <= m_size; ++x0)
            for (int d0 = 0; d0 < 4; ++d0) {
                if (used[index(x0, y0, d0)] || !is_edge(x0, y0, d0)) continue;
                bool is_first = true;
                int  x = x0, y = y0, d = d0;
                do {
                    used[index(x, y, d)] = true;
                    x += dir[d][0];
                    y += dir[d][1];
                    // Turn to the dark side first, it keeps diagonal neighbours separated
                    int next = d;
                    for (int turn : {1, 0, 3})
                        if (is_edge(x, y, (d + turn) % 4)) {
                            next = (d + turn) % 4;
                            break;
                        }
                    if (next == d) continue;
                    const int    prev      = d;
                    d                      = next;
                    const bool   is_convex = next == (prev + 1) % 4;
                    const bool   is_split  = is_convex && is_edge(x, y, (prev + 3) % 4);
                    const double r         = is_split ? std::max(radius, MIN_SPLIT) : is_convex ? radius : 0.;
                    const double px = x + offset, py = y + offset;
                    path << (is_first ? 'M' : 'L') << px - dir[prev][0] * r << ' ' << py - dir[prev][1] * r;
                    is_first = false;
                    if (r <= 0.) continue;
                    const double ex = px + dir[next][0] * r, ey = py + dir[next][1] * r;
                    if (radius > 0.)
                        path << 'A' << r << ' ' << r << " 0 0 1 " << ex << ' ' << ey;
                    else
                        path << 'L' << ex << ' ' << ey;
                } while (x != x0 || y != y0 || d != d0);
                path << 'Z';
            }

    std::ostringstream svg;
    svg.imbue(std::locale::classic());
    svg << "<svg xmlns=\"http://www.w3.org/2000/svg\" " << MARK_ATTR << "=\"1\" " << TEXT_ATTR << "=\"" << to_hex(m_params.text) << "\" "
        << ECC_ATTR << "=\"" << int(m_params.error_correction) << "\" " << VERSION_ATTR << "=\"" << m_params.min_version << "\" "
        << WIDTH_ATTR << "=\"" << m_params.width << "\" " << ROUNDING_ATTR << "=\"" << m_params.rounding << "\" "
        << INVERTED_ATTR << "=\"" << int(m_params.inverted) << "\" "
        << "width=\"" << m_params.width << "mm\" height=\"" << m_params.width << "mm\" viewBox=\"0 0 " << total << ' ' << total << "\">"
        << "<path fill=\"#000000\" fill-rule=\"evenodd\" d=\"" << path.str() << "\"/></svg>\n";
    return svg.str();
}

std::optional<QRCodeParams> QRCode::params_from_svg(const std::string &svg)
{
    size_t begin = svg.find("<svg");
    if (begin == std::string::npos) return {};
    size_t end = svg.find('>', begin);
    if (end == std::string::npos) return {};
    const std::string tag = svg.substr(begin, end - begin);
    if (!attribute(tag, MARK_ATTR).has_value()) return {};

    std::optional<std::string> hex = attribute(tag, TEXT_ATTR);
    if (!hex.has_value()) return {};
    std::optional<std::string> text = from_hex(*hex);
    if (!text.has_value()) return {};

    QRCodeParams result;
    result.text = std::move(*text);
    // File could be edited by hand, clamp before conversion to integer
    auto to_int = [](double value, int min, int max) { return int(std::clamp(value, double(min), double(max))); };
    if (auto v = number(attribute(tag, ECC_ATTR))) result.error_correction = QRErrorCorrection(to_int(*v, 0, 3));
    if (auto v = number(attribute(tag, VERSION_ATTR))) result.min_version = to_int(*v, MIN_VERSION, MAX_VERSION);
    if (auto v = number(attribute(tag, WIDTH_ATTR)); v && *v > 0.) result.width = *v;
    if (auto v = number(attribute(tag, ROUNDING_ATTR))) result.rounding = std::clamp(*v, 0., 1.);
    if (auto v = number(attribute(tag, INVERTED_ATTR))) result.inverted = *v != 0.;
    return result;
}

} // namespace Slic3r
