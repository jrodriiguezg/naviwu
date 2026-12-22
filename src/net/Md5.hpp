#pragma once

#include <cstddef>
#include <string>

namespace net {

// Hash MD5 RFC 1321 independiente de endianness (seguro en PowerPC big-endian).
std::string md5Hex(const std::string& input);

// Genera un salt hexadecimal aleatorio para autenticación Subsonic.
std::string generateSalt(size_t length = 12);

// Autotest rápido con vectores RFC 1321.
bool md5SelfTest();

} // namespace net
