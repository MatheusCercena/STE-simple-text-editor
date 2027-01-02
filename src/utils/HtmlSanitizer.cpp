#include "utils/HtmlSanitizer.h"

#include <QColor>
#include <QRegularExpression>
#include <QStringList>
#include <QStringTokenizer>
#include <QStringView>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace ste {

namespace {

bool isAsciiAlpha(QChar ch) noexcept {
    const ushort u = ch.unicode();
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z');
}

bool isAsciiAlnumOrDash(QChar ch) noexcept {
    const ushort u = ch.unicode();
    return isAsciiAlpha(ch) || (u >= '0' && u <= '9') || u == '-' || u == '_' || u == ':';
}

bool isHtmlWhitespace(QChar ch) noexcept {
    const ushort u = ch.unicode();
    return u == ' ' || u == '\t' || u == '\n' || u == '\r' || u == '\f';
}

bool isVoidAllowedTag(const QString& tag) noexcept {
    return tag == QLatin1StringView("br") || tag == QLatin1StringView("hr") ||
           tag == QLatin1StringView("img");
}

bool isAllowedTag(const QString& tag) noexcept {
    static const QStringList kAllowed = {
        QStringLiteral("p"),      QStringLiteral("div"),        QStringLiteral("br"),
        QStringLiteral("hr"),     QStringLiteral("h1"),         QStringLiteral("h2"),
        QStringLiteral("h3"),     QStringLiteral("h4"),         QStringLiteral("h5"),
        QStringLiteral("h6"),     QStringLiteral("blockquote"), QStringLiteral("pre"),
        QStringLiteral("ul"),     QStringLiteral("ol"),         QStringLiteral("li"),
        QStringLiteral("b"),      QStringLiteral("strong"),     QStringLiteral("i"),
        QStringLiteral("em"),     QStringLiteral("u"),          QStringLiteral("s"),
        QStringLiteral("strike"), QStringLiteral("del"),        QStringLiteral("code"),
        QStringLiteral("span"),   QStringLiteral("sub"),        QStringLiteral("sup"),
        QStringLiteral("img"),
    };
    return kAllowed.contains(tag);
}

bool isBlockAlignableTag(const QString& tag) noexcept {
    return tag == QLatin1StringView("p") || tag == QLatin1StringView("div") ||
           tag == QLatin1StringView("h1") || tag == QLatin1StringView("h2") ||
           tag == QLatin1StringView("h3") || tag == QLatin1StringView("h4") ||
           tag == QLatin1StringView("h5") || tag == QLatin1StringView("h6") ||
           tag == QLatin1StringView("li") || tag == QLatin1StringView("blockquote");
}

bool isRawTextDroppedTag(const QString& tag) noexcept {
    return tag == QLatin1StringView("script") || tag == QLatin1StringView("style");
}

bool isContainerDroppedTag(const QString& tag) noexcept {
    static const QStringList kDroppedContainers = {
        QStringLiteral("iframe"),   QStringLiteral("object"),   QStringLiteral("applet"),
        QStringLiteral("noscript"), QStringLiteral("template"), QStringLiteral("svg"),
        QStringLiteral("math"),     QStringLiteral("head"),     QStringLiteral("title"),
        QStringLiteral("form"),     QStringLiteral("button"),   QStringLiteral("textarea"),
        QStringLiteral("select"),   QStringLiteral("video"),    QStringLiteral("audio"),
        QStringLiteral("canvas"),   QStringLiteral("frameset"),
    };
    return kDroppedContainers.contains(tag);
}

bool isVoidDroppedTag(const QString& tag) noexcept {
    static const QStringList kDroppedVoid = {
        QStringLiteral("embed"), QStringLiteral("meta"),  QStringLiteral("link"),
        QStringLiteral("base"),  QStringLiteral("input"), QStringLiteral("source"),
        QStringLiteral("track"), QStringLiteral("frame"), QStringLiteral("area"),
        QStringLiteral("param"), QStringLiteral("wbr"),
    };
    return kDroppedVoid.contains(tag);
}

QString escapeHtmlAttribute(const QString& value) {
    QString out;
    out.reserve(value.size());
    for (const QChar ch : value) {
        switch (ch.unicode()) {
        case '&':
            out += QLatin1StringView("&amp;");
            break;
        case '<':
            out += QLatin1StringView("&lt;");
            break;
        case '>':
            out += QLatin1StringView("&gt;");
            break;
        case '"':
            out += QLatin1StringView("&quot;");
            break;
        default:
            out += ch;
            break;
        }
    }
    return out;
}

QString decodeHtmlEntities(QStringView input) {
    QString out;
    out.reserve(input.size());

    const qsizetype len = input.size();
    qsizetype i = 0;
    while (i < len) {
        if (input[i] != QLatin1Char('&')) {
            out += input[i];
            ++i;
            continue;
        }

        const qsizetype semi = input.indexOf(QLatin1Char(';'), i + 1);
        if (semi == -1 || semi - i > 12) {
            out += input[i];
            ++i;
            continue;
        }

        const QStringView entity = input.sliced(i + 1, semi - i - 1);
        if (entity == QLatin1StringView("amp")) {
            out += QLatin1Char('&');
        } else if (entity == QLatin1StringView("lt")) {
            out += QLatin1Char('<');
        } else if (entity == QLatin1StringView("gt")) {
            out += QLatin1Char('>');
        } else if (entity == QLatin1StringView("quot")) {
            out += QLatin1Char('"');
        } else if (entity == QLatin1StringView("apos")) {
            out += QLatin1Char('\'');
        } else if (entity == QLatin1StringView("nbsp")) {
            out += QChar(0x00A0);
        } else if (entity.startsWith(QLatin1Char('#'))) {
            bool ok = false;
            uint codePoint = 0;
            if (entity.size() > 2 &&
                (entity[1] == QLatin1Char('x') || entity[1] == QLatin1Char('X'))) {
                codePoint = entity.sliced(2).toUInt(&ok, 16);
            } else {
                codePoint = entity.sliced(1).toUInt(&ok, 10);
            }
            const bool validScalar = ok && codePoint > 0 && codePoint <= 0x10FFFFu &&
                                     !(codePoint >= 0xD800u && codePoint <= 0xDFFFu);
            if (!validScalar) {
                out += input.sliced(i, semi - i + 1);
                i = semi + 1;
                continue;
            }
            out += QString::fromUcs4(reinterpret_cast<const char32_t*>(&codePoint), 1);
        } else {
            out += input.sliced(i, semi - i + 1);
        }
        i = semi + 1;
    }

    return out;
}

QString normalizeSafeDbImageUrl(const QString& rawDecodedValue) {
    const QString trimmed = rawDecodedValue.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QLatin1Char('\\'))) {
        return {};
    }
    for (const QChar ch : trimmed) {
        if (ch.isSpace() || ch.unicode() < 0x20 || ch.unicode() == 0x7F) {
            return {};
        }
    }

    const QUrl url(trimmed, QUrl::StrictMode);
    if (!url.isValid() || url.hasQuery() || url.hasFragment() || !url.userInfo().isEmpty() ||
        url.port() != -1) {
        return {};
    }
    if (url.scheme().compare(QStringLiteral("db"), Qt::CaseInsensitive) != 0 ||
        url.host().compare(QStringLiteral("img"), Qt::CaseInsensitive) != 0) {
        return {};
    }

    const QString path = url.path(QUrl::FullyEncoded);
    static const QRegularExpression kImagePathPattern(
        QStringLiteral(R"(^/(?:pending[/_])?[1-9][0-9]*$)"));
    if (!kImagePathPattern.match(path).hasMatch()) {
        return {};
    }
    return QStringLiteral("db://img") + path;
}

