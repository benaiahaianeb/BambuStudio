#include <catch2/catch.hpp>

#include <clocale>

#include "libslic3r/BoundingBox.hpp"
#include "libslic3r/ClipperUtils.hpp"
#include "libslic3r/ExPolygon.hpp"
#include "libslic3r/NSVGUtils.hpp"
#include "libslic3r/QRCode.hpp"

using namespace Slic3r;

namespace {
// Shape the way the SVG gizmo loads it
ExPolygons to_shape(const QRCode &code)
{
    EmbossShape::SvgFile svg;
    svg.file_data = std::make_shared<std::string>(code.to_svg());
    REQUIRE(init_image(svg) != nullptr);
    ExPolygons result;
    // value used by the gizmo for 1:1 scale
    for (const ExPolygonsWithId &s : create_shape_with_ids(*svg.image, NSVGLineParams{0.01 / SCALING_FACTOR / SCALING_FACTOR})) {
        CHECK(s.is_healed);
        append(result, s.expoly);
    }
    return result;
}

bool contains(const ExPolygons &shape, const Point &p)
{
    return std::any_of(shape.begin(), shape.end(), [&p](const ExPolygon &e) { return e.contains(p); });
}
} // namespace

TEST_CASE("QR code shape matches its modules", "[QRCode]")
{
    QRCodeParams params;
    params.text     = GENERATE(std::string("https://example.com"), std::string("K\xC3\xA4se \"<&>\" 123"));
    params.width    = GENERATE(30., 85.);
    params.rounding = GENERATE(0., .5, 1.);
    params.inverted = GENERATE(false, true);
    params.error_correction = GENERATE(QRErrorCorrection::Low, QRErrorCorrection::High);

    std::optional<QRCode> code = QRCode::create(params);
    REQUIRE(code.has_value());
    ExPolygons shape = to_shape(*code);

    // printed size
    BoundingBox bb = get_extents(shape);
    CHECK(unscale<double>(bb.size().x()) == Approx(params.width).margin(0.01));
    CHECK(unscale<double>(bb.size().y()) == Approx(params.width).margin(0.01));

    // center of each module, y of the shape is up
    const int    margin = params.inverted ? QRCode::MARGIN : 0;
    const double m      = code->module_size();
    int          wrong  = 0;
    for (int y = -margin; y < code->size() + margin; ++y)
        for (int x = -margin; x < code->size() + margin; ++x) {
            Point p(bb.min.x() + scale_((x + margin + .5) * m), bb.max.y() - scale_((y + margin + .5) * m));
            if (contains(shape, p) != (code->is_dark(x, y) != params.inverted)) ++wrong;
        }
    CHECK(wrong == 0);

    // No vertex is shared, otherwise extruded mesh is not manifold
    Points points = to_points(shape);
    std::sort(points.begin(), points.end());
    CHECK(std::adjacent_find(points.begin(), points.end()) == points.end());
}

TEST_CASE("QR code parameters survive in the document", "[QRCode]")
{
    QRCodeParams params;
    params.text             = "WIFI:S:\"a>b\";\n\xE2\x82\xAC";
    params.error_correction = QRErrorCorrection::Quartile;
    params.min_version      = 7;
    params.width            = 42.5;
    params.rounding         = .5;
    params.inverted         = true;
    std::optional<QRCode> code = QRCode::create(params);
    REQUIRE(code.has_value());
    CHECK(code->version() == 7);
    std::optional<QRCodeParams> loaded = QRCode::params_from_svg(code->to_svg());
    REQUIRE(loaded.has_value());
    CHECK(*loaded == params);

    CHECK_FALSE(QRCode::params_from_svg("").has_value());
    CHECK_FALSE(QRCode::params_from_svg("<svg width=\"1\"></svg>").has_value());
    CHECK_FALSE(QRCode::params_from_svg("<svg data-qr-code=\"1\" data-qr-text=\"zz\"></svg>").has_value());
    // damaged values are ignored or clamped
    auto damaged = QRCode::params_from_svg("<svg data-qr-code=\"1\" data-qr-text=\"61\" data-qr-ecc=\"99\" data-qr-min-version=\"1e30\" data-qr-width=\"-3\"></svg>");
    REQUIRE(damaged.has_value());
    CHECK(damaged->error_correction == QRErrorCorrection::High);
    CHECK(damaged->min_version == QRCode::MAX_VERSION);
    CHECK(damaged->width == Approx(30.));
}

TEST_CASE("QR code capacity", "[QRCode]")
{
    QRCodeParams params;
    CHECK_FALSE(QRCode::create(params).has_value());
    params.error_correction = QRErrorCorrection::Low;
    params.text             = std::string(2953, 'x');
    REQUIRE(QRCode::create(params).has_value());
    CHECK(QRCode::create(params)->version() == QRCode::MAX_VERSION);
    params.text += 'x';
    CHECK_FALSE(QRCode::create(params).has_value());
}

TEST_CASE("QR code color", "[QRCode]")
{
    auto check = [](const std::vector<std::string> &colors, int base, int filament, bool inverted, const std::string &new_color = "", const std::vector<bool> &mixed = {}) {
        QRColorChoice c = choose_qr_color(colors, base, mixed);
        CHECK(c.filament == filament);
        CHECK(c.inverted == inverted);
        CHECK(c.new_color == new_color);
    };
    check({"#FFFFFF"}, 1, 0, false, "#000000");                         // only one filament
    check({"#101010"}, 1, 0, true, "#FFFFFF");                          // dark model
    check({"#FFFFFF", "#FFFF00", "#202020", "#0000FF"}, 1, 3, false);   // darkest one
    check({"#FFFFFF", "#F0F0F0", "#000000"}, 1, 0, false, "#000000", {false, false, true}); // mixed filament is not used
    check({"#000000", "#FFFFFFFF"}, 1, 2, true);                        // with alpha
    check({"#000000", "#FFFFFF"}, 2, 1, false);
    check({"#E00000", "#FFFFFF"}, 1, 2, true);                          // better than one more filament
    check({"#FFFFFF", "#000000"}, 0, 1, false);                         // no model
    check({"nonsense", "#000000"}, 1, 1, false);
    check({}, 1, 1, false);
    CHECK(*color_contrast("#000000", "#ffffff") == Approx(21.));
    CHECK_FALSE(color_contrast("#00000", "#ffffff").has_value());
}
