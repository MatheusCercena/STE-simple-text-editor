#include "app/AppConfig.h"
#include "app/AppPaths.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

namespace {

class ScopedEnvVar {
public:
    ScopedEnvVar(const char* name, const QByteArray& value)
        : m_name(name), m_hadPrevious(qEnvironmentVariableIsSet(name)), m_previous(qgetenv(name)) {
        qputenv(m_name, value);
    }

    ~ScopedEnvVar() {
        if (m_hadPrevious) {
            qputenv(m_name, m_previous);
        } else {
            qunsetenv(m_name);
        }
    }

    ScopedEnvVar(const ScopedEnvVar&) = delete;
    ScopedEnvVar& operator=(const ScopedEnvVar&) = delete;

private:
    const char* m_name;
    bool m_hadPrevious = false;
    QByteArray m_previous;
};

bool writeTextFile(const QString& path, const QByteArray& content) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const qint64 written = file.write(content);
    file.close();
    return written == content.size();
}

} // namespace

class TestAppPathsConfig : public QObject {
    Q_OBJECT

private slots:
    void resolveExplicitDirs();
    void resolveEmptyDirsRemainEmptyAndFailEnsure();
    void resolveNativeXdgPathsRespectEnv();
    void ensureUserDirsCreatesAllDirectories();
    void ensureUserDirsFailsWhenPathIsRegularFile();
    void configDefaultsOnEmptyFile();
    void configRoundTripAndReloadInNewInstance();
    void configMatchesMainWindowSessionKeyNames();
    void configClampsOutOfRangeValues();
    void configFallsBackToDefaultsOnCorruptOrEmptyKeys();
    void configEmptyStringsRemoveKeys();
    void configIgnoresPortableFlagInConfigOrDataDirs();
};

void TestAppPathsConfig::resolveExplicitDirs() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString cfg = tmp.filePath(QStringLiteral("cfg//sub/.."));
    const QString data = tmp.filePath(QStringLiteral("data/"));
    const ste::AppPaths paths = ste::AppPaths::resolve(cfg, data);

    const QString expectedCfg = QDir::cleanPath(tmp.filePath(QStringLiteral("cfg")));
    const QString expectedData = QDir::cleanPath(tmp.filePath(QStringLiteral("data")));

    QCOMPARE(paths.configDir(), expectedCfg);
    QCOMPARE(paths.configFilePath(), expectedCfg + QStringLiteral("/settings.ini"));
    QCOMPARE(paths.dataDir(), expectedData);
    QCOMPARE(paths.defaultVaultsDir(), expectedData + QStringLiteral("/vaults"));
    QCOMPARE(paths.backupsDir(), expectedData + QStringLiteral("/backups"));
}

void TestAppPathsConfig::resolveEmptyDirsRemainEmptyAndFailEnsure() {
    const ste::AppPaths paths = ste::AppPaths::resolve(QStringLiteral("   "), QString{});

    QVERIFY(paths.configDir().isEmpty());
    QVERIFY(paths.configFilePath().isEmpty());
    QVERIFY(paths.dataDir().isEmpty());
    QVERIFY(paths.defaultVaultsDir().isEmpty());
    QVERIFY(paths.backupsDir().isEmpty());

    const ste::Result<bool> res = paths.ensureUserDirs();
    QVERIFY(!res.ok());
    QVERIFY(!res.error.isEmpty());
}