bool isSafeAlignment(const QString& value, QString* normalized) {
    const QString lower = value.trimmed().toLower();
    if (lower == QLatin1StringView("left") || lower == QLatin1StringView("right") ||
        lower == QLatin1StringView("center") || lower == QLatin1StringView("justify")) {
        *normalized = lower;
        return true;
    }
    return false;
}

bool isSafeCssLength(const QString& value, QString* normalized) {
    const QString lower = value.trimmed().toLower();
    static const QRegularExpression kLengthPattern(
        QStringLiteral(R"(^(?:0|[0-9]+(?:\.[0-9]+)?(?:px|pt|em|rem|%))$)"));
    if (kLengthPattern.match(lower).hasMatch()) {
        *normalized = lower;
        return true;
    }
    return false;
}

double linearizeSrgbChannel(double c) noexcept {
    return (c <= 0.04045) ? (c / 12.92) : std::pow((c + 0.055) / 1.055, 2.4);
}

QColor parseCssColor(const QString& rawValue) {
    const QString value = rawValue.trimmed().toLower();
    if (value.isEmpty()) {
        return {};
    }

    static const QRegularExpression kRgbPattern(QStringLiteral(
        R"(^rgba?\(\s*([0-9]{1,3})\s*,\s*([0-9]{1,3})\s*,\s*([0-9]{1,3})(?:\s*,\s*([0-9]*\.?[0-9]+))?\s*\)$)"));
    const QRegularExpressionMatch rgbMatch = kRgbPattern.match(value);
    if (rgbMatch.hasMatch()) {
        const int r = rgbMatch.captured(1).toInt();
        const int g = rgbMatch.captured(2).toInt();
        const int b = rgbMatch.captured(3).toInt();
        if (r > 255 || g > 255 || b > 255) {
            return {};
        }
        int a = 255;
        if (!rgbMatch.captured(4).isEmpty()) {
            const double alpha = rgbMatch.captured(4).toDouble();
            if (alpha < 0.0 || alpha > 1.0) {
                return {};
            }
            a = static_cast<int>(std::lround(alpha * 255.0));
        }
        return QColor(r, g, b, a);
    }

    const QColor named = QColor::fromString(value);
    return named;
}

