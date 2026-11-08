/**
 * @file topology_io.cpp
 * @brief Implementation of topology JSON (de)serialization and fixture I/O
 *        (see topology_io.h).
 * @req SIM-T-008
 */

#include "sim/world/topology_io.h"

#include <cstdio>
#include <cstring>

#include "shared/comm/json.h"

namespace irr {

namespace {

/* ---- shared helpers --------------------------------------------------- */

/** @brief Set an optional diagnostic string and return false. */
bool fail(std::string *err, const char *msg)
{
    if (err != nullptr) {
        *err = msg;
    }
    return false;
}

/** @brief Field writer that emits a leading comma for every key after the first. */
struct FieldWriter {
    irr_json_writer_t *w; /**< Underlying JSON writer. */
    bool first;           /**< true until the first key has been emitted. */
    /** @brief Bind to a writer; the first key is treated as first. */
    explicit FieldWriter(irr_json_writer_t *writer) : w(writer), first(true) {}
    /**
     * @brief Emit a comma when needed, then the key.
     */
    void key(const char *k)
    {
        if (!first) {
            irr_json_w_comma(w);
        }
        first = false;
        irr_json_w_key(w, k);
    }
};

/* Strict field readers: reject duplicate keys and parse failures. */

/** @brief Read an int64 field, rejecting duplicates and parse failures. */
bool field_i64(irr_json_reader_t *r, bool *seen, int64_t *out, std::string *err)
{
    if (*seen) {
        return fail(err, "duplicate field");
    }
    if (!irr_json_read_int(r, out)) {
        return fail(err, "bad integer");
    }
    *seen = true;
    return true;
}

/** @brief Read a boolean field, rejecting duplicates and parse failures. */
bool field_bool(irr_json_reader_t *r, bool *seen, bool *out, std::string *err)
{
    if (*seen) {
        return fail(err, "duplicate field");
    }
    if (!irr_json_read_bool(r, out)) {
        return fail(err, "bad boolean");
    }
    *seen = true;
    return true;
}

/** @brief Read a string field, rejecting duplicates and parse failures. */
bool field_str(irr_json_reader_t *r, bool *seen, char *out, size_t out_size,
               std::string *err)
{
    if (*seen) {
        return fail(err, "duplicate field");
    }
    if (!irr_json_read_string(r, out, out_size)) {
        return fail(err, "bad string");
    }
    *seen = true;
    return true;
}

/* ---- writer ----------------------------------------------------------- */

/** @brief Write a WC object. */
void write_wc(irr_json_writer_t *w, const WcState &wc)
{
    irr_json_w_obj_begin(w);
    FieldWriter f(w);
    f.key("serial");
    irr_json_w_string(w, wc.serial);
    f.key("irrigation_active");
    irr_json_w_bool(w, wc.irrigation_active);
    f.key("datetime");
    irr_json_w_obj_begin(w);
    FieldWriter dt(w);
    dt.key("y");
    irr_json_w_int(w, wc.year);
    dt.key("mo");
    irr_json_w_int(w, wc.month);
    dt.key("d");
    irr_json_w_int(w, wc.day);
    dt.key("h");
    irr_json_w_int(w, wc.hour);
    dt.key("mi");
    irr_json_w_int(w, wc.minute);
    dt.key("s");
    irr_json_w_int(w, wc.second);
    irr_json_w_obj_end(w);
    f.key("schedule");
    irr_json_w_obj_begin(w);
    FieldWriter sc(w);
    sc.key("start_min");
    irr_json_w_int(w, wc.schedule_start_min);
    sc.key("duration_min");
    irr_json_w_int(w, wc.schedule_duration_min);
    irr_json_w_obj_end(w);
    f.key("tank_water_ml");
    irr_json_w_int(w, wc.tank_water_ml);
    f.key("tank_capacity_ml");
    irr_json_w_int(w, wc.tank_capacity_ml);
    f.key("faults");
    irr_json_w_obj_begin(w);
    FieldWriter fl(w);
    fl.key("rs485");
    irr_json_w_bool(w, wc.fault_rs485);
    fl.key("config_flash");
    irr_json_w_bool(w, wc.fault_config_flash);
    fl.key("oled");
    irr_json_w_bool(w, wc.fault_oled);
    fl.key("buzzer");
    irr_json_w_bool(w, wc.fault_buzzer);
    irr_json_w_obj_end(w);
    irr_json_w_obj_end(w);
}

/** @brief Write a VC object. */
void write_vc(irr_json_writer_t *w, const VcState &vc)
{
    irr_json_w_obj_begin(w);
    FieldWriter f(w);
    f.key("id");
    irr_json_w_int(w, vc.id);
    f.key("serial");
    irr_json_w_string(w, vc.serial);
    f.key("address");
    irr_json_w_int(w, vc.address);
    f.key("light_lux");
    irr_json_w_int(w, vc.light_lux);
    f.key("temp_mc");
    irr_json_w_int(w, vc.temp_mc);
    f.key("moisture_pct");
    irr_json_w_int(w, vc.moisture_pct);
    f.key("pressure_pa");
    irr_json_w_int(w, vc.pressure_pa);
    f.key("pressure_valid");
    irr_json_w_bool(w, vc.pressure_valid);
    f.key("faults");
    irr_json_w_obj_begin(w);
    FieldWriter fl(w);
    fl.key("valve");
    irr_json_w_bool(w, vc.fault_valve);
    fl.key("pressure_sensor");
    irr_json_w_bool(w, vc.fault_pressure_sensor);
    fl.key("temp");
    irr_json_w_bool(w, vc.fault_temp_sensor);
    fl.key("light");
    irr_json_w_bool(w, vc.fault_light_sensor);
    fl.key("moisture");
    irr_json_w_bool(w, vc.fault_moisture_sensor);
    irr_json_w_obj_end(w);
    irr_json_w_obj_end(w);
}

/** @brief Map a network type to its wire string. */
const char *network_type_str(NetworkType t)
{
    switch (t) {
    case NetworkType::kLine:
        return "line";
    case NetworkType::kTrunk:
        return "trunk";
    case NetworkType::kPyramid:
    default:
        return "pyramid";
    }
}

/** @brief Parse a wire network-type string into a NetworkType. */
bool parse_network_type(const char *s, NetworkType *out)
{
    if (strcmp(s, "line") == 0) {
        *out = NetworkType::kLine;
        return true;
    }
    if (strcmp(s, "trunk") == 0) {
        *out = NetworkType::kTrunk;
        return true;
    }
    if (strcmp(s, "pyramid") == 0) {
        *out = NetworkType::kPyramid;
        return true;
    }
    return false;
}

/** @brief Write a line object including its VC array. */
void write_line(irr_json_writer_t *w, const LineState &line)
{
    irr_json_w_obj_begin(w);
    FieldWriter f(w);
    f.key("id");
    irr_json_w_int(w, line.id);
    f.key("valve_open");
    irr_json_w_bool(w, line.valve_open);
    f.key("fault_break");
    irr_json_w_bool(w, line.fault_break);
    f.key("vcs");
    irr_json_w_array_begin(w);
    for (size_t i = 0; i < line.vcs.size(); i++) {
        if (i > 0) {
            irr_json_w_comma(w);
        }
        write_vc(w, line.vcs[i]);
    }
    irr_json_w_array_end(w);
    f.key("network_type");
    irr_json_w_string(w, network_type_str(line.network_type));
    irr_json_w_obj_end(w);
}

/** @brief Write a PC object including its line array. */
void write_pc(irr_json_writer_t *w, const PcState &pc)
{
    irr_json_w_obj_begin(w);
    FieldWriter f(w);
    f.key("id");
    irr_json_w_int(w, pc.id);
    f.key("serial");
    irr_json_w_string(w, pc.serial);
    f.key("address");
    irr_json_w_int(w, pc.address);
    f.key("pump_on");
    irr_json_w_bool(w, pc.pump_on);
    f.key("pressure_pa");
    irr_json_w_int(w, pc.pressure_setpoint_pa);
    f.key("active_pump");
    irr_json_w_int(w, pc.active_pump);
    f.key("level_ml");
    irr_json_w_int(w, pc.level_ml);
    f.key("level_valid");
    irr_json_w_bool(w, pc.level_valid);
    f.key("faults");
    irr_json_w_obj_begin(w);
    FieldWriter fl(w);
    fl.key("leak");
    irr_json_w_bool(w, pc.fault_leak);
    fl.key("config_storage");
    irr_json_w_bool(w, pc.fault_config_storage);
    fl.key("pump");
    irr_json_w_bool(w, pc.fault_pump);
    fl.key("valve");
    irr_json_w_bool(w, pc.fault_valve);
    fl.key("water_meter");
    irr_json_w_bool(w, pc.fault_water_meter);
    fl.key("rs485");
    irr_json_w_bool(w, pc.fault_rs485);
    fl.key("flow");
    irr_json_w_bool(w, pc.fault_flow);
    irr_json_w_obj_end(w);
    f.key("lines");
    irr_json_w_array_begin(w);
    for (size_t i = 0; i < pc.lines.size(); i++) {
        if (i > 0) {
            irr_json_w_comma(w);
        }
        write_line(w, pc.lines[i]);
    }
    irr_json_w_array_end(w);
    irr_json_w_obj_end(w);
}

/** @brief Render the whole topology through a bounded writer. */
size_t write_into(const SimTopology &topo, char *buf, size_t cap)
{
    if (cap == 0) {
        return 0;
    }
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, cap);
    irr_json_w_obj_begin(&w);
    FieldWriter f(&w);
    f.key("physical_sim");
    irr_json_w_bool(&w, topo.physical_sim_enabled);
    f.key("wc");
    write_wc(&w, topo.wc);
    f.key("pcs");
    irr_json_w_array_begin(&w);
    for (size_t i = 0; i < topo.pcs.size(); i++) {
        if (i > 0) {
            irr_json_w_comma(&w);
        }
        write_pc(&w, topo.pcs[i]);
    }
    irr_json_w_array_end(&w);
    irr_json_w_obj_end(&w);

