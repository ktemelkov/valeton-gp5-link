#include "hardware.h"

#include <errno.h>
#include <hal/nrf_gpio.h>
#include <hal/nrf_power.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(gp5_hardware, LOG_LEVEL_INF);

#ifndef GP5_LED_ENABLED
#define GP5_LED_ENABLED 0
#endif

static const struct gpio_dt_spec pins[] = {
    GPIO_DT_SPEC_GET(DT_NODELABEL(gp5_top), gpios),
    GPIO_DT_SPEC_GET(DT_NODELABEL(gp5_bottom), gpios),
};
static const struct gpio_dt_spec led =
    GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static struct gp5_button buttons[2];
static struct gpio_callback callback;
static struct k_spinlock lock;
static bool led_state;
static uint32_t wake_mask;
static uint32_t wake_pending;

/* GPREGRET2 distinguishes our System OFF wake from other resets. */
#define SYSTEM_OFF_MARKER 0xa5

static int capture_wake_buttons(void)
{
    if (nrf_power_gpregret_get(NRF_POWER, 1) == SYSTEM_OFF_MARKER) {
        wake_mask = NRF_P0->LATCH &
                    (BIT(DT_GPIO_PIN(DT_NODELABEL(gp5_top), gpios)) |
                     BIT(DT_GPIO_PIN(DT_NODELABEL(gp5_bottom), gpios)));
    }
    nrf_power_gpregret_set(NRF_POWER, 1, 0);
    return 0;
}
SYS_INIT(capture_wake_buttons, PRE_KERNEL_1, 0);

static void on_edge(const struct device *device, struct gpio_callback *cb,
                    gpio_port_pins_t changed)
{
    ARG_UNUSED(device);
    ARG_UNUSED(cb);
    uint32_t now = k_uptime_get_32();
    for (unsigned i = 0; i < ARRAY_SIZE(pins); ++i) {
        if ((changed & BIT(pins[i].pin)) == 0) {
            continue;
        }
        int level = gpio_pin_get_raw(pins[i].port, pins[i].pin);
        if (level < 0) {
            LOG_ERR("Cannot read button %u: %d", i, level);
            continue;
        }
        k_spinlock_key_t key = k_spin_lock(&lock);
        gp5_button_edge(&buttons[i], (uint8_t)level, now);
        k_spin_unlock(&lock, key);
    }
}

int gp5_hardware_init(void)
{
    if (!gpio_is_ready_dt(&pins[0]) || !gpio_is_ready_dt(&pins[1]) ||
        !gpio_is_ready_dt(&led)) {
        LOG_ERR("GPIO device not ready");
        return -ENODEV;
    }
    if (pins[0].port != pins[1].port) {
        LOG_ERR("Button pins must share a GPIO port");
        return -EINVAL;
    }
    for (unsigned i = 0; i < ARRAY_SIZE(pins); ++i) {
        int err = gpio_pin_configure_dt(&pins[i], GPIO_INPUT);
        if (err != 0) {
            LOG_ERR("Button %u configuration failed: %d", i, err);
            return err;
        }
        int level = gpio_pin_get_raw(pins[i].port, pins[i].pin);
        if (level < 0) {
            LOG_ERR("Button %u initial read failed: %d", i, level);
            return level;
        }
        uint32_t now = k_uptime_get_32();
        if ((wake_mask & BIT(pins[i].pin)) != 0) {
            gp5_button_init_wake(&buttons[i], (uint8_t)level, now);
            wake_pending |= BIT(i);
        } else {
            gp5_button_init(&buttons[i], (uint8_t)level, now);
        }
    }
    gpio_init_callback(&callback, on_edge, BIT(pins[0].pin) | BIT(pins[1].pin));
    int err = gpio_add_callback(pins[0].port, &callback);
    if (err != 0) {
        LOG_ERR("Button callback registration failed: %d", err);
        return err;
    }
    for (unsigned i = 0; i < ARRAY_SIZE(pins); ++i) {
        err = gpio_pin_interrupt_configure_dt(&pins[i], GPIO_INT_EDGE_BOTH);
        if (err != 0) {
            LOG_ERR("Button %u interrupt configuration failed: %d", i, err);
            return err;
        }
        k_spinlock_key_t key = k_spin_lock(&lock);
        int level = gpio_pin_get_raw(pins[i].port, pins[i].pin);
        if (level >= 0 && buttons[i].level != (uint8_t)level) {
            gp5_button_edge(&buttons[i], (uint8_t)level, k_uptime_get_32());
        }
        k_spin_unlock(&lock, key);
        if (level < 0) {
            LOG_ERR("Button %u read after interrupt setup failed: %d", i, level);
            return level;
        }
    }
    /* LED polarity is assumed active-low until verified on the board. */
    err = gpio_pin_configure(led.port, led.pin, GPIO_OUTPUT_HIGH);
    if (err != 0) {
        LOG_ERR("LED setup failed: %d", err);
        return err;
    }
    return 0;
}

