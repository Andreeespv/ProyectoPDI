#include "ui/MainWindow.h"
#include <QApplication>
#include <QFont>
#include <QStyleFactory>

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("ProtoboardAnalyzer");
    QApplication::setOrganizationName("PDI-Team");
    QApplication::setStyle(QStyleFactory::create("Fusion"));

    QFont defaultFont("Segoe UI", 9);
    app.setFont(defaultFont);

    MainWindow window;
    window.show();

    return app.exec();
}