    if (w.overflow) {
        buf[0] = '\0';
        return 0;
    }
    buf[w.len] = '\0';
    return w.len;
}

/* ---- reader (strict) -------------------------------------------------- */

/** @brief Strictly read the WC fault object. */
bool read_wc_faults(irr_json_reader_t *r, WcState *wc, std::string *err)
{
    if (!irr_json_begin_object(r)) {
        return fail(err, "bad faults object");
    }
    bool seen_rs485 = false, seen_cf = false, seen_oled = false, seen_buzz = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "rs485") == 0) {
            if (!field_bool(r, &seen_rs485, &wc->fault_rs485, err)) return false;
        } else if (strcmp(key, "config_flash") == 0) {
            if (!field_bool(r, &seen_cf, &wc->fault_config_flash, err)) return false;
        } else if (strcmp(key, "oled") == 0) {
            if (!field_bool(r, &seen_oled, &wc->fault_oled, err)) return false;
        } else if (strcmp(key, "buzzer") == 0) {
            if (!field_bool(r, &seen_buzz, &wc->fault_buzzer, err)) return false;
        } else {
            return fail(err, "unknown fault field");
        }
    }
    if (!irr_json_end_object_value(r)) {
        return fail(err, "bad faults object");
    }
    if (!seen_rs485 || !seen_cf || !seen_oled || !seen_buzz) {
        return fail(err, "missing fault field");
    }
    return true;
}

