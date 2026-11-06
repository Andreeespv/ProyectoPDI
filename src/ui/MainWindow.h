#pragma once

#include "database/DatabaseManager.h"
#include "vision/ProtoboardAnalyzer.h"
#include "vision/ComponentSegmenter.h"

#include <QImage>
#include <QMainWindow>
#include <vector>

class QListWidgetItem;

namespace pdi {
class GridCalibrationDialog;
}

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

protected:
    void resizeEvent(QResizeEvent* event) override;

private slots:
    void onCreateNewBox();
    void onBoxSelectionChanged(int index);
    void onRoboflowSampleSelected(int index);
    void onLoadPhoto();
    void onGenerateDemoBoard();
    void onAnalyzeBoard();
    void onPhotoHistorySelected();

    // Consultas de componentes y topología de nodos
    void onQueryFilterChanged();
    void onClearQueryFilter();
    void onTopologyItemDoubleClicked(QListWidgetItem* item);

    // Acciones de exportación desde GUI (Botón y Menú)
    void onExportReportDialog();
    void onExportCsv();
    void onExportJson();
    void onExportSpice();

private:
    void refreshBoxesCombo();
    void refreshRoboflowSamplesCombo();
    void refreshTypeFilterCombo();
    void refreshPhotosForCurrentBox();
    void populateAnalysisTables(const QVector<pdi::ComponentRecord>& components,
                                const QVector<pdi::ConnectionRecord>& connections,
                                const QVector<pdi::NodeTopologyRecord>& topologies);
    void updateCanvasImage(const QImage& img);
    int currentBoxId() const;
    int ensureActivePhotoAnalyzed();
    void performExportWithFilter(const QString& defaultExt, const QString& fileFilter);

    Ui::MainWindow* ui;
    pdi::DatabaseManager m_db;
    pdi::ProtoboardAnalyzer m_analyzer;
    pdi::GridCalibrationDialog* m_calibrationTab = nullptr;
    QString m_currentImagePath;
    QImage m_currentDisplayedImage;
    int m_currentPhotoId = -1;

    // Miembros integrados para OE2
    ComponentSegmenter m_segmenter;
    std::vector<DetectedComponent> m_currentDetectedComponents;
};