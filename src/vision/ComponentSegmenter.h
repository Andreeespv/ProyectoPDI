#ifndef COMPONENT_SEGMENTER_H
#define COMPONENT_SEGMENTER_H

#include <opencv2/opencv.hpp>
#include <vector>
#include <string>

struct DetectedComponent {
    std::string type;       // "Resistor", "LED", "IC_DIP", o "Unknown"
    cv::Rect boundingBox;   // Coordenadas del componente en la imagen rectificada
    cv::Point2f centroid;   // Centroide geométrico
    double area;            // Área en píxeles
    double aspectRatio;     // Relación de aspecto ancho/alto

    cv::Point2f pinA_point;
    cv::Point2f pinB_point;
    std::string pinA_grid;
    std::string pinB_grid;
};

class ComponentSegmenter {
public:
    ComponentSegmenter();
    ~ComponentSegmenter();

    std::vector<DetectedComponent> processImage(const cv::Mat& warpedBoardImage, const cv::Mat& boardMask);

private:
    cv::Mat filterBoardBackground(const cv::Mat& inputImage, const cv::Mat& boardMask);
    std::string classifyByGeometry(double area, double aspectRatio);
};

#endif // COMPONENT_SEGMENTER_H