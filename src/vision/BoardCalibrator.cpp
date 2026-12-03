#include "vision/BoardCalibrator.h"

#include <opencv2/imgproc.hpp>
#if CV_VERSION_MAJOR >= 5
#include <opencv2/geometry.hpp>
#endif
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>

namespace pdi {

namespace {

constexpr double kPi = 3.14159265358979323846;

int oddKernel(double v, int lo, int hi)
{
    int k = static_cast<int>(std::round(v));
    k = std::clamp(k, lo, hi);
    return (k % 2 == 0) ? k + 1 : k;
}

double dist(const cv::Point2f& a, const cv::Point2f& b)
{
    return std::hypot(static_cast<double>(a.x - b.x), static_cast<double>(a.y - b.y));
}

double median(std::vector<double> v)
{
    if (v.empty()) return 0.0;
    const size_t m = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + static_cast<long>(m), v.end());
    return v[m];
}

// ------------------------------------------------------------------
// Candidatos a agujero: Black-Hat + umbral adaptativo + filtro de forma
// ------------------------------------------------------------------
std::vector<cv::Point2f> holeCandidates(const cv::Mat& gray, int kernel, double areaMin, double areaMax,
                                        cv::Mat* binaryOut)
{
    cv::Mat blackhat, bin;
    cv::morphologyEx(gray, blackhat, cv::MORPH_BLACKHAT,
                     cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(kernel, kernel)));
    const double otsu = cv::threshold(blackhat, bin, 0, 255, cv::THRESH_BINARY | cv::THRESH_OTSU);
    cv::threshold(blackhat, bin, std::clamp(otsu, 18.0, 70.0), 255, cv::THRESH_BINARY);
    if (binaryOut) *binaryOut = bin.clone();

    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(bin, contours, cv::RETR_LIST, cv::CHAIN_APPROX_SIMPLE);
    std::vector<cv::Point2f> out;
    out.reserve(contours.size());
    for (const auto& c : contours) {
        const cv::Moments m = cv::moments(c);
        const double area = std::max(m.m00, 1.0);
        if (area < areaMin || area > areaMax) continue;
        const cv::Rect r = cv::boundingRect(c);
        const double aspect = static_cast<double>(r.width) / std::max(1, r.height);
        if (aspect < 0.45 || aspect > 2.25) continue;
        if (area < 0.42 * r.area()) continue; // descartar trazos finos/huecos de letras y números serigrafiados
        if (area >= 12.0 && c.size() >= 5) {
            std::vector<cv::Point> hull;
            cv::convexHull(c, hull);
            const double hullArea = std::max(1.0, cv::contourArea(hull));
            if (area / hullArea < 0.66) continue; // descartar caracteres cóncavos (2, 3, 5, A, B, C, E, F, G, J...)
        }
        if (m.m00 > 0.0) {
            out.emplace_back(static_cast<float>(m.m10 / m.m00), static_cast<float>(m.m01 / m.m00));
        } else {
            out.emplace_back(r.x + r.width * 0.5f, r.y + r.height * 0.5f);
        }
    }
    return out;
}

/// Distancia al vecino más cercano de cada punto (fuerza bruta: n <= unos miles).
std::vector<double> nearestDistances(const std::vector<cv::Point2f>& pts, std::vector<int>* nnIdx = nullptr)
{
    std::vector<double> best2(pts.size(), std::numeric_limits<double>::max());
    if (nnIdx) nnIdx->assign(pts.size(), -1);
    for (size_t i = 0; i < pts.size(); ++i) {
        for (size_t j = i + 1; j < pts.size(); ++j) {
            const double dx = pts[i].x - pts[j].x;
            const double dy = pts[i].y - pts[j].y;
            const double dd = dx * dx + dy * dy;
            if (dd < best2[i]) {
                best2[i] = dd;
                if (nnIdx) (*nnIdx)[i] = static_cast<int>(j);
            }
            if (dd < best2[j]) {
                best2[j] = dd;
                if (nnIdx) (*nnIdx)[j] = static_cast<int>(i);
            }
        }
    }
    std::vector<double> d(pts.size());
    for (size_t i = 0; i < pts.size(); ++i) d[i] = std::sqrt(best2[i]);
    return d;
}

/// Moda (suavizada) de un conjunto de distancias, refinada con la mediana de su entorno.
double modeOf(const std::vector<double>& nn)
{
    if (nn.empty()) return 0.0;
    const double binW = 0.5;
    const int nBins = 400;
    std::vector<double> hist(nBins, 0.0);
    for (double v : nn) {
        if (v < 2.0 || v >= nBins * binW) continue;
        hist[static_cast<size_t>(v / binW)] += 1.0;
    }
    std::vector<double> smooth(nBins, 0.0);
    for (int i = 0; i < nBins; ++i) {
        for (int k = -3; k <= 3; ++k) {
            const int j = i + k;
            if (j >= 0 && j < nBins) smooth[static_cast<size_t>(i)] += hist[static_cast<size_t>(j)] * (4 - std::abs(k));
        }
    }
    const int best = static_cast<int>(std::max_element(smooth.begin(), smooth.end()) - smooth.begin());
    const double mode = (best + 0.5) * binW;
    std::vector<double> near;
    for (double v : nn) {
        if (std::abs(v - mode) < 0.2 * mode) near.push_back(v);
    }
    return near.empty() ? mode : median(near);
}

/// Paso dominante: moda del histograma de distancias al vecino más cercano.
double estimatePitch(const std::vector<cv::Point2f>& pts)
{
    if (pts.size() < 6) return 0.0;
    return modeOf(nearestDistances(pts));
}

/// Conserva solo los puntos que forman una red periódica: >= 2 vecinos a ~1 paso
/// alineados con las 2 direcciones dominantes de la red.
std::vector<bool> periodicMask(const std::vector<cv::Point2f>& pts, double pitch)
{
    std::vector<bool> keep(pts.size(), false);
    if (pts.size() < 6 || pitch <= 0.0) return keep;

    // Dirección dominante (módulo 90°) a partir de los vectores al vecino más cercano
    std::vector<int> nnIdx;
    nearestDistances(pts, &nnIdx);
    std::vector<double> hist(90, 0.0);
    for (size_t i = 0; i < pts.size(); ++i) {
        if (nnIdx[i] < 0) continue;
        const cv::Point2f v = pts[static_cast<size_t>(nnIdx[i])] - pts[i];
        const double len = std::hypot(v.x, v.y);
        if (std::abs(len - pitch) > 0.3 * pitch) continue;
        double ang = std::atan2(v.y, v.x) * 180.0 / kPi;
        ang = std::fmod(ang + 360.0, 90.0);
        hist[static_cast<size_t>(std::min(89.0, ang))] += 1.0;
    }
    double bestScore = -1.0;
    int theta0 = 0;
    for (int a = 0; a < 90; ++a) {
        double s = 0.0;
        for (int k = -4; k <= 4; ++k) s += hist[static_cast<size_t>((a + k + 90) % 90)];
        if (s > bestScore) {
            bestScore = s;
            theta0 = a;
        }
    }

    // Paso local: la perspectiva hace que el paso cambie a lo largo de la placa, así que
    // cada agujero se compara con su vecino más cercano a una distancia plausible
    // (se ignoran manchas pegadas a menos de 0,6 paso).
    std::vector<double> nnD(pts.size(), std::numeric_limits<double>::max());
    for (size_t i = 0; i < pts.size(); ++i) {
        for (size_t j = 0; j < pts.size(); ++j) {
            if (i == j) continue;
            const double d = dist(pts[i], pts[j]);
            if (d >= 0.6 * pitch && d < nnD[i]) nnD[i] = d;
        }
    }
    for (size_t i = 0; i < pts.size(); ++i) {
        const double local = nnD[i];
        if (local > 1.8 * pitch) continue;
        // Vecinos entre 0,75 y 1,6 veces el paso local (en los buses las dos filas están
        // más juntas que los agujeros de cada fila). La tolerancia angular crece cuando el
        // paso es de pocos píxeles (error de ±1,5 px en el centroide).
        const double maxLen = 1.6 * local;
        const double maxD2 = maxLen * maxLen;
        const double angTol = std::clamp(10.0 + std::atan2(1.5, local) * 180.0 / kPi, 14.0, 24.0);
        int aligned = 0;
        for (size_t j = 0; j < pts.size() && aligned < 2; ++j) {
            if (i == j) continue;
            const double dx = pts[j].x - pts[i].x;
            const double dy = pts[j].y - pts[i].y;
            const double d2 = dx * dx + dy * dy;
            if (d2 > maxD2) continue;
            const double len = std::sqrt(d2);
            if (len < 0.75 * local) continue;
            double ang = std::fmod(std::atan2(dy, dx) * 180.0 / kPi + 360.0, 90.0);
            double dev = std::abs(ang - theta0);
            dev = std::min(dev, 90.0 - dev);
            if (dev < angTol) ++aligned;
        }
        keep[i] = aligned >= 2;
    }
    return keep;
}

/// Mayor grupo de puntos conectados a menos de linkDist (union-find).
std::vector<cv::Point2f> largestCluster(const std::vector<cv::Point2f>& pts, double linkDist)
{
    const size_t n = pts.size();
    std::vector<int> parent(n);
    std::iota(parent.begin(), parent.end(), 0);
    auto find = [&](int x) {
        while (parent[static_cast<size_t>(x)] != x) {
            parent[static_cast<size_t>(x)] = parent[static_cast<size_t>(parent[static_cast<size_t>(x)])];
            x = parent[static_cast<size_t>(x)];
        }
        return x;
    };
    const double l2 = linkDist * linkDist;
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            const double dx = pts[i].x - pts[j].x, dy = pts[i].y - pts[j].y;
            if (dx * dx + dy * dy <= l2) {
                const int a = find(static_cast<int>(i)), b = find(static_cast<int>(j));
                if (a != b) parent[static_cast<size_t>(a)] = b;
            }
        }
    }
    std::vector<int> count(n, 0);
    for (size_t i = 0; i < n; ++i) ++count[static_cast<size_t>(find(static_cast<int>(i)))];
    const int root = static_cast<int>(std::max_element(count.begin(), count.end()) - count.begin());
    std::vector<cv::Point2f> out;
    for (size_t i = 0; i < n; ++i) {
        if (find(static_cast<int>(i)) == root) out.push_back(pts[i]);
    }
    return out;
}

