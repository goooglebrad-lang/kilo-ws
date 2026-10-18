#include "sim/scenario/yaml_util.h"

#include <set>
#include <sstream>
#include <vector>

#include <yaml-cpp/eventhandler.h>
#include <yaml-cpp/parser.h>

namespace irr {

namespace {

class DuplicateKeyDetector : public YAML::EventHandler {
public:
    std::vector<std::string> duplicates;

    void OnDocumentStart(const YAML::Mark &) override {}
    void OnDocumentEnd() override {}

    void OnNull(const YAML::Mark &, YAML::anchor_t) override { onValueNode(); }
    void OnAlias(const YAML::Mark &, YAML::anchor_t) override { onValueNode(); }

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

    void OnSequenceStart(const YAML::Mark &, const std::string &, YAML::anchor_t,
                         YAML::EmitterStyle::value) override
    {
        stack.push_back(Frame{false, Expect::VALUE, {}});
    }
    void OnSequenceEnd() override { finishCollection(); }

    void OnMapStart(const YAML::Mark &, const std::string &, YAML::anchor_t,
                    YAML::EmitterStyle::value) override
    {
        stack.push_back(Frame{true, Expect::KEY, {}});
    }
    void OnMapEnd() override { finishCollection(); }

private:
    enum class Expect { KEY, VALUE };
    struct Frame {
        bool isMap;
        Expect expect;
        std::set<std::string> keys;
    };
    std::vector<Frame> stack;

    void onValueNode()
    {
        if (!stack.empty() && stack.back().isMap) {
            stack.back().expect = Expect::KEY;
        }
    }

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
