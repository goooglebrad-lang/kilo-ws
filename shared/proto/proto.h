#ifndef PROTO_H
#define PROTO_H

/*
 * Application protocol message types and payload structures.
 * All multi-byte fields are little-endian. Sizes are kept <= COMM_MAX_PAYLOAD.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Device kinds for discovery */
#define PROTO_KIND_WC  1u
#define PROTO_KIND_PC  2u
#define PROTO_KIND_VC  3u

/* PC operating modes */
#define PROTO_MODE_TEST   0u
#define PROTO_MODE_AUTO   1u
#define PROTO_MODE_SLAVE  2u

/* Message types */
typedef enum {
    PROTO_REQ_HELLO       = 0x01u,
    PROTO_RSP_HELLO       = 0x02u,
    PROTO_REQ_TELEMETRY   = 0x03u,
    PROTO_RSP_TELEMETRY   = 0x04u,
    PROTO_REQ_VALVE       = 0x05u,
    PROTO_RSP_VALVE       = 0x06u,
    PROTO_REQ_PUMP        = 0x07u,
    PROTO_RSP_PUMP        = 0x08u,
    PROTO_REQ_MODE        = 0x09u,
    PROTO_RSP_MODE        = 0x0Au,
    PROTO_REQ_SELFTEST    = 0x0Bu,
    PROTO_RSP_SELFTEST    = 0x0Cu,
    PROTO_REQ_CONFIG_GET  = 0x0Du,
    PROTO_RSP_CONFIG_GET  = 0x0Eu,
    PROTO_REQ_CONFIG_SET  = 0x0Fu,
    PROTO_RSP_CONFIG_SET  = 0x10u,
    PROTO_EVT_ALARM       = 0x11u,
    PROTO_REQ_LOG_GET     = 0x12u,
    PROTO_RSP_LOG_GET     = 0x13u,
    PROTO_REQ_POWER       = 0x14u,
    PROTO_RSP_POWER       = 0x15u,
    PROTO_REQ_WATERING    = 0x16u,
    PROTO_RSP_WATERING    = 0x17u,
} proto_type_t;

/* PROTO_REQ_HELLO / PROTO_RSP_HELLO */
typedef struct {
    uint8_t  major;
    uint8_t  minor;
    uint8_t  patch;
    uint8_t  kind;                 /* PROTO_KIND_* */
    uint32_t serial;               /* LE */
    uint16_t capabilities;         /* LE bitmask */
} proto_hello_t;

/* PROTO_REQ_TELEMETRY / PROTO_RSP_TELEMETRY */
typedef struct {
    uint8_t  mode;                 /* PC only: PROTO_MODE_* */
    uint8_t  flags;                /* status flags */
    int16_t  pressure_kpa;         /* PC: main pressure */
    int16_t  flow_ml_min;          /* PC: flow rate */
    uint8_t  level_pct;            /* PC: tank level */
    int16_t  soil_moist_pct;       /* VC: soil moisture *10 */
    int16_t  light_lux;            /* VC: illuminance */
    int16_t  temp_c_x10;           /* ambient temperature *10 */
    int16_t  voltage_mv;           /* supply voltage mV */
} proto_telemetry_t;

/* PROTO_REQ_VALVE / PROTO_RSP_VALVE: open/close a PC line valve or a VC valve */
typedef struct {
    uint8_t  index;                /* PC: 1..4 ; VC: ignored (0) */
    uint8_t  state;                /* 0 = close, 1 = open */
} proto_valve_t;

/* PROTO_REQ_PUMP / PROTO_RSP_PUMP */
typedef struct {
    uint8_t  pump;                 /* 1 = main, 2 = reserve */
    uint8_t  state;                /* 0 = off, 1 = on */
} proto_pump_t;

/* PROTO_REQ_MODE / PROTO_RSP_MODE */
typedef struct {
    uint8_t  mode;                 /* PROTO_MODE_* */
} proto_mode_t;

/* PROTO_REQ_SELFTEST / PROTO_RSP_SELFTEST */
typedef struct {
    uint8_t  stage;                /* 0 = electronics/power, 1 = sensors,
                                      2 = communication, 3 = hydraulics */
    uint8_t  result;               /* 0 = fail, 1 = pass */
    uint8_t  checks_total;
    uint8_t  checks_failed;
} proto_selftest_t;

/* PROTO_REQ_WATERING / PROTO_RSP_WATERING: start/stop a watering run */
typedef struct {
    uint8_t  line;                 /* PC output line 1..4 */
    uint8_t  state;                /* 0 = stop, 1 = start */
    uint16_t target_ml;            /* target volume, LE */
} proto_watering_t;

/* PROTO_EVT_ALARM */
typedef struct {
    uint8_t  code;                 /* alarm code */
    uint8_t  severity;             /* 0 = warning, 1 = critical */
    int16_t  value;                /* offending value */
} proto_alarm_t;

/* Generic error code embedded as a 1-byte payload on a NAK response. */
#define PROTO_ERR_NONE       0u
#define PROTO_ERR_UNKNOWN    1u
#define PROTO_ERR_BUSY       2u
#define PROTO_ERR_RANGE      3u

#ifdef __cplusplus
}
#endif

#endif /* PROTO_H */