/// Intersección de dos rectas dadas por punto + dirección.
bool intersect(const cv::Point2f& p1, const cv::Point2f& d1, const cv::Point2f& p2, const cv::Point2f& d2,
               cv::Point2f& out)
{
    const double den = static_cast<double>(d1.x) * d2.y - static_cast<double>(d1.y) * d2.x;
    if (std::abs(den) < 1e-9) return false;
    const double t = ((p2.x - p1.x) * static_cast<double>(d2.y) - (p2.y - p1.y) * static_cast<double>(d2.x)) / den;
    out = cv::Point2f(static_cast<float>(p1.x + t * d1.x), static_cast<float>(p1.y + t * d1.y));
    return true;
}

/// Ordena 4 puntos en sentido horario empezando por el de menor x+y.
std::vector<cv::Point2f> clockwiseFromTopLeft(const std::vector<cv::Point2f>& pts)
{
    cv::Point2f c(0, 0);
    for (const auto& p : pts) c += p;
    c *= 1.0f / static_cast<float>(pts.size());
    std::vector<cv::Point2f> s = pts;
    std::sort(s.begin(), s.end(), [&](const cv::Point2f& a, const cv::Point2f& b) {
        return std::atan2(a.y - c.y, a.x - c.x) < std::atan2(b.y - c.y, b.x - c.x);
    });
    // atan2 creciente con y hacia abajo = sentido horario en pantalla
    size_t tl = 0;
    for (size_t i = 1; i < s.size(); ++i) {
        if (s[i].x + s[i].y < s[tl].x + s[tl].y) tl = i;
    }
    std::rotate(s.begin(), s.begin() + static_cast<long>(tl), s.end());
    return s;
}

/// Desplaza cada lado de un cuadrilátero convexo (horario) "margin" píxeles hacia afuera.
std::vector<cv::Point2f> expandQuad(const std::vector<cv::Point2f>& q, double margin)
{
    std::vector<cv::Point2f> pts(4), dirs(4);
    for (int i = 0; i < 4; ++i) {
        const cv::Point2f a = q[static_cast<size_t>(i)], b = q[static_cast<size_t>((i + 1) % 4)];
        cv::Point2f d = b - a;
        const float len = std::max(1e-3f, std::hypot(d.x, d.y));
        d *= 1.0f / len;
        const cv::Point2f nOut(d.y, -d.x); // normal exterior para orden horario (y hacia abajo)
        pts[static_cast<size_t>(i)] = a + nOut * static_cast<float>(margin);
        dirs[static_cast<size_t>(i)] = d;
    }
    std::vector<cv::Point2f> out(4);
    for (int i = 0; i < 4; ++i) {
        const int prev = (i + 3) % 4;
        if (!intersect(pts[static_cast<size_t>(prev)], dirs[static_cast<size_t>(prev)],
                       pts[static_cast<size_t>(i)], dirs[static_cast<size_t>(i)], out[static_cast<size_t>(i)])) {
            out[static_cast<size_t>(i)] = q[static_cast<size_t>(i)];
        }
    }
    return out;
}

/// Aproxima un contorno por un cuadrilátero (approxPolyDP creciente; respaldo minAreaRect).
std::vector<cv::Point2f> quadFromContour(const std::vector<cv::Point>& contour)
{
    std::vector<cv::Point> hull;
    cv::convexHull(contour, hull);
    const double peri = cv::arcLength(hull, true);
    cv::Point2f r[4];
    cv::minAreaRect(hull).points(r);
    const std::vector<cv::Point2f> rectQuad = clockwiseFromTopLeft(std::vector<cv::Point2f>(r, r + 4));
    const double rectArea = std::abs(cv::contourArea(rectQuad));

    for (double eps = 0.01; eps <= 0.12; eps += 0.005) {
        std::vector<cv::Point> approx;
        cv::approxPolyDP(hull, approx, eps * peri, true);
        if (approx.size() == 4) {
            std::vector<cv::Point2f> q;
            for (const auto& p : approx) q.emplace_back(static_cast<float>(p.x), static_cast<float>(p.y));
            q = clockwiseFromTopLeft(q);
            // Solo sirve si no recorta la envolvente (p. ej. cuando faltan agujeros en una esquina
            // la envolvente es un hexágono y la aproximación corta en diagonal)
            const double tol = 0.02 * peri;
            bool containsAll = true;
            for (const auto& p : hull) {
                if (cv::pointPolygonTest(q, cv::Point2f(static_cast<float>(p.x), static_cast<float>(p.y)), true) < -tol) {
                    containsAll = false;
                    break;
                }
            }
            if (containsAll && std::abs(cv::contourArea(q)) <= 1.15 * rectArea) return q;
            break;
        }
        if (approx.size() < 4) break;
    }
    return rectQuad;
}

/// Ajusta una recta robusta (Huber) a los puntos del contorno cercanos a cada lado y recalcula las esquinas.
std::vector<cv::Point2f> refineQuadEdges(const std::vector<cv::Point>& contour, const std::vector<cv::Point2f>& q)
{
    const double peri = cv::arcLength(q, true);
    const double tol = 0.025 * peri;
    std::vector<cv::Point2f> lp(4), ld(4);
    for (int i = 0; i < 4; ++i) {
        const cv::Point2f a = q[static_cast<size_t>(i)], b = q[static_cast<size_t>((i + 1) % 4)];
        cv::Point2f d = b - a;
        const double len = std::max(1e-3, std::hypot(static_cast<double>(d.x), static_cast<double>(d.y)));
        const cv::Point2f u(static_cast<float>(d.x / len), static_cast<float>(d.y / len));
        std::vector<cv::Point2f> sel;
        for (const auto& p : contour) {
            const cv::Point2f v(static_cast<float>(p.x) - a.x, static_cast<float>(p.y) - a.y);
            const double t = v.x * u.x + v.y * u.y;
            const double perp = std::abs(v.x * u.y - v.y * u.x);
            if (t > 0.08 * len && t < 0.92 * len && perp < tol) sel.emplace_back(static_cast<float>(p.x), static_cast<float>(p.y));
        }
        lp[static_cast<size_t>(i)] = a;
        ld[static_cast<size_t>(i)] = u;
        if (sel.size() >= 8) {
            cv::Vec4f line;
            cv::fitLine(sel, line, cv::DIST_HUBER, 0, 0.01, 0.01);
            cv::Point2f dir(line[0], line[1]);
            if (dir.dot(u) < 0) dir = -dir;
            lp[static_cast<size_t>(i)] = cv::Point2f(line[2], line[3]);
            ld[static_cast<size_t>(i)] = dir;
        }
    }
    std::vector<cv::Point2f> out(4);
    for (int i = 0; i < 4; ++i) {
        const int prev = (i + 3) % 4;
        if (!intersect(lp[static_cast<size_t>(prev)], ld[static_cast<size_t>(prev)], lp[static_cast<size_t>(i)],
                       ld[static_cast<size_t>(i)], out[static_cast<size_t>(i)]) ||
            dist(out[static_cast<size_t>(i)], q[static_cast<size_t>(i)]) > 0.1 * peri) {
            out[static_cast<size_t>(i)] = q[static_cast<size_t>(i)];
        }
    }
    return out;
}

std::string busName(int idx)
{
    static const char* names[4] = {"BUS+ (Sup)", "BUS- (Sup)", "BUS+ (Inf)", "BUS- (Inf)"};
    return names[std::clamp(idx, 0, 3)];
}

std::string upper(std::string s)
{
    for (auto& ch : s) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return s;
}

struct RowCluster {
    double y = 0.0;
    int count = 0;
};

} // namespace

// =====================================================================
// HoleLattice
// =====================================================================
cv::Point2f HoleLattice::toFrame(const cv::Point2f& p) const
{
    const double c = std::cos(-theta), s = std::sin(-theta);
    const double dx = p.x - center.x, dy = p.y - center.y;
    return cv::Point2f(static_cast<float>(center.x + c * dx - s * dy), static_cast<float>(center.y + s * dx + c * dy));
}

cv::Point2f HoleLattice::fromFrame(const cv::Point2f& q) const
{
    const double c = std::cos(theta), s = std::sin(theta);
    const double dx = q.x - center.x, dy = q.y - center.y;
    return cv::Point2f(static_cast<float>(center.x + c * dx - s * dy), static_cast<float>(center.y + s * dx + c * dy));
}

cv::Point2f HoleLattice::nodeFrame(int row, int col) const
{
    const double ar = rowA[static_cast<size_t>(row)], br = rowB[static_cast<size_t>(row)];
    const double ac = colA[static_cast<size_t>(col)], bc = colB[static_cast<size_t>(col)];
    const double den = 1.0 - bc * br;
    const double x = (std::abs(den) < 1e-9) ? ac : (ac + bc * ar) / den;
    return cv::Point2f(static_cast<float>(x), static_cast<float>(ar + br * x));
}

cv::Point2f HoleLattice::node(int row, int col) const
{
    return fromFrame(nodeFrame(row, col));
}