/** @brief Strictly read the WC datetime object with range checks. */
bool read_datetime(irr_json_reader_t *r, WcState *wc, std::string *err)
{
    if (!irr_json_begin_object(r)) {
        return fail(err, "bad datetime object");
    }
    bool seen_y = false, seen_mo = false, seen_d = false, seen_h = false,
         seen_mi = false, seen_s = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "y") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_y, &v, err)) return false;
            if (v < 2000 || v > 2100) return fail(err, "year out of range");
            wc->year = (int)v;
        } else if (strcmp(key, "mo") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_mo, &v, err)) return false;
            if (v < 1 || v > 12) return fail(err, "month out of range");
            wc->month = (int)v;
        } else if (strcmp(key, "d") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_d, &v, err)) return false;
            if (v < 1 || v > 31) return fail(err, "day out of range");
            wc->day = (int)v;
        } else if (strcmp(key, "h") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_h, &v, err)) return false;
            if (v < 0 || v > 23) return fail(err, "hour out of range");
            wc->hour = (int)v;
        } else if (strcmp(key, "mi") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_mi, &v, err)) return false;
            if (v < 0 || v > 59) return fail(err, "minute out of range");
            wc->minute = (int)v;
        } else if (strcmp(key, "s") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_s, &v, err)) return false;
            if (v < 0 || v > 59) return fail(err, "second out of range");
            wc->second = (int)v;
        } else {
            return fail(err, "unknown datetime field");
        }
    }
    if (!irr_json_end_object_value(r)) {
        return fail(err, "bad datetime object");
    }
    if (!seen_y || !seen_mo || !seen_d || !seen_h || !seen_mi || !seen_s) {
        return fail(err, "missing datetime field");
    }
    return true;
}

