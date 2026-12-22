#include "ui/OnScreenKeyboard.hpp"
#include "i18n/I18n.hpp"

namespace ui {

namespace {

const std::vector<std::vector<std::string>> kLowerRows = {
    {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"},
    {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p"},
    {"a", "s", "d", "f", "g", "h", "j", "k", "l", "ñ"},
    {"z", "x", "c", "v", "b", "n", "m", ".", ":", "/"}
};

const std::vector<std::vector<std::string>> kUpperRows = {
    {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"},
    {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P"},
    {"A", "S", "D", "F", "G", "H", "J", "K", "L", "Ñ"},
    {"Z", "X", "C", "V", "B", "N", "M", "-", "_", "@"}
};

const std::vector<std::vector<std::string>> kSymbolRows = {
    {"!", "@", "#", "$", "%", "^", "&", "*", "(", ")"},
    {"-", "_", "=", "+", "[", "]", "{", "}", "\\", "|"},
    {";", ":", "'", "\"", ",", ".", "<", ">", "/", "?"},
    {"~", "`", "http://", "https://", ":4533", ".com", ".net", ".org", ".es", ".local"}
};

size_t utf8CharCount(const std::string& s) {
    size_t count = 0;
    for (unsigned char c : s) {
        if ((c & 0xC0U) != 0x80U) {
            ++count;
        }
    }
    return count;
}

} // namespace

OnScreenKeyboard::OnScreenKeyboard() = default;

void OnScreenKeyboard::open(const KeyboardOptions& options) {
    options_ = options;
    text_ = options.initialText;
    mode_ = KeyboardMode::Lower;
    row_ = 1;
    col_ = 0;
    open_ = true;
}

void OnScreenKeyboard::open(const std::string& initialText) {
    KeyboardOptions opts;
    opts.title = i18n::tr("Buscar", "Search");
    opts.confirmLabel = i18n::tr("Buscar", "Search");
    opts.initialText = initialText;
    opts.masked = false;
    opts.showUrlShortcuts = false;
    opts.maxLength = 64;
    open(opts);
}

void OnScreenKeyboard::close() {
    open_ = false;
}

std::string OnScreenKeyboard::displayText() const {
    if (!options_.masked) {
        return text_;
    }
    const size_t n = utf8CharCount(text_);
    std::string out;
    out.reserve(n * 3);
    for (size_t i = 0; i < n; ++i) {
        out += "•";
    }
    return out;
}

const char* OnScreenKeyboard::modeLabel() const {
    switch (mode_) {
        case KeyboardMode::Lower:   return "abc";
        case KeyboardMode::Upper:   return "ABC";
        case KeyboardMode::Symbols: return "!@#";
        default:                    return "abc";
    }
}

int OnScreenKeyboard::rowCount() const {
    return 5;
}

std::vector<std::string> OnScreenKeyboard::rowKeys(int rowIndex) const {
    if (rowIndex >= 0 && rowIndex < 4) {
        if (mode_ == KeyboardMode::Upper) return kUpperRows[static_cast<size_t>(rowIndex)];
        if (mode_ == KeyboardMode::Symbols) return kSymbolRows[static_cast<size_t>(rowIndex)];
        return kLowerRows[static_cast<size_t>(rowIndex)];
    }

    const std::string shiftLabel = (mode_ == KeyboardMode::Upper) ? "abc" : i18n::tr("Mayús", "Shift");
    const std::string symLabel = (mode_ == KeyboardMode::Symbols) ? "abc" : "!@#";
    const std::string okLabel = options_.confirmLabel.empty() ? i18n::tr("Aceptar", "OK") : options_.confirmLabel;
    const std::string delLabel = i18n::tr("Borrar", "Del");
    const std::string clearLabel = i18n::tr("Limpiar", "Clear");
    const std::string spaceLabel = i18n::tr("Espacio", "Space");
    const std::string cancelLabel = i18n::tr("Cancelar", "Cancel");

    if (options_.showUrlShortcuts) {
        return {"http://", "https://", shiftLabel, symLabel, delLabel, clearLabel, okLabel};
    }
    return {shiftLabel, symLabel, spaceLabel, delLabel, clearLabel, cancelLabel, okLabel};
}

void OnScreenKeyboard::clampCol() {
    const int cols = static_cast<int>(rowKeys(row_).size());
    if (col_ >= cols) {
        col_ = cols - 1;
    }
    if (col_ < 0) {
        col_ = 0;
    }
}

void OnScreenKeyboard::popUtf8Char() {
    if (text_.empty()) return;
    while (!text_.empty() && (static_cast<unsigned char>(text_.back()) & 0xC0U) == 0x80U) {
        text_.pop_back();
    }
    if (!text_.empty()) {
        text_.pop_back();
    }
}

void OnScreenKeyboard::appendText(const std::string& s) {
    if (text_.size() + s.size() <= options_.maxLength) {
        text_ += s;
    }
}

KeyboardAction OnScreenKeyboard::tapKey(int rowIndex, int colIndex) {
    if (!open_ || rowIndex < 0 || rowIndex >= rowCount()) {
        return KeyboardAction::None;
    }
    const auto keys = rowKeys(rowIndex);
    if (colIndex < 0 || colIndex >= static_cast<int>(keys.size())) {
        return KeyboardAction::None;
    }
    row_ = rowIndex;
    col_ = colIndex;
    return handleButton(Button::A);
}

KeyboardAction OnScreenKeyboard::handleButton(Button btn) {
    if (!open_) return KeyboardAction::None;

    const int rows = rowCount();
    switch (btn) {
        case Button::Up:
            row_ = (row_ - 1 + rows) % rows;
            clampCol();
            break;

        case Button::Down:
            row_ = (row_ + 1) % rows;
            clampCol();
            break;

        case Button::Left: {
            const int cols = static_cast<int>(rowKeys(row_).size());
            col_ = (col_ - 1 + cols) % cols;
            break;
        }

        case Button::Right: {
            const int cols = static_cast<int>(rowKeys(row_).size());
            col_ = (col_ + 1) % cols;
            break;
        }

        case Button::L:
        case Button::ZL:
            mode_ = (mode_ == KeyboardMode::Upper) ? KeyboardMode::Lower : KeyboardMode::Upper;
            clampCol();
            break;

        case Button::R:
        case Button::ZR:
            mode_ = (mode_ == KeyboardMode::Symbols) ? KeyboardMode::Lower : KeyboardMode::Symbols;
            clampCol();
            break;

        case Button::X:
            if (!options_.showUrlShortcuts) {
                appendText(" ");
            } else {
                appendText("http://");
            }
            break;

        case Button::Y:
            popUtf8Char();
            break;

        case Button::B:
            open_ = false;
            return KeyboardAction::Cancelled;

        case Button::Plus:
            open_ = false;
            return KeyboardAction::Submitted;

        case Button::A: {
            const auto keys = rowKeys(row_);
            const std::string& key = keys[static_cast<size_t>(col_)];
            if (row_ == 4) {
                if (key == "Mayús" || key == "Shift") {
                    mode_ = KeyboardMode::Upper;
                } else if (key == "abc") {
                    mode_ = KeyboardMode::Lower;
                } else if (key == "!@#") {
                    mode_ = KeyboardMode::Symbols;
                } else if (key == "Espacio" || key == "Space") {
                    appendText(" ");
                } else if (key == "Borrar" || key == "Del") {
                    popUtf8Char();
                } else if (key == "Limpiar" || key == "Clear") {
                    text_.clear();
                } else if (key == "Cancelar" || key == "Cancel") {
                    open_ = false;
                    return KeyboardAction::Cancelled;
                } else if (key == "http://" || key == "https://") {
                    // Si la URL ya empieza por http:// o https://, reemplazar el prefijo cómodamente.
                    if (text_.rfind("http://", 0) == 0) {
                        text_.replace(0, 7, key);
                    } else if (text_.rfind("https://", 0) == 0) {
                        text_.replace(0, 8, key);
                    } else {
                        text_ = key + text_;
                    }
                } else {
                    // Botón de confirmación ("Buscar" / "Aceptar")
                    open_ = false;
                    return KeyboardAction::Submitted;
                }
                clampCol();
            } else {
                appendText(key);
            }
            break;
        }

        default:
            break;
    }

    return KeyboardAction::None;
}

} // namespace ui
