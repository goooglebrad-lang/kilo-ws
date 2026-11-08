#ifndef IRR_SIM_SCENARIO_YAML_UTIL_H
#define IRR_SIM_SCENARIO_YAML_UTIL_H

/**
 * @file yaml_util.h
 * @brief YAML helpers for the strict scenario/config schema.
 *
 * @req SIM-F-002
 *
 * Provides duplicate-key detection: yaml-cpp silently keeps the last duplicate
 * mapping key, which the strict schema must reject.
 */

#include <string>

namespace irr {

/**
 * @brief Detect a duplicate mapping key in a YAML document.
 *
 * @param yamlText      YAML document text.
 * @param outDuplicate  Receives the first duplicate key found, when any.
 * @return              true when the document contains a duplicate mapping key.
 *
 * @note Only the first duplicate is reported; the document is not otherwise
 *       validated here.
 */
bool findDuplicateKey(const std::string &yamlText, std::string &outDuplicate);

} // namespace irr

#endif