bool isColorReadableOnPureBlack(const QString& value, QString* normalized) {
    const QColor color = parseCssColor(value);
    if (!color.isValid() || color.alpha() < 204) { // Require >= 80% opacity on #000000.
        return false;
    }

    const double r = linearizeSrgbChannel(color.redF());
    const double g = linearizeSrgbChannel(color.greenF());
    const double b = linearizeSrgbChannel(color.blueF());
    const double luminance = (0.2126 * r) + (0.7152 * g) + (0.0722 * b);

    // WCAG AA contrast ratio >= 4.5:1 against pure black (#000000, luminance 0.0).
    const double contrastRatio = (luminance + 0.05) / 0.05;
    if (contrastRatio < 4.5) {
        return false;
    }

    *normalized = color.name(QColor::HexRgb);
    return true;
}

QString sanitizeStyleAttribute(const QString& rawDecodedStyle) {
    if (rawDecodedStyle.contains(QLatin1Char('\\')) ||
        rawDecodedStyle.contains(QLatin1StringView("/*"))) {
        return {};
    }

    QStringList kept;
    for (const QStringView decl :
         QStringTokenizer(QStringView(rawDecodedStyle), QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const qsizetype colon = decl.indexOf(QLatin1Char(':'));
        if (colon <= 0) {
            continue;
        }
        const QStringView propView = decl.sliced(0, colon).trimmed();
        const QStringView valueView = decl.sliced(colon + 1).trimmed();
        if (propView.isEmpty() || valueView.isEmpty()) {
            continue;
        }

        const QString prop = propView.toString().toLower();
        const QString lowerValue = valueView.toString().toLower();

        if (lowerValue.contains(QLatin1StringView("url(")) ||
            lowerValue.contains(QLatin1StringView("expression(")) ||
            lowerValue.contains(QLatin1StringView("@import")) ||
            lowerValue.contains(QLatin1StringView("behavior")) ||
            lowerValue.contains(QLatin1StringView("-moz-binding"))) {
            continue;
        }

        // Explicitly drop all background, font-family/size, and line-height overrides so
        // pasted content respects the pure-black #000000 theme, Noto fonts, and 1.25x spacing.
        if (prop == QLatin1StringView("font-weight")) {
            static const QRegularExpression kWeightPattern(
                QStringLiteral(R"(^(?:normal|bold|bolder|lighter|[1-9]00)$)"));
            if (kWeightPattern.match(lowerValue).hasMatch()) {
                kept.append(prop + QLatin1Char(':') + lowerValue);
            }
        } else if (prop == QLatin1StringView("font-style")) {
            if (lowerValue == QLatin1StringView("normal") ||
                lowerValue == QLatin1StringView("italic") ||
                lowerValue == QLatin1StringView("oblique")) {
                kept.append(prop + QLatin1Char(':') + lowerValue);
            }
        } else if (prop == QLatin1StringView("text-decoration") ||
                   prop == QLatin1StringView("text-decoration-line")) {
            const QStringList tokens =
                lowerValue.split(QRegularExpression(QStringLiteral(R"(\s+)")), Qt::SkipEmptyParts);
            QStringList safeTokens;
            bool allSafe = !tokens.isEmpty();
            for (const QString& tok : tokens) {
                if (tok == QLatin1StringView("none") || tok == QLatin1StringView("underline") ||
                    tok == QLatin1StringView("line-through")) {
                    safeTokens.append(tok);
                } else {
                    allSafe = false;
                    break;
                }
            }
            if (allSafe) {
                kept.append(prop + QLatin1Char(':') + safeTokens.join(QLatin1Char(' ')));
            }
        } else if (prop == QLatin1StringView("text-align")) {
            QString norm;
            if (isSafeAlignment(lowerValue, &norm)) {
                kept.append(prop + QLatin1Char(':') + norm);
            }
        } else if (prop == QLatin1StringView("margin-left") ||
                   prop == QLatin1StringView("margin-right") ||
                   prop == QLatin1StringView("padding-left") ||
                   prop == QLatin1StringView("text-indent")) {
            QString norm;
            if (isSafeCssLength(lowerValue, &norm)) {
                kept.append(prop + QLatin1Char(':') + norm);
            }
        } else if (prop == QLatin1StringView("color")) {
            QString norm;
            if (isColorReadableOnPureBlack(lowerValue, &norm)) {
                kept.append(prop + QLatin1Char(':') + norm);
            }
        }
    }

    return kept.join(QStringLiteral("; "));
}

bool isSafePositiveDimension(const QString& rawValue, QString* normalized) {
    const QString trimmed = rawValue.trimmed();
    static const QRegularExpression kDimPattern(QStringLiteral(R"(^[1-9][0-9]{0,4}$)"));
    if (kDimPattern.match(trimmed).hasMatch()) {
        *normalized = trimmed;
        return true;
    }
    return false;
}

using AttrPair = std::pair<QString, QString>;

struct ParsedTag {
    bool valid = false;
    bool isClosing = false;
    bool selfClosing = false;
    QString name;
    std::vector<AttrPair> attributes;
    qsizetype endPos = 0;
};

ParsedTag parseTag(const QString& html, qsizetype startPos) {
    ParsedTag result;
    const qsizetype len = html.size();
    qsizetype i = startPos + 1;
    if (i >= len) {
        return result;
    }

    if (html[i] == QLatin1Char('/')) {
        result.isClosing = true;
        ++i;
    }

    if (i >= len || !isAsciiAlpha(html[i])) {
        return result;
    }

    const qsizetype nameStart = i;
    while (i < len && isAsciiAlnumOrDash(html[i])) {
        ++i;
    }
    result.name = html.sliced(nameStart, i - nameStart).toLower();

    while (i < len) {
        while (i < len && isHtmlWhitespace(html[i])) {
            ++i;
        }
        if (i >= len) {
            return result;
        }
        if (html[i] == QLatin1Char('>')) {
            result.valid = true;
            result.endPos = i + 1;
            return result;
        }
        if (html[i] == QLatin1Char('/') && i + 1 < len && html[i + 1] == QLatin1Char('>')) {
            result.selfClosing = true;
            result.valid = true;
            result.endPos = i + 2;
            return result;
        }

        const qsizetype attrStart = i;
        while (i < len && !isHtmlWhitespace(html[i]) && html[i] != QLatin1Char('=') &&
               html[i] != QLatin1Char('>') && html[i] != QLatin1Char('/')) {
            ++i;
        }
        const QString attrName = html.sliced(attrStart, i - attrStart).toLower();
        if (attrName.isEmpty()) {
            ++i;
            continue;
        }

        while (i < len && isHtmlWhitespace(html[i])) {
            ++i;
        }

        QString attrValue;
        if (i < len && html[i] == QLatin1Char('=')) {
            ++i;
            while (i < len && isHtmlWhitespace(html[i])) {
                ++i;
            }
            if (i < len && (html[i] == QLatin1Char('"') || html[i] == QLatin1Char('\''))) {
                const QChar quote = html[i];
                ++i;
                const qsizetype valStart = i;
                while (i < len && html[i] != quote) {
                    ++i;
                }
                attrValue = html.sliced(valStart, i - valStart);
                if (i < len) {
                    ++i;
                }
            } else {
                const qsizetype valStart = i;
                while (i < len && !isHtmlWhitespace(html[i]) && html[i] != QLatin1Char('>')) {
                    ++i;
                }
                attrValue = html.sliced(valStart, i - valStart);
            }
        }

        if (!result.isClosing) {
            result.attributes.emplace_back(attrName, attrValue);
        }
    }

    return result;
}

qsizetype skipRawTextElement(const QString& html, qsizetype afterOpenTag, const QString& tagName) {
    const qsizetype len = html.size();
    qsizetype pos = afterOpenTag;
    const QString needle = QStringLiteral("</") + tagName;

    while (pos < len) {
        const qsizetype idx = html.indexOf(needle, pos, Qt::CaseInsensitive);
        if (idx == -1) {
            return len;
        }
        qsizetype afterName = idx + needle.size();
        if (afterName < len &&
            (isHtmlWhitespace(html[afterName]) || html[afterName] == QLatin1Char('>') ||
             html[afterName] == QLatin1Char('/'))) {
            const qsizetype closeAngle = html.indexOf(QLatin1Char('>'), afterName);
            return (closeAngle == -1) ? len : (closeAngle + 1);
        }
        pos = afterName;
    }

    return len;
}

QString buildSanitizedOpeningTag(const ParsedTag& tag, bool* shouldDrop) {
    *shouldDrop = false;
    QString out;
    out += QLatin1Char('<');
    out += tag.name;

    bool hasSafeImageSrc = false;

    for (const auto& [attrName, rawValue] : tag.attributes) {
        if (attrName.startsWith(QStringLiteral("on"))) {
            continue;
        }

        const QString decoded = decodeHtmlEntities(rawValue);

        if (tag.name == QLatin1StringView("img")) {
            if (attrName == QLatin1StringView("src")) {
                const QString safeUrl = normalizeSafeDbImageUrl(decoded);
                if (!safeUrl.isEmpty()) {
                    out +=
                        QStringLiteral(" src=\"") + escapeHtmlAttribute(safeUrl) + QLatin1Char('"');
                    hasSafeImageSrc = true;
                }
            } else if (attrName == QLatin1StringView("alt")) {
                out += QStringLiteral(" alt=\"") + escapeHtmlAttribute(decoded) + QLatin1Char('"');
            } else if (attrName == QLatin1StringView("width") ||
                       attrName == QLatin1StringView("height")) {
                QString norm;
                if (isSafePositiveDimension(decoded, &norm)) {
                    out += QLatin1Char(' ') + attrName + QStringLiteral("=\"") + norm +
                           QLatin1Char('"');
                }
            }
            continue;
        }

        if (attrName == QLatin1StringView("style")) {
            const QString safeStyle = sanitizeStyleAttribute(decoded);
            if (!safeStyle.isEmpty()) {
                out +=
                    QStringLiteral(" style=\"") + escapeHtmlAttribute(safeStyle) + QLatin1Char('"');
            }
        } else if (attrName == QLatin1StringView("align") && isBlockAlignableTag(tag.name)) {
            QString norm;
            if (isSafeAlignment(decoded, &norm)) {
                out += QStringLiteral(" align=\"") + norm + QLatin1Char('"');
            }
        }
    }

    if (tag.name == QLatin1StringView("img") && !hasSafeImageSrc) {
        *shouldDrop = true;
        return {};
    }

    out += QLatin1Char('>');
    return out;
}

void popClosingTag(std::vector<QString>& openTags, const QString& tagName, QString& out) {
    auto it = std::find(openTags.rbegin(), openTags.rend(), tagName);
    if (it == openTags.rend()) {
        return;
    }

    while (!openTags.empty()) {
        const QString top = openTags.back();
        openTags.pop_back();
        out += QStringLiteral("</") + top + QLatin1Char('>');
        if (top == tagName) {
            break;
        }
    }
}

void popDropTag(std::vector<QString>& dropStack, const QString& tagName) {
    auto it = std::find(dropStack.rbegin(), dropStack.rend(), tagName);
    if (it == dropStack.rend()) {
        return;
    }

    while (!dropStack.empty()) {
        const QString top = dropStack.back();
        dropStack.pop_back();
        if (top == tagName) {
            break;
        }
    }
}

} // namespace

