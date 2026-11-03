#include "vision/ProtoboardAnalyzer.h"

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

namespace pdi {

bool ProtoboardAnalyzer::loadImage(const QString& filePath)
{
    m_originalMat = cv::imread(filePath.toStdString(), cv::IMREAD_COLOR);
    if (m_originalMat.empty()) {
        return false;
    }
    m_annotatedMat = m_originalMat.clone();
    return true;
}

void ProtoboardAnalyzer::generateDemoBoard()
{
    // Crear un lienzo blanco-crema simulando una protoboard de 800x500
    m_originalMat = cv::Mat(500, 800, CV_8UC3, cv::Scalar(242, 242, 238));

    // Líneas de buses de alimentación superior e inferior
    cv::line(m_originalMat, cv::Point(40, 45), cv::Point(760, 45), cv::Scalar(40, 40, 220), 2);
    cv::line(m_originalMat, cv::Point(40, 75), cv::Point(760, 75), cv::Scalar(220, 80, 40), 2);
    cv::line(m_originalMat, cv::Point(40, 425), cv::Point(760, 425), cv::Scalar(40, 40, 220), 2);
    cv::line(m_originalMat, cv::Point(40, 455), cv::Point(760, 455), cv::Scalar(220, 80, 40), 2);

    // Canal central de la protoboard
    cv::rectangle(m_originalMat, cv::Rect(40, 235, 720, 30), cv::Scalar(215, 215, 210), cv::FILLED);

    // Dibujar matriz de agujeros (pines)
    for (int col = 60; col <= 740; col += 20) {
        for (int row = 110; row <= 210; row += 25) {
            cv::circle(m_originalMat, cv::Point(col, row), 3, cv::Scalar(90, 90, 90), cv::FILLED);
        }
        for (int row = 290; row <= 390; row += 25) {
            cv::circle(m_originalMat, cv::Point(col, row), 3, cv::Scalar(90, 90, 90), cv::FILLED);
        }
    }

    // Simular Componente 1: Resistencia (cuerpo beige con bandas) entre C5 y C11
    cv::line(m_originalMat, cv::Point(140, 160), cv::Point(260, 160), cv::Scalar(120, 120, 120), 3);
    cv::rectangle(m_originalMat, cv::Rect(170, 148, 60, 24), cv::Scalar(150, 200, 230), cv::FILLED);
    cv::rectangle(m_originalMat, cv::Rect(170, 148, 60, 24), cv::Scalar(60, 90, 120), 2);

    // Simular Componente 2: LED Rojo entre E11 y E15
    cv::circle(m_originalMat, cv::Point(300, 210), 18, cv::Scalar(50, 50, 230), cv::FILLED);
    cv::circle(m_originalMat, cv::Point(300, 210), 18, cv::Scalar(20, 20, 140), 2);

    // Simular Componente 3: Circuito IntegradoDIP-8 cruzando el canal central (Cols 20-23)
    cv::rectangle(m_originalMat, cv::Rect(430, 205, 90, 90), cv::Scalar(45, 45, 45), cv::FILLED);

    // Simular Componente 4: Cable puente verde entre F15 y F21
    cv::line(m_originalMat, cv::Point(340, 290), cv::Point(440, 290), cv::Scalar(40, 180, 40), 6);

    m_annotatedMat = m_originalMat.clone();
}

AnalysisResult ProtoboardAnalyzer::analyzeBoard(int boxId, int photoId)
{
    AnalysisResult result;
    if (m_originalMat.empty()) {
        result.success = false;
        result.summaryMessage = "No hay ninguna imagen cargada para analizar.";
        return result;
    }

    m_annotatedMat = m_originalMat.clone();

    // Preprocesamiento base con OpenCV (Escala de grises + Desenfoque + Borde Canny / Umbralización)
    cv::Mat gray, blurred, edges;
    cv::cvtColor(m_originalMat, gray, cv::COLOR_BGR2GRAY);
    cv::GaussianBlur(gray, blurred, cv::Size(5, 5), 1.5);
    cv::Canny(blurred, edges, 50, 150);

    // Dilatar bordes para agrupar cuerpos de componentes
    cv::Mat kernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(5, 5));
    cv::Mat dilated;
    cv::dilate(edges, dilated, kernel);

    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(dilated, contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

    int compIndex = 1;
    for (const auto& contour : contours) {
        cv::Rect bbox = cv::boundingRect(contour);
        double area = bbox.area();

        // Filtrar ruido pequeño (agujeros sueltos) y bordes gigantes de toda la placa
        if (area < 700 || area > (m_originalMat.cols * m_originalMat.rows * 0.45)) {
            continue;
        }

        ComponentRecord comp;
        comp.boxId = boxId;
        comp.photoId = photoId;
        comp.boundingBox = QRect(bbox.x, bbox.y, bbox.width, bbox.height);

        // Clasificación heurística inicial de ejemplo (lista para reemplazar por clasificador / CNN / color)
        double aspect = static_cast<double>(bbox.width) / std::max(1, bbox.height);
        if (aspect > 2.2) {
            comp.type = "Resistencia / Cable";
            comp.label = QString("R/W-%1").arg(compIndex);
            comp.confidence = 0.88;
        } else if (aspect >= 0.8 && aspect <= 1.3 && area > 2500) {
            comp.type = "Circuito Integrado (IC)";
            comp.label = QString("U%1").arg(compIndex);
            comp.confidence = 0.92;
        } else {
            comp.type = "LED / Componente";
            comp.label = QString("COMP-%1").arg(compIndex);
            comp.confidence = 0.84;
        }

        // Estimación aproximada de columna/fila en la protoboard según posición (x, y)
        int approxColA = std::max(1, bbox.x / 20);
        int approxColB = std::max(1, (bbox.x + bbox.width) / 20);
        QChar rowChar = (bbox.y < m_originalMat.rows / 2) ? 'C' : 'F';
        comp.pinA = QString("%1%2").arg(rowChar).arg(approxColA);
        comp.pinB = QString("%1%2").arg(rowChar).arg(approxColB);

        result.detectedComponents.append(comp);

        // Dibujar bounding box y etiqueta sobre m_annotatedMat
        cv::rectangle(m_annotatedMat, bbox, cv::Scalar(0, 180, 60), 2);
        cv::circle(m_annotatedMat, cv::Point(bbox.x, bbox.y + bbox.height / 2), 4, cv::Scalar(255, 0, 0), cv::FILLED);
        cv::circle(m_annotatedMat, cv::Point(bbox.x + bbox.width, bbox.y + bbox.height / 2), 4, cv::Scalar(255, 0, 0), cv::FILLED);

        std::string tag = (comp.label + " [" + comp.pinA + "-" + comp.pinB + "]").toStdString();
        cv::putText(m_annotatedMat, tag, cv::Point(bbox.x, std::max(15, bbox.y - 6)),
                    cv::FONT_HERSHEY_SIMPLEX, 0.45, cv::Scalar(10, 90, 20), 1, cv::LINE_AA);

        ++compIndex;
    }

    // Comprobar conexiones entre componentes que compartan columna en la misma mitad de la protoboard
    for (int i = 0; i < result.detectedComponents.size(); ++i) {
        for (int j = i + 1; j < result.detectedComponents.size(); ++j) {
            const auto& c1 = result.detectedComponents[i];
            const auto& c2 = result.detectedComponents[j];

            if (c1.pinB == c2.pinA || c1.pinA == c2.pinA || c1.pinB == c2.pinB) {
                ConnectionRecord conn;
                conn.photoId = photoId;
                conn.fromComponentId = i + 1;
                conn.toComponentId = j + 1;
                conn.nodeName = QString("Nodo compartido (%1 <-> %2)").arg(c1.label, c2.label);
                conn.isValid = true;
                result.detectedConnections.append(conn);
            }
        }
    }

    result.success = true;
    result.summaryMessage = QString("Análisis completado: %1 componente(s) y %2 conexión(es) detectadas.")
                                .arg(result.detectedComponents.size())
                                .arg(result.detectedConnections.size());
    return result;
}

QImage ProtoboardAnalyzer::getAnnotatedQImage() const
{
    return cvMatToQImage(m_annotatedMat);
}

QImage ProtoboardAnalyzer::getOriginalQImage() const
{
    return cvMatToQImage(m_originalMat);
}

bool ProtoboardAnalyzer::hasImage() const
{
    return !m_originalMat.empty();
}

QImage ProtoboardAnalyzer::cvMatToQImage(const cv::Mat& mat)
{
    if (mat.empty()) {
        return QImage();
    }

    if (mat.type() == CV_8UC3) {
        cv::Mat rgb;
        cv::cvtColor(mat, rgb, cv::COLOR_BGR2RGB);
        return QImage(rgb.data, rgb.cols, rgb.rows, static_cast<int>(rgb.step), QImage::Format_RGB888).copy();
    } else if (mat.type() == CV_8UC1) {
        return QImage(mat.data, mat.cols, mat.rows, static_cast<int>(mat.step), QImage::Format_Grayscale8).copy();
    }
    return QImage();
}

} // namespace pdi
