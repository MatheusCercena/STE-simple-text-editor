#include "app/WelcomeContent.h"

#include <QTextDocument>

namespace ste {

namespace {

// TODO: Review welcome note copy and initial starter nodes before v1.0.0.
// TODO: Evaluate bundling an optional quick-guide vault inside the program directory.
constexpr const char16_t* kWelcomeNoteTitle = u"My first note";

constexpr const char16_t* kWelcomeNoteHtml =
    u"<h1>Welcome to Simple Text Editor</h1>"
    u"<p>Your private, 100% offline notebook is ready! This quick welcome note doubles as a "
    u"live showcase of everything sitting in the toolbar above — feel free to edit it, "
    u"experiment with styles, or replace it with your own notes.</p>"

    u"<h2>1. Fonts, Sizes &amp; Character Styles</h2>"
    u"<p><span style=\"font-family:'Noto Sans'; font-size:11pt;\">Sans-serif (Noto Sans, 11pt) "
    u"for clean everyday writing</span> · "
    u"<span style=\"font-family:'Noto Serif'; font-size:14pt;\">Serif (Noto Serif, 14pt) "
    u"for long-form reading</span> · "
    u"<span style=\"font-family:'Noto Sans Mono'; font-size:10pt;\">Monospace (Noto Sans Mono, "
    u"10pt) for code &amp; snippets</span></p>"
    u"<p><span style=\"font-size:9pt;\">Small note (9pt)</span> · "
    u"<span style=\"font-size:12pt;\">Body text (12pt)</span> · "
    u"<span style=\"font-size:16pt;\">Large emphasis (16pt)</span></p>"
    u"<p>Style your words with <b>Bold</b>, <i>Italic</i>, <u>Underline</u>, "
    u"<b><i><u>all three together</u></i></b>, or toggle <b>Aa</b> case on any selection.</p>"

    u"<h2>2. Text Colors &amp; Highlights</h2>"
    u"<p>Use vibrant text colors like "
    u"<span style=\"color:#E05252;\">Coral Red</span>, "
    u"<span style=\"color:#5CA4FF;\">Sky Blue</span>, "
    u"<span style=\"color:#5BD68A;\">Emerald Green</span>, and "
    u"<span style=\"color:#F0B849;\">Warm Amber</span> — or pick any custom shade using the "
    u"dropdown arrow beside the color button.</p>"
    u"<p>Call out key lines with subtle dark-mode highlights: "
    u"<span style=\"background-color:#5A4500;\">Amber highlight</span>, "
    u"<span style=\"background-color:#0F4C5C;\">Teal highlight</span>, and "
    u"<span style=\"background-color:#4A1D4A;\">Plum highlight</span>.</p>"

    u"<h2>3. Paragraph Alignment &amp; Lists</h2>"
    u"<p align=\"left\">Left-aligned paragraph — great for standard notes and quick drafts.</p>"
    u"<p align=\"center\">Centered paragraph — handy for titles, quotes, or dividers.</p>"
    u"<p align=\"right\">Right-aligned paragraph — ideal for dates, signatures, or tags.</p>"
    u"<p align=\"justify\">Justified paragraph — stretches text cleanly across both margins for "
    u"tidy blocks of prose, articles, and structured essays inside your encrypted notebook.</p>"
    u"<ul>"
    u"<li>Bullet lists (and arrow lists) keep ideas crisp and scannable.</li>"
    u"<li>Use the indent buttons on the toolbar to nest or outdent paragraphs.</li>"
    u"</ul>"
    u"<ol>"
    u"<li>Numbered lists work great for checklists and step-by-step plans.</li>"
    u"<li>Headings (H1–H3) automatically build the live Heading Index on the lower left!</li>"
    u"</ol>"

    u"<h2>4. Special Symbols (&Omega;)</h2>"
    u"<p>Click the <b>&Omega;</b> picker in the toolbar to insert curated symbols with one click: "
    u"&#8594; &#8592; &#8593; &#8595; &#8226; &#9733; &#10003; &#10007; &#8734; &#8776; &#8800; "
    u"&#8804; &#8805; &#177; &#169; &#8482; &#167; &#182; &#8364; &#163; &#165; &#176; &#955; "
    u"&#960; &#937;</p>"

    u"<h2>5. Zoom, Search, Spell Check &amp; Focus Mode</h2>"
    u"<h3>Reading Zoom</h3>"
    u"<p>Use <b>-</b>, <b>100%</b>, and <b>+</b> on the toolbar (or <b>Ctrl + Mouse Wheel</b>) "
    u"to scale reading zoom between 50% and 200% without altering the actual font size.</p>"
    u"<h3>Fast Search (Ctrl+F)</h3>"
    u"<p>Type in the toolbar search box to jump across matches using the <b>&lt;</b> and "
    u"<b>&gt;</b> arrows. Click the scope button next to the search box to switch between "
    u"searching the <b>Current Node</b> or searching <b>All Nodes</b> instantaneously via FTS5.</p>"
    u"<h3>Spell Check, Pin &amp; Sidebar</h3>"
    u"<p>Toggle on-demand spell checking with the <b>ABC</b> button, hide the toolbar with the "
    u"<b>Pin</b> button for distraction-free writing, and toggle the left sidebar using the "
    u"square arrow button in the upper corner. Right-click any node in the sidebar to add, "
    u"duplicate, move, or delete notes — or double-click an expanded node (or press <b>F2</b>) "
    u"to rename it.</p>"

    u"<h2>6. Hamburger Menu (&equiv;)</h2>"
    u"<ul>"
    u"<li><b>New File:</b> Create a fresh notebook (with or without password encryption).</li>"
    u"<li><b>Open File:</b> Open any existing <code>.db</code> notebook file.</li>"
    u"<li><b>Save File:</b> Save immediately (your changes also auto-save every minute).</li>"
    u"<li><b>Save As:</b> Save a copy of your notebook, choosing with or without a password.</li>"
    u"<li><b>Export Page to PDF:</b> Print-ready PDF with automatic white-paper color "
    u"conversion.</li>"
    u"<li><b>Export Database (.db):</b> Create a consolidated standalone copy of your vault.</li>"
    u"<li><b>Trash:</b> Restore recently deleted notes or empty the trash permanently.</li>"
    u"<li><b>Settings:</b> Manage vault security, spell-check language, and storage options.</li>"
    u"</ul>";

} // namespace

QString WelcomeContent::title() {
    return QString::fromUtf16(kWelcomeNoteTitle);
}

QString WelcomeContent::html() {
    return QString::fromUtf16(kWelcomeNoteHtml);
}

QString WelcomeContent::plainText() {
    QTextDocument doc;
    doc.setHtml(html());
    return doc.toPlainText();
}

} // namespace ste
