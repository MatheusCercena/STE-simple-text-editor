#pragma once

#include <QTextFormat>

namespace ste::note_editor_detail {

inline constexpr int kMinFontPointSize = 6;
inline constexpr int kMaxFontPointSize = 96;

// Custom QTextFormat property key (above UserProperty) storing logical unzoomed point size.
inline constexpr int kBasePointSizeProperty = QTextFormat::UserProperty + 1;

} // namespace ste::note_editor_detail
