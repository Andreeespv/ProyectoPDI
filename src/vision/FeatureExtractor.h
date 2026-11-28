#pragma once

// =====================================================================
// FeatureExtractor (OE2 - T2.1.2: Extracción de características y
// filtrado por contornos) - B. Aros
// ---------------------------------------------------------------------
// 1) Construye una máscara de primer plano (todo lo que no es la placa):
//    se estima el color de fondo de la protoboard y se marcan los píxeles
//    que se alejan de él; luego se eliminan los blobs pequeños aislados
//    (agujeros vacíos, serigrafía, ruido).
// 2) Para cada contorno candidato calcula descriptores de forma
//    (área, perímetro, circularidad, solidez, extensión, elongación,
//    orientación por PCA, momentos de Hu) y de color (HSV medio del cuerpo,
//    fracción de píxeles oscuros, metálicos y saturados).
// 3) Filtra contornos que no corresponden a componentes (ruido, agujeros,
//    líneas impresas de los buses, regiones del tamaño de la placa, bordes),
//    dejando registrado el motivo del rechazo.
// =====================================================================

#include "vision/GridGeometry.h"

#include <opencv2/core.hpp>
#include <array>
#include <string>
#include <vector>

namespace pdi {

struct ComponentFeatures {
    bool valid = false;
    std::string rejectReason;          ///< vacío si pasó el filtro

    std::vector<cv::Point> contour;
    cv::Rect bbox;
    cv::RotatedRect rotatedRect;
    cv::Point2f centroid;              ///< centroide por momentos (m10/m00, m01/m00)

    // --- Forma ---
    double area = 0.0;                 ///< área del contorno [px²]
    double perimeter = 0.0;
    double circularity = 0.0;          ///< 4·pi·A / P²  (1 = círculo)
    double solidity = 0.0;             ///< A / A_envolvente_convexa
    double extent = 0.0;               ///< A / A_bbox
    double elongation = 1.0;           ///< lado largo / lado corto del rectángulo rotado
    double orientationDeg = 0.0;       ///< ángulo del eje principal (PCA), 0° = horizontal
    double lengthPitches = 0.0;        ///< largo del rectángulo rotado en pasos de 2,54 mm
    double widthPitches = 0.0;         ///< ancho del rectángulo rotado en pasos de 2,54 mm
    std::array<double, 7> huMoments{}; ///< log10 |Hu_i| con signo

    // --- Color / textura ---
    double bodyHue = 0.0;              ///< tono medio del cuerpo (OpenCV 0..180), sin conductores
    double bodySat = 0.0;
    double bodyVal = 0.0;
    double darkFraction = 0.0;         ///< fracción de píxeles muy oscuros (V < 80)
    double metalFraction = 0.0;        ///< fracción de píxeles tipo conductor metálico
    double saturatedFraction = 0.0;    ///< fracción con S > 80
    double bodyCircularity = 0.0;      ///< circularidad del cuerpo sin conductores
    double bodyElongation = 1.0;       ///< elongación del cuerpo sin conductores
};

class FeatureExtractor {
public:
    explicit FeatureExtractor(const GridGeometry& grid);

    /// Máscara binaria (CV_8UC1, 0/255) de todo lo que no es la placa (sin agujeros aislados).
    cv::Mat foregroundMask(const cv::Mat& bgr) const;

    /// Máscara de píxeles con aspecto de conductor metálico (gris poco saturado, brillo medio/alto).
    static cv::Mat metalLeadMask(const cv::Mat& bgr, const cv::Mat& foreground);

    /// Estima el color de fondo de la placa (mediana por canal sobre una submuestra).
    static cv::Vec3b estimateBoardColor(const cv::Mat& bgr);

    /// Calcula los descriptores de un contorno sobre la imagen BGR.
    ComponentFeatures extract(const cv::Mat& bgr, const std::vector<cv::Point>& contour) const;

    /// Dentro del ROI ampliado medio paso, devuelve la máscara (en coordenadas de outerRoi)
    /// del blob de primer plano con más píxeles dentro del ROI original. Vacía si no hay.
    cv::Mat dominantBlobMask(const cv::Mat& foreground, const cv::Rect& roi, cv::Rect& outerRoi) const;

    /// Busca, dentro de un ROI (p. ej. bounding box de YOLO), el blob dominante y extrae sus descriptores.
    ComponentFeatures extractFromRegion(const cv::Mat& bgr, const cv::Mat& foreground, const cv::Rect& roi) const;

    /// Aplica el filtro por contornos. Devuelve true si el contorno es un componente plausible;
    /// si no, deja el motivo en features.rejectReason.
    bool passesContourFilter(ComponentFeatures& features, const cv::Size& imageSize) const;

    const GridGeometry& grid() const { return m_grid; }

private:
    GridGeometry m_grid;
};

} // namespace pdi
