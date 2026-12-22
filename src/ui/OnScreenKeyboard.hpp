#pragma once

#include "ui/Input.hpp"

#include <string>
#include <vector>

namespace ui {

enum class KeyboardAction {
    None,
    Submitted,
    Cancelled
};

enum class KeyboardMode {
    Lower = 0,
    Upper,
    Symbols
};

struct KeyboardOptions {
    std::string title = "Buscar";
    std::string confirmLabel = "Buscar";
    std::string initialText;
    bool masked = false;           // Oculta caracteres al escribir (contraseñas)
    bool showUrlShortcuts = false; // Muestra atajos directos http:// y https://
    size_t maxLength = 128;
};

// Teclado virtual completo controlado por botones:
// minúsculas, mayúsculas, números, símbolos, atajos http:///https:// y modo contraseña oculta.
class OnScreenKeyboard {
public:
    OnScreenKeyboard();

    void open(const KeyboardOptions& options);
    void open(const std::string& initialText = "");
    void close();
    bool isOpen() const { return open_; }

    KeyboardAction handleButton(Button btn);
    KeyboardAction tapKey(int rowIndex, int colIndex);

    const std::string& title() const { return options_.title; }
    const std::string& text() const { return text_; }
    std::string displayText() const;
    bool isMasked() const { return options_.masked; }
    KeyboardMode mode() const { return mode_; }
    const char* modeLabel() const;

    int row() const { return row_; }
    int col() const { return col_; }

    int rowCount() const;
    std::vector<std::string> rowKeys(int rowIndex) const;

private:
    void popUtf8Char();
    void appendText(const std::string& s);
    void clampCol();

    bool open_ = false;
    KeyboardOptions options_;
    KeyboardMode mode_ = KeyboardMode::Lower;
    std::string text_;
    int row_ = 1;
    int col_ = 0;
};

} // namespace ui