/** @brief Strictly read the WC schedule object with range checks. */
bool read_schedule(irr_json_reader_t *r, WcState *wc, std::string *err)
{
    if (!irr_json_begin_object(r)) {
        return fail(err, "bad schedule object");
    }
    bool seen_start = false, seen_dur = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "start_min") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_start, &v, err)) return false;
            if (v < 0 || v > 1439) return fail(err, "start_min out of range");
            wc->schedule_start_min = (int)v;
        } else if (strcmp(key, "duration_min") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_dur, &v, err)) return false;
            if (v < 0 || v > 1440) return fail(err, "duration_min out of range");
            wc->schedule_duration_min = (int)v;
        } else {
            return fail(err, "unknown schedule field");
        }
    }
    if (!irr_json_end_object_value(r)) {
        return fail(err, "bad schedule object");
    }
    if (!seen_start || !seen_dur) {
        return fail(err, "missing schedule field");
    }
    return true;
}

/** @brief Strictly read a WC object. */
bool read_wc(irr_json_reader_t *r, WcState *wc, std::string *err)
{
    if (!irr_json_begin_object(r)) {
        return fail(err, "bad wc object");
    }
    bool seen_serial = false, seen_ia = false, seen_dt = false, seen_sc = false,
         seen_water = false, seen_cap = false, seen_faults = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "serial") == 0) {
            if (!field_str(r, &seen_serial, wc->serial, sizeof(wc->serial), err))
                return false;
        } else if (strcmp(key, "irrigation_active") == 0) {
            if (!field_bool(r, &seen_ia, &wc->irrigation_active, err)) return false;
        } else if (strcmp(key, "datetime") == 0) {
            if (seen_dt) return fail(err, "duplicate field");
            seen_dt = true;
            if (!read_datetime(r, wc, err)) return false;
        } else if (strcmp(key, "schedule") == 0) {
            if (seen_sc) return fail(err, "duplicate field");
            seen_sc = true;
            if (!read_schedule(r, wc, err)) return false;
        } else if (strcmp(key, "tank_water_ml") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_water, &v, err)) return false;
            if (v < 0) return fail(err, "tank_water_ml out of range");
            wc->tank_water_ml = v;
        } else if (strcmp(key, "tank_capacity_ml") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_cap, &v, err)) return false;
            if (v < 0) return fail(err, "tank_capacity_ml out of range");
            wc->tank_capacity_ml = v;
        } else if (strcmp(key, "faults") == 0) {
            if (seen_faults) return fail(err, "duplicate field");
            seen_faults = true;
            if (!read_wc_faults(r, wc, err)) return false;
        } else {
            return fail(err, "unknown wc field");
        }
    }
    if (!irr_json_end_object_value(r)) {
        return fail(err, "bad wc object");
    }
    if (!seen_serial || !seen_ia || !seen_dt || !seen_sc || !seen_water ||
        !seen_cap || !seen_faults) {
        return fail(err, "missing wc field");
    }
    return true;
}

