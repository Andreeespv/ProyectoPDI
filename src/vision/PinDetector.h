#pragma once

// =====================================================================
// PinDetector (OE3 - T3.1.1: Cálculo de centroide en pines detectados)
// B. Aros
// ---------------------------------------------------------------------
// Detecta los terminales reales de cada componente (en vez de usar los
// puntos medios del borde del recuadro) y calcula el centroide de cada uno:
//
//  * Componentes de 2 terminales (resistencia, diodo, LED, condensador,
//    cable puente): se toma el blob del componente (cuerpo + conductores)
//    dentro del ROI ampliado, se obtiene su eje principal por PCA
//    (momentos de segundo orden) y se proyectan sus píxeles sobre ese eje.
//    Cada pin es el centroide de los píxeles de la punta (último ~30 % de
//    paso en cada extremo), es decir, donde el conductor entra al agujero.
//
//  * Circuitos integrados DIP: primero se buscan las patas metálicas en
//    las franjas justo fuera de los bordes largos del cuerpo y se usa el
//    centroide (momentos) de cada pata. Si no son visibles, se aplica la
//    plantilla de huella en unidades de paso (2,54 mm) anclada a las
//    columnas de la grilla. La numeración sigue la convención DIP según
//    la muesca/punto del encapsulado (pin 1 abajo-izquierda con muesca a
//    la izquierda, sentido antihorario).
// =====================================================================

#include "vision/FeatureExtractor.h"
#include "vision/GridGeometry.h"

#include <opencv2/core.hpp>
#include <string>
#include <vector>

namespace pdi {

enum class ComponentKind {
    TwoTerminal, ///< resistencias, diodos, LEDs, condensadores, cables puente
    DualInline   ///< circuitos integrados DIP que cruzan el canal central
};

enum class PinMethod {
    LeadTips,          ///< punta de conductor detectada (centroide de la punta)
    LegBlobs,          ///< pata metálica de un IC detectada (centroide del blob)
    FootprintTemplate, ///< plantilla de huella en pasos de 2,54 mm
    BoxEdgeFallback    ///< respaldo: puntos medios del rectángulo (sin conductores visibles)
};

const char* pinMethodName(PinMethod method);

struct DetectedPin {
    int number = 0;              ///< numeración 1..N (DIP: convención estándar)
    cv::Point2f center;          ///< centroide del pin en píxeles de la imagen
    PinMethod method = PinMethod::BoxEdgeFallback;
    double confidence = 0.0;     ///< confianza de la detección [0..1]
};

struct PinDetectionResult {
    ComponentKind kind = ComponentKind::TwoTerminal;
    std::vector<DetectedPin> pins;
    double axisAngleDeg = 0.0;   ///< orientación del eje principal (0° = horizontal)
    std::string note;            ///< descripción del método usado
};

class PinDetector {
public:
    explicit PinDetector(const GridGeometry& grid);

    /// Deduce el tipo de huella a partir del nombre de clase ("IC", "IC_DIP", "IC (DIP)" -> DIP).
    static ComponentKind kindFromType(const std::string& typeName);

    /// Detecta los pines del componente encerrado en bbox.
    /// @param foreground máscara de FeatureExtractor::foregroundMask() de la misma imagen
    PinDetectionResult detect(const cv::Mat& bgr, const cv::Mat& foreground,
                              const cv::Rect& bbox, ComponentKind kind) const;

private:
    PinDetectionResult detectTwoTerminal(const cv::Mat& bgr, const cv::Mat& foreground,
                                         const cv::Rect& bbox) const;
    PinDetectionResult detectDualInline(const cv::Mat& bgr, const cv::Mat& foreground,
                                        const cv::Rect& bbox) const;
    PinDetectionResult boxEdgeFallback(const cv::Rect& bbox, const std::string& reason) const;

    GridGeometry m_grid;
    FeatureExtractor m_features;
};

} // namespace pdi