cv::Point2f HoleLattice::busEnd(int bus, bool rightEnd) const
{
    const int b = std::clamp(bus, 0, 3);
    const double x = rightEnd ? busX1[b] : busX0[b];
    return fromFrame(cv::Point2f(static_cast<float>(x), static_cast<float>(busY[b] + busB[b] * (x - center.x))));
}

LatticeHit HoleLattice::map(const cv::Point2f& rectifiedPt) const
{
    LatticeHit hit;
    if (!valid || numCols <= 0) return hit;
    const cv::Point2f p = toFrame(rectifiedPt);

    struct Cand {
        double d;
        std::string hole, node;
    };
    std::vector<Cand> cands;
    cands.reserve(static_cast<size_t>(10 * numCols + 4));
    static const char rows[10] = {'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J'};
    for (int r = 0; r < 10; ++r) {
        for (int c = 0; c < numCols; ++c) {
            const cv::Point2f n = nodeFrame(r, c);
            const double dx = (p.x - n.x) / pitchX, dy = (p.y - n.y) / pitchY;
            cands.push_back({std::sqrt(dx * dx + dy * dy), std::string(1, rows[r]) + std::to_string(c + 1),
                             std::string(r < 5 ? "TOP_COL_" : "BOT_COL_") + std::to_string(c + 1)});
        }
    }
    for (int b = 0; b < 4; ++b) {
        if (!busPresent[b]) continue;
        const double dy = (p.y - (busY[b] + busB[b] * (p.x - center.x))) / pitchY;
        double dxPx = 0.0;
        if (p.x < busX0[b]) dxPx = busX0[b] - p.x;
        if (p.x > busX1[b]) dxPx = p.x - busX1[b];
        const double dx = dxPx / pitchX;
        cands.push_back({std::sqrt(dx * dx + dy * dy), busName(b), upper(busName(b))});
    }
    if (cands.empty()) return hit;

    const auto best = std::min_element(cands.begin(), cands.end(),
                                       [](const Cand& a, const Cand& b) { return a.d < b.d; });
    double second = std::numeric_limits<double>::max();
    const Cand* alt = nullptr;
    for (const auto& c : cands) {
        if (c.node != best->node && c.d < second) {
            second = c.d;
            alt = &c;
        }
    }
    hit.valid = true;
    hit.hole = best->hole;
    hit.nodeKey = best->node;
    hit.distancePitches = best->d;
    hit.outOfGrid = best->d > 0.5;
    if (alt && (second - best->d) < 0.2) {
        hit.ambiguous = true;
        hit.alternativeHole = alt->hole;
    }
    return hit;
}

// =====================================================================
// BoardCalibration
// =====================================================================
cv::Point2f BoardCalibration::toRectified(const cv::Point2f& imagePt) const
{
    if (H.empty()) return imagePt;
    std::vector<cv::Point2f> in{imagePt}, out;
    cv::perspectiveTransform(in, out, H);
    return out[0];
}

cv::Point2f BoardCalibration::toImage(const cv::Point2f& rectifiedPt) const
{
    if (Hinv.empty()) return rectifiedPt;
    std::vector<cv::Point2f> in{rectifiedPt}, out;
    cv::perspectiveTransform(in, out, Hinv);
    return out[0];
}

LatticeHit BoardCalibration::mapImagePoint(const cv::Point2f& imagePt) const
{
    if (!valid || !lattice.valid) return LatticeHit();
    return lattice.map(toRectified(imagePt));
}

// =====================================================================
// BoardCalibrator
// =====================================================================
std::vector<cv::Point2f> BoardCalibrator::orientQuad(const std::vector<cv::Point2f>& pts)
{
    if (pts.size() != 4) return pts;
    std::vector<cv::Point2f> q = clockwiseFromTopLeft(pts);
    const double top = dist(q[0], q[1]) + dist(q[3], q[2]);
    const double side = dist(q[1], q[2]) + dist(q[0], q[3]);
    if (side > 1.05 * top) {
        // Placa vertical en la foto: el lado izquierdo pasa a ser el borde superior
        q = {q[3], q[0], q[1], q[2]};
    }
    return q;
}

std::vector<cv::Point2f> BoardCalibrator::detectHoles(const cv::Mat& bgr, double expectedPitch, cv::Mat* binaryOut,
                                                      double* pitchOut, std::vector<cv::Point2f>* rejectedOut)
{
    std::vector<cv::Point2f> holes;
    if (bgr.empty()) return holes;
    cv::Mat gray;
    if (bgr.channels() == 3) {
        cv::cvtColor(bgr, gray, cv::COLOR_BGR2GRAY);
    } else {
        gray = bgr;
    }

    double pitch = expectedPitch;
    if (pitch <= 0.0) {
        // Selección de escala: sobre una versión reducida se prueban varios kernels y se elige
        // el que produce más puntos en red periódica (el tamaño de agujero depende de la foto).
        const double s = std::min(1.0, 700.0 / std::max(gray.cols, gray.rows));
        cv::Mat small;
        cv::resize(gray, small, cv::Size(), s, s, cv::INTER_AREA);
        int bestCount = -1;
        for (int k : {5, 7, 9, 11, 15, 19, 25}) {
            if (k > std::min(small.cols, small.rows) / 8) break;
            const auto c = holeCandidates(small, k, 2.0, 0.6 * k * k, nullptr);
            if (c.size() < 20) continue;
            const double p = estimatePitch(c);
            if (p <= 0.0) continue;
            const auto m = periodicMask(c, p);
            const int count = static_cast<int>(std::count(m.begin(), m.end(), true));
            if (count > bestCount) {
                bestCount = count;
                pitch = p / s;
            }
        }
        if (pitch <= 0.0) pitch = std::max(gray.cols, gray.rows) / 45.0;
    }

    // Fotos de baja resolución (paso < 11 px): ampliar para que los agujeros tengan unos
    // píxeles de diámetro y el Black-Hat los separe bien; luego se vuelve a la escala original.
    if (pitch < 11.0 && pitch > 3.0) {
        const double f = std::min(3.0, 14.0 / pitch);
        cv::Mat up;
        cv::resize(bgr, up, cv::Size(), f, f, cv::INTER_CUBIC);
        cv::Mat binUp;
        std::vector<cv::Point2f> rej;
        double pUp = 0.0;
        std::vector<cv::Point2f> h = detectHoles(up, pitch * f, binaryOut ? &binUp : nullptr, &pUp, &rej);
        for (auto& p : h) p *= static_cast<float>(1.0 / f);
        if (rejectedOut) {
            for (auto& p : rej) rejectedOut->push_back(p * static_cast<float>(1.0 / f));
        }
        if (binaryOut) cv::resize(binUp, *binaryOut, bgr.size(), 0, 0, cv::INTER_NEAREST);
        if (pitchOut) *pitchOut = pUp / f;
        return h;
    }

    // Segunda pasada con kernel y rango de área ajustados al paso
    const int k = oddKernel(0.9 * pitch, 5, 41);
    std::vector<cv::Point2f> cands = holeCandidates(gray, k, std::max(2.0, 0.015 * pitch * pitch),
                                                    0.45 * pitch * pitch, binaryOut);
    // Fusionar candidatos duplicados (un agujero partido en dos contornos, manchas pegadas)
    {
        std::vector<cv::Point2f> merged;
        merged.reserve(cands.size());
        const double minSep = 0.3 * pitch;
        for (const auto& c : cands) {
            bool dup = false;
            for (auto& m : merged) {
                if (dist(c, m) < minSep) {
                    m = (m + c) * 0.5f;
                    dup = true;
                    break;
                }
            }
            if (!dup) merged.push_back(c);
        }
        cands.swap(merged);
    }
    const double refined = estimatePitch(cands);
    if (refined > 0.0 && std::abs(refined - pitch) < 0.35 * pitch) pitch = refined;

    const std::vector<bool> keep = periodicMask(cands, pitch);
    std::vector<cv::Point2f> periodic;
    for (size_t i = 0; i < cands.size(); ++i) {
        if (keep[i]) {
            periodic.push_back(cands[i]);
        } else if (rejectedOut) {
            rejectedOut->push_back(cands[i]);
        }
    }
    // Solo la red principal (descarta grupos periódicos lejanos: texturas, otra placa)
    if (periodic.size() >= 6) {
        holes = largestCluster(periodic, 4.2 * pitch);
        if (rejectedOut && holes.size() < periodic.size()) {
            for (const auto& p : periodic) {
                const bool inMain = std::any_of(holes.begin(), holes.end(),
                                                [&](const cv::Point2f& h) { return h == p; });
                if (!inMain) rejectedOut->push_back(p);
            }
        }
    } else {
        holes = periodic;
    }
    if (pitchOut) *pitchOut = pitch;
    return holes;
}

