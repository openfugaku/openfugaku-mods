/* EXR II power-controller wake alarm and supply-hold release.
 * This routine owns SPI1 from entry until power is removed. */
#include "generated/exr2.generated.h"
#include "../include/fm_camera_restart.h"

typedef unsigned int u32;

#define REG32(address) (*(volatile u32 *)(address))
#define SPI1 FM_EXR2_RESTART_SPI_BASE
#define GPIO(bank) (FM_EXR2_RESTART_GPIO_BASE + (bank) * FM_EXR2_RESTART_GPIO_STRIDE)
#define GPIO_POWER GPIO(FM_RESTART_POWER_GPIO_BANK)
#define GPIO_PANEL GPIO(FM_RESTART_PANEL_GPIO_BANK)
#define PIN (1u << FM_RESTART_GPIO_PIN)
#define PIN_MASK (PIN << 16)
#define COMMAND(reg, value) (FM_EXR2_RESTART_WRITE | ((reg) << 8) | (value))

static void spi_prepare(void)
{
    /* Stop any previous owner before dropping its chip select and flushing
     * both FIFOs. Stage 3 and late triggers can enter with different state. */
    REG32(SPI1) &= ~FM_EXR2_RESTART_SPI_ENABLE;
    while (REG32(SPI1) & FM_EXR2_RESTART_SPI_BUSY) {}
    REG32(GPIO_PANEL) = PIN_MASK | PIN;
    REG32(GPIO_POWER) = PIN_MASK | PIN;
    REG32(SPI1 + FM_EXR2_RESTART_SPI_FIFO_CONTROL) = FM_EXR2_RESTART_SPI_FIFO_RESET;
    REG32(SPI1 + FM_EXR2_RESTART_SPI_FIFO_CONTROL) = 0;
    REG32(SPI1) = FM_RESTART_SPI_IDLE_CONTROL;
    REG32(SPI1 + FM_EXR2_RESTART_SPI_FORMAT) = FM_RESTART_SPI_FORMAT_VALUE;
    REG32(SPI1 + FM_EXR2_RESTART_SPI_STATUS) = FM_EXR2_RESTART_SPI_STATUS_CLEAR;
    REG32(SPI1 + FM_EXR2_RESTART_SPI_RX_COUNT) = 1u;
    REG32(SPI1 + FM_EXR2_RESTART_SPI_TX_COUNT) = 1u;
}

static unsigned char exchange(u32 word)
{
    u32 value;
    REG32(GPIO_POWER) = PIN_MASK;
    REG32(SPI1) = FM_RESTART_SPI_IDLE_CONTROL | FM_EXR2_RESTART_SPI_ENABLE;
    REG32(SPI1 + FM_EXR2_RESTART_SPI_STATUS) = FM_EXR2_RESTART_SPI_STATUS_CLEAR;
    REG32(SPI1 + FM_EXR2_RESTART_SPI_TX) = word;
    while ((REG32(SPI1 + FM_EXR2_RESTART_SPI_RX_COUNT) & FM_EXR2_RESTART_SPI_COUNT_MASK) == 0 ||
           (REG32(SPI1 + FM_EXR2_RESTART_SPI_STATUS) & FM_EXR2_RESTART_SPI_RX_READY) == 0) {}
    value = REG32(SPI1 + FM_EXR2_RESTART_SPI_RX);
    REG32(SPI1) = FM_RESTART_SPI_IDLE_CONTROL;
    while (REG32(SPI1) & FM_EXR2_RESTART_SPI_BUSY) {}
    REG32(GPIO_POWER) = PIN_MASK | PIN;
    return (unsigned char)value;
}

__attribute__((noreturn)) void fm_camera_restart(void)
{
    unsigned char packet[FM_EXR2_RESTART_PACKET_BYTES];
    unsigned int i, sum = 0;
    __asm__ volatile ("cpsid if" ::: "memory");
    spi_prepare();
    for (i = 0; i != FM_EXR2_RESTART_PACKET_BYTES; ++i)
        packet[i] = exchange((FM_EXR2_RESTART_PACKET_REGISTER + i) << 8);
    packet[0] = 1;
    packet[1] = packet[2] = packet[3] = packet[13] = 0;
    sum = 0;
    for (i = 0; i != 15; ++i)
        sum += packet[i];
    packet[15] = (unsigned char)(0u - sum);
    for (i = 0; i != FM_EXR2_RESTART_PACKET_BYTES; ++i)
        (void)exchange(COMMAND(FM_EXR2_RESTART_PACKET_REGISTER + i, packet[i]));
    (void)exchange(COMMAND(FM_EXR2_RESTART_ALARM_LOW, 1u));
    (void)exchange(COMMAND(FM_EXR2_RESTART_ALARM_HIGH, 0u));
    (void)exchange(COMMAND(FM_EXR2_RESTART_ALARM_ENABLE, 1u));
    (void)exchange(COMMAND(FM_EXR2_RESTART_POWER_COMMAND, FM_EXR2_RESTART_POWER_OFF_VALUE));
    for (i = 0; i != FM_EXR2_RESTART_GPIO_BANKS; ++i) {
        u32 base = GPIO(i);
        REG32(base + FM_EXR2_RESTART_GPIO_CONFIG) = 0;
        REG32(base + FM_EXR2_RESTART_GPIO_MODE3) = FM_EXR2_RESTART_GPIO_INACTIVE_MASK;
        REG32(base + FM_EXR2_RESTART_GPIO_MODE4) = FM_EXR2_RESTART_GPIO_INACTIVE_MASK;
        REG32(base + FM_EXR2_RESTART_GPIO_MODE2) = FM_EXR2_RESTART_GPIO_INACTIVE_MASK;
        REG32(base + FM_EXR2_RESTART_GPIO_MODE1) = FM_EXR2_RESTART_GPIO_INACTIVE_MASK;
        REG32(base + FM_EXR2_RESTART_GPIO_OUTPUT) = FM_EXR2_RESTART_GPIO_INACTIVE_MASK;
    }
    REG32(FM_EXR2_RESTART_POWER_HOLD) &= ~FM_EXR2_RESTART_POWER_HOLD_MASK;
    for (;;) {}
}
