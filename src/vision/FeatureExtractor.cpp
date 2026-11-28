#include "vision/FeatureExtractor.h"

#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <climits>
#include <cmath>

namespace pdi {

namespace {

// Umbral (distancia Chebyshev en BGR) para considerar que un píxel no es la placa.
constexpr int kForegroundDiff = 45;

int medianFromHistogram(const int hist[256], int total)
{
    int acc = 0;
    for (int v = 0; v < 256; ++v) {
        acc += hist[v];
        if (acc * 2 >= total) {
            return v;
        }
    }
    return 255;
}

cv::Rect clipRect(const cv::Rect& r, const cv::Size& size)
{
    return r & cv::Rect(0, 0, size.width, size.height);
}

} // namespace

FeatureExtractor::FeatureExtractor(const GridGeometry& grid)
    : m_grid(grid)
{
}

cv::Vec3b FeatureExtractor::estimateBoardColor(const cv::Mat& bgr)
{
    int hist[3][256] = {{0}};
    int total = 0;
    const int step = std::max(1, std::min(bgr.cols, bgr.rows) / 200);
    for (int y = 0; y < bgr.rows; y += step) {
        const cv::Vec3b* row = bgr.ptr<cv::Vec3b>(y);
        for (int x = 0; x < bgr.cols; x += step) {
            for (int c = 0; c < 3; ++c) {
                ++hist[c][row[x][c]];
            }
            ++total;
        }
    }
    if (total == 0) {
        return cv::Vec3b(240, 240, 240);
    }
    return cv::Vec3b(static_cast<uchar>(medianFromHistogram(hist[0], total)),
                     static_cast<uchar>(medianFromHistogram(hist[1], total)),
                     static_cast<uchar>(medianFromHistogram(hist[2], total)));
}

cv::Mat FeatureExtractor::foregroundMask(const cv::Mat& bgr) const
{
    cv::Mat mask;
    if (bgr.empty() || bgr.type() != CV_8UC3) {
        return mask;
    }

    // 1. Distancia de cada píxel al color de la placa (máximo por canal)
    const cv::Vec3b board = estimateBoardColor(bgr);
    cv::Mat diff;
    cv::absdiff(bgr, cv::Scalar(board[0], board[1], board[2]), diff);
    std::vector<cv::Mat> ch;
    cv::split(diff, ch);
    cv::Mat maxDiff = cv::max(ch[0], cv::max(ch[1], ch[2]));
    cv::threshold(maxDiff, mask, kForegroundDiff, 255, cv::THRESH_BINARY);

    // 2. Cierre leve para unir cuerpo y conductores separados por antialiasing
    cv::morphologyEx(mask, mask, cv::MORPH_CLOSE,
                     cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3)));

    // 3. Eliminar blobs pequeños aislados: agujeros vacíos, serigrafía y ruido
    cv::Mat labels, stats, centroids;
    const int n = cv::connectedComponentsWithStats(mask, labels, stats, centroids, 8, CV_32S);
    const double minBlobArea = 0.30 * m_grid.holeCellArea();
    std::vector<uchar> keep(static_cast<size_t>(n), 0);
    for (int i = 1; i < n; ++i) {
        keep[static_cast<size_t>(i)] = stats.at<int>(i, cv::CC_STAT_AREA) >= minBlobArea ? 255 : 0;
    }
    for (int y = 0; y < mask.rows; ++y) {
        const int* lab = labels.ptr<int>(y);
        uchar* m = mask.ptr<uchar>(y);
        for (int x = 0; x < mask.cols; ++x) {
            m[x] = keep[static_cast<size_t>(lab[x])];
        }
    }

    // 4. Cierre de ~medio paso (ya sin agujeros aislados) para reunir cuerpos partidos por
    //    zonas de color parecido a la placa (banda del cátodo de un diodo, reflejos).
    const int r = std::max(1, static_cast<int>(std::round(0.25 * m_grid.minPitch())));
    cv::morphologyEx(mask, mask, cv::MORPH_CLOSE,
                     cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(2 * r + 1, 2 * r + 1)));
    return mask;
}

