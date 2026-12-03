// =====================================================================
// Prueba de la GUI de calibración (sin interacción): abre la ventana de
// diagnóstico y el editor de esquinas, aplica esquinas manuales por código
// y guarda capturas de cada paso. Útil con QT_QPA_PLATFORM=offscreen.
// Uso: test_gui_calibracion <dir_salida> [imagen] [x1,y1,x2,y2,x3,y3,x4,y4]
// =====================================================================

#include "ui/CornerAdjustDialog.h"
#include "ui/GridCalibrationDialog.h"
#include "vision/ProtoboardAnalyzer.h"

#include <QApplication>
#include <QDir>
#include <QTimer>

#include <cstdio>
#include <iostream>

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    if (argc < 2) {
        std::cerr << "Uso: test_gui_calibracion <dir_salida> [imagen] [esquinas]\n";
        return 2;
    }
    const QString out = QString::fromLocal8Bit(argv[1]);
    QDir().mkpath(out);

    pdi::ProtoboardAnalyzer analyzer;
    if (argc >= 3) {
        if (!analyzer.loadImage(QString::fromLocal8Bit(argv[2]))) {
            std::cerr << "No se pudo cargar la imagen\n";
            return 2;
        }
    } else {
        analyzer.generateDemoBoard();
    }

    auto grabWidget = [&](QWidget& w, const QString& name) {
        w.show();
        for (int i = 0; i < 5; ++i) app.processEvents();
        w.grab().save(out + "/" + name);
    };

    // 1) Ventana de calibración con detección automática
    pdi::GridCalibrationDialog dlg(&analyzer);
    dlg.resize(1500, 860);
    dlg.show();
    app.processEvents();
    dlg.refreshCalibration();
    grabWidget(dlg, "gui_1_automatica.png");

    // 2) Editor de esquinas con las esquinas actuales
    const QVector<QPointF> corners = analyzer.currentBoardCorners();
    std::printf("Esquinas automaticas:");
    for (const auto& p : corners) std::printf(" (%.0f,%.0f)", p.x(), p.y());
    std::printf("\n");
    {
        pdi::CornerAdjustDialog editor(analyzer.getOriginalQImage(), corners, false);
        editor.resize(1100, 760);
        grabWidget(editor, "gui_2_editor_esquinas.png");
    }

    // 3) Esquinas manuales aplicadas por código (como si el usuario las hubiera arrastrado)
    if (argc >= 4) {
        float v[8] = {0};
        if (std::sscanf(argv[3], "%f,%f,%f,%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6],
                        &v[7]) == 8) {
            QVector<QPointF> manual;
            for (int k = 0; k < 4; ++k) manual.append(QPointF(v[2 * k], v[2 * k + 1]));
            analyzer.setManualBoardCorners(manual);
            dlg.refreshCalibration();
            grabWidget(dlg, "gui_3_manual.png");
            std::printf("Manual aplicado: %s\n", analyzer.hasManualBoardCorners() ? "si" : "no");
        }
    }

    // 4) Mapeo de pines con la calibración actual
    const pdi::AnalysisResult res = analyzer.analyzeBoard(1, 1);
    std::printf("Analisis: %s\n", res.summaryMessage.toStdString().c_str());
    for (const auto& c : res.detectedComponents) {
        std::printf("  %-8s %-20s [%s - %s]\n", c.label.toStdString().c_str(), c.type.toStdString().c_str(),
                    c.pinA.toStdString().c_str(), c.pinB.toStdString().c_str());
    }
    analyzer.saveAnnotatedImage(out + "/gui_4_analisis.png");
    return 0;
}
