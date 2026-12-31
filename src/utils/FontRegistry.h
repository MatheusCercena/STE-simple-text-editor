#pragma once

#include <QFont>
#include <QString>
#include <QStringList>

#include <array>
#include <optional>
#include <vector>

namespace ste {

// Typography and zoom defaults (FR-14 amended by ADR 0006, NFR-21).
inline constexpr int kDefaultFontPointSize = 11;
inline constexpr int kDefaultLineHeightPercent = 125;
inline constexpr int kDefaultZoomPercent = 100;
inline constexpr int kMinZoomPercent = 50;
inline constexpr int kMaxZoomPercent = 200;
inline constexpr int kZoomStepPercent = 10;

enum class FontCategory {
    SansSerif,
    Serif,
    Monospace,
};

struct CuratedFontSpec {
    FontCategory category = FontCategory::SansSerif;
    const char* primaryFamily = "";
    const char* fallbackFamily = "";
    const char* genericFamily = "";
};

class FontRegistry {
public:
    static const std::array<CuratedFontSpec, 3>& curatedFonts() noexcept;
    static const CuratedFontSpec& specForCategory(FontCategory category) noexcept;
    static const CuratedFontSpec& defaultSpec() noexcept;
    static const QStringList& familyListForCategory(FontCategory category);
    static QStringList primaryFamilyNames();

    // Checks <applicationDirPath>/fonts/ once per application lifecycle and loads
    // any .ttf/.otf files via QFontDatabase::addApplicationFont(). Otherwise relies
    // on installed system fonts with DejaVu and generic fallbacks (ADR 0006).
    static int ensureInitialized();

    // Loads any readable .ttf/.otf files found directly inside fontsDir.
    // Returns the number of font files successfully registered.
    static int loadFontsFromDirectory(const QString& fontsDir);

    static QFont createFont(FontCategory category, int pointSize = kDefaultFontPointSize);
    static QFont defaultFont(int pointSize = kDefaultFontPointSize);
    static std::optional<CuratedFontSpec> findSpecByFamily(const QString& family);

    static QString defaultFontsDirectoryPath();
    static bool isInitialized() noexcept;
    static const std::vector<int>& loadedApplicationFontIds() noexcept;
};

} // namespace ste
