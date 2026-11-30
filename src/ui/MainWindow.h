#pragma once

#include "database/DatabaseManager.h"
#include "vision/ProtoboardAnalyzer.h"

#include <QImage>
#include <QMainWindow>

class QActionGroup;
class QDragEnterEvent;
class QDropEvent;
class QListWidgetItem;
class QTableWidgetItem;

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
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void onCreateNewBox();
    void onDeleteCurrentBox();
    void onBoxSelectionChanged(int index);
    void onDetectionModeActionTriggered();
    void onConfidenceDialogRequested();
    void onLoadPhoto();
    void onAnalyzeBoard();
    void onPhotoHistorySelected();
    void onDeleteSelectedPhoto();
    void onOpenCalibrationDialog();

    // Consultas, edición de valor, selección interactiva y topología de nodos
    void onQueryFilterChanged();
    void onClearQueryFilter();
    void onComponentRowSelected();
    void onComponentTableItemChanged(QTableWidgetItem* item);
    void onTopologyItemDoubleClicked(QListWidgetItem* item);
    void onToggleShowOriginal(bool checked);
    void onClearComponentSelection();
    void onShowQuickHelp();

    // Acciones de exportación desde GUI (Botón y Menú)
    void onExportReportDialog();
    void onExportCsv();
    void onExportJson();
    void onExportSpice();
    void onExportAnnotatedImage();

private:
    void applyDesktopTheme();
    void setupTopMenus();
    bool loadPhotoFromFilePath(const QString& filePath);
    void updateActiveImageBanner(const QString& displayName);
    QString formatComponentConnectionsSummary(const pdi::ComponentRecord& comp,
                                              const QVector<pdi::NodeTopologyRecord>& topologies) const;
    void refreshBoxesCombo();
    void refreshBoxSummaryBanner();
    void refreshTypeFilterCombo();
    void refreshPhotosForCurrentBox();
    void runLivePreviewIfEnabled();
    void populateAnalysisTables(const QVector<pdi::ComponentRecord>& components,
                                const QVector<pdi::ConnectionRecord>& connections,
                                const QVector<pdi::NodeTopologyRecord>& topologies);
    void updateSelectedComponentCard(int selectedRow);
    void updateCanvasImage(const QImage& img);
    void redrawCurrentCanvas(int highlightRow = -1);
    int findComponentAtCanvasPos(const QPoint& labelPos) const;
    int currentBoxId() const;
    int ensureActivePhotoAnalyzed();
    void performExportWithFilter(const QString& defaultExt, const QString& fileFilter);

    Ui::MainWindow* ui;
    pdi::DatabaseManager m_db;
    pdi::ProtoboardAnalyzer m_analyzer;
    pdi::GridCalibrationDialog* m_calibrationDialog = nullptr;
    QActionGroup* m_modeActionGroup = nullptr;
    int m_confidencePercent = 35;
    QString m_currentImagePath;
    QString m_lastBannerText;
    QImage m_currentDisplayedImage;
    pdi::AnalysisResult m_livePreviewResult;
    QVector<pdi::ComponentRecord> m_displayedComponents;
    QVector<pdi::NodeTopologyRecord> m_displayedTopologies;
    int m_currentPhotoId = -1;
};
