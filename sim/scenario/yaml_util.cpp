/**
 * @file yaml_util.cpp
 * @brief Implementation of duplicate-key detection (see yaml_util.h).
 * @req SIM-F-002
 */

#include "sim/scenario/yaml_util.h"

#include <set>
#include <sstream>
#include <vector>

#include <yaml-cpp/eventhandler.h>
#include <yaml-cpp/parser.h>

namespace irr {

namespace {

/**
 * @brief Event-handler that records duplicate keys in every mapping.
 *
 * Tracks a stack of collection frames so keys are only compared within the same
 * mapping.
 */
class DuplicateKeyDetector : public YAML::EventHandler {
public:
    std::vector<std::string> duplicates; /**< duplicate keys, in encounter order */

    /** @brief Ignored. */
    void OnDocumentStart(const YAML::Mark &) override {}
    /** @brief Ignored. */
    void OnDocumentEnd() override {}

    /** @brief Treat as a value node. */
    void OnNull(const YAML::Mark &, YAML::anchor_t) override { onValueNode(); }
    /** @brief Treat as a value node. */
    void OnAlias(const YAML::Mark &, YAML::anchor_t) override { onValueNode(); }

    /**
     * @brief Record a scalar, treating mapping keys specially.
     */
    void OnScalar(const YAML::Mark &, const std::string &, YAML::anchor_t,
                  const std::string &value) override
    {
        if (stack.empty()) {
            return;
        }
        Frame &top = stack.back();
        if (top.isMap && top.expect == Expect::KEY) {
            if (!top.keys.insert(value).second) {
                duplicates.push_back(value);
            }
            top.expect = Expect::VALUE;
        } else if (top.isMap) {
            top.expect = Expect::KEY;
        }
    }

    /** @brief Push a sequence frame. */
    void OnSequenceStart(const YAML::Mark &, const std::string &, YAML::anchor_t,
                         YAML::EmitterStyle::value) override
    {
        stack.push_back(Frame{false, Expect::VALUE, {}});
    }
    /** @brief Pop the current sequence frame. */
    void OnSequenceEnd() override { finishCollection(); }

    /** @brief Push a mapping frame. */
    void OnMapStart(const YAML::Mark &, const std::string &, YAML::anchor_t,
                    YAML::EmitterStyle::value) override
    {
        stack.push_back(Frame{true, Expect::KEY, {}});
    }
    /** @brief Pop the current mapping frame. */
    void OnMapEnd() override { finishCollection(); }

private:
    /**
     * @brief Whether the next node in a mapping is a key or a value.
     */
    enum class Expect {
        KEY,  /**< expecting a mapping key */
        VALUE /**< expecting a mapping value */
    };
    /**
     * @brief Parsing state for one nested collection.
     */
    struct Frame {
        bool isMap;                  /**< true for a mapping, false for a sequence */
        Expect expect;               /**< next expected node role */
        std::set<std::string> keys;  /**< keys already seen in this mapping */
    };
    std::vector<Frame> stack;        /**< nested collection frames */

    /** @brief Mark the containing mapping as expecting a key again. */
    void onValueNode()
    {
        if (!stack.empty() && stack.back().isMap) {
            stack.back().expect = Expect::KEY;
        }
    }

    /** @brief Pop a completed collection and reset its parent to key mode. */
    void finishCollection()
    {
        if (!stack.empty()) {
            stack.pop_back();
        }
        if (!stack.empty() && stack.back().isMap) {
            stack.back().expect = Expect::KEY;
        }
    }
};

} // namespace

/**
 * @brief Detect a duplicate mapping key in a YAML document.
 */
bool findDuplicateKey(const std::string &yamlText, std::string &outDuplicate)
{
    std::istringstream in(yamlText);
    YAML::Parser parser(in);
    DuplicateKeyDetector detector;

    while (parser.HandleNextDocument(detector)) {
    }

    if (!detector.duplicates.empty()) {
        outDuplicate = detector.duplicates.front();
        return true;
    }
    return false;
}

} // namespace irr
