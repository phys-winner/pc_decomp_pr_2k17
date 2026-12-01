/* Prey has no pass roles of its own yet: the Frostpunk tables (tools/dxvk_mobile_overlay.py there)
 * name Frostpunk's shaders.  An empty name never matches a DXBC SHA-1, so pass_role() returns
 * ROLE_NONE for every shader and the policy branches stay off. */
#pragma once
#include "objects.h"
namespace rdvk {
struct PassRole { const char* name; uint8_t role; };
static const PassRole kPassRoles[] = {{"", ROLE_NONE}};
static const char* const kTonemaps[] = {""};
}  // namespace rdvk
