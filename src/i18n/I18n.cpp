#include "i18n/I18n.hpp"

#include <atomic>

namespace i18n {

namespace {
std::atomic<int> gCurrentLanguage{static_cast<int>(Language::English)};
} // namespace

void setLanguage(Language lang) {
    gCurrentLanguage.store(static_cast<int>(lang), std::memory_order_relaxed);
}

Language currentLanguage() {
    return static_cast<Language>(gCurrentLanguage.load(std::memory_order_relaxed));
}

Language resolveLanguage(LanguagePref pref, Language systemDefault) {
    if (pref == LanguagePref::Spanish) return Language::Spanish;
    if (pref == LanguagePref::English) return Language::English;
    return systemDefault;
}

const char* prefToString(LanguagePref pref) {
    switch (pref) {
        case LanguagePref::Spanish: return "es";
        case LanguagePref::English: return "en";
        default:                    return "auto";
    }
}

LanguagePref prefFromString(const std::string& s) {
    if (s == "es") return LanguagePref::Spanish;
    if (s == "en") return LanguagePref::English;
    return LanguagePref::Auto;
}

LanguagePref nextPref(LanguagePref pref) {
    switch (pref) {
        case LanguagePref::Auto:    return LanguagePref::Spanish;
        case LanguagePref::Spanish: return LanguagePref::English;
        case LanguagePref::English: return LanguagePref::Auto;
        default:                    return LanguagePref::Auto;
    }
}

std::string prefDisplayName(LanguagePref pref, Language resolved) {
    if (pref == LanguagePref::Spanish) return "Español";
    if (pref == LanguagePref::English) return "English";
    return (resolved == Language::Spanish) ? "Auto (Español)" : "Auto (English)";
}

} // namespace i18n