/** @brief Strictly read the VC fault object. */
bool read_vc_faults(irr_json_reader_t *r, VcState *vc, std::string *err)
{
    if (!irr_json_begin_object(r)) {
        return fail(err, "bad faults object");
    }
    bool seen_valve = false, seen_ps = false, seen_temp = false, seen_light = false,
         seen_moist = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "valve") == 0) {
            if (!field_bool(r, &seen_valve, &vc->fault_valve, err)) return false;
        } else if (strcmp(key, "pressure_sensor") == 0) {
            if (!field_bool(r, &seen_ps, &vc->fault_pressure_sensor, err)) return false;
        } else if (strcmp(key, "temp") == 0) {
            if (!field_bool(r, &seen_temp, &vc->fault_temp_sensor, err)) return false;
        } else if (strcmp(key, "light") == 0) {
            if (!field_bool(r, &seen_light, &vc->fault_light_sensor, err)) return false;
        } else if (strcmp(key, "moisture") == 0) {
            if (!field_bool(r, &seen_moist, &vc->fault_moisture_sensor, err)) return false;
        } else {
            return fail(err, "unknown fault field");
        }
    }
    if (!irr_json_end_object_value(r)) {
        return fail(err, "bad faults object");
    }
    if (!seen_valve || !seen_ps || !seen_temp || !seen_light) {
        return fail(err, "missing fault field");
    }
    return true;
}

/** @brief Strictly read a VC object. */
bool read_vc(irr_json_reader_t *r, VcState *vc, std::string *err)
{
    if (!irr_json_begin_object(r)) {
        return fail(err, "bad vc object");
    }
    bool seen_id = false, seen_serial = false, seen_light = false, seen_temp = false,
         seen_moist = false, seen_press = false, seen_pvalid = false,
         seen_faults = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "id") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_id, &v, err)) return false;
            if (v < 1 || v > kMaxVcPerLine) return fail(err, "vc id out of range");
            vc->id = (int)v;
        } else if (strcmp(key, "serial") == 0) {
            if (!field_str(r, &seen_serial, vc->serial, sizeof(vc->serial), err))
                return false;
        } else if (strcmp(key, "address") == 0) {
            /* Optional (legacy fixtures predate the VC address field). */
            bool seen_address = false;
            int64_t v;
            if (!field_i64(r, &seen_address, &v, err)) return false;
            if (v < 0 || v > 255) return fail(err, "vc address out of range");
            vc->address = (int)v;
        } else if (strcmp(key, "light_lux") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_light, &v, err)) return false;
            if (v < 0) return fail(err, "light_lux out of range");
            vc->light_lux = v;
        } else if (strcmp(key, "temp_mc") == 0) {
            if (!field_i64(r, &seen_temp, &vc->temp_mc, err)) return false;
        } else if (strcmp(key, "moisture_pct") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_moist, &v, err)) return false;
            if (v < 0 || v > 100) return fail(err, "moisture_pct out of range");
            vc->moisture_pct = v;
        } else if (strcmp(key, "pressure_pa") == 0) {
            if (!field_i64(r, &seen_press, &vc->pressure_pa, err)) return false;
        } else if (strcmp(key, "pressure_valid") == 0) {
            if (!field_bool(r, &seen_pvalid, &vc->pressure_valid, err)) return false;
        } else if (strcmp(key, "faults") == 0) {
            if (seen_faults) return fail(err, "duplicate field");
            seen_faults = true;
            if (!read_vc_faults(r, vc, err)) return false;
        } else {
            return fail(err, "unknown vc field");
        }
    }
    if (!irr_json_end_object_value(r)) {
        return fail(err, "bad vc object");
    }
    if (!seen_id || !seen_serial || !seen_light || !seen_temp || !seen_moist ||
        !seen_press || !seen_pvalid || !seen_faults) {
        return fail(err, "missing vc field");
    }
    return true;
}

/** @brief Strictly read the VC array, enforcing bounds and contiguity. */
bool read_vcs(irr_json_reader_t *r, LineState *line, std::string *err)
{
    if (!irr_json_begin_array(r)) {
        return fail(err, "bad vcs array");
    }
    while (irr_json_array_next(r)) {
        if ((int)line->vcs.size() >= kMaxVcPerLine) {
            return fail(err, "too many vcs");
        }
        VcState vc{};
        if (!read_vc(r, &vc, err)) {
            return false;
        }
        if (vc.id != (int)line->vcs.size() + 1) {
            return fail(err, "vc ids not contiguous");
        }
        line->vcs.push_back(vc);
    }
    if (!irr_json_end_array(r)) {
        return fail(err, "bad vcs array");
    }
    return true;
}