void TestAppPathsConfig::resolveNativeXdgPathsRespectEnv() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString xdgConfig = tmp.filePath(QStringLiteral("xdg-config"));
    const QString xdgData = tmp.filePath(QStringLiteral("xdg-data"));

    const QString prevOrg = QCoreApplication::organizationName();
    const QString prevApp = QCoreApplication::applicationName();
    QCoreApplication::setOrganizationName(QStringLiteral("ste-test-org"));
    QCoreApplication::setApplicationName(QStringLiteral("ste-test-app"));

    {
#if !defined(Q_OS_WIN)
        const ScopedEnvVar cfgEnv("XDG_CONFIG_HOME", xdgConfig.toUtf8());
        const ScopedEnvVar dataEnv("XDG_DATA_HOME", xdgData.toUtf8());
#else
        Q_UNUSED(xdgConfig);
        Q_UNUSED(xdgData);
#endif

        const QString expectedCfg =
            QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
        const QString expectedData =
            QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));

        const ste::AppPaths paths = ste::AppPaths::resolve();

        QCOMPARE(paths.configDir(), expectedCfg);
        QCOMPARE(paths.configFilePath(),
                 QDir::cleanPath(QDir(expectedCfg).filePath(QStringLiteral("settings.ini"))));
        QCOMPARE(paths.dataDir(), expectedData);
        QCOMPARE(paths.defaultVaultsDir(),
                 QDir::cleanPath(QDir(expectedData).filePath(QStringLiteral("vaults"))));
        QCOMPARE(paths.backupsDir(),
                 QDir::cleanPath(QDir(expectedData).filePath(QStringLiteral("backups"))));

#if !defined(Q_OS_WIN)
        QVERIFY(paths.configDir().startsWith(QDir::cleanPath(xdgConfig)));
        QVERIFY(paths.dataDir().startsWith(QDir::cleanPath(xdgData)));

        const ste::Result<bool> ensureRes = paths.ensureUserDirs();
        QVERIFY2(ensureRes.ok(), qPrintable(ensureRes.error));
        QVERIFY(QFileInfo(paths.configDir()).isDir());
        QVERIFY(QFileInfo(paths.dataDir()).isDir());
        QVERIFY(QFileInfo(paths.defaultVaultsDir()).isDir());
        QVERIFY(QFileInfo(paths.backupsDir()).isDir());
#else
        QVERIFY(!paths.configDir().isEmpty());
        QVERIFY(!paths.dataDir().isEmpty());
#endif
    }

    QCoreApplication::setOrganizationName(prevOrg);
    QCoreApplication::setApplicationName(prevApp);
}

void TestAppPathsConfig::ensureUserDirsCreatesAllDirectories() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const ste::AppPaths paths = ste::AppPaths::resolve(tmp.filePath(QStringLiteral("config")),
                                                       tmp.filePath(QStringLiteral("share")));
    const ste::Result<bool> res = paths.ensureUserDirs();
    QVERIFY2(res.ok(), qPrintable(res.error));

    QVERIFY(QFileInfo(paths.configDir()).isDir());
    QVERIFY(QFileInfo(paths.dataDir()).isDir());
    QVERIFY(QFileInfo(paths.defaultVaultsDir()).isDir());
    QVERIFY(QFileInfo(paths.backupsDir()).isDir());

    // Calling again is idempotent.
    const ste::Result<bool> second = paths.ensureUserDirs();
    QVERIFY2(second.ok(), qPrintable(second.error));
}

void TestAppPathsConfig::ensureUserDirsFailsWhenPathIsRegularFile() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString blocker = tmp.filePath(QStringLiteral("config-file"));
    QVERIFY(writeTextFile(blocker, "not-a-directory"));

    const ste::AppPaths paths =
        ste::AppPaths::resolve(blocker, tmp.filePath(QStringLiteral("data")));
    const ste::Result<bool> res = paths.ensureUserDirs();
    QVERIFY(!res.ok());
    QVERIFY(!res.error.isEmpty());
}

void TestAppPathsConfig::configDefaultsOnEmptyFile() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const ste::AppPaths paths = ste::AppPaths::resolve(tmp.filePath(QStringLiteral("cfg")),
                                                       tmp.filePath(QStringLiteral("data")));
    ste::AppConfig cfg(paths);

    QCOMPARE(cfg.filePath(), paths.configFilePath());
    QCOMPARE(cfg.status(), QSettings::NoError);
    QVERIFY(cfg.lastVaultPath().isEmpty());
    QVERIFY(cfg.spellCheckLanguage().isEmpty());
    QCOMPARE(cfg.spellCheckEnabled(), ste::AppConfig::kDefaultSpellCheckEnabled);
    QCOMPARE(cfg.pasteRichPrompt(), ste::AppConfig::kDefaultPasteRichPrompt);
    QCOMPARE(cfg.defaultPasteMode(), ste::AppConfig::kDefaultPasteMode);
    QCOMPARE(cfg.pasteNoticeShown(), ste::AppConfig::kDefaultPasteNoticeShown);
    QCOMPARE(cfg.maxBackups(), ste::AppConfig::kDefaultMaxBackups);
    QCOMPARE(cfg.trashRetentionDays(), ste::AppConfig::kDefaultTrashRetentionDays);
    QCOMPARE(cfg.toolbarPinned(), ste::AppConfig::kDefaultToolbarPinned);
}