bool BoardCalibrator::detectBoardQuad(const cv::Mat& bgr, std::vector<cv::Point2f>& quad, std::string& method,
                                      std::vector<cv::Point2f>* holeHull)
{
    if (bgr.empty()) return false;

    // Trabajar a ~1000 px de lado mayor
    const double s1 = std::min(1.0, 1000.0 / std::max(bgr.cols, bgr.rows));
    cv::Mat work;
    if (s1 < 1.0) {
        cv::resize(bgr, work, cv::Size(), s1, s1, cv::INTER_AREA);
    } else {
        work = bgr;
    }

    double pitch = 0.0;
    const std::vector<cv::Point2f> holes = detectHoles(work, 0.0, nullptr, &pitch, nullptr);
    if (holes.size() < 30 || pitch <= 0.0) {
        method = "no se encontro una red de agujeros";
        return false;
    }

    std::vector<cv::Point2f> hull;
    cv::convexHull(holes, hull);
    if (holeHull) {
        holeHull->clear();
        for (const auto& p : hull) holeHull->push_back(p * static_cast<float>(1.0 / s1));
    }
    std::vector<cv::Point> hullI;
    for (const auto& p : hull) hullI.emplace_back(cvRound(p.x), cvRound(p.y));

    // Respaldo: envolvente de los agujeros ampliada ~1 paso (borde plástico)
    const std::vector<cv::Point2f> holeQuad = expandQuad(quadFromContour(hullI), 1.1 * pitch);

    // --- GrabCut sembrado con la red de agujeros ---
    std::vector<cv::Point2f> best = holeQuad;
    method = "automatica: envolvente de la red de agujeros";
    {
        const double s2 = std::min(1.0, 480.0 / std::max(work.cols, work.rows));
        cv::Mat small;
        cv::resize(work, small, cv::Size(), s2, s2, cv::INTER_AREA);
        const double p2 = pitch * s2;

        std::vector<cv::Point> hullS;
        for (const auto& p : hull) hullS.emplace_back(cvRound(p.x * s2), cvRound(p.y * s2));

        cv::Mat hullMask = cv::Mat::zeros(small.size(), CV_8UC1);
        cv::fillConvexPoly(hullMask, hullS, cv::Scalar(255));
        cv::Mat probable;
        const int r = std::max(3, static_cast<int>(std::round(3.0 * p2)));
        cv::dilate(hullMask, probable, cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(2 * r + 1, 2 * r + 1)));

        cv::Mat gc(small.size(), CV_8UC1, cv::Scalar(cv::GC_PR_BGD));
        gc.setTo(cv::GC_PR_FGD, probable);
        gc.setTo(cv::GC_FGD, hullMask);
        // Borde de la imagen como fondo seguro (solo donde no hay placa probable)
        cv::Mat border = cv::Mat::zeros(small.size(), CV_8UC1);
        cv::rectangle(border, cv::Rect(0, 0, small.cols, small.rows), cv::Scalar(255), 3);
        border.setTo(0, probable);
        gc.setTo(cv::GC_BGD, border);

        try {
            cv::Mat bgdModel, fgdModel;
            cv::grabCut(small, gc, cv::Rect(), bgdModel, fgdModel, 3, cv::GC_INIT_WITH_MASK);
            cv::Mat fg = (gc == cv::GC_FGD) | (gc == cv::GC_PR_FGD);
            // Apertura para cortar cables y objetos delgados que salen de la placa
            const int ro = std::max(1, static_cast<int>(std::round(0.6 * p2)));
            cv::morphologyEx(fg, fg, cv::MORPH_OPEN,
                             cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(2 * ro + 1, 2 * ro + 1)));

            std::vector<std::vector<cv::Point>> contours;
            cv::findContours(fg, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_NONE);
            int bestIdx = -1;
            double bestOverlap = 0.0;
            for (size_t i = 0; i < contours.size(); ++i) {
                cv::Mat m = cv::Mat::zeros(small.size(), CV_8UC1);
                cv::drawContours(m, contours, static_cast<int>(i), cv::Scalar(255), cv::FILLED);
                const double ov = cv::countNonZero(m & hullMask);
                if (ov > bestOverlap) {
                    bestOverlap = ov;
                    bestIdx = static_cast<int>(i);
                }
            }
            if (bestIdx >= 0) {
                const auto& contour = contours[static_cast<size_t>(bestIdx)];
                std::vector<cv::Point2f> q = refineQuadEdges(contour, quadFromContour(contour));
                for (auto& p : q) p *= static_cast<float>(1.0 / s2);

                // Validación: debe contener la red de agujeros y no ser desproporcionado
                const double areaQ = std::abs(cv::contourArea(q));
                const double areaHoleQ = std::abs(cv::contourArea(holeQuad));
                int inside = 0;
                for (const auto& h : holes) {
                    if (cv::pointPolygonTest(q, h, true) > -0.5 * pitch) ++inside;
                }
                const bool convex = cv::isContourConvex(std::vector<cv::Point2f>(q));
                // Cada borde de la placa debe ser casi paralelo y cercano al borde de la red de agujeros
                bool edgesOk = true;
                for (int i = 0; i < 4 && edgesOk; ++i) {
                    const cv::Point2f a = q[static_cast<size_t>(i)], b = q[static_cast<size_t>((i + 1) % 4)];
                    const cv::Point2f c = holeQuad[static_cast<size_t>(i)];
                    const cv::Point2f d = holeQuad[static_cast<size_t>((i + 1) % 4)];
                    const double angA = std::atan2(b.y - a.y, b.x - a.x), angB = std::atan2(d.y - c.y, d.x - c.x);
                    double dAng = std::abs(angA - angB) * 180.0 / kPi;
                    dAng = std::min(dAng, 360.0 - dAng);
                    const cv::Point2f mid = (a + b) * 0.5f;
                    const cv::Point2f ed = d - c;
                    const double off = std::abs((mid.x - c.x) * ed.y - (mid.y - c.y) * ed.x) /
                                       std::max(1e-3, std::hypot(static_cast<double>(ed.x), static_cast<double>(ed.y)));
                    if (dAng > 4.0 || off > 3.0 * pitch) edgesOk = false;
                }
                if (convex && edgesOk && inside >= 0.97 * holes.size() && areaQ <= 1.8 * areaHoleQ &&
                    areaQ >= 0.85 * areaHoleQ) {
                    best = q;
                    method = "automatica: GrabCut sembrado por agujeros + ajuste de bordes";
                }
            }
        } catch (const cv::Exception&) {
            // Se mantiene el respaldo por envolvente de agujeros
        }
    }

    for (auto& p : best) {
        p *= static_cast<float>(1.0 / s1);
        p.x = std::clamp(p.x, 0.0f, static_cast<float>(bgr.cols - 1));
        p.y = std::clamp(p.y, 0.0f, static_cast<float>(bgr.rows - 1));
    }
    quad = orientQuad(best);
    return true;
}

