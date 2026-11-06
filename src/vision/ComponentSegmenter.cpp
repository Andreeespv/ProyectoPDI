#include "ComponentSegmenter.h"

ComponentSegmenter::ComponentSegmenter() {}

ComponentSegmenter::~ComponentSegmenter() {}

std::vector<DetectedComponent> ComponentSegmenter::processImage(const cv::Mat& warpedBoardImage, const cv::Mat& boardMask) {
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