#pragma once

#include <string>

namespace i18n {

enum class Language {
    Spanish = 0,
    English = 1
};

enum class LanguagePref {
    Auto = 0,
    Spanish = 1,
    English = 2
};

// Thread-safe (usa std::atomic internamente) y 100% independiente de SDL2.
void setLanguage(Language lang);
Language currentLanguage();

inline bool isEnglish() {
    return currentLanguage() == Language::English;
}

inline const char* tr(const char* es, const char* en) {
    return isEnglish() ? en : es;
}

inline std::string trs(const char* es, const char* en) {
    return std::string(tr(es, en));
}

Language resolveLanguage(LanguagePref pref, Language systemDefault);
const char* prefToString(LanguagePref pref);
LanguagePref prefFromString(const std::string& s);
LanguagePref nextPref(LanguagePref pref);
std::string prefDisplayName(LanguagePref pref, Language resolved);

} // namespace i18n