void TestAppPathsConfig::configRoundTripAndReloadInNewInstance() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const ste::AppPaths paths = ste::AppPaths::resolve(tmp.filePath(QStringLiteral("cfg")),
                                                       tmp.filePath(QStringLiteral("data")));
    QVERIFY(paths.ensureUserDirs().ok());

    const QString vaultPath = QDir(paths.defaultVaultsDir()).filePath(QStringLiteral("notes.db"));

    {
        ste::AppConfig writer(paths);
        writer.setLastVaultPath(QStringLiteral("  ") + vaultPath + QStringLiteral("  "));
        writer.setSpellCheckLanguage(QStringLiteral("  pt_BR  "));
        writer.setSpellCheckEnabled(true);
        writer.setPasteRichPrompt(true);
        writer.setDefaultPasteMode(ste::PasteMode::RichText);
        writer.setPasteNoticeShown(true);
        writer.setMaxBackups(1);
        writer.setTrashRetentionDays(90);
        writer.setToolbarPinned(false);
        QVERIFY(writer.sync());
        QCOMPARE(writer.status(), QSettings::NoError);
    }

    QVERIFY(QFileInfo::exists(paths.configFilePath()));

    {
        ste::AppConfig reader(paths.configFilePath());
        QCOMPARE(reader.lastVaultPath(), vaultPath);
        QCOMPARE(reader.spellCheckLanguage(), QStringLiteral("pt_BR"));
        QCOMPARE(reader.spellCheckEnabled(), true);
        QCOMPARE(reader.pasteRichPrompt(), false);
        QCOMPARE(reader.defaultPasteMode(), ste::PasteMode::RichText);
        QCOMPARE(reader.pasteNoticeShown(), true);
        QCOMPARE(reader.maxBackups(), 1);
        QCOMPARE(reader.trashRetentionDays(), 90);
        QCOMPARE(reader.toolbarPinned(), false);
    }
}

void TestAppPathsConfig::configMatchesMainWindowSessionKeyNames() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString iniPath = tmp.filePath(QStringLiteral("settings.ini"));
    {
        ste::AppConfig cfg(iniPath);
        cfg.setLastVaultPath(QStringLiteral("/tmp/example.db"));
        cfg.setSpellCheckLanguage(QStringLiteral("en_US"));
        cfg.setMaxBackups(1);
        cfg.setTrashRetentionDays(45);
        QVERIFY(cfg.sync());
    }

    QSettings raw(iniPath, QSettings::IniFormat);
    QCOMPARE(raw.value(QStringLiteral("vault/lastDatabasePath")).toString(),
             QStringLiteral("/tmp/example.db"));
    QCOMPARE(raw.value(QStringLiteral("spell/language")).toString(), QStringLiteral("en_US"));
    QCOMPARE(raw.value(QStringLiteral("storage/maxBackups")).toInt(), 1);
    QCOMPARE(raw.value(QStringLiteral("storage/trashRetentionDays")).toInt(), 45);
}

void TestAppPathsConfig::configClampsOutOfRangeValues() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString iniPath = tmp.filePath(QStringLiteral("settings.ini"));
    {
        ste::AppConfig cfg(iniPath);
        cfg.setMaxBackups(99);
        cfg.setTrashRetentionDays(-5);
        QVERIFY(cfg.sync());
    }

    {
        ste::AppConfig reader(iniPath);
        QCOMPARE(reader.maxBackups(), ste::AppConfig::kMaxBackupsMax);
        QCOMPARE(reader.trashRetentionDays(), ste::AppConfig::kTrashRetentionDaysMin);
    }

    {
        QSettings raw(iniPath, QSettings::IniFormat);
        raw.setValue(QStringLiteral("storage/maxBackups"), -3);
        raw.setValue(QStringLiteral("storage/trashRetentionDays"), 99999);
        raw.sync();
    }

    {
        ste::AppConfig reader(iniPath);
        QCOMPARE(reader.maxBackups(), ste::AppConfig::kMaxBackupsMin);
        QCOMPARE(reader.trashRetentionDays(), ste::AppConfig::kTrashRetentionDaysMax);
    }
}

