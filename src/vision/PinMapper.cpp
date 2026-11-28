#include "vision/PinMapper.h"

#include <opencv2/imgproc.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>

namespace pdi {

std::string ComponentPinMap::pinA() const
{
    return pins.empty() ? std::string() : pins.front().hole;
}

std::string ComponentPinMap::pinB() const
{
    return pins.size() < 2 ? std::string() : pins.back().hole;
}

std::string ComponentPinMap::summary() const
{
    std::string s;
    for (const auto& p : pins) {
        if (!s.empty()) s += " ";
        s += std::to_string(p.pin.number) + ":" + p.hole;
        if (p.outOfGrid || p.ambiguous) s += "?";
    }
    return s;
}

PinMapper::PinMapper(const GridGeometry& grid)
    : m_grid(grid)
{
    static const char rowNames[10] = {'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J'};
    for (int c = 1; c <= GridGeometry::kNumCols; ++c) {
        const float x = static_cast<float>(m_grid.colX(c));
        for (int r = 0; r < 10; ++r) {
            Hole h;
            h.p = cv::Point2f(x, static_cast<float>(m_grid.rowY(r)));
            h.name = std::string(1, rowNames[r]) + std::to_string(c);
            h.node = electricalNode(h.name);
            m_holes.push_back(h);
        }
        if (GridGeometry::busColumnHasHole(c)) {
            for (int b = 0; b < 4; ++b) {
                Hole h;
                h.p = cv::Point2f(x, static_cast<float>(m_grid.busRowY(b)));
                h.name = GridGeometry::busName(b);
                h.node = electricalNode(h.name);
                m_holes.push_back(h);
            }
        }
    }
}

std::string PinMapper::electricalNode(const std::string& hole)
{
    if (hole.empty()) return std::string();
    std::string up = hole;
    std::transform(up.begin(), up.end(), up.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    if (up.rfind("BUS", 0) == 0 || up.size() < 2) return up;
    const char row = up[0];
    const bool top = (row >= 'A' && row <= 'E');
    return std::string(top ? "TOP_COL_" : "BOT_COL_") + up.substr(1);
}

MappedPin PinMapper::mapPin(const DetectedPin& pin) const
{
    MappedPin out;
    out.pin = pin;

    auto dist = [&](const Hole& h) {
        const double dx = (pin.center.x - h.p.x) / m_grid.pitchX();
        const double dy = (pin.center.y - h.p.y) / m_grid.pitchY();
        return std::sqrt(dx * dx + dy * dy);
    };

    // 1) Agujero más cercano
    double best = std::numeric_limits<double>::max();
    const Hole* bestHole = nullptr;
    for (const auto& h : m_holes) {
        const double d = dist(h);
        if (d < best) {
            best = d;
            bestHole = &h;
        }
    }
    if (!bestHole) return out;

    // 2) Agujero más cercano que pertenezca a OTRO nodo eléctrico
    double secondOtherNode = std::numeric_limits<double>::max();
    const Hole* altHole = nullptr;
    for (const auto& h : m_holes) {
        if (h.node == bestHole->node) continue;
        const double d = dist(h);
        if (d < secondOtherNode) {
            secondOtherNode = d;
            altHole = &h;
        }
    }

    out.hole = bestHole->name;
    out.nodeKey = bestHole->node;
    out.distancePitches = best;
    out.outOfGrid = best > kMaxDistancePitches;
    if (altHole && (secondOtherNode - best) < kAmbiguityMarginPitches) {
        out.ambiguous = true;
        out.alternativeHole = altHole->name;
    }
    return out;
}

ComponentPinMap PinMapper::mapComponent(const PinDetectionResult& detection) const
{
    ComponentPinMap map;
    map.kind = detection.kind;
    map.detectionNote = detection.note;

    std::vector<std::string> notes;
    for (const auto& p : detection.pins) {
        MappedPin mp = mapPin(p);
        if (mp.outOfGrid) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "pin %d a %.2f pasos del agujero %s",
                          p.number, mp.distancePitches, mp.hole.c_str());
            notes.emplace_back(buf);
        }
        if (mp.ambiguous) {
            notes.push_back("pin " + std::to_string(p.number) + " ambiguo entre " + mp.hole +
                            " y " + mp.alternativeHole);
        }
        map.pins.push_back(mp);
    }

