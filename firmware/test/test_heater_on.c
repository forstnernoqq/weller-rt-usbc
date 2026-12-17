/* The heater driver compiled with HEATER_ENABLED=1 (the library itself is built with 0). */
#undef HEATER_ENABLED
#define HEATER_ENABLED 1
#include "../src/drv/heater.c"
#include "test.h"
#include "../src/sim/sim_hw.h"

static void test_enable_path(void)
{
    sim_gpio_reset();
    heater_init();
    CHECK(!heater_allowed());
    heater_set_duty_pm(500);
    CHECK(!sim_heater_pin_timer());                          /* no interlocks: output stays low */
    heater_set_interlocks(IL_ALL);
    CHECK(!heater_allowed());                                /* v2: Q3 must be on as well */
    heater_q3(true);
    CHECK(sim_q3());
    CHECK(heater_allowed());
    heater_set_duty_pm(449);
    CHECK(sim_heater_pin_timer()); CHECK(heater_is_on());
    CHECK_EQ(sim_heater_carrier_pm(), 500);                  /* 449 permille of the frame = half the carrier in the window */
    CHECK_NEAR(heater_last_duty_pm(), 449, 1);
    heater_set_duty_pm(1000);
    CHECK_EQ(sim_heater_carrier_pm(), 1000);                 /* clamped: the measurement hole stays */
    CHECK_EQ(heater_last_duty_pm(), 898);
    heater_set_duty_pm(0);
    CHECK(!sim_heater_pin_timer()); CHECK(!heater_is_on());
    CHECK_EQ(heater_last_duty_pm(), 0);
}

static void test_each_interlock_forces_off(void)
{
    const uint8_t all[] = { IL_STATE, IL_PD, IL_NOFAULT, IL_VDDA, IL_FRESH, IL_DISPLAY, IL_VH };
    for (unsigned i = 0; i < sizeof all; i++) {
        sim_gpio_reset(); heater_init(); heater_q3(true);
        heater_set_interlocks(IL_ALL);
        heater_set_duty_pm(400);
        CHECK(sim_heater_pin_timer());
        heater_set_interlocks((uint8_t)(IL_ALL & ~all[i]));  /* drop exactly one interlock */
        heater_set_duty_pm(400);
        CHECK(!sim_heater_pin_timer());                      /* the next duty update switches off */
        CHECK(!heater_is_on());
    }
}

static void test_force_off_idempotent(void)
{
    sim_gpio_reset(); heater_init(); heater_q3(true);
    heater_set_interlocks(IL_ALL); heater_set_duty_pm(300);
    heater_force_off(); heater_force_off();
    CHECK(!sim_heater_pin_timer()); CHECK(!heater_is_on()); CHECK_EQ(sim_heater_carrier_pm(), 0);
    heater_set_duty_pm(300);                                 /* can be re-enabled afterwards */
    CHECK(sim_heater_pin_timer());
    for (int i = 0; i < 1500; i++) heater_tick_1ms();
    CHECK_EQ(heater_on_ms(), 1500);
}

/* Q3: off after init, opening it forces the PWM off, and the PWM cannot start without it */
static void test_q3(void)
{
    sim_gpio_reset(); heater_init();
    CHECK(!sim_q3()); CHECK(!heater_q3_on()); CHECK_EQ(heater_q3_on_ms(), 0);
    heater_set_interlocks(IL_ALL);
    heater_set_duty_pm(300);
    CHECK(!sim_heater_pin_timer());
    heater_q3(true);
    for (int i = 0; i < 70; i++) heater_tick_1ms();
    CHECK_EQ(heater_q3_on_ms(), 70);
    heater_q3(true);                                         /* idempotent: the settle time is not restarted */
    CHECK_EQ(heater_q3_on_ms(), 70);
    heater_set_duty_pm(300);
    CHECK(sim_heater_pin_timer());
    heater_q3(false);
    CHECK(!sim_heater_pin_timer()); CHECK(!heater_is_on()); CHECK(!sim_q3()); CHECK_EQ(heater_q3_on_ms(), 0);
}

int main(void)
{
    RUN(test_q3);
    RUN(test_enable_path); RUN(test_each_interlock_forces_off); RUN(test_force_off_idempotent);
    TEST_DONE();
}
