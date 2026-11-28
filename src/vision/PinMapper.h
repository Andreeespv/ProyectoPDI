#pragma once

// =====================================================================
// PinMapper (OE3 - T3.1.2: Mapeo de proximidad de pines a nodos lógicos)
// B. Aros (mejora compatible con ProtoboardAnalyzer::mapPointToGridPin)
// ---------------------------------------------------------------------
// Ancla cada pin detectado al agujero más cercano de la grilla virtual por
// distancia euclidiana normalizada en pasos (dx/pasoX, dy/pasoY) y reporta:
//   - distancia al agujero (en pasos de 2,54 mm),
//   - "fuera de grilla" si está a más de medio paso,
//   - "ambiguo" si el segundo agujero más cercano pertenece a OTRO nodo
//     eléctrico y está casi a la misma distancia (C11 y D11 son el mismo
//     nodo, por lo que no cuentan como ambigüedad).
// Además valida la huella del componente (paso 5 del diseño de ImgCorr):
// dos terminales no pueden caer en el mismo agujero/nodo y, en un DIP,
// las filas de patas deben quedar a ambos lados del canal central.
// Los nombres de agujero ("C11", "BUS+ (Sup)") son los mismos que usa el
// resto del sistema (topología, base de datos y exportación).
// =====================================================================

#include "vision/GridGeometry.h"
#include "vision/PinDetector.h"

#include <opencv2/core.hpp>
#include <string>
#include <vector>

namespace pdi {

struct MappedPin {
    DetectedPin pin;
    std::string hole;            ///< agujero asignado, ej. "C11" o "BUS+ (Sup)"
    std::string nodeKey;         ///< nodo eléctrico, ej. "TOP_COL_11"
    double distancePitches = 0.0;
    bool outOfGrid = false;
    bool ambiguous = false;
    std::string alternativeHole; ///< segundo candidato cuando es ambiguo
};

struct ComponentPinMap {
    ComponentKind kind = ComponentKind::TwoTerminal;
    std::vector<MappedPin> pins;
    bool needsReview = false;
    std::string reviewNote;      ///< motivos por los que hay que revisar el mapeo
    std::string detectionNote;   ///< método de detección usado

    /// Terminal A/B para el modelo de 2 pines (ComponentRecord::pinA/pinB).
    /// En un DIP: pin 1 y pin N (los dos del extremo de la muesca; en un 555, GND y VCC).
    std::string pinA() const;
    std::string pinB() const;
    std::string summary() const; ///< ej. "1:F16 2:F17 ... 8:E16"
};

class PinMapper {
public:
    explicit PinMapper(const GridGeometry& grid);

    MappedPin mapPin(const DetectedPin& pin) const;
    ComponentPinMap mapComponent(const PinDetectionResult& detection) const;

    /// Clave de nodo eléctrico de un agujero (mismo formato que ProtoboardAnalyzer::electricalNodeKey).
    static std::string electricalNode(const std::string& hole);

    static constexpr double kMaxDistancePitches = 0.5;   ///< umbral de medio paso
    static constexpr double kAmbiguityMarginPitches = 0.2;

private:
    struct Hole {
        cv::Point2f p;
        std::string name;
        std::string node;
    };

    GridGeometry m_grid;
    std::vector<Hole> m_holes;
};

/// Dibuja los pines mapeados (verde = OK, naranja = revisar) con el agujero asignado.
void drawPinOverlay(cv::Mat& image, const ComponentPinMap& map, const GridGeometry& grid);

} // namespace pdi