    // Validación de huella
    std::set<std::string> holes;
    for (const auto& mp : map.pins) {
        if (!holes.insert(mp.hole).second && mp.hole.rfind("BUS", 0) != 0) {
            notes.push_back("dos pines en el mismo agujero " + mp.hole);
            break;
        }
    }
    if (map.kind == ComponentKind::TwoTerminal && map.pins.size() == 2) {
        const auto& a = map.pins[0];
        const auto& b = map.pins[1];
        if (!a.nodeKey.empty() && a.nodeKey == b.nodeKey) {
            notes.push_back("ambos terminales en el mismo nodo " + a.nodeKey + " (corto o deteccion erronea)");
        }
        const double dx = (a.pin.center.x - b.pin.center.x) / m_grid.pitchX();
        const double dy = (a.pin.center.y - b.pin.center.y) / m_grid.pitchY();
        if (std::sqrt(dx * dx + dy * dy) < 0.8) {
            notes.push_back("terminales separados menos de un paso");
        }
    } else if (map.kind == ComponentKind::DualInline && !map.pins.empty()) {
        const size_t n = map.pins.size() / 2;
        const bool firstTop = map.pins.front().nodeKey.rfind("TOP", 0) == 0;
        const bool lastTop = map.pins[n].nodeKey.rfind("TOP", 0) == 0;
        if (firstTop == lastTop) {
            notes.push_back("las filas del DIP no quedan a ambos lados del canal central");
        }
    }

    for (const auto& p : map.pins) {
        if (p.pin.method == PinMethod::BoxEdgeFallback) {
            notes.push_back("pines estimados por el borde del recuadro (sin conductores visibles)");
            break;
        }
    }

    map.needsReview = !notes.empty();
    for (size_t i = 0; i < notes.size(); ++i) {
        if (i) map.reviewNote += "; ";
        map.reviewNote += notes[i];
    }
    return map;
}

void drawPinOverlay(cv::Mat& image, const ComponentPinMap& map, const GridGeometry& grid)
{
    if (image.empty()) return;
    const int radius = std::max(3, static_cast<int>(std::round(0.22 * grid.minPitch())));
    const double fontScale = std::clamp(0.016 * grid.minPitch(), 0.28, 0.8);
    const cv::Scalar ok(40, 200, 40), review(0, 140, 255), white(255, 255, 255), dark(20, 20, 20);

    for (const auto& mp : map.pins) {
        const bool bad = mp.outOfGrid || mp.ambiguous || map.needsReview;
        const cv::Point c(static_cast<int>(std::round(mp.pin.center.x)),
                          static_cast<int>(std::round(mp.pin.center.y)));
        cv::circle(image, c, radius + 1, white, cv::FILLED, cv::LINE_AA);
        cv::circle(image, c, radius, bad ? review : ok, cv::FILLED, cv::LINE_AA);

        // En un DIP se rotula el pin 1 con su número y los demás solo con el agujero
        std::string text = mp.hole;
        if (map.kind == ComponentKind::DualInline && mp.pin.number == 1) text = "1:" + mp.hole;
        const bool below = (map.kind == ComponentKind::DualInline) ? (mp.nodeKey.rfind("BOT", 0) == 0) : false;
        const cv::Point org(c.x - radius * 2, below ? c.y + radius + static_cast<int>(14 * fontScale / 0.33)
                                                    : c.y - radius - 3);
        cv::putText(image, text, org, cv::FONT_HERSHEY_SIMPLEX, fontScale, white, 3, cv::LINE_AA);
        cv::putText(image, text, org, cv::FONT_HERSHEY_SIMPLEX, fontScale, bad ? review : dark, 1, cv::LINE_AA);
    }
}

} // namespace pdi