/** @brief Strictly read a line object. */
bool read_line(irr_json_reader_t *r, LineState *line, std::string *err)
{
    if (!irr_json_begin_object(r)) {
        return fail(err, "bad line object");
    }
    bool seen_id = false, seen_vo = false, seen_break = false, seen_vcs = false;
    bool seen_nt = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "id") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_id, &v, err)) return false;
            if (v < 1 || v > kLinesPerPc) return fail(err, "line id out of range");
            line->id = (int)v;
        } else if (strcmp(key, "network_type") == 0) {
            if (seen_nt) return fail(err, "duplicate field");
            seen_nt = true;
            char nt[16];
            if (!irr_json_read_string(r, nt, sizeof(nt))) {
                return fail(err, "bad network_type");
            }
            if (!parse_network_type(nt, &line->network_type)) {
                return fail(err, "unknown network_type");
            }
        } else if (strcmp(key, "valve_open") == 0) {
            if (!field_bool(r, &seen_vo, &line->valve_open, err)) return false;
        } else if (strcmp(key, "fault_break") == 0) {
            if (!field_bool(r, &seen_break, &line->fault_break, err)) return false;
        } else if (strcmp(key, "vcs") == 0) {
            if (seen_vcs) return fail(err, "duplicate field");
            seen_vcs = true;
            if (!read_vcs(r, line, err)) return false;
        } else {
            return fail(err, "unknown line field");
        }
    }
    if (!irr_json_end_object_value(r)) {
        return fail(err, "bad line object");
    }
    if (!seen_id || !seen_vo || !seen_break || !seen_vcs) {
        return fail(err, "missing line field");
    }
    return true;
}

/** @brief Strictly read the line array, enforcing exactly four lines. */
bool read_lines(irr_json_reader_t *r, PcState *pc, std::string *err)
{
    if (!irr_json_begin_array(r)) {
        return fail(err, "bad lines array");
    }
    while (irr_json_array_next(r)) {
        if ((int)pc->lines.size() >= kLinesPerPc) {
            return fail(err, "too many lines");
        }
        LineState line{};
        if (!read_line(r, &line, err)) {
            return false;
        }
        if (line.id != (int)pc->lines.size() + 1) {
            return fail(err, "line ids not contiguous");
        }
        pc->lines.push_back(line);
    }
    if (!irr_json_end_array(r)) {
        return fail(err, "bad lines array");
    }
    if ((int)pc->lines.size() != kLinesPerPc) {
        return fail(err, "pc must have four lines");
    }
    return true;
}

/** @brief Strictly read the PC fault object. */
bool read_pc_faults(irr_json_reader_t *r, PcState *pc, std::string *err)
{
    if (!irr_json_begin_object(r)) {
        return fail(err, "bad faults object");
    }
    bool seen_leak = false, seen_cs = false, seen_pump = false, seen_valve = false,
         seen_wm = false, seen_rs485 = false, seen_flow = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "leak") == 0) {
            if (!field_bool(r, &seen_leak, &pc->fault_leak, err)) return false;
        } else if (strcmp(key, "config_storage") == 0) {
            if (!field_bool(r, &seen_cs, &pc->fault_config_storage, err)) return false;
        } else if (strcmp(key, "pump") == 0) {
            if (!field_bool(r, &seen_pump, &pc->fault_pump, err)) return false;
        } else if (strcmp(key, "valve") == 0) {
            if (!field_bool(r, &seen_valve, &pc->fault_valve, err)) return false;
        } else if (strcmp(key, "water_meter") == 0) {
            if (!field_bool(r, &seen_wm, &pc->fault_water_meter, err)) return false;
        } else if (strcmp(key, "rs485") == 0) {
            if (!field_bool(r, &seen_rs485, &pc->fault_rs485, err)) return false;
        } else if (strcmp(key, "flow") == 0) {
            if (!field_bool(r, &seen_flow, &pc->fault_flow, err)) return false;
        } else {
            return fail(err, "unknown fault field");
        }
    }
    if (!irr_json_end_object_value(r)) {
        return fail(err, "bad faults object");
    }
    if (!seen_leak || !seen_cs || !seen_pump || !seen_valve || !seen_wm ||
        !seen_rs485) {
        return fail(err, "missing fault field");
    }
    return true;
}