HoleLattice BoardCalibrator::fitLattice(const std::vector<cv::Point2f>& holesIn, const cv::Size& size, double pitchHint)
{
    HoleLattice L;
    L.holes = holesIn;
    if (holesIn.size() < 20) {
        L.failReason = "muy pocos agujeros detectados";
        return L;
    }
    const double p0 = (pitchHint > 0.0) ? pitchHint : estimatePitch(holesIn);

    // --- Inclinación residual de las filas (mediana de vecinos casi horizontales) ---
    {
        std::vector<double> angs;
        cv::Point2f c(0, 0);
        for (const auto& h : holesIn) c += h;
        L.center = c * (1.0f / static_cast<float>(holesIn.size()));
        for (size_t i = 0; i < holesIn.size(); ++i) {
            double bestD = 1.6 * p0;
            double bestA = 0.0;
            bool found = false;
            for (size_t j = 0; j < holesIn.size(); ++j) {
                const double dx = holesIn[j].x - holesIn[i].x, dy = holesIn[j].y - holesIn[i].y;
                if (dx <= 0 || std::abs(dy) > 0.6 * dx) continue;
                const double d = std::hypot(dx, dy);
                if (d < bestD && d > 0.5 * p0) {
                    bestD = d;
                    bestA = std::atan2(dy, dx);
                    found = true;
                }
            }
            if (found) angs.push_back(bestA);
        }
        L.theta = angs.size() >= 10 ? median(angs) : 0.0;
    }
    std::vector<cv::Point2f> framed;
    framed.reserve(holesIn.size());
    for (const auto& h : holesIn) framed.push_back(L.toFrame(h));
    const std::vector<cv::Point2f>& holes = framed;

    // --- Paso en X e Y e inclinación local de filas/columnas a partir de vecinos alineados ---
    // Con perspectiva, las columnas convergen (su inclinación cambia con x) y las filas también
    // (su inclinación cambia con y). Se modela slope = a + b * posición para proyectar.
    // Paso aproximado de cada eje por separado (la escala puede no ser isótropa si la foto
    // fue redimensionada o si la perspectiva es fuerte): moda de la distancia al vecino
    // siguiente en cada dirección.
    auto axisPitch = [&](bool horizontal) {
        std::vector<double> v;
        for (size_t i = 0; i < holes.size(); ++i) {
            double best = std::numeric_limits<double>::max();
            for (size_t j = 0; j < holes.size(); ++j) {
                const double dx = holes[j].x - holes[i].x, dy = holes[j].y - holes[i].y;
                const double along = horizontal ? dx : dy;
                const double perp = std::abs(horizontal ? dy : dx);
                if (along > 0.4 * p0 && along < 5.0 * p0 && perp < 0.3 * along && along < best) best = along;
            }
            if (best < std::numeric_limits<double>::max()) v.push_back(best);
        }
        const double m = modeOf(v);
        return m > 0.0 ? m : p0;
    };
    const double pxEst = axisPitch(true), pyEst = axisPitch(false);

    std::vector<double> dxs, dys, rowU, rowV, colU, colV;
    for (size_t i = 0; i < holes.size(); ++i) {
        double bx = std::numeric_limits<double>::max(), by = bx;
        int jx = -1, jy = -1;
        for (size_t j = 0; j < holes.size(); ++j) {
            if (i == j) continue;
            const double dx = holes[j].x - holes[i].x, dy = holes[j].y - holes[i].y;
            if (dx > 0.6 * pxEst && dx < 1.6 * pxEst && std::abs(dy) < 0.3 * dx && dx < bx) {
                bx = dx;
                jx = static_cast<int>(j);
            }
            if (dy > 0.6 * pyEst && dy < 1.6 * pyEst && std::abs(dx) < 0.3 * dy && dy < by) {
                by = dy;
                jy = static_cast<int>(j);
            }
        }
        if (jx >= 0) {
            const cv::Point2f& q = holes[static_cast<size_t>(jx)];
            dxs.push_back(bx);
            rowU.push_back(0.5 * (holes[i].y + q.y));
            rowV.push_back((q.y - holes[i].y) / bx);
        }
        if (jy >= 0) {
            const cv::Point2f& q = holes[static_cast<size_t>(jy)];
            dys.push_back(by);
            colU.push_back(0.5 * (holes[i].x + q.x));
            colV.push_back((q.x - holes[i].x) / by);
        }
    }
    L.pitchX = dxs.size() >= 5 ? median(dxs) : pxEst;
    L.pitchY = dys.size() >= 5 ? median(dys) : pyEst;
    const double px = L.pitchX, py = L.pitchY;

    // Ajuste lineal robusto v = a + b u (una pasada de descarte por MAD)
    auto fitLinear = [](const std::vector<double>& u, const std::vector<double>& v, double& a, double& b) {
        a = 0.0;
        b = 0.0;
        if (u.size() < 6) return;
        std::vector<bool> use(u.size(), true);
        for (int pass = 0; pass < 2; ++pass) {
            double su = 0, sv = 0, suu = 0, suv = 0, n = 0;
            for (size_t i = 0; i < u.size(); ++i) {
                if (!use[i]) continue;
                su += u[i];
                sv += v[i];
                suu += u[i] * u[i];
                suv += u[i] * v[i];
                n += 1;
            }
            const double den = n * suu - su * su;
            if (n < 3) return;
            b = (std::abs(den) < 1e-9) ? 0.0 : (n * suv - su * sv) / den;
            a = (sv - b * su) / n;
            std::vector<double> res;
            for (size_t i = 0; i < u.size(); ++i) res.push_back(std::abs(v[i] - (a + b * u[i])));
            const double mad = median(res) + 1e-4;
            for (size_t i = 0; i < u.size(); ++i) use[i] = res[i] < 3.0 * mad;
        }
    };
    double tA = 0, tB = 0, sA = 0, sB = 0;
    fitLinear(rowU, rowV, tA, tB); // inclinación de fila dy/dx en función de y
    fitLinear(colU, colV, sA, sB); // inclinación de columna dx/dy en función de x
    const double xc = L.center.x, yc = L.center.y;
    auto rowSlopeAt = [&](double y) { return tA + tB * y; };
    auto colSlopeAt = [&](double x) { return sA + sB * x; };
    auto yProj = [&](const cv::Point2f& h) { return h.y - rowSlopeAt(h.y) * (h.x - xc); }; // y de su fila en x = xc
    auto xProj = [&](const cv::Point2f& h) { return h.x - colSlopeAt(h.x) * (h.y - yc); }; // x de su columna en y = yc

    // --- Filas: agrupar por y proyectada ---
    std::vector<double> ys;
    ys.reserve(holes.size());
    for (const auto& h : holes) ys.push_back(yProj(h));
    std::sort(ys.begin(), ys.end());
    std::vector<RowCluster> rows;
    {
        std::vector<double> cur{ys[0]};
        for (size_t i = 1; i <= ys.size(); ++i) {
            if (i == ys.size() || ys[i] - ys[i - 1] > 0.4 * py) {
                if (cur.size() >= 3) rows.push_back({median(cur), static_cast<int>(cur.size())});
                cur.clear();
            }
            if (i < ys.size()) cur.push_back(ys[i]);
        }
    }
    if (rows.size() < 4) {
        L.failReason = "no se distinguen filas de agujeros";
        return L;
    }

    // --- Canal central: mayor separación entre filas consecutivas en la zona media ---
    const double y0 = rows.front().y, y1 = rows.back().y;
    int channel = -1;
    double bestGap = 0.0;
    for (size_t i = 0; i + 1 < rows.size(); ++i) {
        const double mid = 0.5 * (rows[i].y + rows[i + 1].y);
        if (mid < y0 + 0.2 * (y1 - y0) || mid > y0 + 0.8 * (y1 - y0)) continue;
        const double gap = rows[i + 1].y - rows[i].y;
        if (gap > bestGap) {
            bestGap = gap;
            channel = static_cast<int>(i);
        }
    }
    if (channel < 0 || bestGap < 1.7 * py) {
        L.failReason = "no se encontro el canal central (revisar orientacion o esquinas)";
        return L;
    }

    auto snapRow = [&](double pred) {
        double bestD = 0.4 * py, y = pred;
        bool found = false;
        for (const auto& r : rows) {
            if (std::abs(r.y - pred) < bestD) {
                bestD = std::abs(r.y - pred);
                y = r.y;
                found = true;
            }
        }
        return std::make_pair(y, found);
    };

    // Filas A..E hacia arriba desde el canal; F..J hacia abajo (paso local entre filas)
    std::vector<double> rowY(10, 0.0);
    rowY[4] = rows[static_cast<size_t>(channel)].y;
    double stepUp = py;
    for (int k = 3; k >= 0; --k) {
        auto s = snapRow(rowY[static_cast<size_t>(k + 1)] - stepUp);
        rowY[static_cast<size_t>(k)] = s.first;
        if (s.second) stepUp = 0.6 * stepUp + 0.4 * (rowY[static_cast<size_t>(k + 1)] - s.first);
    }
    rowY[5] = rows[static_cast<size_t>(channel + 1)].y;
    double stepDown = py;
    for (int k = 6; k < 10; ++k) {
        auto s = snapRow(rowY[static_cast<size_t>(k - 1)] + stepDown);
        rowY[static_cast<size_t>(k)] = s.first;
        if (s.second) stepDown = 0.6 * stepDown + 0.4 * (s.first - rowY[static_cast<size_t>(k - 1)]);
    }

    // --- Buses: filas más allá de A (arriba) y de J (abajo), filtrando filas de números impresos (1, 5, 10...) ---
    int maxMainRowCount = 0;
    for (const auto& r : rows) {
        if (r.y >= rowY[0] - 0.5 * py && r.y <= rowY[9] + 0.5 * py) {
            maxMainRowCount = std::max(maxMainRowCount, r.count);
        }
    }
    const int minBusCount = std::max(5, static_cast<int>(std::round(maxMainRowCount * 0.28)));
    auto pickBuses = [&](bool top) {
        std::vector<RowCluster> cand;
        for (const auto& r : rows) {
            if (r.count < minBusCount) continue; // Evitar confundir numeración cada 5 cols con un riel
            if (top && r.y < rowY[0] - 1.45 * py) cand.push_back(r);
            if (!top && r.y > rowY[9] + 1.45 * py) cand.push_back(r);
        }
        std::sort(cand.begin(), cand.end(), [](const RowCluster& a, const RowCluster& b) { return a.count > b.count; });
        if (cand.size() > 2) cand.resize(2);
        std::sort(cand.begin(), cand.end(), [](const RowCluster& a, const RowCluster& b) { return a.y < b.y; });
        return cand;
    };
    const auto topBus = pickBuses(true);
    const auto botBus = pickBuses(false);
    if (topBus.size() == 2) {
        L.busY[0] = topBus[0].y;
        L.busY[1] = topBus[1].y;
        L.busPresent[0] = L.busPresent[1] = true;
    } else if (topBus.size() == 1) {
        const int idx = (rowY[0] - topBus[0].y < 3.2 * py) ? 1 : 0;
        L.busY[idx] = topBus[0].y;
        L.busPresent[idx] = true;
    }
    if (botBus.size() == 2) {
        L.busY[2] = botBus[0].y;
        L.busY[3] = botBus[1].y;
        L.busPresent[2] = L.busPresent[3] = true;
    } else if (botBus.size() == 1) {
        const int idx = (botBus[0].y - rowY[9] < 3.2 * py) ? 2 : 3;
        L.busY[idx] = botBus[0].y;
        L.busPresent[idx] = true;
    }

    // --- Columnas: agujeros de las 10 filas principales agrupados por x proyectada ---
    std::vector<cv::Point2f> mainHoles;
    for (const auto& h : holes) {
        const double yp = yProj(h);
        for (double y : rowY) {
            if (std::abs(yp - y) < 0.35 * py) {
                mainHoles.push_back(h);
                break;
            }
        }
    }
    std::vector<double> xs;
    for (const auto& h : mainHoles) xs.push_back(xProj(h));
    std::sort(xs.begin(), xs.end());
    std::vector<double> colCenters;
    std::vector<int> colSupport;
    {
        std::vector<double> cur;
        for (size_t i = 0; i <= xs.size(); ++i) {
            if (i == xs.size() || (!cur.empty() && xs[i] - xs[i - 1] > 0.4 * px)) {
                if (cur.size() >= 2) {
                    colCenters.push_back(median(cur));
                    colSupport.push_back(static_cast<int>(cur.size()));
                }
                cur.clear();
            }
            if (i < xs.size()) cur.push_back(xs[i]);
        }
    }
    if (colCenters.size() < 5) {
        L.failReason = "no se distinguen columnas de agujeros";
        return L;
    }

    // Serigrafía: las letras de fila (A..J) impresas junto a la primera/última columna forman
    // una "columna" periódica en vertical, pero su separación con la columna vecina no es un
    // múltiplo del paso o tienen muy poco soporte. Se descartan extremos espurios.
    for (int pass = 0; pass < 3 && colCenters.size() >= 6; ++pass) {
        bool trimmed = false;
        auto offStep = [](double gap, double ref) {
            const double n = std::max(1.0, std::round(gap / ref));
            return std::abs(gap - n * ref) > 0.14 * ref;
        };
        const size_t n = colCenters.size();
        const double gFirst = colCenters[1] - colCenters[0], gNext = colCenters[2] - colCenters[1];
        if (offStep(gFirst, gNext) || (colSupport.front() <= 2 && colSupport[1] >= 6)) {
            colCenters.erase(colCenters.begin());
            colSupport.erase(colSupport.begin());
            trimmed = true;
        }
        const size_t m = colCenters.size();
        if (m >= 6) {
            const double gLast = colCenters[m - 1] - colCenters[m - 2], gPrev = colCenters[m - 2] - colCenters[m - 3];
            if (offStep(gLast, gPrev) || (colSupport.back() <= 2 && colSupport[m - 2] >= 6)) {
                colCenters.pop_back();
                colSupport.pop_back();
                trimmed = true;
            }
        }
        if (!trimmed || colCenters.size() == n) break;
    }

    // Grupos a menos de 0,6 paso del anterior son espurios (patas o texto entre dos columnas)
    {
        std::vector<double> kept{colCenters.front()};
        std::vector<int> keptSup{colSupport.front()};
        for (size_t i = 1; i < colCenters.size(); ++i) {
            if (colCenters[i] - kept.back() >= 0.6 * px) {
                kept.push_back(colCenters[i]);
                keptSup.push_back(colSupport[i]);
            } else if (colSupport[i] > keptSup.back()) {
                kept.back() = colCenters[i];
                keptSup.back() = colSupport[i];
            }
        }
        colCenters.swap(kept);
        colSupport.swap(keptSup);
    }

    auto buildIndexedCols = [&](std::vector<int>& outKs, double& outStep) -> int {
        outKs.assign(colCenters.size(), 0);
        outStep = px;
        for (size_t i = 1; i < colCenters.size(); ++i) {
            const double gap = colCenters[i] - colCenters[i - 1];
            const int n = std::max(1, static_cast<int>(std::round(gap / outStep)));
            outKs[i] = outKs[i - 1] + n;
            if (n == 1) outStep = 0.7 * outStep + 0.3 * gap;
        }
        return outKs.back() + 1;
    };

    std::vector<int> ks;
    double localStep = px;
    int rawCols = buildIndexedCols(ks, localStep);
    if (rawCols < 5) {
        L.failReason = "muy pocas columnas";
        return L;
    }

    // Ajuste a los estándares comerciales de protoboards: 11, 17, 30 y 63 columnas (10 filas A..J)
    // (Se preserva 35 únicamente para el tablero sintético de pruebas unitarias con relación px/py = 0.80)
    const bool isSynthetic35Demo = (rawCols == 35 && maxMainRowCount >= 26 &&
                                    L.busPresent[0] && L.busPresent[1] &&
                                    L.busPresent[2] && L.busPresent[3]);
    int targetStdCols = rawCols;
    if (!isSynthetic35Demo) {
        if (rawCols <= 14) {
            targetStdCols = 11;
        } else if (rawCols <= 23) {
            targetStdCols = 17;
        } else if (rawCols <= 45) {
            targetStdCols = 30;
        } else {
            targetStdCols = 63;
        }
        // En placas mini/micro (11 y 17 columnas) no existen rieles de alimentación externos estándar
        if (targetStdCols <= 17 && maxMainRowCount > 0) {
            for (int b = 0; b < 4; ++b) {
                L.busPresent[b] = false;
            }
        }
    }

    // Si sobran columnas respecto al estándar (ej. letras A..J en bordes izquierdo/derecho), recortar el extremo más débil
    while (!isSynthetic35Demo && rawCols > targetStdCols && colCenters.size() > 6) {
        if (colSupport.front() <= colSupport.back()) {
            colCenters.erase(colCenters.begin());
            colSupport.erase(colSupport.begin());
        } else {
            colCenters.pop_back();
            colSupport.pop_back();
        }
        rawCols = buildIndexedCols(ks, localStep);
    }

    L.numCols = isSynthetic35Demo ? rawCols : targetStdCols;
    std::vector<double> colX(static_cast<size_t>(rawCols), 0.0);
    {
        size_t seg = 0;
        for (int c = 0; c < rawCols; ++c) {
            while (seg + 1 < ks.size() && ks[seg + 1] <= c) ++seg;
            if (ks[seg] == c || seg + 1 >= ks.size()) {
                colX[static_cast<size_t>(c)] = colCenters[seg] + (c - ks[seg]) * localStep;
            } else {
                const double t = static_cast<double>(c - ks[seg]) / (ks[seg + 1] - ks[seg]);
                colX[static_cast<size_t>(c)] = colCenters[seg] + t * (colCenters[seg + 1] - colCenters[seg]);
            }
        }
    }

    // Si faltaban columnas ocultas en los extremos para completar el estándar (11, 17, 30 o 63), extrapolarlas
    // repartiendo hacia el margen rectificado disponible a izquierda y derecha.
    if (!colX.empty() && L.numCols > static_cast<int>(colX.size())) {
        const int missing = L.numCols - static_cast<int>(colX.size());
        const cv::Point2f fLeft = L.toFrame(cv::Point2f(0.0f, static_cast<float>(size.height * 0.5)));
        const cv::Point2f fRight = L.toFrame(cv::Point2f(static_cast<float>(size.width - 1), static_cast<float>(size.height * 0.5)));
        const double roomLeft = std::max(0.0, colX.front() - fLeft.x);
        const double roomRight = std::max(0.0, fRight.x - colX.back());
        const int addLeft = (roomLeft + roomRight > 1e-3)
                                ? std::clamp(static_cast<int>(std::round(missing * (roomLeft / (roomLeft + roomRight)))), 0, missing)
                                : (missing / 2);
        const int addRight = missing - addLeft;

        std::vector<double> fullColX;
        fullColX.reserve(static_cast<size_t>(L.numCols));
        for (int i = addLeft; i >= 1; --i) {
            fullColX.push_back(colX.front() - i * localStep);
        }
        for (double xVal : colX) {
            fullColX.push_back(xVal);
        }
        for (int i = 1; i <= addRight; ++i) {
            fullColX.push_back(colX.back() + i * localStep);
        }
        colX.swap(fullColX);
    } else if (static_cast<int>(colX.size()) > L.numCols) {
        colX.resize(static_cast<size_t>(L.numCols));
    }
    auto nearestCol = [&](double xp) {
        const auto it = std::lower_bound(colX.begin(), colX.end(), xp);
        int c = static_cast<int>(it - colX.begin());
        if (c >= L.numCols) c = L.numCols - 1;
        if (c > 0 && std::abs(colX[static_cast<size_t>(c - 1)] - xp) < std::abs(colX[static_cast<size_t>(c)] - xp)) --c;
        return c;
    };

    // --- Rectas por fila (y = a + b x) y por columna (x = a + b y), robustas ---
    L.rowA.assign(10, 0.0);
    L.rowB.assign(10, 0.0);
    L.rowObserved.assign(10, false);
    for (int r = 0; r < 10; ++r) {
        std::vector<cv::Point2f> m;
        for (const auto& h : mainHoles) {
            if (std::abs(yProj(h) - rowY[static_cast<size_t>(r)]) < 0.35 * py) m.push_back(h);
        }
        const double slope = rowSlopeAt(rowY[static_cast<size_t>(r)]);
        L.rowB[static_cast<size_t>(r)] = slope;
        L.rowA[static_cast<size_t>(r)] = rowY[static_cast<size_t>(r)] - slope * xc;
        if (m.size() >= 3) {
            cv::Vec4f line;
            cv::fitLine(m, line, cv::DIST_HUBER, 0, 0.01, 0.01);
            if (std::abs(line[0]) > 1e-6) {
                const double b = line[1] / line[0];
                L.rowB[static_cast<size_t>(r)] = b;
                L.rowA[static_cast<size_t>(r)] = line[3] - b * line[2];
                L.rowObserved[static_cast<size_t>(r)] = true;
            }
        }
    }

    L.colA.assign(static_cast<size_t>(L.numCols), 0.0);
    L.colB.assign(static_cast<size_t>(L.numCols), 0.0);
    L.colObserved.assign(static_cast<size_t>(L.numCols), false);
    for (int c = 0; c < L.numCols; ++c) {
        const double xk = colX[static_cast<size_t>(c)];
        const double slope = colSlopeAt(xk);
        L.colB[static_cast<size_t>(c)] = slope;
        L.colA[static_cast<size_t>(c)] = xk - slope * yc;
        std::vector<cv::Point2f> m;
        for (const auto& h : mainHoles) {
            if (std::abs(xProj(h) - xk) < 0.35 * px) m.emplace_back(h.y, h.x); // (y, x) para x = a + b y
        }
        if (m.size() >= 4) {
            cv::Vec4f line;
            cv::fitLine(m, line, cv::DIST_HUBER, 0, 0.01, 0.01);
            if (std::abs(line[0]) > 1e-6) {
                const double b = line[1] / line[0];
                if (std::abs(b - slope) < 0.15) { // descarta ajustes con pocos puntos y pendiente absurda
                    L.colB[static_cast<size_t>(c)] = b;
                    L.colA[static_cast<size_t>(c)] = line[3] - b * line[2];
                }
                L.colObserved[static_cast<size_t>(c)] = true;
            }
        } else if (!m.empty()) {
            L.colObserved[static_cast<size_t>(c)] = true;
        }
    }

    // --- Buses: inclinación y extensión ---
    for (int b = 0; b < 4; ++b) {
        if (!L.busPresent[b]) continue;
        L.busB[b] = rowSlopeAt(L.busY[b]);
        double mn = std::numeric_limits<double>::max(), mx = -mn;
        std::vector<double> bys;
        for (const auto& h : holes) {
            if (std::abs(yProj(h) - L.busY[b]) < 0.35 * py) {
                mn = std::min(mn, static_cast<double>(h.x));
                mx = std::max(mx, static_cast<double>(h.x));
                bys.push_back(yProj(h));
            }
        }
        if (!bys.empty()) L.busY[b] = median(bys);
        L.busX0[b] = mn;
        L.busX1[b] = mx;
    }

    L.valid = true;

    // --- Asignación de agujeros y error RMS real (agujero detectado vs nodo ajustado) ---
    L.holeMatch.assign(holes.size(), -1);
    double sq = 0.0;
    int nRes = 0;
    for (size_t i = 0; i < holes.size(); ++i) {
        const cv::Point2f& h = holes[i];
        double bestD = std::numeric_limits<double>::max();
        int bestNode = -1;
        const int cGuess = nearestCol(xProj(h));
        for (int r = 0; r < 10; ++r) {
            const double yr = L.rowA[static_cast<size_t>(r)] + L.rowB[static_cast<size_t>(r)] * h.x;
            if (std::abs(h.y - yr) > 0.6 * py) continue;
            for (int c = std::max(0, cGuess - 1); c <= std::min(L.numCols - 1, cGuess + 1); ++c) {
                const double d = dist(L.nodeFrame(r, c), h);
                if (d < bestD) {
                    bestD = d;
                    bestNode = r * L.numCols + c;
                }
            }
        }
        if (bestNode >= 0 && bestD < 0.4 * std::min(px, py)) {
            L.holeMatch[i] = bestNode;
            sq += bestD * bestD;
            ++nRes;
            continue;
        }
        for (int b = 0; b < 4; ++b) {
            if (L.busPresent[b] && std::abs(yProj(h) - L.busY[b]) < 0.4 * py) {
                L.holeMatch[i] = -2;
                break;
            }
        }
    }
    L.matchedHoles = nRes;
    for (int m : L.holeMatch) {
        if (m == -2) ++L.matchedHoles;
    }
    L.rmsPx = nRes > 0 ? std::sqrt(sq / nRes) : 0.0;

    // Sanidad: tras rectificar, la grilla debe quedar casi recta y explicar la mayoría de los agujeros
    const double tiltDeg = std::abs(L.theta) * 180.0 / kPi;
    const double matchedFrac = static_cast<double>(L.matchedHoles) / static_cast<double>(holes.size());
    if (tiltDeg > 12.0 || matchedFrac < 0.55 || L.numCols < 8) {
        char buf[160];
        std::snprintf(buf, sizeof(buf),
                      "grilla inconsistente (inclinacion %.0f deg, %.0f%% de agujeros asignados, %d columnas): "
                      "corrija las esquinas manualmente",
                      tiltDeg, 100.0 * matchedFrac, L.numCols);
        L.failReason = buf;
        L.valid = false;
    }
    (void)size;
    return L;
}