cv::Mat FeatureExtractor::metalLeadMask(const cv::Mat& bgr, const cv::Mat& foreground)
{
    cv::Mat hsv, metal;
    cv::cvtColor(bgr, hsv, cv::COLOR_BGR2HSV);
    // Conductores: casi sin saturación y brillo medio/alto (los agujeros son más oscuros)
    cv::inRange(hsv, cv::Scalar(0, 0, 95), cv::Scalar(180, 50, 235), metal);
    if (!foreground.empty() && foreground.size() == metal.size()) {
        cv::bitwise_and(metal, foreground, metal);
    }
    return metal;
}

ComponentFeatures FeatureExtractor::extract(const cv::Mat& bgr, const std::vector<cv::Point>& contour) const
{
    ComponentFeatures f;
    if (bgr.empty() || contour.size() < 3) {
        f.rejectReason = "contorno vacio";
        return f;
    }

    f.contour = contour;
    f.bbox = clipRect(cv::boundingRect(contour), bgr.size());
    f.area = cv::contourArea(contour);
    f.perimeter = cv::arcLength(contour, true);
    f.circularity = (f.perimeter > 0.0) ? (4.0 * CV_PI * f.area / (f.perimeter * f.perimeter)) : 0.0;

    std::vector<cv::Point> hull;
    cv::convexHull(contour, hull);
    const double hullArea = cv::contourArea(hull);
    f.solidity = (hullArea > 0.0) ? f.area / hullArea : 0.0;
    f.extent = (f.bbox.area() > 0) ? f.area / static_cast<double>(f.bbox.area()) : 0.0;

    f.rotatedRect = cv::minAreaRect(contour);
    const double longSide = std::max(f.rotatedRect.size.width, f.rotatedRect.size.height);
    const double shortSide = std::max(1.0f, std::min(f.rotatedRect.size.width, f.rotatedRect.size.height));
    f.elongation = longSide / shortSide;
    const double pitch = std::sqrt(m_grid.pitchX() * m_grid.pitchY());
    f.lengthPitches = longSide / pitch;
    f.widthPitches = shortSide / pitch;

    // Momentos: centroide, orientación del eje principal y momentos de Hu
    const cv::Moments m = cv::moments(contour);
    if (m.m00 > 0.0) {
        f.centroid = cv::Point2f(static_cast<float>(m.m10 / m.m00), static_cast<float>(m.m01 / m.m00));
        f.orientationDeg = 0.5 * std::atan2(2.0 * m.mu11, m.mu20 - m.mu02) * 180.0 / CV_PI;
    } else {
        f.centroid = cv::Point2f(f.bbox.x + f.bbox.width * 0.5f, f.bbox.y + f.bbox.height * 0.5f);
    }
    double hu[7];
    cv::HuMoments(m, hu);
    for (int i = 0; i < 7; ++i) {
        f.huMoments[static_cast<size_t>(i)] =
            (hu[i] == 0.0) ? 0.0 : -std::copysign(1.0, hu[i]) * std::log10(std::abs(hu[i]));
    }

    // --- Descriptores de color dentro del contorno ---
    if (f.bbox.area() <= 0) {
        f.rejectReason = "bbox vacio";
        return f;
    }
    cv::Mat roiBgr = bgr(f.bbox);
    cv::Mat filled = cv::Mat::zeros(f.bbox.size(), CV_8UC1);
    std::vector<std::vector<cv::Point>> cs{contour};
    cv::drawContours(filled, cs, 0, cv::Scalar(255), cv::FILLED, cv::LINE_8, cv::noArray(),
                     INT_MAX, cv::Point(-f.bbox.x, -f.bbox.y));

    cv::Mat hsv;
    cv::cvtColor(roiBgr, hsv, cv::COLOR_BGR2HSV);
    cv::Mat metal = metalLeadMask(roiBgr, filled);

    int total = 0, dark = 0, metalCount = 0, saturated = 0, bodyCount = 0;
    double sumS = 0.0, sumV = 0.0, sinH = 0.0, cosH = 0.0;
    cv::Mat body = cv::Mat::zeros(filled.size(), CV_8UC1);
    for (int y = 0; y < filled.rows; ++y) {
        const uchar* fm = filled.ptr<uchar>(y);
        const uchar* mm = metal.ptr<uchar>(y);
        const cv::Vec3b* px = hsv.ptr<cv::Vec3b>(y);
        uchar* bm = body.ptr<uchar>(y);
        for (int x = 0; x < filled.cols; ++x) {
            if (!fm[x]) continue;
            ++total;
            const int h = px[x][0], s = px[x][1], v = px[x][2];
            if (v < 80) ++dark;
            if (s > 80) ++saturated;
            if (mm[x]) {
                ++metalCount;
                continue;
            }
            bm[x] = 255;
            ++bodyCount;
            sumS += s;
            sumV += v;
            if (s > 40) {
                const double ang = h * 2.0 * CV_PI / 180.0; // H de OpenCV está en [0,180)
                sinH += std::sin(ang);
                cosH += std::cos(ang);
            }
        }
    }
    if (total > 0) {
        f.darkFraction = static_cast<double>(dark) / total;
        f.metalFraction = static_cast<double>(metalCount) / total;
        f.saturatedFraction = static_cast<double>(saturated) / total;
    }
    if (bodyCount > 0) {
        f.bodySat = sumS / bodyCount;
        f.bodyVal = sumV / bodyCount;
        if (sinH != 0.0 || cosH != 0.0) {
            double deg = std::atan2(sinH, cosH) * 180.0 / CV_PI;
            if (deg < 0.0) deg += 360.0;
            f.bodyHue = deg / 2.0;
        }
    }

    // Forma del cuerpo sin conductores (distingue cuerpos circulares de alargados)
    cv::morphologyEx(body, body, cv::MORPH_OPEN,
                     cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(5, 5)));
    std::vector<std::vector<cv::Point>> bodyContours;
    cv::findContours(body, bodyContours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_NONE);
    double bestArea = 0.0;
    for (const auto& bc : bodyContours) {
        const double a = cv::contourArea(bc);
        if (a > bestArea) {
            bestArea = a;
            const double p = cv::arcLength(bc, true);
            f.bodyCircularity = (p > 0.0) ? 4.0 * CV_PI * a / (p * p) : 0.0;
            const cv::RotatedRect rr = cv::minAreaRect(bc);
            const double l = std::max(rr.size.width, rr.size.height);
            const double s = std::max(1.0f, std::min(rr.size.width, rr.size.height));
            f.bodyElongation = l / s;
        }
    }

    f.valid = true;
    return f;
}

