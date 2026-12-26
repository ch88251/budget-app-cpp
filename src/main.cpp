#include "ui/MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QMessageBox>
#include <QStandardPaths>
#include <QStyleFactory>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("budget"));
    QApplication::setApplicationDisplayName(QStringLiteral("Budget"));
    QApplication::setApplicationVersion(QStringLiteral("1.0"));
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); // amounts are US dollars

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption file(QStringLiteral("db"), QStringLiteral("Budget file to use."), QStringLiteral("path"));
    parser.addOption(file);
    parser.process(app);

    QString path = parser.value(file);
    if (path.isEmpty()) {
        const QDir dir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
        dir.mkpath(QStringLiteral("."));
        path = dir.filePath(QStringLiteral("budget.db"));
    }

    try {
        Store store(path);
        MainWindow window(store);
        window.show();
        return QApplication::exec();
    } catch (const std::exception &e) {
        QMessageBox::critical(nullptr, QStringLiteral("Budget"), QString::fromUtf8(e.what()));
        return 1;
    }
}