/** @brief Strictly read a PC object. */
bool read_pc(irr_json_reader_t *r, PcState *pc, std::string *err)
{
    if (!irr_json_begin_object(r)) {
        return fail(err, "bad pc object");
    }
    bool seen_id = false, seen_serial = false, seen_addr = false, seen_pump = false,
         seen_press = false, seen_apump = false, seen_faults = false, seen_lines = false;
    bool seen_level = false, seen_level_valid = false;
    char key[32];
    while (irr_json_next_key(r, key, sizeof(key))) {
        if (strcmp(key, "id") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_id, &v, err)) return false;
            if (v < 1 || v > kMaxPc) return fail(err, "pc id out of range");
            pc->id = (int)v;
        } else if (strcmp(key, "serial") == 0) {
            if (!field_str(r, &seen_serial, pc->serial, sizeof(pc->serial), err))
                return false;
        } else if (strcmp(key, "address") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_addr, &v, err)) return false;
            if (v < 1) return fail(err, "address out of range");
            pc->address = (int)v;
        } else if (strcmp(key, "pump_on") == 0) {
            if (!field_bool(r, &seen_pump, &pc->pump_on, err)) return false;
        } else if (strcmp(key, "pressure_pa") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_press, &v, err)) return false;
            if (v < 0) return fail(err, "pressure out of range");
            pc->pressure_setpoint_pa = v;
        } else if (strcmp(key, "active_pump") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_apump, &v, err)) return false;
            if (v < 0 || v > 2) return fail(err, "active_pump out of range");
            pc->active_pump = (uint8_t)v;
        } else if (strcmp(key, "level_ml") == 0) {
            int64_t v;
            if (!field_i64(r, &seen_level, &v, err)) return false;
            if (v < 0) return fail(err, "level out of range");
            pc->level_ml = v;
        } else if (strcmp(key, "level_valid") == 0) {
            if (!field_bool(r, &seen_level_valid, &pc->level_valid, err)) return false;
        } else if (strcmp(key, "faults") == 0) {
            if (seen_faults) return fail(err, "duplicate field");
            seen_faults = true;
            if (!read_pc_faults(r, pc, err)) return false;
        } else if (strcmp(key, "lines") == 0) {
            if (seen_lines) return fail(err, "duplicate field");
            seen_lines = true;
            if (!read_lines(r, pc, err)) return false;
        } else {
            return fail(err, "unknown pc field");
        }
    }
    if (!irr_json_end_object_value(r)) {
        return fail(err, "bad pc object");
    }
    if (!seen_id || !seen_serial || !seen_addr || !seen_pump || !seen_press ||
        !seen_faults || !seen_lines) {
        return fail(err, "missing pc field");
    }
    return true;
}

/** @brief Strictly read the PC array, enforcing bounds and contiguity. */
bool read_pcs(irr_json_reader_t *r, SimTopology *topo, std::string *err)
{
    if (!irr_json_begin_array(r)) {
        return fail(err, "bad pcs array");
    }
    while (irr_json_array_next(r)) {
        if ((int)topo->pcs.size() >= kMaxPc) {
            return fail(err, "too many pcs");
        }
        PcState pc{};
        if (!read_pc(r, &pc, err)) {
            return false;
        }
        if (pc.id != (int)topo->pcs.size() + 1) {
            return fail(err, "pc ids not contiguous");
        }
        topo->pcs.push_back(pc);
    }
    if (!irr_json_end_array(r)) {
        return fail(err, "bad pcs array");
    }
    if (topo->pcs.empty()) {
        return fail(err, "no pcs");
    }
    return true;
}

} /* namespace */

/**
 * @brief Serialize a complete topology into a bounded buffer.
 *              overflow.
 */
size_t serializeTopology(const SimTopology &topo, char *buf, size_t cap)
{
    return write_into(topo, buf, cap);
}

/**
 * @brief Serialize a single WC object.
 */
size_t serializeWc(const WcState &wc, char *buf, size_t cap)
{
    if (cap == 0) {
        return 0;
    }
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, cap);
    write_wc(&w, wc);
    if (w.overflow) {
        buf[0] = '\0';
        return 0;
    }
    buf[w.len] = '\0';
    return w.len;
}