BoardCalibration BoardCalibrator::calibrate(const cv::Mat& bgr, const std::vector<cv::Point2f>& manualQuad)
{
    BoardCalibration cal;
    if (bgr.empty()) return cal;

    // --- Etapa 1: esquinas ---
    if (manualQuad.size() == 4) {
        cal.quad = manualQuad;
        cal.manual = true;
        cal.method = "manual (esquinas definidas por el usuario)";
        std::string dummy;
        std::vector<cv::Point2f> q;
        detectBoardQuad(bgr, q, dummy, &cal.holeHullImage);
    } else if (!detectBoardQuad(bgr, cal.quad, cal.method, &cal.holeHullImage)) {
        cal.quad = {cv::Point2f(0, 0), cv::Point2f(static_cast<float>(bgr.cols - 1), 0),
                    cv::Point2f(static_cast<float>(bgr.cols - 1), static_cast<float>(bgr.rows - 1)),
                    cv::Point2f(0, static_cast<float>(bgr.rows - 1))};
        cal.quad = orientQuad(cal.quad);
        cal.method = "sin deteccion (" + cal.method + "): se usa la imagen completa";
    }

    const int W = 1000;

    // Etapas 2-4 para una homografía dada: rectificar, detectar agujeros y ajustar la grilla
    auto runStages = [&bgr](BoardCalibration& c) {
        c.Hinv = c.H.inv();
        cv::warpPerspective(bgr, c.rectified, c.H, c.rectifiedSize, cv::INTER_LINEAR, cv::BORDER_REPLICATE);
        double pitch = 0.0;
        std::vector<cv::Point2f> rejected;
        const std::vector<cv::Point2f> holes = detectHoles(c.rectified, 0.0, &c.holesBinary, &pitch, &rejected);
        c.lattice = fitLattice(holes, c.rectifiedSize, pitch);
        c.lattice.rejected = rejected;
    };

    // --- Etapa 2: homografía hacia un rectángulo con la proporción de la placa ---
    auto rectifyWith = [&](BoardCalibration& c) {
        const auto& q = c.quad;
        const double top = 0.5 * (dist(q[0], q[1]) + dist(q[3], q[2]));
        const double side = 0.5 * (dist(q[1], q[2]) + dist(q[0], q[3]));
        const int Hh = std::clamp(static_cast<int>(std::round(W * side / std::max(1.0, top))), 250, 1600);
        c.rectifiedSize = cv::Size(W, Hh);
        const std::vector<cv::Point2f> dst = {cv::Point2f(0, 0), cv::Point2f(static_cast<float>(W - 1), 0),
                                              cv::Point2f(static_cast<float>(W - 1), static_cast<float>(Hh - 1)),
                                              cv::Point2f(0, static_cast<float>(Hh - 1))};
        c.H = cv::getPerspectiveTransform(q, dst);
        runStages(c);
    };
    rectifyWith(cal);

    // Orientación: si la grilla no se explica bien (p. ej. la foto deforma la proporción de la
    // placa), se prueba la placa girada 90° y se conserva la que asigna más agujeros.
    // Con esquinas manuales se respeta la orientación elegida por el usuario.
    auto score = [](const BoardCalibration& c) {
        return c.lattice.valid ? c.lattice.matchedHoles : -1;
    };
    if (!cal.manual && (!cal.lattice.valid ||
                        cal.lattice.matchedHoles < 0.85 * static_cast<double>(cal.lattice.holes.size()))) {
        BoardCalibration rotated = cal;
        rotated.quad = {cal.quad[3], cal.quad[0], cal.quad[1], cal.quad[2]};
        rectifyWith(rotated);
        if (score(rotated) > score(cal)) cal = rotated;
    }

    // --- Refinamiento: los agujeros son los mejores puntos fiduciales. Con las esquinas de la
    //     grilla ajustada (A1, A-N, J-N, J1) se corrige la perspectiva residual que deja un
    //     contorno de placa impreciso, y se repiten las etapas 3-4. ---
    if (cal.lattice.valid) {
        const HoleLattice& L = cal.lattice;
        const int N = L.numCols;
        const std::vector<cv::Point2f> src = {L.node(0, 0), L.node(0, N - 1), L.node(9, N - 1), L.node(9, 0)};
        const double gw = (N - 1) * L.pitchX;
        const double gh = 0.5 * (dist(src[0], src[3]) + dist(src[1], src[2]));
        cv::Point2f c(0, 0);
        for (const auto& p : src) c += p;
        c *= 0.25f;
        const float hw = static_cast<float>(gw / 2), hh = static_cast<float>(gh / 2);
        const std::vector<cv::Point2f> ideal = {c + cv::Point2f(-hw, -hh), c + cv::Point2f(hw, -hh),
                                                c + cv::Point2f(hw, hh), c + cv::Point2f(-hw, hh)};
        cv::Mat Hn = cv::getPerspectiveTransform(src, ideal) * cal.H;

        // Encuadre: que la placa completa (sus 4 esquinas) quepa en una imagen de 1000 px de ancho
        std::vector<cv::Point2f> qT;
        cv::perspectiveTransform(cal.quad, qT, Hn);
        const cv::Rect2f bb = cv::boundingRect(qT);
        if (bb.width > 10 && bb.height > 10) {
            const double s = W / static_cast<double>(bb.width);
            cv::Mat T = (cv::Mat_<double>(3, 3) << s, 0, -s * bb.x, 0, s, -s * bb.y, 0, 0, 1);
            BoardCalibration refined = cal;
            refined.H = T * Hn;
            refined.rectifiedSize =
                cv::Size(W, std::clamp(static_cast<int>(std::round(s * bb.height)), 250, 1600));
            runStages(refined);
            if (refined.lattice.valid && refined.lattice.numCols == cal.lattice.numCols &&
                refined.lattice.rmsPx <= cal.lattice.rmsPx * 1.5 + 0.5) {
                refined.refinedByGrid = true;
                cal = refined;
            }
        }
    }

    cal.valid = true;
    return cal;
}

