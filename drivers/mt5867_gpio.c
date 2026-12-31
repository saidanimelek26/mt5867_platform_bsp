#include <stdint.h>
#include "mt5867_riu.h"
#include "mt5867_gpio_table.h"
#include "mt5867_drivers.h"

static const mt5867_gpio_desc_t *gpio_lookup(uint32_t pin)
{
    if (pin < 1U || pin > MT5867_GPIO_MAX_PIN) {
        return NULL;
    }
    const mt5867_gpio_desc_t *d = &mt5867_gpio_table[pin];
    if (d->oen_reg == 0U && d->out_reg == 0U && d->in_reg == 0U) {
        return NULL;
    }
    return d;
}

int mt5867_gpio_set_input(uint32_t pin)
{
    const mt5867_gpio_desc_t *d = gpio_lookup(pin);
    if (!d) {
        return -1;
    }
    mt5867_riu_write_bit(d->oen_reg, d->oen_mask, 1); /* OEN active-low */
    return 0;
}

int mt5867_gpio_set_output(uint32_t pin, int level)
{
    const mt5867_gpio_desc_t *d = gpio_lookup(pin);
    if (!d) {
        return -1;
    }
    mt5867_riu_write_bit(d->out_reg, d->out_mask, level ? 1 : 0);
    mt5867_riu_write_bit(d->oen_reg, d->oen_mask, 0);
    return 0;
}

int mt5867_gpio_get_dir(uint32_t pin)
{
    const mt5867_gpio_desc_t *d = gpio_lookup(pin);
    if (!d) {
        return -1;
    }
    return (mt5867_riu_read8(d->oen_reg) & d->oen_mask) ? 1 : 0;
}

int mt5867_gpio_get_val(uint32_t pin)
{
    const mt5867_gpio_desc_t *d = gpio_lookup(pin);
    if (!d) {
        return -1;
    }
    return (mt5867_riu_read8(d->in_reg) & d->in_mask) ? 1 : 0;
}
