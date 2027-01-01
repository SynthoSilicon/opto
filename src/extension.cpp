#include <le/extension.hpp>

static_assert(LE_EXTENSION_API_VERSION == 1, "opto targets extension API v1");

// Its commands keep nothing between calls, so there is nothing to register.
void le_ext_opto_register(le::ext::Registry &) {}
