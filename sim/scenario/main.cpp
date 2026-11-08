/**
 * @file main.cpp
 * @brief irrigation-sim: headless scenario runner entry point.
 *
 * Usage:
 *   irrigation-sim &lt;scenario.yaml&gt; [--config-dir &lt;dir&gt;] [--workdir &lt;dir&gt;]
 *
 * Exit codes: 0 = all assertions passed, 1 = assertion failure,
 *             2 = schema/parse error or missing files.
 */

// REQ: SIM-F-002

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

/**
 * @brief Read an entire file into a string.
 */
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

/**
 * @brief Write @p content to @p path.
 */
void writeFile(const std::string &path, const std::string &content)
{
    std::ofstream out(path);
    if (out.is_open()) {
        out << content;
    }
}

/**
 * @brief Derive the default report directory from the executable path.
 */
std::string defaultWorkDir(const char *argv0)
{
    std::string exe(argv0 ? argv0 : "");
    std::string::size_type pos = exe.find_last_of('/');
    if (pos == std::string::npos) {
        return "scenario-runs";
    }
    return exe.substr(0, pos) + "/../scenario-runs";
}

} // namespace

/**
 * @brief Load a scenario and config fixture, run the scenario and report.
 *              2 on a schema/parse error or missing file.
 */
int main(int argc, char **argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: irrigation-sim <scenario.yaml> [--config-dir <dir>] [--workdir <dir>]\n");
        return 2;
    }

    std::string scenarioPath = argv[1];
    std::string configDir = "configs";
    std::string workDir = defaultWorkDir(argv[0]);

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
