#include "MemoriesModel.h"
#include "qqmlapplicationengine.h"
#include <QtQml/qqml.h>   // declares qmlRegisterSingletonType/Instance
#include <QQmlEngine>
#include <QQmlApplicationEngine>
#include <QJSEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QGuiApplication>
#include <QStyleHints>
#include <QDir>
#include <QFile>
#include <QLocale>

#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <windows.h>
#include <csignal>
#include <conio.h>
#include <ntsecapi.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#endif

#include <cstring>
#include <iostream>

// Include lots of our headers
#include "logcategories.h"
#include "wfviewtypes.h"
#include "prefs.h"
#include "commhandler.h"
#include "rigcommander.h"
#include "icomcommander.h"
#include "kenwoodcommander.h"
#include "yaesucommander.h"
#include "freqmemory.h"
#include "rigidentities.h"
#include "repeaterattributes.h"

#include "packettypes.h"
#include "rigserver.h"
#include "icomserver.h"
#include "kenwoodserver.h"
#include "yaesuserver.h"
#include "rigctld.h"
#include "audiodevices.h"
#include "cachingqueue.h"
#include "mcphooks.h"

#ifdef WFVIEW_MCP
#include "mcpprobe.h"
#endif

#include "cluster.h"
#include "colorprefs.h"
#include "tciserver.h"

#include "usbcontroller.h"
#include "ControllerController.h"

#include "MainController.h"
#include "ReceiverController.h"
#include "RigCreatorController.h"
#include "SelectRadioController.h"
#include "CWSenderController.h"

#include "waterfallitem.h"
#include "spectrumitem.h"



#include "MeterItem.h"
#include "AnalogMeterItem.h"
#include "DebugController.h"

#include "logcategories.h"
#include "LoggingController.h"
#include "McpController.h"

bool debugMode=false;

// MCP options are parsed in every build, so a build without MCP support can
// say so instead of rejecting the flags.
struct McpCommandLine
{
    bool use = false;
    quint16 port = 8765;
    QString bind = QStringLiteral("127.0.0.1");
    QString token;
    bool allowWrite = false;
    QString error;
};
static McpCommandLine mcpArgs;

// Returns true if argv[*i] is an MCP option, consuming its value if it has one.
static bool parseMcpArg(int argc, char* argv[], int* i)
{
    const QString arg = QString::fromLocal8Bit(argv[*i]);
    if (arg == QStringLiteral("--use-mcp")) {
        mcpArgs.use = true;
        return true;
    }
    if (arg == QStringLiteral("--mcp-allow-write")) {
        mcpArgs.allowWrite = true;
        return true;
    }

    auto value = [&](const QString& name, QString* out) {
        if (arg == name) {
            if (*i + 1 < argc)
                *out = QString::fromLocal8Bit(argv[++*i]);
            else
                mcpArgs.error = name + QStringLiteral(" needs a value");
            return true;
        }
        if (arg.startsWith(name + QLatin1Char('='))) {
            *out = arg.mid(name.size() + 1);
            return true;
        }
        return false;
    };

    QString port;
    if (value(QStringLiteral("--mcp-port"), &port)) {
        bool ok = false;
        const uint number = port.toUInt(&ok);
        if (!ok || number == 0 || number > 65535)
            mcpArgs.error = QStringLiteral("Invalid --mcp-port: ") + port;
        else
            mcpArgs.port = quint16(number);
        return true;
    }
    return value(QStringLiteral("--mcp-bind"), &mcpArgs.bind) || value(QStringLiteral("--mcp-token"), &mcpArgs.token);
}

// Call after parsing. Returns false if the MCP options are unusable.
static bool finishMcpArgs()
{
    if (!mcpArgs.error.isEmpty()) {
        std::cerr << mcpArgs.error.toStdString() << "\n";
        return false;
    }
    if (mcpArgs.token.isEmpty())
        mcpArgs.token = qEnvironmentVariable("WFVIEW_MCP_TOKEN");
#ifndef WFVIEW_MCP
    if (mcpArgs.use)
        std::cerr << "This build has no MCP support (build with qmake CONFIG+=mcp); ignoring --use-mcp.\n";
    mcpArgs.use = false;
#endif
    return true;
}