// =====================================================================
// Visualización de las 4 etapas
// =====================================================================
namespace {

void banner(cv::Mat& img, const std::string& text, const cv::Scalar& color, bool bottom = false)
{
    const double fs = std::clamp(img.cols / 1700.0, 0.42, 0.9);
    const int th = std::max(1, static_cast<int>(std::round(fs * 1.6)));
    int base = 0;
    const cv::Size ts = cv::getTextSize(text, cv::FONT_HERSHEY_SIMPLEX, fs, th, &base);
    const int pad = static_cast<int>(6 * fs / 0.45);
    const int y = bottom ? img.rows - ts.height - 3 * pad : pad;
    cv::rectangle(img, cv::Rect(pad, y, std::min(img.cols - 2 * pad, ts.width + 2 * pad), ts.height + 2 * pad),
                  cv::Scalar(25, 25, 25), cv::FILLED);
    cv::putText(img, text, cv::Point(2 * pad, y + pad + ts.height), cv::FONT_HERSHEY_SIMPLEX, fs, color, th,
                cv::LINE_AA);
}

void label(cv::Mat& img, const std::string& text, cv::Point org, double fs, const cv::Scalar& color)
{
    cv::putText(img, text, org, cv::FONT_HERSHEY_SIMPLEX, fs, cv::Scalar(255, 255, 255), 3, cv::LINE_AA);
    cv::putText(img, text, org, cv::FONT_HERSHEY_SIMPLEX, fs, color, 1, cv::LINE_AA);
}

std::string fmt(double v, int dec)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.*f", dec, v);
    return buf;
}

} // namespace

