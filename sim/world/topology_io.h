#ifndef IRR_SIM_WORLD_TOPOLOGY_IO_H
#define IRR_SIM_WORLD_TOPOLOGY_IO_H

/*
 * Host-only JSON (de)serialization and fixture-file persistence for the
 * simulator topology. Uses the bounded shared JSON writer/parser directly (not
 * a DOM), so the whole document is rendered into a caller-owned buffer and
 * parsing is strict: unknown/duplicate/out-of-range fields are rejected rather
 * than defaulted. Fixture I/O uses direct file access (fopen), not the HTTP
 * body, so a full topology is not subject to IRR_HTTP_MAX_BODY.
 */

#include <cstddef>
#include <string>

#include "sim/world/topology.h"

namespace irr {

/* Bounded host stack buffer for the largest representable topology JSON
 * (4 PCs x 4 lines x 30 VCs is well under this). */
constexpr size_t kTopologyJsonBufSize = 65536;

/* Serialize into buf (cap bytes). Returns bytes written (excluding NUL) and
 * writes a NUL terminator when cap > 0. Returns 0 and leaves buf empty on
 * overflow. */
size_t serializeTopology(const SimTopology &topo, char *buf, size_t cap);

/* Serialize a single object (the same shape used inside serializeTopology). */
size_t serializeWc(const WcState &wc, char *buf, size_t cap);
size_t serializePc(const PcState &pc, char *buf, size_t cap);
size_t serializeLine(const LineState &line, char *buf, size_t cap);
size_t serializeVc(const VcState &vc, char *buf, size_t cap);

/* Parse a serialized topology. On success fills *out and returns true; on
 * failure returns false and writes a short diagnostic into *err (if non-null).
 * The document must be the complete, strictly-valid schema. */
bool deserializeTopology(const char *json, size_t len, SimTopology *out,
                         std::string *err);

/* Host-only file I/O. save/load return false (with *err populated) on any
 * filesystem or parse failure. */
bool loadTopologyFile(SimTopology &topo, const std::string &path,
                      std::string *err);
bool saveTopologyFile(const SimTopology &topo, const std::string &path,
                      std::string *err);

} /* namespace irr */

#endif /* IRR_SIM_WORLD_TOPOLOGY_IO_H */