int gp5_hardware_poll(struct gp5_button_events *events)
{
    k_spinlock_key_t key = k_spin_lock(&lock);
    uint32_t now = k_uptime_get_32();
    int top_level = gpio_pin_get_raw(pins[0].port, pins[0].pin);
    int bottom_level = gpio_pin_get_raw(pins[1].port, pins[1].pin);
    if (top_level < 0 || bottom_level < 0) {
        k_spin_unlock(&lock, key);
        return top_level < 0 ? top_level : bottom_level;
    }
    gp5_button_edge(&buttons[0], (uint8_t)top_level, now);
    gp5_button_edge(&buttons[1], (uint8_t)bottom_level, now);
    events->top = gp5_button_poll(&buttons[0], now);
    events->top_state = buttons[0].state;
    events->bottom = gp5_button_poll(&buttons[1], now);
    events->bottom_state = buttons[1].state;
    if (events->top == GP5_BUTTON_RELEASE || events->top == GP5_BUTTON_HOLD) {
        wake_pending &= ~BIT(0);
    }
    if (events->bottom == GP5_BUTTON_RELEASE || events->bottom == GP5_BUTTON_HOLD) {
        wake_pending &= ~BIT(1);
    }
    k_spin_unlock(&lock, key);
    return 0;
}

bool gp5_hardware_wake_pending(void)
{
    return wake_pending != 0;
}

uint32_t gp5_hardware_wake_mask(void)
{
    return wake_mask;
}

void gp5_hardware_suppress(unsigned button)
{
    if (button >= ARRAY_SIZE(buttons)) {
        LOG_ERR("Invalid button index %u", button);
        return;
    }
    k_spinlock_key_t key = k_spin_lock(&lock);
    buttons[button].state = GP5_BUTTON_LONG_PRESSED;
    k_spin_unlock(&lock, key);
}

void gp5_hardware_led_toggle(void)
{
#if GP5_LED_ENABLED
    led_state = !led_state;
    int err = gpio_pin_set_raw(led.port, led.pin, led_state ? 0 : 1);
    if (err != 0) {
        LOG_ERR("LED update failed: %d", err);
    }
#else
    ARG_UNUSED(led_state);
#endif
}

int gp5_hardware_prepare_sleep(void)
{
    int err = gpio_pin_set_raw(led.port, led.pin, 1);
    if (err != 0) {
        LOG_ERR("Cannot turn LED off before sleep: %d", err);
        return err;
    }
    for (unsigned i = 0; i < ARRAY_SIZE(pins); ++i) {
        nrf_gpio_pin_latch_clear(pins[i].pin);
        err = gpio_pin_interrupt_configure_dt(&pins[i], GPIO_INT_LEVEL_ACTIVE);
        if (err != 0) {
            LOG_ERR("Cannot set button %u wake sense: %d", i, err);
            for (unsigned j = 0; j < ARRAY_SIZE(pins); ++j) {
                int restore = gpio_pin_interrupt_configure_dt(&pins[j], GPIO_INT_EDGE_BOTH);
                if (restore != 0) {
                    LOG_ERR("Cannot restore button %u interrupt: %d", j, restore);
                }
            }
            return err;
        }
    }
    nrf_power_gpregret_set(NRF_POWER, 1, SYSTEM_OFF_MARKER);
    return 0;
}
