#ifndef COMPONENT_SEGMENTER_H
#define COMPONENT_SEGMENTER_H

#include "vision/FeatureExtractor.h"
#include "vision/PinMapper.h"

#include <opencv2/opencv.hpp>
#include <vector>
#include <string>

struct DetectedComponent {
    std::string type;       // "Resistor", "LED", "IC_DIP", "Jumper", "Diode", "Capacitor" o "Unknown"
    cv::Rect boundingBox;   // Coordenadas del componente en la imagen rectificada
    cv::Point2f centroid;   // Centroide geométrico (momentos del contorno)
    double area;            // Área en píxeles
    double aspectRatio;     // Relación lado largo / lado corto (rectángulo rotado)

    cv::Point2f pinA_point;
    cv::Point2f pinB_point;
    std::string pinA_grid;
    std::string pinB_grid;

    // --- OE2 / T2.1.2: descriptores del componente ---
    pdi::ComponentFeatures features;
    double confidence = 0.0;   // confianza de la clasificación por características

    // --- OE3 / T3.1.1 + T3.1.2: todos los pines detectados y mapeados a la grilla ---
    pdi::ComponentPinMap pinMap;
};

class ComponentSegmenter {
public:
    ComponentSegmenter();
    ~ComponentSegmenter();

    std::vector<DetectedComponent> processImage(const cv::Mat& warpedBoardImage, const cv::Mat& boardMask);

    /// Candidatos descartados por el filtro de contornos en la última llamada (con su motivo).
    const std::vector<pdi::ComponentFeatures>& rejectedCandidates() const { return m_rejected; }

    /// T2.1.3: clasificación por reglas sobre los descriptores de forma y color.
    static std::string classifyByFeatures(const pdi::ComponentFeatures& f, const pdi::GridGeometry& grid,
                                          double& confidence);

private:
    cv::Mat filterBoardBackground(const cv::Mat& inputImage, const cv::Mat& boardMask);
    std::string classifyByGeometry(double area, double aspectRatio);

    std::vector<pdi::ComponentFeatures> m_rejected;
};

#endif // COMPONENT_SEGMENTER_H
