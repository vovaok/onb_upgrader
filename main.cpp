#include <QCoreApplication>
#include <QCommandLineParser>
#include <QCommandLineOption>
#include <iostream>
#include "objnet/onbupgrader.h"
#include "objnet/objnetmaster.h"
#include "udponbinterface.h"

using namespace Objnet;

uint32_t cid = 0;
QByteArray fw;

bool loadFirmware(QString filename, QDir dir);
void showDevTable(const ObjnetMaster *master);

int main(int argc, char *argv[])
{
    QCoreApplication a(argc, argv);
    QCoreApplication::setApplicationName("OnbUpgrader");
    QCoreApplication::setApplicationVersion("1.0");

    QCommandLineParser parser;
    parser.setApplicationDescription("Upgrade firmware of ONB devices");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption(QCommandLineOption{{"f", "file"}, "Firmware file", "file"});
    parser.addOption(QCommandLineOption{{"p", "path"}, "Directory where search the firmware", "path"});
    parser.addOption(QCommandLineOption{{"c", "classid"}, "Class ID of ONB device (8 hex digits)", "classId"});
//    parser.addOption(QCommandLineOption{{"s", "serial"}, "Serial number of ONB device (8 hex digits)", "serial"});
    parser.addPositionalArgument("command", "One of the commands, if no specifed it's assumed as flash", "flash|list");
    parser.process(a);

    QDir dir(".");
    uint32_t serial = 0;
    QString filename;

    if (parser.isSet("f"))
        filename = parser.value("f");

    if (parser.isSet("p"))
        dir.setPath(parser.value("p"));

    if (parser.isSet("c"))
        cid = parser.value("c").toUInt(nullptr, 16);

//    if (parser.isSet("s"))
//        serial = parser.value("s").toUInt(nullptr, 16);

    QStringList args = parser.positionalArguments();

    bool flash = (args.isEmpty() || args[0] == "flash");
    bool list = args.size() > 0 && args[0] == "list";

    if (list)
    {
        ObjnetMaster *master = new ObjnetMaster(new UdpOnbInterface());
        qInfo() << "Wait for devices...";
        QTimer::singleShot(1000, [=](){
            showDevTable(master);
            exit(0);
        });
    }

    if (flash)
    {
        if (!loadFirmware(filename, dir))
        {
            qCritical("Firmware file is bad");
            a.exit(2);
        }

        ObjnetMaster *master = new ObjnetMaster(new UdpOnbInterface());
        OnbUpgrader *upg = new OnbUpgrader(master);
        upg->logEvent = [](std::string msg){ std::cout << msg; };

        upg->load(fw.data(), fw.size());

        QTimer *tim = new QTimer(master);
        int timeout = 3000;
        QObject::connect(tim, &QTimer::timeout, [&](){
            if (!master->isConnected())
            {
                if (timeout > 0)
                    timeout -= tim->interval();
                else
                {
                    qCritical() << "Can't establish ONB connection";
                    a.exit(3);
                }
                return;
            }
            if (upg->isIdle())
            {
                qDebug() << "Start scan...";
                upg->scan();
            }
            else if (upg->isReady())
            {
                tim->stop();
                if (!upg->deviceCount())
                {
                    qCritical() << "No devices to upgrade";
                    a.exit(4);
                }
                else
                {
                    showDevTable(master);
                }
                qDebug() << "scan finished";
                upg->start();
            }
        });
        tim->start(200);
        qDebug() << "Wait for devices...";

        QObject::connect(upg, &OnbUpgrader::finished, [&a](){
            a.quit();
        });
    }

    int result = a.exec();

//    if (result)
        this_thread::sleep_for(1s);

    return result;
}


bool loadFirmware(QString filename, QDir dir)
{
    if (filename.isEmpty())
    {
        qWarning() << "no file specified - use the newest one in" << dir.absolutePath();

        QStringList files = dir.entryList(QDir::Files | QDir::NoDotAndDotDot, QDir::Time | QDir::Reversed);
        for (const QString &fname: files)
        {
            if (fname.endsWith(".bin"))
            {
                QFile f(fname);
                if (f.size() > 1024*1024) // file is too big
                    continue;
                if (f.open(QIODevice::ReadOnly))
                {
                    QByteArray ba = f.readAll();
                    f.close();
                    const OnbUpgrader::AppInfo *appinfo = OnbUpgrader::findAppInfo(ba);
                    if (!appinfo)
                        continue;

                    qInfo().noquote() << fname << QString::fromStdString(appinfo->versionString());
                    if (!cid || cid == appinfo->cid)
                    {
                        // берём первую попавшуюся прошивку
                        cid = appinfo->cid;
                        fw = ba;
                        return true;
                    }
                }
            }
        }
    }
    else
    {
        QFile f(dir.filePath(filename));
        if (f.open(QIODevice::ReadOnly))
        {
            fw = f.readAll();
            f.close();
            cid = OnbUpgrader::getClassId(fw);
            return cid;
        }
    }
    return false;
}

void showDevTable(const ObjnetMaster *master)
{
    const int w1 = 12, w2 = 8, w3 = 8, w4 = 6, w5 = 24;

    const QString h1(w1, QChar(u'─'));
    const QString h2(w2, QChar(u'─'));
    const QString h3(w3, QChar(u'─'));
    const QString h4(w4, QChar(u'─'));
    const QString h5(w5, QChar(u'─'));

    qInfo().noquote() << QString("┌─%1─┬─%2─┬─%3─┬─%4─┬─%5─┐")
        .arg(h1).arg(h2).arg(h3).arg(h4).arg(h5);

    qInfo().noquote() << QString("│ %1 │ %2 │ %3 │ %4 │ %5 │")
        .arg("Name", -w1).arg("ClassId", -w2).arg("Serial", -w3)
        .arg("Fw ver", -w4).arg("Build date", -w5);

    qInfo().noquote() << QString("├─%1─┼─%2─┼─%3─┼─%4─┼─%5─┤")
        .arg(h1).arg(h2).arg(h3).arg(h4).arg(h5);

    for (auto it: master->devices())
    {
        ObjnetDevice *dev = it.second;
        if (cid && cid != dev->classId())
            continue;
        qInfo().noquote() << QString("│ %1 │ %2 │ %3 │ %4 │ %5 │")
            .arg(dev->name(), -w1)
            .arg(dev->classId(), -w2, 16)
            .arg(dev->serial(), -w3, 16)
            .arg(dev->versionString(), -w4)
            .arg(dev->buildDate(), -w5);
    }

    qInfo().noquote() << QString("└─%1─┴─%2─┴─%3─┴─%4─┴─%5─┘")
        .arg(h1).arg(h2).arg(h3).arg(h4).arg(h5);
}
