#include "wokwi-api.h"
#include <stddef.h>

enum event_kind { DOOR, TEMP, SHOCK, FAULT };

typedef struct {
    uint32_t ms;
    enum event_kind kind;
    uint8_t value;
} event_t;

#include "timeline.h"

typedef struct {
    pin_t door, analog, fault;
    timer_t timer;
    const event_t *events;
    size_t count, next;
    uint8_t registers[128];
    uint8_t address;
    bool address_pending;
    bool shock;
    timer_t release;
    uint64_t last_edge_ns;
    uint64_t last_door_ns;
    unsigned int burst_edges;
} rack_fixture_t;

static rack_fixture_t fixture;

static bool imu_connect(void *data, uint32_t address, bool read)
{
    rack_fixture_t *state = data;
    (void)address;
    if (!read) state->address_pending = true;
    return true;
}

static uint8_t imu_read(void *data)
{
    rack_fixture_t *state = data;
    uint8_t address = state->address++ & 0x7f;
    if (address == 0x3b) return state->shock ? 0x70 : 0x00;
    if (address == 0x3f) return 0x40;
    if (address == 0x75) return 0x68;
    return state->registers[address];
}

static bool imu_write(void *data, uint8_t value)
{
    rack_fixture_t *state = data;
    if (state->address_pending) {
        state->address = value;
        state->address_pending = false;
    } else {
        state->registers[state->address++ & 0x7f] = value;
    }
    return true;
}

static void drive(rack_fixture_t *state, const event_t *event)
{
    switch (event->kind) {
    case DOOR:
        pin_write(state->door, event->value);
        break;
    case TEMP:
        (void)pin_dac_write(state->analog, event->value ? 0.936f : 0.379f);
        break;
    case SHOCK:
        state->shock = event->value != 0;
        break;
    case FAULT:
        pin_mode(state->fault, event->value ? OUTPUT_LOW : INPUT);
        break;
    }
}

static void advance(void *data)
{
    rack_fixture_t *state = data;
    uint32_t current = state->events[state->next].ms;
    do {
        drive(state, &state->events[state->next++]);
    } while (state->next < state->count && state->events[state->next].ms == current);
    if (state->next < state->count) {
        timer_start(state->timer, (state->events[state->next].ms - current) * 1000U, false);
    }
}

static void close_door(void *data)
{
    rack_fixture_t *state = data;
    pin_write(state->door, 0U);
}

static void monitor_transmitter(void *data, pin_t pin, uint32_t value)
{
    rack_fixture_t *state = data;
    uint64_t now = get_sim_nanos();
    (void)pin;
    (void)value;

    if (now - state->last_edge_ns > 3000000U) {
        state->burst_edges = 0U;
    }
    state->last_edge_ns = now;
    if (++state->burst_edges == 750U &&
        now > 3000000000ULL && now < 196000000000ULL &&
        (state->last_door_ns == 0 || now - state->last_door_ns > 4800000000ULL)) {
        state->last_door_ns = now;
        pin_write(state->door, 1U);
        timer_start(state->release, 760000U, false);
    }
}

#define USE(events_) state->events = events_; state->count = sizeof(events_) / sizeof(*(events_))

void chip_init(void)
{
    rack_fixture_t *state = &fixture;
    uint32_t mode = attr_read(attr_init("mode", 0U));
    state->door = pin_init("DOOR", OUTPUT_LOW);
    state->analog = pin_init("TEMP", ANALOG);
    state->fault = pin_init("FAULT", mode == 2U ? OUTPUT_LOW : INPUT);
    (void)pin_dac_write(state->analog, 0.379f);

    if (mode == 4U) {
        pin_t observe = pin_init("OBS", INPUT);
        const timer_config_t release = {.callback = close_door, .user_data = state};
        const pin_watch_config_t watch = {
            .user_data = state, .edge = BOTH, .pin_change = monitor_transmitter,
        };
        state->release = timer_init(&release);
        pin_watch(observe, &watch);
        return;
    }

    if (mode == 0U || mode == 5U) {
        i2c_config_t imu = {.user_data = state, .address = 0x68,
                            .sda = pin_init("SDA", INPUT), .scl = pin_init("SCL", INPUT),
                            .connect = imu_connect, .read = imu_read, .write = imu_write};
        (void)i2c_init(&imu);
        if (mode == 0U) { USE(s3); } else { USE(functional); }
    } else if (mode == 1U) {
        USE(fault_runtime);
    } else {
        USE(fault_startup);
    }
    timer_config_t timer = {.callback = advance, .user_data = state};
    state->timer = timer_init(&timer);
    timer_start(state->timer, state->events[0].ms * 1000U, false);
}