void TestAppPathsConfig::configFallsBackToDefaultsOnCorruptOrEmptyKeys() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString iniPath = tmp.filePath(QStringLiteral("corrupt.ini"));
    const QByteArray corruptIni = "[vault]\n"
                                  "lastDatabasePath=   \n"
                                  "[spell]\n"
                                  "language=\n"
                                  "enabled=maybe\n"
                                  "[editor]\n"
                                  "pasteRichPrompt=notabool\n"
                                  "[storage]\n"
                                  "maxBackups=abc\n"
                                  "trashRetentionDays=\n"
                                  "[ui]\n"
                                  "toolbarPinned=2\n";
    QVERIFY(writeTextFile(iniPath, corruptIni));

    ste::AppConfig cfg(iniPath);
    QVERIFY(cfg.lastVaultPath().isEmpty());
    QVERIFY(cfg.spellCheckLanguage().isEmpty());
    QCOMPARE(cfg.spellCheckEnabled(), ste::AppConfig::kDefaultSpellCheckEnabled);
    QCOMPARE(cfg.pasteRichPrompt(), ste::AppConfig::kDefaultPasteRichPrompt);
    QCOMPARE(cfg.defaultPasteMode(), ste::AppConfig::kDefaultPasteMode);
    QCOMPARE(cfg.pasteNoticeShown(), ste::AppConfig::kDefaultPasteNoticeShown);
    QCOMPARE(cfg.maxBackups(), ste::AppConfig::kDefaultMaxBackups);
    QCOMPARE(cfg.trashRetentionDays(), ste::AppConfig::kDefaultTrashRetentionDays);
    QCOMPARE(cfg.toolbarPinned(), ste::AppConfig::kDefaultToolbarPinned);
}

void TestAppPathsConfig::configEmptyStringsRemoveKeys() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString iniPath = tmp.filePath(QStringLiteral("settings.ini"));
    {
        ste::AppConfig cfg(iniPath);
        cfg.setLastVaultPath(QStringLiteral("/tmp/v.db"));
        cfg.setSpellCheckLanguage(QStringLiteral("en_GB"));
        QVERIFY(cfg.sync());
        cfg.setLastVaultPath(QStringLiteral("   "));
        cfg.setSpellCheckLanguage(QString{});
        QVERIFY(cfg.sync());
    }

    QSettings raw(iniPath, QSettings::IniFormat);
    QVERIFY(!raw.contains(QStringLiteral("vault/lastDatabasePath")));
    QVERIFY(!raw.contains(QStringLiteral("spell/language")));
}

void TestAppPathsConfig::configIgnoresPortableFlagInConfigOrDataDirs() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString cfgDir = tmp.filePath(QStringLiteral("cfg"));
    const QString dataDir = tmp.filePath(QStringLiteral("data"));
    QVERIFY(QDir().mkpath(cfgDir));
    QVERIFY(QDir().mkpath(dataDir));
    QVERIFY(writeTextFile(QDir(cfgDir).filePath(QStringLiteral("portable.flag")), ""));
    QVERIFY(writeTextFile(QDir(dataDir).filePath(QStringLiteral("portable.flag")), ""));

    const ste::AppPaths paths = ste::AppPaths::resolve(cfgDir, dataDir);
    QCOMPARE(paths.configFilePath(),
             QDir::cleanPath(QDir(cfgDir).filePath(QStringLiteral("settings.ini"))));
    QCOMPARE(paths.backupsDir(),
             QDir::cleanPath(QDir(dataDir).filePath(QStringLiteral("backups"))));
}

QTEST_MAIN(TestAppPathsConfig)
#include "test_app_paths_config.moc"
