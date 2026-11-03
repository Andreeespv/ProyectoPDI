#pragma once

#include "database/DatabaseManager.h"
#include "vision/ProtoboardAnalyzer.h"

#include <QMainWindow>
#include <QImage>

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
    void onLoadPhoto();
    void onGenerateDemoBoard();
    void onAnalyzeBoard();
    void onPhotoHistorySelected();

private:
    void refreshBoxesCombo();
    void refreshPhotosForCurrentBox();
    void populateAnalysisTables(const QVector<pdi::ComponentRecord>& components,
                                const QVector<pdi::ConnectionRecord>& connections);
    void updateCanvasImage(const QImage& img);
    int currentBoxId() const;

    Ui::MainWindow* ui;
    pdi::DatabaseManager m_db;
    pdi::ProtoboardAnalyzer m_analyzer;
    QString m_currentImagePath;
    QImage m_currentDisplayedImage;
};
