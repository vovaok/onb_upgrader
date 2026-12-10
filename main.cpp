#include <QCoreApplication>
#include <QCommandLineParser>
#include <QCommandLineOption>
#include "objnet/onbupgrader.h"
#include "objnet/objnetmaster.h"
#include "udponbinterface.h"

using namespace Objnet;

uint32_t cid = 0;
QByteArray fw;

int main(int argc, char *argv[])
{
    QCoreApplication a(argc, argv);
    QCoreApplication::setApplicationName("OnbUpgrader");
    QCoreApplication::setApplicationVersion("1.0");

    QCommandLineParser parser;
    parser.setApplicationDescription("Upgrade firmware of ONB devices");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption(QCommandLineOption{{"p", "path"}, "Directory where search the firmware", "path"});
    parser.addOption(QCommandLineOption{{"c", "classid"}, "Class ID of ONB device (8 hex digits)", "classId"});
    parser.addPositionalArgument("file", "Filename of the firmware");
    parser.process(a);

    QDir dir(".");
    if (parser.isSet("p"))
        dir.setPath(parser.value("path"));

    if (parser.isSet("c"))
        cid = parser.value("classId").toInt(nullptr, 16);

    QStringList args = parser.positionalArguments();
    if (args.isEmpty())
    {
        // имя файла не указано - пытаемся найти по classId
        if (!cid)
        {
            qCritical() << "You should give filename or classId";
            parser.showHelp(1);
        }

        QStringList files = dir.entryList(QDir::Files | QDir::NoDotAndDotDot);
        for (const QString &fname: files)
        {
            if (fname.endsWith(".bin"))
            {
                QFile f(fname);
                if (f.size() > 1024*1024) // file is too big
                    continue;
                if (f.open(QIODevice::ReadOnly))
                {
                    fw = f.readAll();
                    f.close();
                    if (OnbUpgrader::checkClass(fw.data(), fw.size(), cid))
                        break;
                    fw.clear();
                }
            }
        }
    }
    else
    {
        QFile f(dir.filePath(args[0]));
        if (f.open(QIODevice::ReadOnly))
        {
            fw = f.readAll();
            f.close();
            cid = OnbUpgrader::getClassId(fw.data(), fw.size());
        }
    }

    if (fw.isEmpty() || !cid)
    {
        qCritical("Firmware file is bad");
        return 2;
    }

    ObjnetMaster *master = new ObjnetMaster(new UdpOnbInterface());
    OnbUpgrader upg(master);
    upg.logEvent = [](std::string msg){ qInfo().noquote() << QString::fromStdString(msg); };

    upg.load(fw.data(), fw.size());

    QObject::connect(&upg, &OnbUpgrader::finished, [&a](){
        a.quit();
    });

    upg.scan();

    QTimer tim;
    QObject::connect(&tim, &QTimer::timeout, [=](){
        for (auto &e: master->devices())
        {
            ObjnetDevice *dev = e.second;
            if (dev->classId() == cid)
                qInfo() << dev->name() << "netaddr:" << dev->netAddress() << "classId:" << dev->classId() << "serial:" << dev->serial();
        }
    });
    tim.start(200);

    return a.exec();
}