cv::Mat FeatureExtractor::dominantBlobMask(const cv::Mat& foreground, const cv::Rect& roi,
                                           cv::Rect& outerRoi) const
{
    outerRoi = cv::Rect();
    if (foreground.empty()) {
        return cv::Mat();
    }
    const cv::Rect inner = clipRect(roi, foreground.size());
    if (inner.area() <= 0) {
        return cv::Mat();
    }

    const int pad = static_cast<int>(std::round(0.5 * m_grid.minPitch()));
    const cv::Rect outer = clipRect(cv::Rect(inner.x - pad, inner.y - pad,
                                             inner.width + 2 * pad, inner.height + 2 * pad),
                                    foreground.size());

    cv::Mat labels, stats, centroids;
    const int n = cv::connectedComponentsWithStats(foreground(outer), labels, stats, centroids, 8, CV_32S);
    if (n <= 1) {
        return cv::Mat();
    }

    // Píxeles de cada blob dentro del ROI original
    std::vector<int> overlap(static_cast<size_t>(n), 0);
    const cv::Rect innerLocal(inner.x - outer.x, inner.y - outer.y, inner.width, inner.height);
    for (int y = innerLocal.y; y < innerLocal.y + innerLocal.height; ++y) {
        const int* lab = labels.ptr<int>(y);
        for (int x = innerLocal.x; x < innerLocal.x + innerLocal.width; ++x) {
            if (lab[x] > 0) ++overlap[static_cast<size_t>(lab[x])];
        }
    }
    const int best = static_cast<int>(std::max_element(overlap.begin() + 1, overlap.end()) - overlap.begin());
    if (overlap[static_cast<size_t>(best)] == 0) {
        return cv::Mat();
    }

    // Blob dominante + fragmentos completos (que no tocan el borde del ROI ampliado, es decir,
    // no son trozos recortados de un componente vecino) que caen mayormente dentro del ROI.
    std::vector<uchar> keep(static_cast<size_t>(n), 0);
    for (int i = 1; i < n; ++i) {
        const int area = stats.at<int>(i, cv::CC_STAT_AREA);
        const int left = stats.at<int>(i, cv::CC_STAT_LEFT), top = stats.at<int>(i, cv::CC_STAT_TOP);
        const bool touchesOuter = left == 0 || top == 0 ||
                                  left + stats.at<int>(i, cv::CC_STAT_WIDTH) >= outer.width ||
                                  top + stats.at<int>(i, cv::CC_STAT_HEIGHT) >= outer.height;
        const bool atImageBorder = outer.x == 0 || outer.y == 0 ||
                                   outer.x + outer.width >= foreground.cols ||
                                   outer.y + outer.height >= foreground.rows;
        const bool complete = !touchesOuter || atImageBorder;
        if (i == best || (complete && area > 0 && overlap[static_cast<size_t>(i)] >= 0.6 * area)) {
            keep[static_cast<size_t>(i)] = 255;
        }
    }
    cv::Mat blob(labels.size(), CV_8UC1);
    for (int y = 0; y < labels.rows; ++y) {
        const int* lab = labels.ptr<int>(y);
        uchar* b = blob.ptr<uchar>(y);
        for (int x = 0; x < labels.cols; ++x) {
            b[x] = keep[static_cast<size_t>(lab[x])];
        }
    }

    outerRoi = outer;
    return blob;
}