/**
 * @brief Serialize a single PC object.
 */
size_t serializePc(const PcState &pc, char *buf, size_t cap)
{
    if (cap == 0) {
        return 0;
    }
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, cap);
    write_pc(&w, pc);
    if (w.overflow) {
        buf[0] = '\0';
        return 0;
    }
    buf[w.len] = '\0';
    return w.len;
}

/**
 * @brief Serialize a single line object.
 */
size_t serializeLine(const LineState &line, char *buf, size_t cap)
{
    if (cap == 0) {
        return 0;
    }
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, cap);
    write_line(&w, line);
    if (w.overflow) {
        buf[0] = '\0';
        return 0;
    }
    buf[w.len] = '\0';
    return w.len;
}

/**
 * @brief Serialize a single VC object.
 */
size_t serializeVc(const VcState &vc, char *buf, size_t cap)
{
    if (cap == 0) {
        return 0;
    }
    irr_json_writer_t w;
    irr_json_writer_init(&w, buf, cap);
    write_vc(&w, vc);
    if (w.overflow) {
        buf[0] = '\0';
        return 0;
    }
    buf[w.len] = '\0';
    return w.len;
}

/**
 * @brief Parse a complete serialized topology.
 */
bool deserializeTopology(const char *json, size_t len, SimTopology *out,
                         std::string *err)
{
    if (out == nullptr) {
        return fail(err, "null output");
    }
    irr_json_reader_t r;
    irr_json_reader_init(&r, json, len);

    if (!irr_json_begin_object(&r)) {
        return fail(err, "bad root object");
    }
    SimTopology topo{};
    bool seen_ps = false, seen_wc = false, seen_pcs = false;
    char key[32];
    while (irr_json_next_key(&r, key, sizeof(key))) {
        if (strcmp(key, "physical_sim") == 0) {
            if (seen_ps) return fail(err, "duplicate field");
            seen_ps = true;
            if (!irr_json_read_bool(&r, &topo.physical_sim_enabled)) {
                return fail(err, "bad boolean");
            }
        } else if (strcmp(key, "wc") == 0) {
            if (seen_wc) return fail(err, "duplicate field");
            seen_wc = true;
            if (!read_wc(&r, &topo.wc, err)) {
                return false;
            }
        } else if (strcmp(key, "pcs") == 0) {
            if (seen_pcs) return fail(err, "duplicate field");
            seen_pcs = true;
            if (!read_pcs(&r, &topo, err)) {
                return false;
            }
        } else {
            return fail(err, "unknown root field");
        }
    }
    if (!irr_json_end_object(&r)) {
        return fail(err, "trailing content");
    }
    if (!seen_ps || !seen_wc || !seen_pcs) {
        return fail(err, "missing root field");
    }
    *out = topo;
    return true;
}

/**
 * @brief Load a topology from a fixture file.
 */
bool loadTopologyFile(SimTopology &topo, const std::string &path,
                      std::string *err)
{
    FILE *f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) {
        return fail(err, "open failed");
    }
    char buf[kTopologyJsonBufSize];
    size_t n = std::fread(buf, 1u, sizeof(buf) - 1u, f);
    bool read_err = std::ferror(f) != 0;
    std::fclose(f);
    if (read_err) {
        return fail(err, "read failed");
    }
    buf[n] = '\0';
    SimTopology tmp;
    if (!deserializeTopology(buf, n, &tmp, err)) {
        return false;
    }
    topo = tmp;
    return true;
}

/**
 * @brief Save a topology to a fixture file.
 */
bool saveTopologyFile(const SimTopology &topo, const std::string &path,
                      std::string *err)
{
    char buf[kTopologyJsonBufSize];
    size_t n = serializeTopology(topo, buf, sizeof(buf));
    if (n == 0) {
        return fail(err, "serialize overflow");
    }
    FILE *f = std::fopen(path.c_str(), "wb");
    if (f == nullptr) {
        return fail(err, "open failed");
    }
    size_t written = std::fwrite(buf, 1u, n, f);
    int close_rc = std::fclose(f);
    if (written != n || close_rc != 0) {
        return fail(err, "write failed");
    }
    return true;
}

} /* namespace irr */
