/*
 * irrigation-sim: headless scenario runner entry point.
 *
 * Usage:
 *   irrigation-sim <scenario.yaml> [--config-dir <dir>] [--workdir <dir>]
 *
 * Exit codes: 0 = all assertions passed, 1 = assertion failure,
 *             2 = schema/parse error or missing files.
 */

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>

#include "sim/scenario/config.h"
#include "sim/scenario/runner.h"
#include "sim/scenario/scenario.h"

namespace {

std::string readFile(const std::string &path, bool &ok)
{
    std::ifstream in(path);
    if (!in.is_open()) {
        ok = false;
        return std::string();
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    ok = true;
    return ss.str();
}

void writeFile(const std::string &path, const std::string &content)
{
    std::ofstream out(path);
    if (out.is_open()) {
        out << content;
    }
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: irrigation-sim <scenario.yaml> [--config-dir <dir>] [--workdir <dir>]\n");
        return 2;
    }

    std::string scenarioPath = argv[1];
    std::string configDir = "configs";
    std::string workDir = ".";

    for (int i = 2; i < argc; ++i) {
        if (std::strcmp(argv[i], "--config-dir") == 0 && i + 1 < argc) {
            configDir = argv[++i];
        } else if (std::strcmp(argv[i], "--workdir") == 0 && i + 1 < argc) {
            workDir = argv[++i];
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            return 2;
        }
    }

    bool ok = false;
    std::string scenarioText = readFile(scenarioPath, ok);
    if (!ok) {
        std::fprintf(stderr, "cannot read scenario: %s\n", scenarioPath.c_str());
        return 2;
    }

    irr::ScenarioResult sr = irr::parseScenario(scenarioText, scenarioPath);
    if (!sr.ok) {
        std::fprintf(stderr, "scenario error: %s\n", sr.error.c_str());
        return 2;
    }

    std::string configPath = configDir + "/" + sr.scenario.config + ".yaml";
    std::string configText = readFile(configPath, ok);
    if (!ok) {
        std::fprintf(stderr, "cannot read config fixture: %s\n", configPath.c_str());
        return 2;
    }

    irr::ConfigResult cr = irr::parseConfig(configText, configPath);
    if (!cr.ok) {
        std::fprintf(stderr, "config error: %s\n", cr.error.c_str());
        return 2;
    }

    irr::RunResult run = irr::runScenario(sr.scenario, cr.config);
    if (!run.error.empty()) {
        std::fprintf(stderr, "run error: %s\n", run.error.c_str());
        return 2;
    }

    mkdir(workDir.c_str(), 0755);
    writeFile(workDir + "/" + sr.scenario.id + ".json", run.reportJson);

    std::fputs(run.reportJson.c_str(), stdout);
    return run.ok ? 0 : 1;
}
