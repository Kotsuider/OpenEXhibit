#pragma once
#include <string>
namespace OpenEXhibit::android {
void beginSession(const std::string& userRoot);
void applyOptions(bool& modernRule, bool& modernAnimation);
bool convertText(const std::string&, const char* from, const char* to, std::string&);
}
