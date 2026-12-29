#include "utils/FontRegistry.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QLatin1StringView>

#include <algorithm>

namespace ste {

namespace {

constexpr std::array<CuratedFontSpec, 3> kCuratedFonts = {{
    CuratedFontSpec{
        .category = FontCategory::SansSerif,
        .primaryFamily = "Noto Sans",
        .fallbackFamily = "DejaVu Sans",
        .genericFamily = "sans-serif",
    },
    CuratedFontSpec{
        .category = FontCategory::Serif,
        .primaryFamily = "Noto Serif",
        .fallbackFamily = "DejaVu Serif",
        .genericFamily = "serif",
    },
    CuratedFontSpec{
        .category = FontCategory::Monospace,
        .primaryFamily = "Noto Sans Mono",
        .fallbackFamily = "DejaVu Sans Mono",
        .genericFamily = "monospace",
    },
}};

bool g_initialized = false;
int g_initialLoadedCount = 0;
std::vector<int> g_loadedApplicationFontIds;

QFont::StyleHint styleHintForCategory(FontCategory category) noexcept {
    switch (category) {
    case FontCategory::SansSerif:
        return QFont::SansSerif;
    case FontCategory::Serif:
        return QFont::Serif;
    case FontCategory::Monospace:
        return QFont::Monospace;
    }
    return QFont::SansSerif;
}

} // namespace

const std::array<CuratedFontSpec, 3>& FontRegistry::curatedFonts() noexcept {
    return kCuratedFonts;
}

const CuratedFontSpec& FontRegistry::specForCategory(FontCategory category) noexcept {
    for (const CuratedFontSpec& spec : kCuratedFonts) {
        if (spec.category == category) {
            return spec;
        }
    }
    return kCuratedFonts.front();
}

const CuratedFontSpec& FontRegistry::defaultSpec() noexcept {
    return kCuratedFonts.front();
}

QStringList FontRegistry::primaryFamilyNames() {
    QStringList names;
    names.reserve(static_cast<qsizetype>(kCuratedFonts.size()));
    for (const CuratedFontSpec& spec : kCuratedFonts) {
        names.append(QString::fromLatin1(spec.primaryFamily));
    }
    return names;
}

int FontRegistry::ensureInitialized() {
    if (g_initialized) {
        return g_initialLoadedCount;
    }
    if (QCoreApplication::instance() == nullptr) {
        return 0;
    }

    g_initialLoadedCount = loadFontsFromDirectory(defaultFontsDirectoryPath());
    g_initialized = true;
    return g_initialLoadedCount;
}

int FontRegistry::loadFontsFromDirectory(const QString& fontsDir) {
    if (fontsDir.isEmpty()) {
        return 0;
    }

    const QDir dir(fontsDir);
    if (!dir.exists()) {
        return 0;
    }

    const QStringList filters = {
        QStringLiteral("*.ttf"),
        QStringLiteral("*.otf"),
        QStringLiteral("*.TTF"),
        QStringLiteral("*.OTF"),
    };
    const QFileInfoList entries =
        dir.entryInfoList(filters, QDir::Files | QDir::Readable, QDir::Name);

    int loadedCount = 0;
    for (const QFileInfo& info : entries) {
        const int fontId = QFontDatabase::addApplicationFont(info.absoluteFilePath());
        if (fontId != -1) {
            g_loadedApplicationFontIds.push_back(fontId);
            ++loadedCount;
        }
    }
    return loadedCount;
}

QFont FontRegistry::createFont(FontCategory category, int pointSize) {
    const CuratedFontSpec& spec = specForCategory(category);

    QFont font;
    font.setStyleHint(styleHintForCategory(category));
    if (category == FontCategory::Monospace) {
        font.setFixedPitch(true);
    }
    font.setFamilies({
        QString::fromLatin1(spec.primaryFamily),
        QString::fromLatin1(spec.fallbackFamily),
        QString::fromLatin1(spec.genericFamily),
    });
    font.setPointSize(std::max(1, pointSize));
    return font;
}

QFont FontRegistry::defaultFont(int pointSize) {
    return createFont(FontCategory::SansSerif, pointSize);
}

std::optional<CuratedFontSpec> FontRegistry::findSpecByFamily(const QString& family) {
    const QString trimmed = family.trimmed();
    if (trimmed.isEmpty()) {
        return std::nullopt;
    }

    for (const CuratedFontSpec& spec : kCuratedFonts) {
        if (trimmed.compare(QLatin1StringView(spec.primaryFamily), Qt::CaseInsensitive) == 0 ||
            trimmed.compare(QLatin1StringView(spec.fallbackFamily), Qt::CaseInsensitive) == 0 ||
            trimmed.compare(QLatin1StringView(spec.genericFamily), Qt::CaseInsensitive) == 0) {
            return spec;
        }
    }
    return std::nullopt;
}

QString FontRegistry::defaultFontsDirectoryPath() {
    if (QCoreApplication::instance() == nullptr) {
        return {};
    }
    return QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("fonts"));
}

bool FontRegistry::isInitialized() noexcept {
    return g_initialized;
}

const std::vector<int>& FontRegistry::loadedApplicationFontIds() noexcept {
    return g_loadedApplicationFontIds;
}

} // namespace ste
