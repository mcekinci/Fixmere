// Build scripts select the local publisher input when available.
#define FIXMERE_PUBLIC_REPOSITORY "mcekinci/Fixmere"
#ifdef FIXMERE_PRIVATE_IDENTITY
#include "publisher_private.hpp"
#define FIXMERE_PUBLISHER_TEXT WAYMARK_PUBLISHER_TEXT
#else
#define FIXMERE_PUBLISHER_TEXT L"mcekinci"
#endif
