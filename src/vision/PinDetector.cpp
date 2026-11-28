#include "vision/PinDetector.h"

#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>

namespace pdi {

namespace {

std::string toLower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

/// Centroide (momentos de orden 0 y 1) de un conjunto de puntos.
cv::Point2f centroidOf(const std::vector<cv::Point2f>& pts)
{
    cv::Point2f c(0.f, 0.f);
    if (pts.empty()) return c;
    for (const auto& p : pts) c += p;
    return c * (1.0f / static_cast<float>(pts.size()));
}

} // namespace

const char* pinMethodName(PinMethod method)
{
    switch (method) {
    case PinMethod::LeadTips: return "punta de conductor";
    case PinMethod::LegBlobs: return "pata metalica";
    case PinMethod::FootprintTemplate: return "plantilla de huella";
    case PinMethod::BoxEdgeFallback: return "borde del recuadro";
    }
    return "?";
}

PinDetector::PinDetector(const GridGeometry& grid)
    : m_grid(grid)
    , m_features(grid)
{
}

ComponentKind PinDetector::kindFromType(const std::string& typeName)
{
    const std::string t = toLower(typeName);
    if (t == "ic" || t.rfind("ic ", 0) == 0 || t.rfind("ic_", 0) == 0 || t.rfind("ic(", 0) == 0 ||
        t.find("integrad") != std::string::npos || t.find("dip") != std::string::npos) {
        return ComponentKind::DualInline;
    }
    return ComponentKind::TwoTerminal;
}

PinDetectionResult PinDetector::detect(const cv::Mat& bgr, const cv::Mat& foreground,
                                       const cv::Rect& bbox, ComponentKind kind) const
{
    if (bgr.empty() || foreground.empty() || bbox.area() <= 0) {
        return boxEdgeFallback(bbox, "imagen o mascara vacia");
    }
    return (kind == ComponentKind::DualInline) ? detectDualInline(bgr, foreground, bbox)
                                               : detectTwoTerminal(bgr, foreground, bbox);
}

PinDetectionResult PinDetector::boxEdgeFallback(const cv::Rect& bbox, const std::string& reason) const
{
    PinDetectionResult r;
    r.kind = ComponentKind::TwoTerminal;
    const float cx = bbox.x + bbox.width * 0.5f;
    const float cy = bbox.y + bbox.height * 0.5f;
    DetectedPin a, b;
    a.number = 1;
    b.number = 2;
    a.method = b.method = PinMethod::BoxEdgeFallback;
    a.confidence = b.confidence = 0.4;
    if (bbox.width >= bbox.height) {
        a.center = cv::Point2f(static_cast<float>(bbox.x), cy);
        b.center = cv::Point2f(static_cast<float>(bbox.x + bbox.width), cy);
        r.axisAngleDeg = 0.0;
    } else {
        a.center = cv::Point2f(cx, static_cast<float>(bbox.y));
        b.center = cv::Point2f(cx, static_cast<float>(bbox.y + bbox.height));
        r.axisAngleDeg = 90.0;
    }
    r.pins = {a, b};
    r.note = "respaldo por borde del recuadro: " + reason;
    return r;
}

// ---------------------------------------------------------------------
// Componentes de 2 terminales
// ---------------------------------------------------------------------
PinDetectionResult PinDetector::detectTwoTerminal(const cv::Mat& bgr, const cv::Mat& foreground,
                                                  const cv::Rect& bbox) const
{
    cv::Rect outer;
    const cv::Mat blob = m_features.dominantBlobMask(foreground, bbox, outer);
    if (blob.empty()) {
        return boxEdgeFallback(bbox, "sin blob de primer plano");
    }

    std::vector<cv::Point> nz;
    cv::findNonZero(blob, nz);
    if (nz.size() < 10) {
        return boxEdgeFallback(bbox, "blob demasiado pequeno");
    }

    std::vector<cv::Point2f> pts;
    pts.reserve(nz.size());
    for (const auto& p : nz) {
        pts.emplace_back(static_cast<float>(p.x + outer.x), static_cast<float>(p.y + outer.y));
    }

    // Eje principal por momentos de segundo orden (equivalente a PCA 2D)
    const cv::Point2f mean = centroidOf(pts);
    double cxx = 0.0, cyy = 0.0, cxy = 0.0;
    for (const auto& p : pts) {
        const double dx = p.x - mean.x, dy = p.y - mean.y;
        cxx += dx * dx;
        cyy += dy * dy;
        cxy += dx * dy;
    }
    const double nInv = 1.0 / static_cast<double>(pts.size());
    cxx *= nInv;
    cyy *= nInv;
    cxy *= nInv;
    const double half = 0.5 * (cxx + cyy);
    const double disc = std::sqrt(0.25 * (cxx - cyy) * (cxx - cyy) + cxy * cxy);
    const double l1 = half + disc, l2 = std::max(1e-6, half - disc);

    double theta = 0.5 * std::atan2(2.0 * cxy, cxx - cyy);
    bool isotropic = (l1 / l2) < 1.5;
    if (isotropic) {
        // Cuerpo casi circular sin conductores visibles: se asume la orientación
        // habitual en protoboard (a lo largo de la fila).
        theta = (bbox.width >= bbox.height) ? 0.0 : CV_PI / 2.0;
    }
    const cv::Point2f u(static_cast<float>(std::cos(theta)), static_cast<float>(std::sin(theta)));

    // Proyección sobre el eje y extremos
    std::vector<float> t(pts.size());
    float tmin = 1e9f, tmax = -1e9f;
    for (size_t i = 0; i < pts.size(); ++i) {
        t[i] = (pts[i] - mean).dot(u);
        tmin = std::min(tmin, t[i]);
        tmax = std::max(tmax, t[i]);
    }
    const double length = tmax - tmin;
    if (length < 0.8 * m_grid.minPitch()) {
        return boxEdgeFallback(bbox, "componente mas corto que un paso");
    }

    // Píxeles de cada punta -> centroide del pin
    const float tipLen = static_cast<float>(std::clamp(0.3 * m_grid.minPitch(), 2.0, length / 4.0));
    std::vector<cv::Point2f> tipA, tipB;
    for (size_t i = 0; i < pts.size(); ++i) {
        if (t[i] <= tmin + tipLen) tipA.push_back(pts[i]);
        if (t[i] >= tmax - tipLen) tipB.push_back(pts[i]);
    }

    // Confianza según presencia de conductor metálico en la punta
    const cv::Mat metal = FeatureExtractor::metalLeadMask(bgr(outer), blob);
    auto metalRatio = [&](const std::vector<cv::Point2f>& tip) {
        if (tip.empty()) return 0.0;
        int hits = 0;
        for (const auto& p : tip) {
            const int lx = static_cast<int>(p.x) - outer.x, ly = static_cast<int>(p.y) - outer.y;
            if (metal.at<uchar>(ly, lx)) ++hits;
        }
        return static_cast<double>(hits) / static_cast<double>(tip.size());
    };

    DetectedPin a, b;
    a.center = centroidOf(tipA);
    b.center = centroidOf(tipB);
    a.method = b.method = isotropic ? PinMethod::BoxEdgeFallback : PinMethod::LeadTips;
    a.confidence = isotropic ? 0.5 : (metalRatio(tipA) >= 0.3 ? 0.9 : 0.75);
    b.confidence = isotropic ? 0.5 : (metalRatio(tipB) >= 0.3 ? 0.9 : 0.75);

    // Orden estable: pin 1 a la izquierda (o arriba si el componente es vertical)
    const bool horizontal = std::abs(u.x) >= std::abs(u.y);
    if ((horizontal && a.center.x > b.center.x) || (!horizontal && a.center.y > b.center.y)) {
        std::swap(a, b);
    }
    a.number = 1;
    b.number = 2;

    PinDetectionResult r;
    r.kind = ComponentKind::TwoTerminal;
    r.axisAngleDeg = theta * 180.0 / CV_PI;
    r.pins = {a, b};
    r.note = isotropic ? "cuerpo sin conductores visibles: extremos sobre la fila"
                       : "puntas de conductor por eje principal (PCA)";
    return r;
}

// ---------------------------------------------------------------------
// Circuitos integrados DIP
// ---------------------------------------------------------------------
PinDetectionResult PinDetector::detectDualInline(const cv::Mat& bgr, const cv::Mat& foreground,
                                                 const cv::Rect& bbox) const
{
    PinDetectionResult r;
    r.kind = ComponentKind::DualInline;

    // Cuerpo del encapsulado
    cv::Rect outer;
    const cv::Mat blob = m_features.dominantBlobMask(foreground, bbox, outer);
    cv::Rect body = bbox & cv::Rect(0, 0, bgr.cols, bgr.rows);
    if (!blob.empty()) {
        cv::Rect local = cv::boundingRect(blob);
        // El encapsulado es oscuro: se acota al mayor blob oscuro para no incluir
        // cables o componentes que lo tocan.
        cv::Mat gray, dark;
        cv::cvtColor(bgr(outer), gray, cv::COLOR_BGR2GRAY);
        cv::bitwise_and(gray < 90, blob, dark);
        // Apertura: quita los bordes de agujeros (también oscuros) pegados al encapsulado
        const int k = 2 * std::max(1, static_cast<int>(std::round(0.15 * m_grid.minPitch()))) + 1;
        cv::morphologyEx(dark, dark, cv::MORPH_OPEN,
                         cv::getStructuringElement(cv::MORPH_RECT, cv::Size(k, k)));
        cv::Mat labels, stats, cents;
        const int nd = cv::connectedComponentsWithStats(dark, labels, stats, cents, 8, CV_32S);
        int bestDark = 0, bestArea = 0;
        for (int i = 1; i < nd; ++i) {
            if (stats.at<int>(i, cv::CC_STAT_AREA) > bestArea) {
                bestArea = stats.at<int>(i, cv::CC_STAT_AREA);
                bestDark = i;
            }
        }
        if (bestDark > 0 && bestArea >= 0.3 * cv::countNonZero(blob)) {
            local = cv::Rect(stats.at<int>(bestDark, cv::CC_STAT_LEFT), stats.at<int>(bestDark, cv::CC_STAT_TOP),
                             stats.at<int>(bestDark, cv::CC_STAT_WIDTH), stats.at<int>(bestDark, cv::CC_STAT_HEIGHT));
        }
        if (local.area() > 0) {
            body = cv::Rect(local.x + outer.x, local.y + outer.y, local.width, local.height);
        }
    }
    if (body.area() <= 0) {
        PinDetectionResult fb = boxEdgeFallback(bbox, "IC sin cuerpo");
        fb.kind = ComponentKind::DualInline;
        return fb;
    }

    const double px = m_grid.pitchX();
    const double py = m_grid.pitchY();
    const cv::Rect imgRect(0, 0, bgr.cols, bgr.rows);

    // --- 1) Patas metálicas visibles en franjas fuera de los bordes largos ---
    auto legCentroids = [&](const cv::Rect& band) {
        std::vector<cv::Point2f> out;
        const cv::Rect b = band & imgRect;
        if (b.area() <= 0) return out;
        cv::Mat metal = FeatureExtractor::metalLeadMask(bgr(b), foreground(b));
        cv::Mat labels, stats, cents;
        const int n = cv::connectedComponentsWithStats(metal, labels, stats, cents, 8, CV_32S);
        const double minA = 0.02 * px * py, maxA = 0.6 * px * py;
        for (int i = 1; i < n; ++i) {
            const int a = stats.at<int>(i, cv::CC_STAT_AREA);
            if (a >= minA && a <= maxA) {
                out.emplace_back(static_cast<float>(cents.at<double>(i, 0) + b.x),
                                 static_cast<float>(cents.at<double>(i, 1) + b.y));
            }
        }
        std::sort(out.begin(), out.end(), [](const auto& p, const auto& q) { return p.x < q.x; });
        return out;
    };
    const int bandH = std::max(2, static_cast<int>(std::round(0.6 * py)));
    std::vector<cv::Point2f> topPts = legCentroids(cv::Rect(body.x, body.y - bandH, body.width, bandH));
    std::vector<cv::Point2f> botPts = legCentroids(cv::Rect(body.x, body.y + body.height, body.width, bandH));

    auto spacingOk = [&](const std::vector<cv::Point2f>& v) {
        for (size_t i = 1; i < v.size(); ++i) {
            const double d = v[i].x - v[i - 1].x;
            if (d < 0.65 * px || d > 1.35 * px) return false;
        }
        return true;
    };

    PinMethod method;
    double conf;
    if (topPts.size() >= 2 && topPts.size() == botPts.size() && spacingOk(topPts) && spacingOk(botPts)) {
        method = PinMethod::LegBlobs;
        conf = 0.9;
        r.note = "patas metalicas detectadas (centroide por momentos)";
    } else {
        // --- 2) Plantilla de huella anclada a las columnas de la grilla ---
        method = PinMethod::FootprintTemplate;
        conf = 0.8;
        topPts.clear();
        botPts.clear();
        std::vector<double> xs;
        const double margin = 0.15 * px;
        for (int c = 1; c <= GridGeometry::kNumCols; ++c) {
            const double x = m_grid.colX(c);
            if (x >= body.x + margin && x <= body.x + body.width - margin) xs.push_back(x);
        }
        if (xs.size() < 2) {
            const int n = std::max(2, static_cast<int>(std::round(body.width / px)));
            const double cx = body.x + body.width * 0.5;
            xs.clear();
            for (int i = 0; i < n; ++i) xs.push_back(cx + (i - (n - 1) * 0.5) * px);
            conf = 0.6;
        }
        const double inset = std::min(0.25 * py, 0.15 * body.height);
        const float yTop = static_cast<float>(body.y + inset);
        const float yBot = static_cast<float>(body.y + body.height - inset);
        for (double x : xs) {
            topPts.emplace_back(static_cast<float>(x), yTop);
            botPts.emplace_back(static_cast<float>(x), yBot);
        }
        r.note = "plantilla DIP en pasos de 2,54 mm (patas ocultas bajo el cuerpo)";
    }

    // --- 3) Muesca / punto del pin 1: zona clara dentro del cuerpo oscuro ---
    bool notchRight = false;
    {
        // Solo el interior del cuerpo (sin el contorno) para no confundir el fondo con la muesca
        const int shrink = std::max(2, static_cast<int>(std::round(0.15 * m_grid.minPitch())));
        cv::Rect inner(body.x + shrink, body.y + shrink, body.width - 2 * shrink, body.height - 2 * shrink);
        inner &= imgRect;
        if (inner.width < 4 || inner.height < 4) inner = body & imgRect;
        cv::Mat gray;
        cv::cvtColor(bgr(inner), gray, cv::COLOR_BGR2GRAY);
        const double med = cv::mean(gray)[0];
        const int third = std::max(1, gray.cols * 3 / 10);
        cv::Mat bright = gray > (med + 40.0);
        const int left = cv::countNonZero(bright(cv::Rect(0, 0, third, gray.rows)));
        const int right = cv::countNonZero(bright(cv::Rect(gray.cols - third, 0, third, gray.rows)));
        notchRight = right > 3 && right > 1.5 * left;
    }

    // Numeración DIP (antihoraria vista desde arriba)
    const int n = static_cast<int>(topPts.size());
    std::vector<cv::Point2f> ordered;
    ordered.reserve(static_cast<size_t>(2 * n));
    if (!notchRight) {
        // Muesca a la izquierda: pin 1 abajo-izquierda, recorre abajo de izq. a der. y vuelve por arriba
        for (int i = 0; i < n; ++i) ordered.push_back(botPts[static_cast<size_t>(i)]);
        for (int i = n - 1; i >= 0; --i) ordered.push_back(topPts[static_cast<size_t>(i)]);
    } else {
        // Muesca a la derecha (rotado 180°): pin 1 arriba-derecha
        for (int i = n - 1; i >= 0; --i) ordered.push_back(topPts[static_cast<size_t>(i)]);
        for (int i = 0; i < n; ++i) ordered.push_back(botPts[static_cast<size_t>(i)]);
    }

    for (size_t i = 0; i < ordered.size(); ++i) {
        DetectedPin p;
        p.number = static_cast<int>(i) + 1;
        p.center = ordered[i];
        p.method = method;
        p.confidence = conf;
        r.pins.push_back(p);
    }
    r.axisAngleDeg = 0.0;
    r.note += std::string(" | DIP-") + std::to_string(2 * n) +
              (notchRight ? ", muesca a la derecha" : ", muesca a la izquierda");
    return r;
}

} // namespace pdi
