#ifndef IRR_SIM_SCENARIO_YAML_UTIL_H
#define IRR_SIM_SCENARIO_YAML_UTIL_H

/* YAML helpers: duplicate-key detection (yaml-cpp silently keeps the last
 * duplicate key, which the strict schema must reject). */

#include <string>

namespace irr {

/* Returns true and sets outDuplicate when the document contains a duplicate
 * mapping key. */
bool findDuplicateKey(const std::string &yamlText, std::string &outDuplicate);

} // namespace irr

#endif
