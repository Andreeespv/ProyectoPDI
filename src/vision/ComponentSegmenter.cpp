#include "ComponentSegmenter.h"
#include <cmath>
#include <algorithm>
#include <string>
#include <QDebug>

// ---------------------------------------------------------
// Función auxiliar para mapear un punto (x,y) a la grilla lógica
// ---------------------------------------------------------
namespace {
std::string mapPointToGridPin(int x, int y, int imgW, int imgH) {
    // Escalar coordenadas al marco canónico calibrado 800x500
    double normX = (imgW > 0) ? (static_cast<double>(x) * 800.0 / imgW) : x;
    double normY = (imgH > 0) ? (static_cast<double>(y) * 500.0 / imgH) : y;

    int col = std::clamp(static_cast<int>(std::round((normX - 60.0) / 20.0)) + 1, 1, 35);

    // Buses de alimentación
    if (normY < 90.0) {
        return (normY < 62.0) ? "BUS+ (Sup)" : "BUS- (Sup)";
    }
    if (normY > 410.0) {
        return (normY < 439.0) ? "BUS+ (Inf)" : "BUS- (Inf)";
    }

    // Mitad superior (Filas A-E)
    if (normY < 250.0) {
        const char rowsTop[] = {'A', 'B', 'C', 'D', 'E'};
        int rIdx = std::clamp(static_cast<int>(std::round((normY - 110.0) / 25.0)), 0, 4);
        return std::string(1, rowsTop[rIdx]) + std::to_string(col);
    }

    // Mitad inferior (Filas F-J)
    const char rowsBot[] = {'F', 'G', 'H', 'I', 'J'};
    int rIdx = std::clamp(static_cast<int>(std::round((normY - 290.0) / 25.0)), 0, 4);
    return std::string(1, rowsBot[rIdx]) + std::to_string(col);
}
}

ComponentSegmenter::ComponentSegmenter() {}

ComponentSegmenter::~ComponentSegmenter() {}

std::vector<DetectedComponent> ComponentSegmenter::processImage(const cv::Mat& warpedBoardImage, const cv::Mat& boardMask) {
    qDebug() << "--- INICIANDO PROCESS IMAGE ---";
    qDebug() << "¿La imagen está vacía? :" << warpedBoardImage.empty();
    std::vector<DetectedComponent> detectedComponents;

    if (warpedBoardImage.empty()) return detectedComponents;

    cv::Mat isolatedElements = filterBoardBackground(warpedBoardImage, boardMask);

    cv::Mat gray, thresh;
    if (isolatedElements.channels() == 3) {
        cv::cvtColor(isolatedElements, gray, cv::COLOR_BGR2GRAY);
    } else {
        gray = isolatedElements;
    }

    cv::GaussianBlur(gray, gray, cv::Size(5, 5), 0);
    cv::threshold(gray, thresh, 50, 255, cv::THRESH_BINARY + cv::THRESH_OTSU);

    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(thresh, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

    int imgW = warpedBoardImage.cols;
    int imgH = warpedBoardImage.rows;

    for (const auto& contour : contours) {
        cv::Rect rect = cv::boundingRect(contour);
        double area = cv::contourArea(contour);

        if (area > 40.0 && area < 10000.0) {
            double aspectWidth = static_cast<double>(rect.width);
            double aspectHeight = static_cast<double>(rect.height);
            double aspectRatio = (aspectHeight > 0) ? (aspectWidth / aspectHeight) : 0.0;
            if (aspectRatio < 1.0 && aspectRatio > 0.0) {
                aspectRatio = 1.0 / aspectRatio;
            }

            std::string componentType = classifyByGeometry(area, aspectRatio);

            DetectedComponent comp;
            comp.type = componentType;
            comp.boundingBox = rect;
            comp.centroid = cv::Point2f(rect.x + rect.width / 2.0f, rect.y + rect.height / 2.0f);
            comp.area = area;
            comp.aspectRatio = aspectRatio;

            // ---------------------------------------------------------
            // OBJETIVO 3 (O3) - T3.1.1 y T3.1.2
            // ---------------------------------------------------------
            cv::Point2f termA, termB;

            // T3.1.1: Cálculo de centroide en pines detectados (Dinámico por orientación)
            if (componentType == "IC_DIP") {
                // Circuitos integrados: los pines están arriba y abajo de la muesca central
                termA = cv::Point2f(rect.x + 6, rect.y + 6);
                termB = cv::Point2f(rect.x + rect.width - 6, rect.y + rect.height - 6);
            } else {
                // Componentes pasivos de 2 terminales (Resistencias, LEDs, etc.)
                if (rect.width > rect.height) {
                    // Orientación Horizontal: pines a la izquierda y derecha
                    termA = cv::Point2f(rect.x, rect.y + rect.height / 2.0f);
                    termB = cv::Point2f(rect.x + rect.width, rect.y + rect.height / 2.0f);
                } else {
                    // Orientación Vertical: pines arriba y abajo
                    termA = cv::Point2f(rect.x + rect.width / 2.0f, rect.y);
                    termB = cv::Point2f(rect.x + rect.width / 2.0f, rect.y + rect.height);
                }
            }

            // T3.1.2: Mapeo de proximidad de pines hacia los nodos lógicos
            comp.pinA_point = termA;
            comp.pinB_point = termB;

            // Mapeo lógico en formato texto (ej. "A15", "F12")
            comp.pinA_grid = mapPointToGridPin(static_cast<int>(termA.x), static_cast<int>(termA.y), imgW, imgH);
            comp.pinB_grid = mapPointToGridPin(static_cast<int>(termB.x), static_cast<int>(termB.y), imgW, imgH);
            // ---------------------------------------------------------
            // DIAGNÓSTICO O3: Imprimir resultados usando QDebug (Nativo de Qt)
            qDebug() << "[O3 OK] Componente:" << componentType.c_str()
                     << " | Orientacion:" << ((rect.width > rect.height) ? "Horizontal" : "Vertical");
            qDebug() << "        -> Pin A: Pixeles(" << termA.x << ", " << termA.y << ") = Nodo Grilla [" << comp.pinA_grid.c_str() << "]";
            qDebug() << "        -> Pin B: Pixeles(" << termB.x << ", " << termB.y << ") = Nodo Grilla [" << comp.pinB_grid.c_str() << "]";


            detectedComponents.push_back(comp);
        }
    }

    return detectedComponents;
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