QString HtmlSanitizer::sanitize(const QString& rawHtml) {
    if (rawHtml.isEmpty()) {
        return {};
    }

    QString html = rawHtml;
    html.remove(QChar(0));

    QString out;
    out.reserve(html.size());

    std::vector<QString> openTags;
    std::vector<QString> dropStack;

    const qsizetype len = html.size();
    qsizetype i = 0;

    while (i < len) {
        const qsizetype lt = html.indexOf(QLatin1Char('<'), i);
        if (lt == -1) {
            if (dropStack.empty()) {
                out += QStringView(html).sliced(i);
            }
            break;
        }

        if (lt > i && dropStack.empty()) {
            out += QStringView(html).sliced(i, lt - i);
        }

        if (lt + 1 >= len) {
            if (dropStack.empty()) {
                out += QLatin1StringView("&lt;");
            }
            break;
        }

        // HTML comments: <!-- ... -->
        if (QStringView(html).sliced(lt, std::min<qsizetype>(4, len - lt)) ==
            QLatin1StringView("<!--")) {
            const qsizetype endComment = html.indexOf(QLatin1StringView("-->"), lt + 4);
            i = (endComment == -1) ? len : (endComment + 3);
            continue;
        }

        // Declarations (<!DOCTYPE ...>) and processing instructions (<?xml ...?>).
        if (html[lt + 1] == QLatin1Char('!') || html[lt + 1] == QLatin1Char('?')) {
            const qsizetype endDecl = html.indexOf(QLatin1Char('>'), lt + 2);
            i = (endDecl == -1) ? len : (endDecl + 1);
            continue;
        }

        const ParsedTag tag = parseTag(html, lt);
        if (!tag.valid) {
            if (dropStack.empty()) {
                out += QLatin1StringView("&lt;");
            }
            i = lt + 1;
            continue;
        }

        i = tag.endPos;

        if (tag.isClosing) {
            if (isContainerDroppedTag(tag.name)) {
                popDropTag(dropStack, tag.name);
            } else if (dropStack.empty() && isAllowedTag(tag.name) && !isVoidAllowedTag(tag.name)) {
                popClosingTag(openTags, tag.name, out);
            }
            continue;
        }

        if (isRawTextDroppedTag(tag.name)) {
            if (!tag.selfClosing) {
                i = skipRawTextElement(html, i, tag.name);
            }
            continue;
        }

        if (isContainerDroppedTag(tag.name)) {
            if (!tag.selfClosing) {
                dropStack.push_back(tag.name);
            }
            continue;
        }

        if (!dropStack.empty() || isVoidDroppedTag(tag.name) || !isAllowedTag(tag.name)) {
            continue;
        }

        bool shouldDrop = false;
        const QString opening = buildSanitizedOpeningTag(tag, &shouldDrop);
        if (shouldDrop) {
            continue;
        }

        out += opening;
        if (!isVoidAllowedTag(tag.name)) {
            if (tag.selfClosing) {
                out += QStringLiteral("</") + tag.name + QLatin1Char('>');
            } else {
                openTags.push_back(tag.name);
            }
        }
    }

    while (!openTags.empty()) {
        out += QStringLiteral("</") + openTags.back() + QLatin1Char('>');
        openTags.pop_back();
    }

    if (out.capacity() > out.size() + 1024) {
        out.squeeze();
    }
    return out;
}

} // namespace ste
