// =====================================================================
// Herramienta de validación de la calibración geométrica (etapas 1-4)
// ---------------------------------------------------------------------
// Uso: test_calibracion <dir_salida> <imagen> [<imagen> ...]
//   Cada imagen puede llevar un recorte opcional: ruta@x,y,w,h
//   Guarda <nombre>_e1.png .. _e4.png en el directorio de salida y muestra
//   un resumen (método, esquinas, paso, columnas, buses, RMS, tiempo).
// =====================================================================

#include "vision/BoardCalibrator.h"
#include "vision/ProtoboardAnalyzer.h"

#include <QCoreApplication>
#include <QImage>

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

int main(int argc, char** argv)
{
    if (argc < 3) {
        std::cerr << "Uso: test_calibracion <dir_salida> <imagen>[@x,y,w,h] ...\n";
        return 2;
    }
    const fs::path outDir = argv[1];
    fs::create_directories(outDir);
    int failures = 0;

    // Modo --demo: analiza la placa demo sintética y lista los pines mapeados con la grilla ajustada
    if (std::string(argv[2]) == "--demo") {
        QCoreApplication app(argc, argv);
        pdi::ProtoboardAnalyzer analyzer;
        analyzer.setDetectionMode(pdi::DetectionMode::Auto);
        analyzer.generateDemoBoard();
        const pdi::AnalysisResult res = analyzer.analyzeBoard(1, 1);
        std::printf("Demo (%s): %d componentes\n", res.detectionSource.toStdString().c_str(),
                    static_cast<int>(res.detectedComponents.size()));
        for (const auto& c : res.detectedComponents) {
            std::printf("  %-10s %-22s [%s - %s] box(%d,%d %dx%d)\n", c.label.toStdString().c_str(),
                        c.type.toStdString().c_str(), c.pinA.toStdString().c_str(), c.pinB.toStdString().c_str(),
                        c.boundingBox.x(), c.boundingBox.y(), c.boundingBox.width(), c.boundingBox.height());
        }
        analyzer.saveAnnotatedImage(QString::fromStdString((outDir / "demo_analisis.png").string()));
        const auto& cal = analyzer.boardCalibration();
        cv::Mat s1, s2, s3, s4;
        cv::Mat demo;
        cv::cvtColor(cv::Mat(analyzer.getOriginalQImage().height(), analyzer.getOriginalQImage().width(), CV_8UC3,
                             const_cast<uchar*>(analyzer.getOriginalQImage().bits()),
                             static_cast<size_t>(analyzer.getOriginalQImage().bytesPerLine())),
                     demo, cv::COLOR_RGB2BGR);
        pdi::BoardCalibrator::renderStages(demo, cal, s1, s2, s3, s4);
        cv::imwrite((outDir / "demo_e4.png").string(), s4);
        return 0;
    }

    for (int i = 2; i < argc; ++i) {
        std::string arg = argv[i];
        // Esquinas manuales opcionales: ruta[@recorte]#x1,y1,x2,y2,x3,y3,x4,y4 (P1..P4)
        std::vector<cv::Point2f> manual;
        const auto hash = arg.find('#');
        if (hash != std::string::npos) {
            float v[8] = {0};
            if (std::sscanf(arg.c_str() + hash + 1, "%f,%f,%f,%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4],
                            &v[5], &v[6], &v[7]) == 8) {
                for (int k = 0; k < 4; ++k) manual.emplace_back(v[2 * k], v[2 * k + 1]);
            }
            arg = arg.substr(0, hash);
        }
        cv::Rect crop;
        const auto at = arg.find('@');
        if (at != std::string::npos) {
            int x = 0, y = 0, w = 0, h = 0;
            std::sscanf(arg.c_str() + at + 1, "%d,%d,%d,%d", &x, &y, &w, &h);
            crop = cv::Rect(x, y, w, h);
            arg = arg.substr(0, at);
        }
        cv::Mat img = cv::imread(arg, cv::IMREAD_COLOR);
        if (img.empty()) {
            std::cerr << "No se pudo leer " << arg << "\n";
            ++failures;
            continue;
        }
        if (crop.area() > 0) {
            img = img(crop & cv::Rect(0, 0, img.cols, img.rows)).clone();
            cv::imwrite((outDir / (fs::path(arg).stem().string() + "_input.png")).string(), img);
        }

        const auto t0 = std::chrono::steady_clock::now();
        const pdi::BoardCalibration cal = pdi::BoardCalibrator::calibrate(img, manual);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

        cv::Mat s1, s2, s3, s4;
        pdi::BoardCalibrator::renderStages(img, cal, s1, s2, s3, s4);
        const std::string stem = (outDir / fs::path(arg).stem()).string();
        cv::imwrite(stem + "_e1.png", s1);
        cv::imwrite(stem + "_e2.png", s2);
        cv::imwrite(stem + "_e3.png", s3);
        cv::imwrite(stem + "_e4.png", s4);

        // Diagnóstico: candidatos a agujero en la foto original (verde = red periódica, rojo = descartado)
        {
            std::vector<cv::Point2f> rej;
            double pitch = 0;
            const auto holes = pdi::BoardCalibrator::detectHoles(img, 0.0, nullptr, &pitch, &rej);
            cv::Mat dbg = img.clone();
            for (const auto& p : rej) cv::circle(dbg, p, 2, cv::Scalar(0, 0, 255), cv::FILLED);
            for (const auto& p : holes) cv::circle(dbg, p, 3, cv::Scalar(0, 220, 0), 1);
            cv::imwrite(stem + "_e0.png", dbg);
            std::printf("    [foto original] paso %.1f px, %zu agujeros en red, %zu descartados\n", pitch,
                        holes.size(), rej.size());
        }

        const auto& L = cal.lattice;
        int buses = 0;
        for (bool b : L.busPresent) buses += b ? 1 : 0;
        std::printf("%-28s %5.0f ms | %s\n", fs::path(arg).filename().string().c_str(), ms, cal.method.c_str());
        std::printf("    esquinas: (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f) | rect %dx%d\n", cal.quad[0].x,
                    cal.quad[0].y, cal.quad[1].x, cal.quad[1].y, cal.quad[2].x, cal.quad[2].y, cal.quad[3].x,
                    cal.quad[3].y, cal.rectifiedSize.width, cal.rectifiedSize.height);
        if (L.valid) {
            std::printf("    grilla: %d cols x 10 filas + %d buses | paso %.1f x %.1f px | agujeros %zu, asignados %d | RMS %.2f px\n",
                        L.numCols, buses, L.pitchX, L.pitchY, L.holes.size(), L.matchedHoles, L.rmsPx);
        } else {
            std::printf("    grilla NO ajustada: %s (agujeros %zu)\n", L.failReason.c_str(), L.holes.size());
            ++failures;
        }
    }
    return failures == 0 ? 0 : 1;
}