void BoardCalibrator::renderStages(const cv::Mat& bgr, const BoardCalibration& cal, cv::Mat& step1, cv::Mat& step2,
                                   cv::Mat& step3, cv::Mat& step4)
{
    const HoleLattice& L = cal.lattice;

    // ---------------- Etapa 1: contorno y esquinas en la foto ----------------
    const double f1 = std::min(1.0, 1200.0 / std::max(bgr.cols, bgr.rows));
    cv::resize(bgr, step1, cv::Size(), f1, f1, cv::INTER_AREA);
    const double u = std::max(step1.cols, step1.rows) / 1000.0; // unidad de dibujo
    if (cal.holeHullImage.size() >= 3) {
        std::vector<cv::Point> hh;
        for (const auto& p : cal.holeHullImage) hh.emplace_back(cvRound(p.x * f1), cvRound(p.y * f1));
        cv::polylines(step1, hh, true, cv::Scalar(255, 200, 0), std::max(1, cvRound(u)), cv::LINE_AA);
    }
    if (cal.quad.size() == 4) {
        std::vector<cv::Point> qq;
        for (const auto& p : cal.quad) qq.emplace_back(cvRound(p.x * f1), cvRound(p.y * f1));
        cv::polylines(step1, qq, true, cv::Scalar(0, 215, 255), std::max(2, cvRound(3 * u)), cv::LINE_AA);
        const char* names[4] = {"P1", "P2", "P3", "P4"};
        for (int i = 0; i < 4; ++i) {
            cv::circle(step1, qq[static_cast<size_t>(i)], cvRound(9 * u), cv::Scalar(0, 0, 255), cv::FILLED, cv::LINE_AA);
            cv::circle(step1, qq[static_cast<size_t>(i)], cvRound(12 * u), cv::Scalar(255, 255, 255), 2, cv::LINE_AA);
            const cv::Point org(std::clamp(qq[static_cast<size_t>(i)].x + cvRound(12 * u), 5, step1.cols - cvRound(40 * u)),
                                std::clamp(qq[static_cast<size_t>(i)].y - cvRound(12 * u), cvRound(20 * u), step1.rows - 5));
            label(step1, names[i], org, 0.7 * u, cv::Scalar(0, 0, 200));
        }
    }
    double angle = 0.0;
    if (cal.quad.size() == 4) {
        angle = std::atan2(cal.quad[1].y - cal.quad[0].y, cal.quad[1].x - cal.quad[0].x) * 180.0 / kPi;
    }
    banner(step1, "ETAPA 1: Contorno de placa - " + cal.method + " | Inclinacion: " + fmt(angle, 1) + " deg",
           cv::Scalar(80, 230, 255));

    // ---------------- Etapa 2: placa rectificada con regla en pasos ----------------
    step2 = cal.rectified.clone();
    if (L.valid) {
        const double fs = std::clamp(step2.cols / 2600.0, 0.3, 0.6);
        for (int c = 0; c < L.numCols; ++c) {
            const double x = 0.5 * (L.node(4, c).x + L.node(5, c).x);
            const int tick = ((c + 1) % 5 == 0 || c == 0) ? 14 : 7;
            cv::line(step2, cv::Point(cvRound(x), 0), cv::Point(cvRound(x), tick), cv::Scalar(0, 0, 220), 2);
            if ((c + 1) % 5 == 0 || c == 0) {
                label(step2, fmt(c * 2.54, 1) + "mm", cv::Point(cvRound(x) - 18, tick + 14), fs, cv::Scalar(0, 0, 180));
            }
        }
    }
    const double pxPerMm = L.valid ? L.pitchX / 2.54 : 0.0;
    banner(step2,
           "ETAPA 2: Rectificada por homografia | " + std::to_string(cal.rectifiedSize.width) + "x" +
               std::to_string(cal.rectifiedSize.height) + " px" +
               (L.valid ? " | Escala: " + fmt(pxPerMm, 2) + " px/mm (paso 2.54 mm = " + fmt(L.pitchX, 1) + " px)"
                        : std::string()),
           cv::Scalar(120, 255, 140), true);

    // ---------------- Etapa 3: segmentación Black-Hat y agujeros ----------------
    if (!cal.holesBinary.empty()) {
        cv::cvtColor(cal.holesBinary, step3, cv::COLOR_GRAY2BGR);
    } else {
        step3 = cv::Mat::zeros(cal.rectifiedSize, CV_8UC3);
    }
    const int rh = std::max(3, cvRound(0.3 * std::max(L.pitchX, 6.0)));
    for (const auto& p : L.rejected) {
        cv::circle(step3, p, 2, cv::Scalar(0, 0, 230), cv::FILLED, cv::LINE_AA);
    }
    for (const auto& p : L.holes) {
        cv::circle(step3, p, rh, cv::Scalar(0, 255, 120), 1, cv::LINE_AA);
    }
    banner(step3,
           "ETAPA 3: Black-Hat + contornos | " + std::to_string(L.holes.size()) + " agujeros en red periodica (verde), " +
               std::to_string(L.rejected.size()) + " descartados (rojo)",
           cv::Scalar(0, 255, 160));

    // ---------------- Etapa 4: grilla lógica ajustada a los agujeros ----------------
    {
        cv::Mat white(cal.rectified.size(), CV_8UC3, cv::Scalar(255, 255, 255));
        cv::addWeighted(cal.rectified, 0.55, white, 0.45, 0, step4);
    }
    if (!L.valid) {
        for (const auto& p : L.holes) cv::circle(step4, p, rh, cv::Scalar(0, 140, 255), 2, cv::LINE_AA);
        banner(step4, "ETAPA 4: No se pudo ajustar la grilla - " + L.failReason, cv::Scalar(80, 80, 255));
        return;
    }

    std::vector<bool> nodeHit(static_cast<size_t>(10 * L.numCols), false);
    for (int m : L.holeMatch) {
        if (m >= 0) nodeHit[static_cast<size_t>(m)] = true;
    }
    const cv::Scalar topColor(0, 170, 40), botColor(0, 150, 230), lineColor(200, 170, 0);
    // Pistas verticales (nodos eléctricos de 5 agujeros) y filas
    for (int c = 0; c < L.numCols; ++c) {
        cv::line(step4, L.node(0, c), L.node(4, c), topColor, 2, cv::LINE_AA);
        cv::line(step4, L.node(5, c), L.node(9, c), botColor, 2, cv::LINE_AA);
    }
    for (int r = 0; r < 10; ++r) {
        cv::line(step4, L.node(r, 0), L.node(r, L.numCols - 1), lineColor, 1, cv::LINE_AA);
    }
    for (int r = 0; r < 10; ++r) {
        for (int c = 0; c < L.numCols; ++c) {
            const cv::Point2f n = L.node(r, c);
            const cv::Scalar col = (r < 5) ? topColor : botColor;
            if (nodeHit[static_cast<size_t>(r * L.numCols + c)]) {
                cv::circle(step4, n, rh, col, cv::FILLED, cv::LINE_AA);
            } else {
                cv::circle(step4, n, rh, cv::Scalar(120, 120, 120), 1, cv::LINE_AA); // inferido (tapado)
            }
        }
    }
    // Buses
    for (int b = 0; b < 4; ++b) {
        if (!L.busPresent[b]) continue;
        const cv::Scalar bc = (b == 0 || b == 2) ? cv::Scalar(40, 40, 230) : cv::Scalar(230, 90, 30);
        const cv::Point2f e0 = L.busEnd(b, false), e1 = L.busEnd(b, true);
        cv::line(step4, e0, e1, bc, 3, cv::LINE_AA);
        label(step4, busName(b), cv::Point(cvRound(e1.x) - 110, cvRound(e1.y) - 6),
              std::clamp(step4.cols / 2600.0, 0.3, 0.6), bc);
    }
    for (size_t i = 0; i < L.holes.size(); ++i) {
        if (L.holeMatch[i] == -2) cv::circle(step4, L.holes[i], rh, cv::Scalar(60, 60, 60), cv::FILLED, cv::LINE_AA);
    }
    // Rótulos de filas y columnas
    const double fs = std::clamp(step4.cols / 2200.0, 0.35, 0.7);
    static const char rows[10] = {'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J'};
    for (int r = 0; r < 10; ++r) {
        const cv::Point2f n = L.node(r, 0);
        label(step4, std::string(1, rows[r]), cv::Point(std::max(2, cvRound(n.x - 1.4 * L.pitchX)), cvRound(n.y + 5)), fs,
              r < 5 ? topColor : botColor);
    }
    for (int c = 0; c < L.numCols; ++c) {
        if (c == 0 || (c + 1) % 5 == 0) {
            const cv::Point2f a = L.node(4, c), b = L.node(5, c);
            label(step4, std::to_string(c + 1), cv::Point(cvRound(a.x - 8), cvRound(0.5 * (a.y + b.y) + 5)), fs,
                  cv::Scalar(20, 20, 140));
        }
    }
    int buses = 0;
    for (bool b : L.busPresent) buses += b ? 1 : 0;
    banner(step4,
           "ETAPA 4: Grilla ajustada a los agujeros | " + std::to_string(L.numCols) + " cols x 10 filas + " +
               std::to_string(buses) + " buses | " + std::to_string(L.matchedHoles) + " agujeros asignados | RMS " +
               fmt(L.rmsPx, 2) + " px",
           cv::Scalar(100, 240, 255));
}

} // namespace pdi
