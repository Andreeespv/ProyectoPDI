#include "ComponentSegmenter.h"

#include "vision/PinDetector.h"

#include <QDebug>
#include <algorithm>
#include <cmath>
#include <string>

ComponentSegmenter::ComponentSegmenter() {}

ComponentSegmenter::~ComponentSegmenter() {}

std::vector<DetectedComponent> ComponentSegmenter::processImage(const cv::Mat& warpedBoardImage, const cv::Mat& boardMask) {
    std::vector<DetectedComponent> detectedComponents;
    m_rejected.clear();

    if (warpedBoardImage.empty()) return detectedComponents;

    cv::Mat bgr;
    if (warpedBoardImage.channels() == 3) {
        bgr = warpedBoardImage;
    } else if (warpedBoardImage.channels() == 4) {
        cv::cvtColor(warpedBoardImage, bgr, cv::COLOR_BGRA2BGR);
    } else {
        cv::cvtColor(warpedBoardImage, bgr, cv::COLOR_GRAY2BGR);
    }

    const pdi::GridGeometry grid = pdi::GridGeometry::forImage(bgr.cols, bgr.rows);
    const pdi::FeatureExtractor extractor(grid);
    const pdi::PinDetector pinDetector(grid);
    const pdi::PinMapper pinMapper(grid);

    // ---------------------------------------------------------
    // OE2 - T2.1.2: máscara de primer plano + filtro por contornos
    // ---------------------------------------------------------
    cv::Mat foreground = extractor.foregroundMask(bgr);
    if (!boardMask.empty() && boardMask.size() == foreground.size() && boardMask.type() == CV_8UC1) {
        cv::bitwise_and(foreground, boardMask, foreground);
    }

    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(foreground.clone(), contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_NONE);

    for (const auto& contour : contours) {
        pdi::ComponentFeatures f = extractor.extract(bgr, contour);
        if (!extractor.passesContourFilter(f, bgr.size())) {
            m_rejected.push_back(f);
            continue;
        }

        // ---------------------------------------------------------
        // OE2 - T2.1.3: clasificación por características
        // ---------------------------------------------------------
        double confidence = 0.0;
        const std::string componentType = classifyByFeatures(f, grid, confidence);

        // ---------------------------------------------------------
        // OE3 - T3.1.1: pines reales y su centroide
        // OE3 - T3.1.2: anclaje al agujero / nodo lógico más cercano
        // ---------------------------------------------------------
        const pdi::PinDetectionResult pins =
            pinDetector.detect(bgr, foreground, f.bbox, pdi::PinDetector::kindFromType(componentType));
        const pdi::ComponentPinMap pinMap = pinMapper.mapComponent(pins);

        DetectedComponent comp;
        comp.type = componentType;
        comp.boundingBox = f.bbox;
        comp.centroid = f.centroid;
        comp.area = f.area;
        comp.aspectRatio = f.elongation;
        comp.features = f;
        comp.confidence = confidence;
        comp.pinMap = pinMap;
        if (!pinMap.pins.empty()) {
            comp.pinA_point = pinMap.pins.front().pin.center;
            comp.pinB_point = pinMap.pins.back().pin.center;
            comp.pinA_grid = pinMap.pinA();
            comp.pinB_grid = pinMap.pinB();
        }

        qDebug().noquote() << QString("[OE2/OE3] %1 (conf %2) | area %3 px, elong %4, circ %5 | pines: %6%7")
                                  .arg(QString::fromStdString(componentType))
                                  .arg(confidence, 0, 'f', 2)
                                  .arg(f.area, 0, 'f', 0)
                                  .arg(f.elongation, 0, 'f', 2)
                                  .arg(f.bodyCircularity, 0, 'f', 2)
                                  .arg(QString::fromStdString(pinMap.summary()))
                                  .arg(pinMap.needsReview
                                           ? " | REVISAR: " + QString::fromStdString(pinMap.reviewNote)
                                           : QString());

        detectedComponents.push_back(comp);
    }

    // Orden estable de lectura (izquierda a derecha, arriba a abajo) para etiquetar R1, R2, ...
    std::sort(detectedComponents.begin(), detectedComponents.end(),
              [](const DetectedComponent& a, const DetectedComponent& b) {
                  if (a.boundingBox.x != b.boundingBox.x) return a.boundingBox.x < b.boundingBox.x;
                  return a.boundingBox.y < b.boundingBox.y;
              });

    qDebug().noquote() << QString("[OE2] %1 componente(s) aceptados, %2 contorno(s) descartados por el filtro.")
                              .arg(detectedComponents.size())
                              .arg(m_rejected.size());
    return detectedComponents;
}

std::string ComponentSegmenter::classifyByFeatures(const pdi::ComponentFeatures& f, const pdi::GridGeometry& grid,
                                                   double& confidence)
{
    const double areaCells = f.area / grid.holeCellArea();
    const double hue = f.bodyHue;

    // Circuito integrado: cuerpo oscuro, compacto, casi rectangular y grande
    if (f.bodyVal < 80.0 && f.darkFraction > 0.5 && f.elongation < 2.2 && areaCells > 6.0 && f.extent > 0.7) {
        confidence = 0.85;
        return "IC_DIP";
    }
    // Cable puente: delgado en todo su largo y de color saturado
    if (f.widthPitches < 0.5 && f.lengthPitches >= 1.5 && f.saturatedFraction > 0.5) {
        confidence = 0.80;
        return "Jumper";
    }
    // Diodo: cuerpo oscuro alargado con conductores metálicos
    if (f.lengthPitches >= 2.0 && f.darkFraction > 0.35 && f.metalFraction > 0.05) {
        confidence = 0.70;
        return "Diode";
    }
    // Resistencia: cuerpo cilíndrico alargado con conductores metálicos
    if (f.bodyElongation >= 1.8 && f.lengthPitches >= 2.5 && f.metalFraction > 0.05) {
        confidence = 0.80;
        return "Resistor";
    }
    // Cuerpos circulares / elípticos: LED (rojo, verde, muy saturado y brillante) o condensador
    if (f.bodyElongation < 1.6 && f.bodyCircularity > 0.7) {
        const bool ledHue = (hue <= 10.0 || hue >= 160.0 || (hue >= 35.0 && hue <= 90.0));
        if (ledHue && f.bodySat > 120.0 && f.bodyVal > 180.0) {
            confidence = 0.70;
            return "LED";
        }
        confidence = 0.65;
        return "Capacitor";
    }

    // Respaldo: reglas geométricas originales (área + relación de aspecto)
    confidence = 0.40;
    return ComponentSegmenter().classifyByGeometry(f.area, f.elongation);
}

cv::Mat ComponentSegmenter::filterBoardBackground(const cv::Mat& inputImage, const cv::Mat& boardMask) {
    cv::Mat result;
    if (!boardMask.empty() && boardMask.size() == inputImage.size()) {
        cv::bitwise_and(inputImage, inputImage, result, boardMask);
    } else {
        result = inputImage.clone();
    }
    return result;
}

std::string ComponentSegmenter::classifyByGeometry(double area, double aspectRatio) {
    if (aspectRatio > 1.8 && area < 3000.0) {
        return "Resistor";
    } else if (aspectRatio <= 1.8 && area < 1500.0) {
        return "LED";
    } else if (area >= 1500.0) {
        return "IC_DIP";
    }
    return "Unknown";
}
