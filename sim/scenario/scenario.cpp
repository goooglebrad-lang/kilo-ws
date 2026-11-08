/**
 * @file scenario.cpp
 * @brief Implementation of the strict YAML scenario parser (see scenario.h).
 * @req SIM-F-002
 */

#include "sim/scenario/scenario.h"

#include <set>
#include <sstream>
#include <yaml-cpp/yaml.h>

#include "sim/scenario/yaml_util.h"

namespace irr {

/**
 * @brief Parse a comparison-operator name.
 */
bool parseCmpOp(const std::string &s, CmpOp &op)
{
    if (s == "lt") {
        op = CmpOp::LT;
    } else if (s == "le") {
        op = CmpOp::LE;
    } else if (s == "eq") {
        op = CmpOp::EQ;
    } else if (s == "ge") {
        op = CmpOp::GE;
    } else if (s == "gt") {
        op = CmpOp::GT;
    } else {
        return false;
    }
    return true;
}

/**
 * @brief Apply a comparison operator.
 *            unrecognised operator.
 */
bool applyCmpOp(CmpOp op, int64_t a, int64_t b)
{
    switch (op) {
    case CmpOp::LT: return a < b;
    case CmpOp::LE: return a <= b;
    case CmpOp::EQ: return a == b;
    case CmpOp::GE: return a >= b;
    case CmpOp::GT: return a > b;
    }
    return false;
}

namespace {

/**
 * @brief Reject unknown fields in a YAML mapping.
 */
bool checkKeys(const YAML::Node &map, const std::set<std::string> &allowed,
               const std::string &where, std::string &error)
{
    for (const auto &kv : map) {
        std::string key = kv.first.as<std::string>();
        if (allowed.count(key) == 0) {
            std::ostringstream os;
            os << where << ": unknown field '" << key << "'";
            error = os.str();
            return false;
        }
    }
    return true;
}

/**
 * @brief Parse an assertion-kind name.
 */
bool parseAssertionKind(const std::string &s, AssertionKind &kind)
{
    if (s == "always") {
        kind = AssertionKind::ALWAYS;
    } else if (s == "never") {
        kind = AssertionKind::NEVER;
    } else if (s == "eventually_within") {
        kind = AssertionKind::EVENTUALLY_WITHIN;
    } else if (s == "finally") {
        kind = AssertionKind::FINALLY;
    } else {
        return false;
    }
    return true;
}

/**
 * @brief Parse an action-type name such as "pc.start" or "moist.init".
 */
bool parseActionType(const std::string &s, ActionType &type)
{
    if (s == "pc.start") {
        type = ActionType::PcStart;
    } else if (s == "pc.stop") {
        type = ActionType::PcStop;
    } else if (s == "pc.renew") {
        type = ActionType::PcRenew;
    } else if (s == "pc.reset") {
        type = ActionType::PcReset;
    } else if (s == "vc.command") {
        type = ActionType::VcCommand;
    } else if (s == "vc.reset") {
        type = ActionType::VcReset;
    } else if (s == "fault.inject") {
        type = ActionType::FaultInject;
    } else if (s == "fault.clear") {
        type = ActionType::FaultClear;
    } else if (s == "set") {
        type = ActionType::SetSignal;
    } else if (s == "world.add_water") {
        type = ActionType::AddWater;
    } else if (s == "wc.enqueue") {
        type = ActionType::WcEnqueue;
    } else if (s == "wc.link") {
        type = ActionType::WcLink;
    } else if (s == "wc.abort") {
        type = ActionType::WcAbort;
    } else if (s == "wc.inhibit") {
        type = ActionType::WcInhibit;
    } else if (s == "clock.set") {
        type = ActionType::ClockSet;
    } else if (s == "clock.advance") {
        type = ActionType::ClockAdvance;
    } else if (s == "sched.init") {
        type = ActionType::SchedInit;
    } else if (s == "sched.claim") {
        type = ActionType::SchedClaim;
    } else if (s == "sched.advance") {
        type = ActionType::SchedAdvance;
    } else if (s == "moist.init") {
        type = ActionType::MoistInit;
    } else if (s == "moist.reading") {
        type = ActionType::MoistReading;
    } else if (s == "moist.window") {
        type = ActionType::MoistWindow;
    } else if (s == "moist.record") {
        type = ActionType::MoistRecord;
    } else if (s == "clock.valid") {
        type = ActionType::ClockValid;
    } else if (s == "sa.load") {
        type = ActionType::SaLoad;
    } else if (s == "sa.readback") {
        type = ActionType::SaReadback;
    } else if (s == "sa.enable") {
        type = ActionType::SaEnable;
    } else if (s == "sa.disable") {
        type = ActionType::SaDisable;
    } else if (s == "sa.mode") {
        type = ActionType::SaMode;
    } else if (s == "sa.delivery") {
        type = ActionType::SaDelivery;
    } else if (s == "maint.init") {
        type = ActionType::MaintInit;
    } else if (s == "maint.begin") {
        type = ActionType::MaintBegin;
    } else if (s == "maint.apply") {
        type = ActionType::MaintApply;
    } else if (s == "maint.end") {
        type = ActionType::MaintEnd;
    } else if (s == "maint.refill") {
        type = ActionType::MaintRefill;
    } else if (s == "maint.record") {
        type = ActionType::MaintRecord;
    } else if (s == "maint.seed") {
        type = ActionType::MaintSeed;
    } else if (s == "maint.reset_counters") {
        type = ActionType::MaintReset;
    } else if (s == "maint.poweroff") {
        type = ActionType::MaintPoweroff;
    } else if (s == "maint.set_empty") {
        type = ActionType::MaintEmpty;
    } else if (s == "maint.set_available") {
        type = ActionType::MaintSetAvailable;
    } else if (s == "sched.restore") {
        type = ActionType::SchedRestore;
    } else if (s == "moist.restore") {
        type = ActionType::MoistRestore;
    } else if (s == "cal.init") {
        type = ActionType::CalInit;
    } else if (s == "cal.set") {
        type = ActionType::CalSet;
    } else if (s == "ui.init") {
        type = ActionType::UiInit;
    } else if (s == "ui.fault") {
        type = ActionType::UiFault;
    } else if (s == "ui.ack") {
        type = ActionType::UiAck;
    } else if (s == "ui.set") {
        type = ActionType::UiSet;
    } else if (s == "boot.add") {
        type = ActionType::BootAdd;
    } else if (s == "boot.start") {
        type = ActionType::BootStart;
    } else if (s == "boot.record") {
        type = ActionType::BootRecord;
    } else if (s == "boot.finalize") {
        type = ActionType::BootFinalize;
    } else if (s == "check.start") {
        type = ActionType::CheckStart;
    } else if (s == "check.record") {
        type = ActionType::CheckRecord;
    } else if (s == "check.cancel") {
        type = ActionType::CheckCancel;
    } else if (s == "check.verify") {
        type = ActionType::CheckVerify;
    } else if (s == "check.incomplete") {
        type = ActionType::CheckIncomplete;
    } else if (s == "store.init") {
        type = ActionType::StoreInit;
    } else if (s == "store.commit") {
        type = ActionType::StoreCommit;
    } else if (s == "store.recover") {
        type = ActionType::StoreRecover;
    } else if (s == "store.fault") {
        type = ActionType::StoreFault;
    } else if (s == "store.corrupt") {
        type = ActionType::StoreCorrupt;
    } else if (s == "disc.add") {
        type = ActionType::DiscAdd;
    } else if (s == "disc.assign") {
        type = ActionType::DiscAssign;
    } else if (s == "lease.init") {
        type = ActionType::LeaseInit;
    } else if (s == "lease.renew") {
        type = ActionType::LeaseRenew;
    } else if (s == "link.init") {
        type = ActionType::LinkInit;
    } else if (s == "link.request") {
        type = ActionType::LinkRequest;
    } else if (s == "link.accept") {
        type = ActionType::LinkAccept;
    } else if (s == "link.new_session") {
        type = ActionType::LinkNewSession;
    } else if (s == "frame.pack") {
        type = ActionType::FramePack;
    } else if (s == "frame.unpack") {
        type = ActionType::FrameUnpack;
    } else if (s == "frame.corrupt") {
        type = ActionType::FrameCorrupt;
    } else if (s == "frame.truncate") {
        type = ActionType::FrameTruncate;
    } else if (s == "frame.is_for") {
        type = ActionType::FrameIsFor;
    } else if (s == "hist.init") {
        type = ActionType::HistInit;
    } else if (s == "hist.append") {
        type = ActionType::HistAppend;
    } else if (s == "hist.recover") {
        type = ActionType::HistRecover;
    } else if (s == "hist.fault") {
        type = ActionType::HistFault;
    } else if (s == "update.init") {
        type = ActionType::UpdateInit;
    } else if (s == "update.begin") {
        type = ActionType::UpdateBegin;
    } else if (s == "update.chunk") {
        type = ActionType::UpdateChunk;
    } else if (s == "update.finalize") {
        type = ActionType::UpdateFinalize;
    } else if (s == "update.activate") {
        type = ActionType::UpdateActivate;
    } else if (s == "update.reject") {
        type = ActionType::UpdateReject;
    } else if (s == "update.maintenance") {
        type = ActionType::UpdateMaintenance;
    } else if (s == "update.recover") {
        type = ActionType::UpdateRecover;
    } else if (s == "update.fault") {
        type = ActionType::UpdateFault;
    } else if (s == "query.aggregate") {
        type = ActionType::QueryAggregate;
    } else if (s == "query.range") {
        type = ActionType::QueryRange;
    } else if (s == "comm.add") {
        type = ActionType::CommAdd;
    } else if (s == "comm.bind") {
        type = ActionType::CommBind;
    } else if (s == "comm.replace") {
        type = ActionType::CommReplace;
    } else if (s == "comm.arm") {
        type = ActionType::CommArm;
    } else if (s == "comm.disarm") {
        type = ActionType::CommDisarm;
    } else if (s == "comm.find") {
        type = ActionType::CommFind;
    } else if (s == "comm.validate") {
        type = ActionType::CommValidate;
    } else if (s == "comm.seed") {
        type = ActionType::CommSeed;
    } else if (s == "sup.link") {
        type = ActionType::SupLink;
    } else if (s == "sup.lease") {
        type = ActionType::SupLease;
    } else if (s == "sup.permit") {
        type = ActionType::SupPermit;
    } else if (s == "rev.init") {
        type = ActionType::RevInit;
    } else if (s == "rev.stage") {
        type = ActionType::RevStage;
    } else if (s == "rev.commit") {
        type = ActionType::RevCommit;
    } else if (s == "rev.unarm") {
        type = ActionType::RevUnarm;
    } else if (s == "rev.fault") {
        type = ActionType::RevFault;
    } else if (s == "loop.init") {
        type = ActionType::LoopInit;
    } else if (s == "loop.add") {
        type = ActionType::LoopAdd;
    } else if (s == "loop.manual") {
        type = ActionType::LoopManual;
    } else {
        return false;
    }
    return true;
}

/**
 * @brief Parse a fault-scope name.
 */
bool parseFaultScope(const std::string &s, int &scope)
{
    if (s == "electrical") {
        scope = 0;
    } else if (s == "hydraulic") {
        scope = 1;
    } else if (s == "communication") {
        scope = 2;
    } else if (s == "storage") {
        scope = 3;
    } else {
        return false;
    }
    return true;
}

/**
 * @brief Parse a VC command name.
 */
bool parseVcCmd(const std::string &s, int &cmd)
{
    if (s == "open") {
        cmd = 0;
    } else if (s == "close") {
        cmd = 1;
    } else if (s == "renew") {
        cmd = 2;
    } else if (s == "stop") {
        cmd = 3;
    } else if (s == "identify") {
        cmd = 4;
    } else {
        return false;
    }
    return true;
}

/**
 * @brief Parse a recurrence-kind name.
 */
bool parseRecurKind(const std::string &s, int &kind)
{
    if (s == "daily") {
        kind = 1;
    } else if (s == "weekly") {
        kind = 2;
    } else if (s == "n_days") {
        kind = 3;
    } else {
        return false;
    }
    return true;
}

/**
 * @brief Parse a maintenance-operation name.
 */
bool parseMaintOp(const std::string &s, int &op)
{
    if (s == "fill") {
        op = 1;
    } else if (s == "blowout") {
        op = 2;
    } else {
        return false;
    }
    return true;
}

/**
 * @brief Parse a standalone-mode name.
 */
bool parseStandaloneMode(const std::string &s, int &mode)
{
    if (s == "slave") {
        mode = 0;
    } else if (s == "auto") {
        mode = 1;
    } else if (s == "test") {
        mode = 2;
    } else {
        return false;
    }
    return true;
}

/**
 * @brief Parse a calibration-field name.
 */
bool parseCalField(const std::string &s, int &field)
{
    if (s == "dry") {
        field = 0;
    } else if (s == "wet") {
        field = 1;
    } else if (s == "max_pressure") {
        field = 2;
    } else if (s == "dose") {
        field = 3;
    } else {
        return false;
    }
    return true;
}

/**
 * @brief Parse a local-UI field name.
 */
bool parseUiField(const std::string &s, std::string &field)
{
    if (s == "running" || s == "ready" || s == "provisioning" ||
        s == "wifi_connected" || s == "url_available") {
        field = s;
        return true;
    }
    return false;
}

/**
 * @brief Parse one action entry from the scenario YAML.
 *
 */
bool parseAction(const YAML::Node &node, const std::string &sourceName,
                 std::string &error, Action &action)
{
    if (!node.IsMap()) {
        error = sourceName + ": action must be a mapping";
        return false;
    }
    if (!checkKeys(node, {"at_ms", "type", "valve", "volume_ul", "deadline_us",
                          "permit_us", "renew_us", "vc", "cmd", "arg_us",
                          "scope", "id", "signal", "value", "ml",
                          "destination", "pc", "device", "up",
                          "epoch", "seconds", "recur", "weekday_mask", "n_days",
                          "anchor_epoch", "hour", "minute", "window_minutes",
                          "daily_cap_ul", "dry_threshold", "wet_threshold",
                          "soak_minutes", "max_sample_age_us", "sensor_warmup_us",
                          "campaign_cap_ul", "max_campaign_doses", "campaign_ul",
                          "campaign_doses", "saved_soak_us", "saved_warmup_us",
                          "limit_pending", "sensor", "reading", "quality", "window",
                          "op", "capacity_ul", "limit_ul", "match", "mode",
                          "active", "cycles", "runtime", "stop", "flush",
                          "pump_cycles", "valve_cycles", "pump_runtime_s",
                          "lifetime_volume_ul", "field", "reserved_ul",
                          "state", "doses",
                          "id", "dependency", "blocking", "pass", "skipped",
                          "supported", "plan", "session", "seq", "dst", "src",
                          "channel", "flags", "ts_epoch",
                          "role", "updatable", "version", "length", "hash", "len",
                          "start_epoch", "end_epoch", "bucket_sec",
                          "cursor", "out_len",
                          "serial", "address", "old_serial", "new_serial",
                          "expiry_us", "margin_us", "pc_permit_us", "lifetime_cycles",
                          "dose_ul", "schedule_enabled", "moisture_enabled"},
                   sourceName + ".actions", error)) {
        return false;
    }

    if (!node["at_ms"] || !node["at_ms"].IsScalar()) {
        error = sourceName + ": action missing 'at_ms'";
        return false;
    }
    action.at_ms = node["at_ms"].as<int64_t>();

    if (!node["type"] || !node["type"].IsScalar() ||
        !parseActionType(node["type"].as<std::string>(), action.type)) {
        error = sourceName + ": action missing/unknown 'type'";
        return false;
    }

    /* Read a required scalar integer field. */
    auto intField = [&](const char *key, auto &out) -> bool {
        if (!node[key] || !node[key].IsScalar()) {
            error = sourceName + ": action '" + node["type"].as<std::string>() +
                    "' missing '" + std::string(key) + "'";
            return false;
        }
        out = node[key].as<int64_t>();
        return true;
    };

    switch (action.type) {
    case ActionType::PcStart:
        if (!intField("valve", action.valve) || !intField("volume_ul", action.volume_ul) ||
            !intField("deadline_us", action.deadline_us) ||
            !intField("permit_us", action.permit_us)) {
            return false;
        }
        break;
    case ActionType::PcRenew:
        if (!intField("renew_us", action.renew_us)) {
            return false;
        }
        break;
    case ActionType::VcCommand:
        if (!node["vc"] || !node["vc"].IsScalar()) {
            error = sourceName + ": vc.command missing 'vc'";
            return false;
        }
        action.vc = node["vc"].as<std::string>();
        if (!node["cmd"] || !node["cmd"].IsScalar() ||
            !parseVcCmd(node["cmd"].as<std::string>(), action.cmd)) {
            error = sourceName + ": vc.command missing/unknown 'cmd'";
            return false;
        }
        if (node["arg_us"]) {
            action.arg_us = node["arg_us"].as<int64_t>();
        }
        break;
    case ActionType::VcReset:
        if (!node["vc"] || !node["vc"].IsScalar()) {
            error = sourceName + ": vc.reset missing 'vc'";
            return false;
        }
        action.vc = node["vc"].as<std::string>();
        break;
    case ActionType::FaultInject:
    case ActionType::FaultClear: {
        if (!node["scope"] || !node["scope"].IsScalar() ||
            !parseFaultScope(node["scope"].as<std::string>(), action.scope)) {
            error = sourceName + ": fault action missing/unknown 'scope'";
            return false;
        }
        if (!intField("id", action.fault_id)) {
            return false;
        }
        break;
    }
    case ActionType::SetSignal:
        if (!node["signal"] || !node["signal"].IsScalar()) {
            error = sourceName + ": set missing 'signal'";
            return false;
        }
        action.signal = node["signal"].as<std::string>();
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::AddWater:
        if (!intField("ml", action.ml)) {
            return false;
        }
        break;
    case ActionType::WcEnqueue:
        if (!intField("destination", action.destination) ||
            !intField("volume_ul", action.volume_ul) ||
            !intField("deadline_us", action.deadline_us) ||
            !intField("permit_us", action.permit_us)) {
            return false;
        }
        if (!node["vc"] || !node["vc"].IsScalar()) {
            error = sourceName + ": wc.enqueue missing 'vc'";
            return false;
        }
        action.vc = node["vc"].as<std::string>();
        if (!node["pc"] || !node["pc"].IsScalar()) {
            error = sourceName + ": wc.enqueue missing 'pc'";
            return false;
        }
        action.pc = node["pc"].as<std::string>();
        if (node["valve"]) {
            action.valve = static_cast<int>(node["valve"].as<int64_t>());
        }
        break;
    case ActionType::WcLink:
        if (!node["device"] || !node["device"].IsScalar()) {
            error = sourceName + ": wc.link missing 'device'";
            return false;
        }
        action.device = node["device"].as<std::string>();
        if (!intField("up", action.up)) {
            return false;
        }
        break;
    case ActionType::WcInhibit:
        if (!intField("destination", action.destination)) {
            return false;
        }
        break;
    case ActionType::ClockSet:
        if (!intField("epoch", action.epoch)) {
            return false;
        }
        break;
    case ActionType::ClockAdvance:
        if (!intField("seconds", action.seconds)) {
            return false;
        }
        break;
    case ActionType::SchedInit: {
        if (!node["recur"] || !node["recur"].IsScalar() ||
            !parseRecurKind(node["recur"].as<std::string>(), action.cmd)) {
            error = sourceName + ": sched.init missing/unknown 'recur'";
            return false;
        }
        if (!intField("hour", action.hour) || !intField("minute", action.minute) ||
            !intField("window_minutes", action.window_minutes)) {
            return false;
        }
        if (node["weekday_mask"]) action.weekday_mask = node["weekday_mask"].as<int64_t>();
        if (node["n_days"]) action.n_days = node["n_days"].as<int64_t>();
        if (node["anchor_epoch"]) action.anchor_epoch = node["anchor_epoch"].as<int64_t>();
        break;
    }
    case ActionType::SchedClaim:
    case ActionType::SchedAdvance:
        break;
    case ActionType::MoistInit:
        if (!intField("volume_ul", action.volume_ul) ||
            !intField("daily_cap_ul", action.daily_cap_ul) ||
            !intField("dry_threshold", action.dry_threshold) ||
            !intField("wet_threshold", action.wet_threshold) ||
            !intField("soak_minutes", action.soak_minutes) ||
            !intField("max_sample_age_us", action.max_sample_age_us) ||
            !intField("campaign_cap_ul", action.campaign_cap_ul) ||
            !intField("max_campaign_doses", action.max_campaign_doses)) {
            return false;
        }
        if (node["sensor_warmup_us"]) action.sensor_warmup_us = node["sensor_warmup_us"].as<int64_t>();
        break;
    case ActionType::MoistReading:
        if (!intField("reading", action.reading)) {
            return false;
        }
        if (node["quality"]) action.quality = node["quality"].as<int64_t>();
        if (node["vc"]) action.vc = node["vc"].as<std::string>();
        break;
    case ActionType::MoistWindow:
        if (!intField("window", action.window)) {
            return false;
        }
        break;
    case ActionType::MoistRecord:
        break;
    case ActionType::ClockValid:
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::SaLoad: {
        if (!node["recur"] || !node["recur"].IsScalar() ||
            !parseRecurKind(node["recur"].as<std::string>(), action.cmd)) {
            error = sourceName + ": sa.load missing/unknown 'recur'";
            return false;
        }
        if (!intField("hour", action.hour) || !intField("minute", action.minute) ||
            !intField("window_minutes", action.window_minutes) ||
            !intField("volume_ul", action.volume_ul)) {
            return false;
        }
        if (node["weekday_mask"]) action.weekday_mask = node["weekday_mask"].as<int64_t>();
        if (node["n_days"]) action.n_days = node["n_days"].as<int64_t>();
        if (node["anchor_epoch"]) action.anchor_epoch = node["anchor_epoch"].as<int64_t>();
        break;
    }
    case ActionType::SaReadback:
        if (node["match"]) action.match = node["match"].as<int64_t>();
        break;
    case ActionType::SaEnable:
    case ActionType::SaDisable:
        break;
    case ActionType::SaMode:
        if (!node["mode"] || !node["mode"].IsScalar() ||
            !parseStandaloneMode(node["mode"].as<std::string>(), action.cmd)) {
            error = sourceName + ": sa.mode missing/unknown 'mode'";
            return false;
        }
        break;
    case ActionType::SaDelivery:
        if (!intField("active", action.active)) {
            return false;
        }
        break;
    case ActionType::MaintInit:
        if (!intField("capacity_ul", action.capacity_ul)) {
            return false;
        }
        break;
    case ActionType::MaintBegin:
        if (!node["op"] || !node["op"].IsScalar() ||
            !parseMaintOp(node["op"].as<std::string>(), action.cmd)) {
            error = sourceName + ": maint.begin missing/unknown 'op'";
            return false;
        }
        if (!intField("limit_ul", action.limit_ul)) {
            return false;
        }
        break;
    case ActionType::MaintApply:
    case ActionType::MaintRefill:
    case ActionType::MaintRecord:
    case ActionType::MaintSetAvailable:
        if (!intField("volume_ul", action.volume_ul)) {
            return false;
        }
        break;
    case ActionType::MaintEnd:
        break;
    case ActionType::MaintSeed:
        if (node["pump_cycles"]) action.pump_cycles = node["pump_cycles"].as<int64_t>();
        if (node["valve_cycles"]) action.valve_cycles = node["valve_cycles"].as<int64_t>();
        if (node["pump_runtime_s"]) action.pump_runtime_s = node["pump_runtime_s"].as<int64_t>();
        if (node["lifetime_volume_ul"]) action.lifetime_volume_ul = node["lifetime_volume_ul"].as<int64_t>();
        break;
    case ActionType::MaintReset:
        if (node["cycles"]) action.cycles = node["cycles"].as<int64_t>();
        if (node["runtime"]) action.runtime = node["runtime"].as<int64_t>();
        break;
    case ActionType::MaintPoweroff:
        if (node["stop"]) action.stop = node["stop"].as<int64_t>();
        if (node["flush"]) action.flush = node["flush"].as<int64_t>();
        break;
    case ActionType::MaintEmpty:
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::SchedRestore:
        if (!intField("epoch", action.epoch)) {
            return false;
        }
        break;
    case ActionType::MoistRestore:
        if (!intField("reserved_ul", action.reserved_ul) ||
            !intField("state", action.state) ||
            !intField("doses", action.doses) ||
            !intField("campaign_ul", action.campaign_ul) ||
            !intField("campaign_doses", action.campaign_doses)) {
            return false;
        }
        if (!intField("saved_soak_us", action.saved_soak_us) ||
            !intField("saved_warmup_us", action.saved_warmup_us) ||
            !intField("limit_pending", action.limit_pending)) return false;
        break;
    case ActionType::CalInit:
        break;
    case ActionType::CalSet:
        if (!node["field"] || !node["field"].IsScalar() ||
            !parseCalField(node["field"].as<std::string>(), action.cmd)) {
            error = sourceName + ": cal.set missing/unknown 'field'";
            return false;
        }
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::UiInit:
        break;
    case ActionType::UiFault:
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::UiAck:
        break;
    case ActionType::UiSet:
        if (!node["field"] || !node["field"].IsScalar() ||
            !parseUiField(node["field"].as<std::string>(), action.field)) {
            error = sourceName + ": ui.set missing/unknown 'field'";
            return false;
        }
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::BootAdd:
        if (!intField("id", action.id) ||
            !intField("deadline_us", action.deadline_us)) {
            return false;
        }
        if (node["dependency"]) action.dependency = node["dependency"].as<int64_t>();
        if (node["blocking"]) action.blocking = node["blocking"].as<int64_t>();
        break;
    case ActionType::BootStart:
    case ActionType::BootFinalize:
        break;
    case ActionType::BootRecord:
        if (!intField("id", action.id) || !intField("pass", action.pass)) {
            return false;
        }
        break;
    case ActionType::CheckStart:
        if (!node["plan"] || !node["plan"].IsScalar()) {
            error = sourceName + ": check.start missing 'plan'";
            return false;
        }
        action.plan = node["plan"].as<std::string>();
        break;
    case ActionType::CheckRecord:
        if (!intField("id", action.id) || !intField("pass", action.pass)) {
            return false;
        }
        if (node["skipped"]) action.skipped = node["skipped"].as<int64_t>();
        if (node["supported"]) action.supported = node["supported"].as<int64_t>();
        break;
    case ActionType::CheckCancel:
    case ActionType::CheckVerify:
    case ActionType::CheckIncomplete:
        break;
    case ActionType::StoreInit:
    case ActionType::StoreRecover:
    case ActionType::StoreCorrupt:
        break;
    case ActionType::StoreCommit:
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::StoreFault:
        if (!node["field"] || !node["field"].IsScalar()) {
            error = sourceName + ": store.fault missing 'field'";
            return false;
        }
        action.field = node["field"].as<std::string>();
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::DiscAdd:
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::DiscAssign:
    case ActionType::LeaseInit:
        break;
    case ActionType::LeaseRenew:
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::LinkInit:
        break;
    case ActionType::LinkRequest:
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::LinkAccept:
        if (!intField("session", action.session) || !intField("seq", action.seq)) {
            return false;
        }
        break;
    case ActionType::LinkNewSession:
        break;
    case ActionType::FramePack:
        if (!intField("dst", action.dst) || !intField("src", action.src) ||
            !intField("session", action.session) || !intField("seq", action.seq)) {
            return false;
        }
        break;
    case ActionType::FrameUnpack:
        break;
    case ActionType::FrameCorrupt:
    case ActionType::FrameTruncate:
    case ActionType::FrameIsFor:
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::WcAbort:
        break;
    case ActionType::PcStop:
    case ActionType::PcReset:
        break;
    case ActionType::HistInit:
        if (!intField("capacity_ul", action.capacity_ul)) {
            return false;
        }
        break;
    case ActionType::HistAppend:
        if (!intField("channel", action.channel) || !intField("flags", action.flags) ||
            !intField("ts_epoch", action.ts_epoch) || !intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::HistRecover:
        break;
    case ActionType::HistFault:
        if (!node["field"] || !node["field"].IsScalar()) {
            error = sourceName + ": hist.fault missing 'field'";
            return false;
        }
        action.field = node["field"].as<std::string>();
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::UpdateInit:
        if (!intField("role", action.role)) {
            return false;
        }
        if (node["updatable"]) action.updatable = node["updatable"].as<int64_t>();
        break;
    case ActionType::UpdateBegin:
        if (!intField("role", action.role) || !intField("version", action.version) ||
            !intField("length", action.length) || !intField("hash", action.hash)) {
            return false;
        }
        break;
    case ActionType::UpdateChunk:
        if (!intField("len", action.len) || !intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::UpdateFinalize:
    case ActionType::UpdateActivate:
    case ActionType::UpdateReject:
    case ActionType::UpdateRecover:
        break;
    case ActionType::UpdateMaintenance:
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::UpdateFault:
        if (!node["field"] || !node["field"].IsScalar()) {
            error = sourceName + ": update.fault missing 'field'";
            return false;
        }
        action.field = node["field"].as<std::string>();
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::QueryAggregate:
        if (!intField("channel", action.channel) ||
            !intField("start_epoch", action.start_epoch) ||
            !intField("end_epoch", action.end_epoch) ||
            !intField("bucket_sec", action.bucket_sec)) {
            return false;
        }
        break;
    case ActionType::QueryRange:
        if (!intField("channel", action.channel) ||
            !intField("start_epoch", action.start_epoch) ||
            !intField("end_epoch", action.end_epoch) ||
            !intField("out_len", action.out_len)) {
            return false;
        }
        if (node["cursor"]) action.cursor = node["cursor"].as<int64_t>();
        break;
    case ActionType::CommAdd:
        if (!intField("serial", action.serial) || !intField("role", action.role) ||
            !intField("address", action.address)) {
            return false;
        }
        break;
    case ActionType::CommBind:
        if (!intField("serial", action.serial) || !intField("destination", action.destination)) {
            return false;
        }
        break;
    case ActionType::CommReplace:
        if (!intField("old_serial", action.old_serial) ||
            !intField("new_serial", action.new_serial) ||
            !intField("address", action.address)) {
            return false;
        }
        break;
    case ActionType::CommArm:
    case ActionType::CommDisarm:
    case ActionType::CommFind:
        if (!intField("serial", action.serial)) {
            return false;
        }
        break;
    case ActionType::CommValidate:
        break;
    case ActionType::CommSeed:
        if (!intField("serial", action.serial)) {
            return false;
        }
        if (node["lifetime_volume_ul"]) action.lifetime_volume_ul = node["lifetime_volume_ul"].as<int64_t>();
        if (node["lifetime_cycles"]) action.lifetime_cycles = node["lifetime_cycles"].as<int64_t>();
        break;
    case ActionType::SupLink:
        if (!intField("serial", action.serial) || !intField("up", action.up)) {
            return false;
        }
        break;
    case ActionType::SupLease:
        if (!intField("serial", action.serial) || !intField("expiry_us", action.expiry_us)) {
            return false;
        }
        break;
    case ActionType::SupPermit:
        if (!intField("serial", action.serial) ||
            !intField("pc_permit_us", action.pc_permit_us) ||
            !intField("margin_us", action.margin_us)) {
            return false;
        }
        break;
    case ActionType::RevInit:
        break;
    case ActionType::RevStage:
        if (!intField("version", action.version) || !intField("updatable", action.updatable)) {
            return false;
        }
        break;
    case ActionType::RevCommit:
    case ActionType::RevUnarm:
        break;
    case ActionType::RevFault:
        if (!node["field"] || !node["field"].IsScalar()) {
            error = sourceName + ": rev.fault missing 'field'";
            return false;
        }
        action.field = node["field"].as<std::string>();
        if (!intField("value", action.value)) {
            return false;
        }
        break;
    case ActionType::LoopInit:
        break;
    case ActionType::LoopAdd:
        if (!intField("destination", action.destination) || !intField("volume_ul", action.volume_ul) ||
            !intField("deadline_us", action.deadline_us) || !intField("permit_us", action.permit_us)) {
            return false;
        }
        if (!node["vc"] || !node["vc"].IsScalar()) {
            error = sourceName + ": loop.add missing 'vc'";
            return false;
        }
        action.vc = node["vc"].as<std::string>();
        if (!node["pc"] || !node["pc"].IsScalar()) {
            error = sourceName + ": loop.add missing 'pc'";
            return false;
        }
        action.pc = node["pc"].as<std::string>();
        if (node["schedule_enabled"]) action.schedule_enabled = node["schedule_enabled"].as<int64_t>();
        if (node["moisture_enabled"]) action.moisture_enabled = node["moisture_enabled"].as<int64_t>();
        if (node["recur"]) {
            action.recur = node["recur"].as<std::string>();
            if (!parseRecurKind(action.recur, action.cmd)) {
                error = sourceName + ": loop.add unknown 'recur'";
                return false;
            }
        }
        if (node["hour"]) action.hour = node["hour"].as<int64_t>();
        if (node["minute"]) action.minute = node["minute"].as<int64_t>();
        if (node["window_minutes"]) action.window_minutes = node["window_minutes"].as<int64_t>();
        if (node["weekday_mask"]) action.weekday_mask = node["weekday_mask"].as<int64_t>();
        if (node["n_days"]) action.n_days = node["n_days"].as<int64_t>();
        if (node["anchor_epoch"]) action.anchor_epoch = node["anchor_epoch"].as<int64_t>();
        if (node["dose_ul"]) action.dose_ul = node["dose_ul"].as<int64_t>();
        if (node["dry_threshold"]) action.dry_threshold = node["dry_threshold"].as<int64_t>();
        if (node["wet_threshold"]) action.wet_threshold = node["wet_threshold"].as<int64_t>();
        if (node["soak_minutes"]) action.soak_minutes = node["soak_minutes"].as<int64_t>();
        if (node["daily_cap_ul"]) action.daily_cap_ul = node["daily_cap_ul"].as<int64_t>();
        if (action.moisture_enabled != 0 &&
            (!intField("max_sample_age_us", action.max_sample_age_us) ||
             !intField("campaign_cap_ul", action.campaign_cap_ul) ||
             !intField("max_campaign_doses", action.max_campaign_doses))) return false;
        if (node["sensor_warmup_us"]) action.sensor_warmup_us = node["sensor_warmup_us"].as<int64_t>();
        if (action.moisture_enabled != 0) {
            if (!node["sensor"] || !node["sensor"].IsScalar()) {
                error = sourceName + ": loop.add missing moisture sensor binding";
                return false;
            }
            action.moisture_sensor = node["sensor"].as<std::string>();
        }
        break;
    case ActionType::LoopManual:
        if (!intField("destination", action.destination) || !intField("volume_ul", action.volume_ul) ||
            !intField("deadline_us", action.deadline_us) || !intField("permit_us", action.permit_us)) {
            return false;
        }
        if (!node["vc"] || !node["vc"].IsScalar() || !node["pc"] || !node["pc"].IsScalar()) {
            error = sourceName + ": loop.manual missing 'vc'/'pc'";
            return false;
        }
        action.vc = node["vc"].as<std::string>();
        action.pc = node["pc"].as<std::string>();
        break;
    }
    return true;
}

} // namespace

/**
 * @brief Parse and validate a YAML scenario document.
 *
 *                    @ref ScenarioResult::error is set on any schema violation.
 *
 * @note Parsing is strict: duplicate keys, unknown fields, unknown action or
 *       assertion names and out-of-range timestamps are rejected.
 */
ScenarioResult parseScenario(const std::string &yamlText, const std::string &sourceName)
{
    ScenarioResult result;
    std::string &err = result.error;
    Scenario &sc = result.scenario;

    std::string dup;
    if (findDuplicateKey(yamlText, dup)) {
        err = sourceName + ": duplicate key '" + dup + "'";
        return result;
    }

    YAML::Node root;
    try {
        root = YAML::Load(yamlText);
    } catch (const YAML::Exception &e) {
        err = sourceName + ": YAML parse error: " + e.what();
        return result;
    }

    if (!root.IsMap()) {
        err = sourceName + ": scenario must be a mapping";
        return result;
    }

    if (!checkKeys(root, {"schema", "id", "config", "seed", "duration_ms",
                          "inputs", "actions", "assertions"},
                   sourceName, err)) {
        return result;
    }

    if (!root["schema"] || !root["schema"].IsScalar()) {
        err = sourceName + ": missing 'schema'";
        return result;
    }
    sc.schema = root["schema"].as<int>();
    if (sc.schema != 1) {
        err = sourceName + ": unsupported schema version " + std::to_string(sc.schema);
        return result;
    }

    if (!root["id"] || !root["id"].IsScalar()) {
        err = sourceName + ": missing 'id'";
        return result;
    }
    sc.id = root["id"].as<std::string>();
    if (sc.id.empty()) {
        err = sourceName + ": 'id' must be non-empty";
        return result;
    }

    if (!root["config"] || !root["config"].IsScalar()) {
        err = sourceName + ": missing 'config' (fixture name)";
        return result;
    }
    sc.config = root["config"].as<std::string>();

    if (root["seed"]) {
        sc.seed = root["seed"].as<uint64_t>();
    }

    if (!root["duration_ms"] || !root["duration_ms"].IsScalar()) {
        err = sourceName + ": missing 'duration_ms'";
        return result;
    }
    sc.duration_ms = root["duration_ms"].as<int64_t>();
    if (sc.duration_ms <= 0) {
        err = sourceName + ": 'duration_ms' must be > 0";
        return result;
    }

    if (root["inputs"] && root["inputs"].IsSequence()) {
        for (const auto &in : root["inputs"]) {
            if (!checkKeys(in, {"at_ms", "observation", "set"},
                           sourceName + ".inputs", err)) {
                return result;
            }
            ScenarioInput si;
            if (!in["at_ms"] || !in["at_ms"].IsScalar()) {
                err = sourceName + ": input missing 'at_ms'";
                return result;
            }
            si.at_ms = in["at_ms"].as<int64_t>();
            if (si.at_ms < 0 || si.at_ms > sc.duration_ms) {
                err = sourceName + ": input 'at_ms' outside [0, duration_ms]";
                return result;
            }
            if (!in["observation"] || !in["observation"].IsScalar()) {
                err = sourceName + ": input missing 'observation'";
                return result;
            }
            si.observation = in["observation"].as<std::string>();
            if (!in["set"] || !in["set"].IsScalar()) {
                err = sourceName + ": input missing 'set'";
                return result;
            }
            si.set = in["set"].as<int64_t>();
            sc.inputs.push_back(si);
        }
    }

    if (root["actions"] && root["actions"].IsSequence()) {
        for (const auto &an : root["actions"]) {
            Action action;
            if (!parseAction(an, sourceName, err, action)) {
                return result;
            }
            if (action.at_ms < 0 || action.at_ms > sc.duration_ms) {
                err = sourceName + ": action 'at_ms' outside [0, duration_ms]";
                return result;
            }
            sc.actions.push_back(action);
        }
    }

    if (root["assertions"] && root["assertions"].IsSequence()) {
        for (const auto &a : root["assertions"]) {
            if (!checkKeys(a, {"kind", "observation", "op", "value", "within_ms"},
                           sourceName + ".assertions", err)) {
                return result;
            }
            Assertion as;
            if (!a["kind"] || !a["kind"].IsScalar() ||
                !parseAssertionKind(a["kind"].as<std::string>(), as.kind)) {
                err = sourceName + ": assertion missing/unknown 'kind'";
                return result;
            }
            if (!a["observation"] || !a["observation"].IsScalar()) {
                err = sourceName + ": assertion missing 'observation'";
                return result;
            }
            as.observation = a["observation"].as<std::string>();
            if (!a["op"] || !a["op"].IsScalar() ||
                !parseCmpOp(a["op"].as<std::string>(), as.op)) {
                err = sourceName + ": assertion missing/unknown 'op'";
                return result;
            }
            if (!a["value"] || !a["value"].IsScalar()) {
                err = sourceName + ": assertion missing 'value'";
                return result;
            }
            as.value = a["value"].as<int64_t>();
            if (as.kind == AssertionKind::EVENTUALLY_WITHIN) {
                if (!a["within_ms"] || !a["within_ms"].IsScalar()) {
                    err = sourceName + ": eventually_within missing 'within_ms'";
                    return result;
                }
                as.within_ms = a["within_ms"].as<int64_t>();
                if (as.within_ms <= 0) {
                    err = sourceName + ": 'within_ms' must be > 0";
                    return result;
                }
            }
            sc.assertions.push_back(as);
        }
    }

    result.ok = true;
    return result;
}

} // namespace irr