// wfview's GUI starts MCP through McpController instead.

struct QtMsgHandlerGuard {
    LoggingController* log = nullptr;
    ~QtMsgHandlerGuard() {
        if (log) log->uninstallQtMessageHandler();
    }
};



int main(int argc, char *argv[])
{


#if (QT_VERSION < QT_VERSION_CHECK(6,0,0))
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif
    // Wayland + threaded render loop flashes stale frames during resize;
    // the basic (synchronous) loop eliminates this.
    if (qEnvironmentVariableIsEmpty("QSG_RENDER_LOOP")) {
        QByteArray platform = qgetenv("QT_QPA_PLATFORM");
        QByteArray session  = qgetenv("XDG_SESSION_TYPE");
        if (platform.startsWith("wayland") || session == "wayland")
            qputenv("QSG_RENDER_LOOP", "basic");
    }
    QGuiApplication a(argc, argv);

    a.setApplicationName("wfview");


    qRegisterMetaType<rigInfo>("rigInfo");
    qRegisterMetaType<rigTypedef>("rigTypedef");

    qRegisterMetaType<udpPreferences>("udpPreferences"); // Needs to be registered early.
    qRegisterMetaType<manufacturersType_t>("manufacturersType_t");
    qRegisterMetaType<connectionType_t>("connectionType_t");
    qRegisterMetaType<rigCapabilities>("rigCapabilities");
    qRegisterMetaType<duplexMode_t>("duplexMode_t");
    qRegisterMetaType<rptAccessTxRx_t>("rptAccessTxRx_t");
    qRegisterMetaType<rptrAccessData>();
    qRegisterMetaType<toneInfo>();
    qRegisterMetaType<rigInput>();
    qRegisterMetaType<inputTypes>();
    qRegisterMetaType<meter_t>();
    qRegisterMetaType<meterkind>();
    qRegisterMetaType<freqt>();
    qRegisterMetaType<vfo_t>();
    qRegisterMetaType<modeInfo>();
    qRegisterMetaType<rigMode_t>();
    qRegisterMetaType<pttType_t>();
    qRegisterMetaType<audioPacket>();
    qRegisterMetaType<audioSetup>();
    qRegisterMetaType<SERVERCONFIG>();
    qRegisterMetaType<timekind>();
    qRegisterMetaType<datekind>();
    qRegisterMetaType<QList<radio_cap_packet>>();
    qRegisterMetaType<QVector<BUTTON>*>();
    qRegisterMetaType<QVector<KNOB>*>();
    qRegisterMetaType<QVector<COMMAND>*>();
    qRegisterMetaType<const COMMAND*>();
    qRegisterMetaType<const USBDEVICE*>();
    qRegisterMetaType<QList<radio_cap_packet>>();
    qRegisterMetaType<networkStatus>();
    qRegisterMetaType<IaxStats>();
    qRegisterMetaType<networkAudioLevels>();
    qRegisterMetaType<codecType>();
    qRegisterMetaType<errorType>();
    qRegisterMetaType<usbFeatureType>();
    qRegisterMetaType<funcs>();
    qRegisterMetaType<memoryType>();
    qRegisterMetaType<memoryTagType>();
    qRegisterMetaType<memorySplitType>();
    qRegisterMetaType<antennaInfo>();
    qRegisterMetaType<queueItem>();
    qRegisterMetaType<cacheItem>();
    qRegisterMetaType<spectrumBounds>();
    qRegisterMetaType<centerSpanData>();
    qRegisterMetaType<bandStackType>();
    qRegisterMetaType<widthsType>();
    qRegisterMetaType<yaesu_scope_data>();
    qRegisterMetaType<lpfhpf>();
    qRegisterMetaType<QVector<spotData>>();
    qRegisterMetaType<QList<spotData>>();
    qRegisterMetaType<clusterSettings>();
    qRegisterMetaType<colorPrefsType>();
    qRegisterMetaType<scopeData>();
    qRegisterMetaType<QVector<double>>("QVector<double>");

    a.setOrganizationName("wfview");
    a.setOrganizationDomain("wfview.org");
    a.setDesktopFileName("wfview");


#ifdef QT_DEBUG
    //debugMode = true;
#endif

    QDateTime date = QDateTime::currentDateTime();
    QString formattedTime = date.toString("dd.MM.yyyy hh:mm:ss");
    QString logFilename = (QString("%1/%2-%3.log").arg(QStandardPaths::standardLocations(QStandardPaths::TempLocation)[0]).arg(a.applicationName()).arg(date.toString("yyyyMMddhhmmss")));

    QString settingsFile = NULL;
    QString currentArg;


    const QString helpText = QString("\nUsage:\n-l --logfile filename.log,\n-s --settings filename.ini,\n-c --clearconfig CONFIRM,\n-b --background (not Windows),\n-d --debug,\n-v --version"
                                     ",\n--use-mcp, --mcp-port PORT, --mcp-bind ADDRESS, --mcp-token TOKEN, --mcp-allow-write"
                                     ",\n--no-autoconnect, --no-auto (do not connect to the radio at startup; open Settings instead)"
                                     "\n") // TODO...
                                     ;
    const QString version = QString("wfview version: %1 (Git:%2 on %3 at %4 by %5@%6)\nOperating System: %7 (%8)\nBuild Qt Version %9. Current Qt Version: %10\n")
        .arg(QString(WFVIEW_VERSION))
        .arg(GITSHORT).arg(__DATE__).arg(__TIME__).arg(UNAME).arg(HOST)
        .arg(QSysInfo::prettyProductName()).arg(QSysInfo::buildCpuArchitecture())
        .arg(QT_VERSION_STR).arg(qVersion());

    bool showVersion = false;
    bool noAutoConnect = false;

    for(int c=1; c<argc; c++)
    {
        //qInfo() << "Argc: " << c << " argument: " << argv[c];
        currentArg = QString::fromLocal8Bit(argv[c]);

        if ((currentArg == "-d") || (currentArg == "--debug"))
        {
            debugMode = true;
        }
        else if ((currentArg == "-l") || (currentArg == "--logfile"))
        {
            if (argc > c)
            {
                logFilename = argv[c + 1];
                c += 1;
            }
        }
        else if ((currentArg == "-s") || (currentArg == "--settings"))
        {
            if (argc > c)
            {
                settingsFile = argv[c + 1];
                c += 1;
            }
        }
        else if ((currentArg == "-c") || (currentArg == "--clearconfig"))
        {
            if (argc > c)
            {
                QString confirm = argv[c + 1];
                c += 1;
                if (confirm == "CONFIRM") {
                    QSettings* settings;
                    // Clear config
                    if (settingsFile.isEmpty()) {
                        settings = new QSettings();
                    }
                    else
                    {
                        QString file = settingsFile;
                        QFile info(settingsFile);
                        QString path="";
                        if (!QFileInfo(info).isAbsolute())
                        {
                            path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
                            if (path.isEmpty())
                            {
                                path = QDir::homePath();
                            }
                            path = path + "/";
                            file = info.fileName();
                        }
                        settings = new QSettings(path + file, QSettings::Format::IniFormat);
#if (QT_VERSION < QT_VERSION_CHECK(6,0,0))
                        settings->setIniCodec("UTF-8");
#endif
                    }
                    settings->clear();

                    // Derive the companion .noise profile path the same way
                    // MainController::ensureAudioProcessors() does.
                    QString noisePath;
                    const QString sf = settings->fileName();
                    const QFileInfo fi(sf);
                    if (!sf.isEmpty() && fi.suffix().length() >= 2 && fi.suffix().length() <= 5
                            && fi.absoluteDir().exists()) {
                        noisePath = fi.absoluteDir().absoluteFilePath(fi.baseName() + ".noise");
                    } else {
                        QString appData = QStandardPaths::writableLocation(
                                              QStandardPaths::AppDataLocation);
                        if (appData.isEmpty())
                            appData = QDir::homePath();
                        noisePath = appData + "/wfview.noise";
                    }

                    // Overwrite the noise file with an empty profile store so
                    // stale profiles from the old configuration are discarded.
                    QJsonObject emptyRoot;
                    emptyRoot["version"]  = 1;
                    emptyRoot["profiles"] = QJsonObject();
                    QSaveFile nf(noisePath);
                    if (nf.open(QIODevice::WriteOnly)) {
                        nf.write(QJsonDocument(emptyRoot).toJson(QJsonDocument::Compact));
                        if (nf.commit())
                            std::cout << QString("ANR noise profiles cleared: %1\n")
                                             .arg(noisePath).toStdString();
                        else
                            std::cout << QString("Warning: could not write noise profile file: %1\n")
                                             .arg(noisePath).toStdString();
                    } else {
                        std::cout << QString("Warning: could not open noise profile file for writing: %1\n")
                                         .arg(noisePath).toStdString();
                    }

                    delete settings;
                    std::cout << QString("All wfview settings cleared.\n").toStdString();
                    exit(0);
                }
            }
            std::cout << QString("Error: Clear config not confirmed (please add the word CONFIRM), aborting\n").toStdString();
            std::cout << helpText.toStdString();
            exit(-1);
        }
        else if ((currentArg == "--no-autoconnect") || (currentArg == "--no-auto"))
        {
            noAutoConnect = true;
        }
        else if ((currentArg == "-?") || (currentArg == "--help"))
        {
            std::cout << helpText.toStdString();
            return 0;
        }
        else if ((currentArg == "-v") || (currentArg == "--version"))
        {
            showVersion = true;
	}
        else if (parseMcpArg(argc, argv, &c))
        {
        }
        else {
            std::cout << "Unrecognized option: " << currentArg.toStdString();
            std::cout << helpText.toStdString();
            return -1;
        }

    }

    if (!finishMcpArgs()) {
        std::cout << helpText.toStdString();
        return -1;
    }


    if (showVersion) {
        std::cout << version.toStdString();
        return 0;
    }


    // Load logging window and install message handler as early as possible
    // Install capture BEFORE engine.load so QML warnings also get captured
    std::cout << "DEBUG: Creating LoggingController..." << std::endl;
    auto g_log = std::make_unique<LoggingController>(&a);
    std::cout << "DEBUG: Setting log file path..." << std::endl;
    g_log->setLogFilePath(logFilename);
    g_log->setDebugEnabled(debugMode);
    std::cout << "DEBUG: Installing Qt message handler..." << std::endl;
    g_log->installQtMessageHandler();
    std::cout << "DEBUG: Logging initialized successfully" << std::endl;

#ifdef WFVIEW_MCP
    // Before MainController creates the radio and audio, so their hooks attach.
    if (mcpArgs.use)
        McpProbe::setEnabled(true);
#endif

    // Log initial program information
    qInfo(logSystem()).noquote() << QString("wfview version: %1 (Git:%2 on %3 at %4 by %5@%6)")
                                        .arg(QString(WFVIEW_VERSION),GITSHORT,__DATE__,__TIME__,UNAME,HOST);

    qInfo(logSystem()).noquote() << QString("Operating System: %0 (%1)").arg(QSysInfo::prettyProductName(),QSysInfo::buildCpuArchitecture());
    qInfo(logSystem()).noquote() << "Looking for External Dependencies:";
    qInfo(logSystem()).noquote() << QString("QT Runtime Version: %0").arg(qVersion());
    if (strncmp(QT_VERSION_STR, qVersion(),sizeof(QT_VERSION_STR)))
    {
        qWarning(logSystem()).noquote() << QString("QT Build Version Mismatch: %0").arg(QT_VERSION_STR);
    }

    qInfo(logSystem()).noquote()  << QString("OPUS Version: %0").arg(opus_get_version_string());

#ifdef HID_API_VERSION_MAJOR
    qInfo(logSystem()).noquote() << QString("HIDAPI Version: %0.%1.%2")
                                        .arg(HID_API_VERSION_MAJOR)
                                        .arg(HID_API_VERSION_MINOR)
                                        .arg(HID_API_VERSION_PATCH);

    if (HID_API_VERSION != HID_API_MAKE_VERSION(hid_version()->major, hid_version()->minor, hid_version()->patch)) {
        qWarning(logSystem()).noquote() << QString("HIDAPI Version mismatch: %0.%1.%2")
        .arg(hid_version()->major)
            .arg(hid_version()->minor)
            .arg(hid_version()->patch);
    }
#endif

#ifdef EIGEN_WORLD_VERSION
    qInfo(logSystem()).noquote() << QString("EIGEN Version: %0.%1.%2").arg(EIGEN_WORLD_VERSION).arg(EIGEN_MAJOR_VERSION).arg(EIGEN_MINOR_VERSION);
#endif

#ifdef RTAUDIO_VERSION
    qInfo(logSystem()).noquote() << QString("RTAUDIO Version: %0").arg(RTAUDIO_VERSION);
    if (RTAUDIO_VERSION != RtAudio::getVersion())
    {
        qWarning(logSystem()).noquote() << QString("RTAUDIO Version Mismatch: %0").arg(RtAudio::getVersion().c_str());
    }
#endif

    qInfo(logSystem()).noquote() << QString("PORTAUDIO Version: %0").arg(Pa_GetVersionText());


    a.styleHints()->setWheelScrollLines(1); // one line per wheel click

    // Create MainWindow here
    std::cout << "DEBUG: Opening MainWindow()" << std::endl;
    qDebug(logSystem()) << "Opening MainWindow()";

    //engine.rootContext()->setContextProperty("rig", backend); // shared backend name in QML

    std::cout << "DEBUG: Setting QuickStyle to Fusion" << std::endl;
    QQuickStyle::setStyle("Fusion"); // MUST be before loading any QML that imports Controls
    std::cout << "DEBUG: Creating QQmlApplicationEngine" << std::endl;
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlEngine::quit, &a, &QCoreApplication::quit);

    std::cout << "DEBUG: Creating MainController" << std::endl;
    auto g_mwc = std::make_unique<MainController>(settingsFile, logFilename, debugMode, noAutoConnect, &a);
    std::cout << "DEBUG: MainController created successfully" << std::endl;

    // The MCP server can also be started, stopped and reconfigured from the
    // Experimental settings page; the command line only sets where it starts.
    McpController::Options mcpOptions;
    mcpOptions.enabled = mcpArgs.use;
    mcpOptions.allowWrite = mcpArgs.allowWrite;
    mcpOptions.port = mcpArgs.port;
    mcpOptions.bindAddress = mcpArgs.bind;
    mcpOptions.token = mcpArgs.token;
    auto g_mcp = std::make_unique<McpController>(g_mwc.get(), mcpOptions);
    // Connected before MainController::shutdown below, so MCP stops first.
    QObject::connect(&a, &QCoreApplication::aboutToQuit, g_mcp.get(), &McpController::shutdown);

    QObject::connect(&a, &QCoreApplication::aboutToQuit, g_mwc.get(), &MainController::shutdown);

