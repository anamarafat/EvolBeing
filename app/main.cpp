#include "Gui2DWindow.hpp"
#include <QApplication>

int main(int argc, char* argv[])
{
    /* Code to invoke QT*/
    QApplication app(argc, argv);

    Gui2DWindow window;
    window.show();

    return app.exec();
}