#ifndef IRR_SIM_WORLD_TOPOLOGY_IO_H
#define IRR_SIM_WORLD_TOPOLOGY_IO_H

/**
 * @file topology_io.h
 * @brief Host-only JSON (de)serialization and fixture-file persistence for the
 *        simulator topology.
 *
 * @req SIM-T-008
 *
 * Uses the bounded shared JSON writer/parser directly (not a DOM), so the whole
 * document is rendered into a caller-owned buffer and parsing is strict:
 * unknown/duplicate/out-of-range fields are rejected rather than defaulted.
 * Fixture I/O uses direct file access (fopen), not the HTTP body, so a full
 * topology is not subject to IRR_HTTP_MAX_BODY.
 */

#include <cstddef>
#include <string>

#include "sim/world/topology.h"

namespace irr {

/**
 * @brief Bounded host stack buffer for the largest representable topology JSON
 *        (4 PCs x 4 lines x 30 VCs is well under this).
 */
constexpr size_t kTopologyJsonBufSize = 65536;

/**
 * @brief Serialize a complete topology into a bounded buffer.
 * @param topo  Topology to serialize.
 * @param buf   Destination buffer.
 * @param cap   Destination capacity in bytes.
 * @return      Bytes written excluding the NUL terminator; 0 with @p buf left
 *              empty when @p cap is 0 or the document overflows.
 *
 * @note Writes a NUL terminator when @p cap > 0.
 */
size_t serializeTopology(const SimTopology &topo, char *buf, size_t cap);

/**
 * @brief Serialize a single WC object.
 * @param wc   WC state to serialize.
 * @param buf  Destination buffer.
 * @param cap  Destination capacity in bytes.
 * @return     Bytes written excluding NUL; 0 on empty/overflow.
 */
size_t serializeWc(const WcState &wc, char *buf, size_t cap);
/**
 * @brief Serialize a single PC object.
 * @param pc   PC state to serialize.
 * @param buf  Destination buffer.
 * @param cap  Destination capacity in bytes.
 * @return     Bytes written excluding NUL; 0 on empty/overflow.
 */
size_t serializePc(const PcState &pc, char *buf, size_t cap);
/**
 * @brief Serialize a single line object.
 * @param line  Line state to serialize.
 * @param buf   Destination buffer.
 * @param cap   Destination capacity in bytes.
 * @return      Bytes written excluding NUL; 0 on empty/overflow.
 */
size_t serializeLine(const LineState &line, char *buf, size_t cap);
/**
 * @brief Serialize a single VC object.
 * @param vc   VC state to serialize.
 * @param buf  Destination buffer.
 * @param cap  Destination capacity in bytes.
 * @return     Bytes written excluding NUL; 0 on empty/overflow.
 */
size_t serializeVc(const VcState &vc, char *buf, size_t cap);

/**
 * @brief Parse a complete serialized topology.
 * @param json  JSON document bytes.
 * @param len   Document length in bytes.
 * @param out   Destination topology; filled only on success.
 * @param err   Optional diagnostic string set on failure.
 * @return      true on success; false with @p err populated otherwise.
 *
 * @note The document must be the complete, strictly-valid schema; unknown,
 *       duplicate, missing or out-of-range fields are rejected.
 */
bool deserializeTopology(const char *json, size_t len, SimTopology *out,
                         std::string *err);

/**
 * @brief Load a topology from a fixture file.
 * @param topo  Destination topology; replaced only on success.
 * @param path  File path.
 * @param err   Optional diagnostic string set on failure.
 * @return      true on success; false on any filesystem or parse failure.
 */
bool loadTopologyFile(SimTopology &topo, const std::string &path,
                      std::string *err);
/**
 * @brief Save a topology to a fixture file.
 * @param topo  Topology to write.
 * @param path  File path.
 * @param err   Optional diagnostic string set on failure.
 * @return      true on success; false on serialization or filesystem failure.
 */
bool saveTopologyFile(const SimTopology &topo, const std::string &path,
                      std::string *err);

} /* namespace irr */

#endif /* IRR_SIM_WORLD_TOPOLOGY_IO_H */