#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)   
    qmlRegisterSingletonInstance("WFVIEW", 1, 0, "MainController", g_mwc.get());
    qmlRegisterSingletonInstance("WFVIEW", 1, 0, "Logging", g_log.get());
    qmlRegisterSingletonInstance("WFVIEW", 1, 0, "Mcp", g_mcp.get());
#else
    qmlRegisterSingletonType<MainController>("WFVIEW", 1, 0, "MainController",
                                             [](QQmlEngine*, QJSEngine*) -> QObject* { return g_mwc.get(); });

    qmlRegisterSingletonType<LoggingController>("WFVIEW", 1, 0, "Logging",
                                                [](QQmlEngine*, QJSEngine*) -> QObject* { return g_log.get(); });

    qmlRegisterSingletonType<McpController>("WFVIEW", 1, 0, "Mcp",
                                            [](QQmlEngine*, QJSEngine*) -> QObject* { return g_mcp.get(); });
#endif

    // Guard ensures handler removed before engine/app destructors run
    QtMsgHandlerGuard handlerGuard{ g_log.get() };

    QObject::connect(&a, &QCoreApplication::aboutToQuit,
                     g_log.get(), &LoggingController::uninstallQtMessageHandler,
                     Qt::DirectConnection);

    qmlRegisterType<ReceiverController>("WFVIEW", 1, 0, "ReceiverController");
    qmlRegisterType<RigCreatorController>("WFVIEW", 1, 0, "RigCreatorController");
    qmlRegisterType<DebugController>("WFVIEW", 1, 0, "DebugController");
    qmlRegisterType<SelectRadioController>("WFVIEW", 1, 0, "SelectRadioController");
    qmlRegisterType<CWSenderController>("WFVIEW", 1, 0, "CWSenderController");
    qmlRegisterType<MemoriesModel>("WFVIEW", 1, 0, "MemoriesModel");
    qmlRegisterType<ControllerController>("WFVIEW", 1, 0, "ControllerController");

    // Members of ReceiverController
    qmlRegisterType<SpectrumItem>("WFVIEW", 1, 0, "SpectrumItem");
    qmlRegisterType<WaterfallItem>("WFVIEW", 1, 0, "WaterfallItem");
    qmlRegisterType<FreqCtrlQuick>("WFVIEW", 1, 0, "FreqCtrlQuick");
    qmlRegisterType<MeterItem>("WFVIEW", 1, 0, "Meter");
    qmlRegisterType<AnalogMeterItem>("WFVIEW", 1, 0, "AnalogMeter");


    // Helpers
    qmlRegisterType<IniTableModel>("WFVIEW", 1, 0, "IniTableModel");
    qmlRegisterType<IniSortProxy>("WFVIEW", 1, 0, "IniSortProxy");
    qmlRegisterSingletonType<ClipboardProxy>("WFVIEW", 1, 0, "Clipboard",
                                             [](QQmlEngine*, QJSEngine*) -> QObject* { return new ClipboardProxy; });


    std::cout << "DEBUG: Checking if resources are available" << std::endl;
    // Debug: Check if resources are available
    QDir resourcesDir(":/qml");
    std::cout << "DEBUG: QML directory exists: " << (resourcesDir.exists() ? "true" : "false") << std::endl;
    qInfo() << "QML directory exists:" << resourcesDir.exists();
    qInfo() << "Available resources in :/qml:";
    QStringList resources = resourcesDir.entryList();
    for (const QString& res : resources) {
        qInfo() << "  " << res;
        std::cout << "  " << res.toStdString() << std::endl;
    }

    // Debug: Check if MainWindow.qml exists
    QFile mainWindowFile(":/qml/MainWindow.qml");
    std::cout << "DEBUG: MainWindow.qml exists: " << (mainWindowFile.exists() ? "true" : "false") << std::endl;
    qInfo() << "MainWindow.qml exists in qml:" << mainWindowFile.exists();

    // Connect to QML warnings/errors
    std::cout << "DEBUG: Connecting to QML warnings" << std::endl;
    QObject::connect(&engine, &QQmlApplicationEngine::warnings,
                     [](const QList<QQmlError> &warnings) {
                         for (const QQmlError &warning : warnings) {
                             std::cout << "QML Warning/Error: " << warning.toString().toStdString() << std::endl;
                             qWarning() << "QML Warning/Error:" << warning.toString();
                         }
                     });

    std::cout << "DEBUG: Connecting to objectCreated" << std::endl;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated,
                     &a,
                     [&a](QObject *obj, const QUrl &url) {
                         if (obj)
                             return;

                         const QString msg = QStringLiteral("Failed to load QML:\n%1").arg(url.toString());
                         qCritical().noquote() << msg;

                         // Ensure we really quit even if something is half-initialized
                         QMetaObject::invokeMethod(&a, "quit", Qt::QueuedConnection);
                     },
                     Qt::QueuedConnection);


    std::cout << "DEBUG: About to load MainWindow.qml from resources" << std::endl;
    engine.load(QUrl(QStringLiteral("qrc:/qml/MainWindow.qml")));
    std::cout << "DEBUG: engine.load() returned" << std::endl;
    if (engine.rootObjects().isEmpty())
    {
        qCritical() << "rootObjects is empty";
        return -1;
    }

    qInfo() << "connStatus index:"
            << g_mwc->metaObject()->indexOfProperty("connStatus");

    // This needs to be removed eventually
    //wfmain w(settingsFile, logFilename, debugMode);
    //w.show();

    return a.exec();

}

