#pragma once

#include <QString>

namespace ste {

// Default welcome note created for brand-new vaults (initial setup and New File).
// TODO: Review welcome note copy and initial starter nodes before v1.0.0.
// TODO: Evaluate bundling an optional quick-guide vault inside the program directory.
class WelcomeContent {
public:
    static QString title();
    static QString html();
    static QString plainText();
};

} // namespace ste
