#include "include/mainwindow.h"

#include <QApplication>
#include <QDebug>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    MainWindow w;
    qRegisterMetaType<TopBarData>("TopBarData");
    w.showFullScreen();
    return QApplication::exec();
}