ComponentFeatures FeatureExtractor::extractFromRegion(const cv::Mat& bgr, const cv::Mat& foreground,
                                                      const cv::Rect& roi) const
{
    ComponentFeatures empty;
    cv::Rect outer;
    cv::Mat blob = dominantBlobMask(foreground, roi, outer);
    if (blob.empty()) {
        empty.rejectReason = "sin primer plano en el ROI";
        return empty;
    }

    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(blob, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_NONE, outer.tl());
    if (contours.empty()) {
        empty.rejectReason = "sin contorno";
        return empty;
    }
    const auto it = std::max_element(contours.begin(), contours.end(),
                                     [](const auto& a, const auto& b) {
                                         return cv::contourArea(a) < cv::contourArea(b);
                                     });
    return extract(bgr, *it);
}

bool FeatureExtractor::passesContourFilter(ComponentFeatures& f, const cv::Size& imageSize) const
{
    if (!f.valid) {
        if (f.rejectReason.empty()) f.rejectReason = "descriptores invalidos";
        return false;
    }

    const double cell = m_grid.holeCellArea();
    const double imageArea = static_cast<double>(imageSize.area());
    const double shortSide = std::min(f.rotatedRect.size.width, f.rotatedRect.size.height);

    if (f.area < 0.5 * cell) {
        f.rejectReason = "ruido o agujero aislado (area menor a medio paso^2)";
        return false;
    }
    if (f.area > 0.35 * imageArea) {
        f.rejectReason = "region del tamano de la placa / fondo";
        return false;
    }
    if (shortSide < 0.2 * m_grid.minPitch() && f.lengthPitches > 8.0) {
        f.rejectReason = "linea impresa (riel de bus o borde)";
        return false;
    }
    const bool touchesBorder = f.bbox.x <= 1 || f.bbox.y <= 1 ||
                               f.bbox.x + f.bbox.width >= imageSize.width - 1 ||
                               f.bbox.y + f.bbox.height >= imageSize.height - 1;
    if (touchesBorder && (f.elongation > 6.0 || f.area > 0.10 * imageArea)) {
        f.rejectReason = "borde de la imagen o de la placa";
        return false;
    }
    if (f.solidity < 0.15) {
        f.rejectReason = "region muy irregular (sombra o ruido)";
        return false;
    }

    f.rejectReason.clear();
    return true;
}

} // namespace pdi
